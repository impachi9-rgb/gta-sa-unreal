"""Run the computing parts of the 1.0 US CAEAudioHardware and CAEAudioUtility in Unicorn.

Two kinds of fixture lines:

  convert <bytes|ms> <value> <rate> <channels> | <result>
      CAEAudioUtility::ConvertFromBytesToMS (0x4D9EF0) and ConvertFromMSToBytes (0x4D9F40).

  channel_frequency <static|stream> <original> <current> <factor> | <stored> <DirectSound calls>
      CAEAudioChannel::SetFrequencyScalingFactor (0x4D7D00) of a static channel and
      CAEStreamingChannel::SetFrequencyScalingFactor (0x4F2060) with CAEAudioChannel::SetFrequency
      (0x4D7A50), for a factor other than 0 on a channel that is not paused, over a stand-in
      DirectSound buffer whose SetFrequency (+0x44) is recorded.

  sequence ... then one line per call on one CAEAudioHardware object, as the sound manager drives
  it: AllocateChannels (0x5B9340), SetChannelVolume (0x4D8870), SetChannelFlags (0x4D9500),
  SetChannelFrequencyScalingFactor (0x4D8960), GetChannelPlayTimes (0x4D8820), PlaySound
  (0x4D86B0), PauseAllSounds (0x4D95F0), StopSound (0x4D88E0) and RescaleChannelVolumes
  (0x4D8990), the volume and ducking pass that Service and ResumeAllSounds run.

The channels are stand-ins: their virtual GetPlayTime (+0xC) and GetLength (+0x10) return
generated values, and Play (+0x14), Stop (+0x1C), SetFrequencyScalingFactor (+0x20) and the
non-virtual CAEAudioChannel::SetVolume (0x4D7C60) are recorded. CAEMP3BankLoader::GetSoundBuffer
(0x4E0280), GetLoopOffset (0x4E0380) and CAEStaticChannel::SetAudioBuffer (0x4F0C40) answer
with generated values. The CRT pow (0x822130, SSE2 path), floor and CAEAudioUtility::AudioLog10
(0x4D9E50) run unmodified. Floats are written as their bits. Only generated data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

import prepare_collision_oracle as collision
from prepare_ped_physics_oracle import EXE_HASH, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_MXCSR

BYTES_TO_MS, MS_TO_BYTES = 0x4D9EF0, 0x4D9F40
ALLOCATE, SET_VOLUME, SET_FLAGS, SET_FREQUENCY = 0x5B9340, 0x4D8870, 0x4D9500, 0x4D8960
PLAY_TIMES, PLAY_SOUND, PAUSE_ALL, STOP_SOUND, RESCALE = 0x4D8820, 0x4D86B0, 0x4D95F0, 0x4D88E0, 0x4D8990
CHANNEL_SET_VOLUME = 0x4D7C60
GET_SOUND_BUFFER, GET_LOOP_OFFSET, SET_AUDIO_BUFFER = 0x4E0280, 0x4E0380, 0x4F0C40
SSE2_AVAILABLE = 0xC9C400
CHANNEL_SET_FREQUENCY_FACTOR, STREAM_SET_FREQUENCY_FACTOR = 0x4D7D00, 0x4F2060

CHANNELS = 64
HARDWARE = collision.HEAP            # the CAEAudioHardware object
CHANNEL_OBJECTS = HARDWARE + 0x2000  # 64 stand-in channels of 0x40 bytes
VTABLE = HARDWARE + 0x3000
STUBS = collision.RETURN + 0x1000    # one ret per virtual slot
PLAY_TIMES_OUT = HARDWARE + 0x3400
SOUND_BUFFER = HARDWARE + 0x3800
DS_BUFFER = HARDWARE + 0x4000         # a stand-in IDirectSoundBuffer
DS_VTABLE = HARDWARE + 0x4100
DS_STUBS = collision.RETURN + 0x2000
AUDIO_CHANNEL = HARDWARE + 0x5000     # a CAEAudioChannel / CAEStreamingChannel (0x60100 bytes)

# CAEAudioHardware fields (offsets read from the functions above).
INITIALISED = 0x0
PREV_SECONDARY_SLOW, PREV_GLOBAL_SLOW = 0x2, 0x3
FLAGS = 0x6               # int16[64]
NUM_AVAILABLE = 0x8C
NUM_CHANNELS = 0x8E
IN_SLOT = 0x90            # uint16[64]
VOLUMES = 0x110           # float[64]
GAINS = 0x210             # float[64]
FREQUENCY_FACTORS = 0x310  # float[64]
MUSIC_MASTER, EFFECTS_MASTER, MUSIC_FADER, EFFECTS_FADER = 0x410, 0x414, 0x418, 0x41C
NON_STREAM_FADER, STREAM_FADER = 0x420, 0x424
PREV_MAX_SECONDARY, PREV_MAX_GLOBAL = 0x428, 0x42C
BANK_LOADER = 0xD98
EFFECTS_3D = 0xDA8
CHANNEL_POINTERS = 0xE64
CHANNEL_FLAGS_FIELD = 0x28  # CAEAudioChannel::m_nFlags, written by PlaySound

SLOTS = {0x4: 'service', 0x8: 'playing', 0xC: 'playtime', 0x10: 'length', 0x14: 'play', 0x18: 'synch',
         0x1C: 'stop', 0x20: 'frequency'}
ARGUMENTS = {'service': 0, 'playing': 0, 'playtime': 0, 'length': 0, 'play': 3, 'synch': 0, 'stop': 0,
             'frequency': 1}


class HardwareOracle(collision.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.write(SSE2_AVAILABLE, '<II', 1, 1)
        self.play_time = [-1] * CHANNELS
        self.length = [0] * CHANNELS
        self.calls = []
        self.buffer = (1, 1000, 22050, -1, 1)  # present, size, rate, loop offset, SetAudioBuffer result
        for offset, name in SLOTS.items():
            self.write(VTABLE + offset, '<I', STUBS + offset)
            self.uc.mem_write(STUBS + offset, b'\xC3')
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u, name=name: self.virtual(uc, name),
                             begin=STUBS + offset, end=STUBS + offset)
        for slot in range(0, 0x80, 4):
            self.write(DS_VTABLE + slot, '<I', DS_STUBS + slot)
            self.uc.mem_write(DS_STUBS + slot, b'\xC3')
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u, slot=slot: self.direct_sound(uc, slot),
                             begin=DS_STUBS + slot, end=DS_STUBS + slot)
        self.write(DS_BUFFER, '<I', DS_VTABLE)
        for address, handler in ((CHANNEL_SET_VOLUME, self.set_volume), (GET_SOUND_BUFFER, self.sound_buffer),
                                 (GET_LOOP_OFFSET, self.loop_offset), (SET_AUDIO_BUFFER, self.set_audio_buffer)):
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u, h=handler: h(uc), begin=address, end=address)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def call(self, address, *args, ecx=None, count=50_000_000):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, ecx=ecx, count=count)

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def arg(self, uc, index):
        return struct.unpack('<I', uc.mem_read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * index, 4))[0]

    def channel_of(self, uc):
        return (uc.reg_read(UC_X86_REG_ECX) - CHANNEL_OBJECTS) // 0x40

    def virtual(self, uc, name):
        index = self.channel_of(uc)
        value = 0
        if name == 'playtime':
            value = self.play_time[index]
        elif name == 'length':
            value = self.length[index]
        elif name in ('play', 'stop', 'frequency'):
            self.calls.append(f'{name}:{index}:' + ','.join('%08x' % self.arg(uc, i) for i in range(ARGUMENTS[name])))
        self.ret(uc, value, 4 * ARGUMENTS[name])

    def direct_sound(self, uc, slot):
        # COM methods are stdcall with the interface first; only SetFrequency (+0x44) is expected.
        if slot != 0x44:
            raise RuntimeError(f'unexpected IDirectSoundBuffer method +{slot:#x}')
        self.calls.append('setfrequency:%d' % self.arg(uc, 1))
        self.ret(uc, 0, 8)

    def set_volume(self, uc):
        self.calls.append(f'volume:{self.channel_of(uc)}:%08x' % self.arg(uc, 0))
        self.ret(uc, 0, 4)

    def sound_buffer(self, uc):
        present, size, rate, _, _ = self.buffer
        if present:
            self.write(self.arg(uc, 2), '<I', size)
            self.write(self.arg(uc, 3), '<H', rate)
        self.ret(uc, SOUND_BUFFER if present else 0, 16)

    def loop_offset(self, uc):
        self.ret(uc, self.buffer[3], 8)

    def set_audio_buffer(self, uc):
        self.ret(uc, self.buffer[4], 24)

    def state(self):
        h = HARDWARE
        fields = [str(self.read(h + NUM_AVAILABLE, '<H')[0]),
                  ' '.join(str(v) for v in self.read(h + IN_SLOT, '<64H')),
                  ' '.join(str(v) for v in self.read(h + FLAGS, '<64h')),
                  ' '.join('%08x' % v for v in self.read(h + VOLUMES, '<64I')),
                  ' '.join('%08x' % v for v in self.read(h + GAINS, '<64I')),
                  ' '.join('%08x' % v for v in self.read(h + FREQUENCY_FACTORS, '<64I')),
                  '%08x %08x %d %d' % (*self.read(h + PREV_MAX_SECONDARY, '<II'),
                                       *self.read(h + PREV_SECONDARY_SLOW, '<BB')),
                  ' '.join(str(self.read(CHANNEL_OBJECTS + 0x40 * i + CHANNEL_FLAGS_FIELD, '<i')[0])
                           for i in range(CHANNELS))]
        return ' / '.join(fields)


def random_volume(rng):
    return f32(rng.choice([rng.uniform(-100, 0), rng.uniform(-40, 10), -100.0, 0.0, -0.0, rng.uniform(-3, 3),
                           rng.uniform(-100, 20)]))


def random_flags(rng):
    if rng.random() < 0.3:
        return rng.randrange(65536) - 32768
    flags = 0
    for bit in (0x1, 0x2, 0x4, 0x10, 0x20, 0x40, 0x80, 0x8, 0x200):
        if rng.random() < 0.3:
            flags |= bit
    return flags


def randomise_channels(o, rng):
    busy = rng.random() < 0.5  # a scene where most channels play
    for i in range(CHANNELS):
        o.length[i] = rng.choice([rng.randint(1, 30000), rng.randint(1, 3000), 0, 32767, rng.randint(-32768, -1),
                                  rng.randint(32768, 300000)])
        if busy and rng.random() < 0.85:
            o.play_time[i] = rng.randint(0, max(o.length[i], 1))
        else:
            o.play_time[i] = rng.choice([-1, -1, rng.randint(0, max(o.length[i], 1)), rng.randint(0, 40000),
                                         rng.randint(-8, -2), o.length[i], rng.randint(0, 70000)])


def prepare(args):
    o = HardwareOracle(args.exe)
    rng = random.Random(0x4D8990)
    counts = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.conversions):
            rate = rng.choice([22050, 24000, 32000, 44100, 48000, 8000, rng.randint(1, 96000), 0x7FFFFFFF,
                               rng.getrandbits(32)])
            channels = rng.choice([1, 2, 1, 2, rng.randrange(65536)])
            value = rng.choice([rng.randrange(1 << 20), rng.randrange(1 << 32), rng.randrange(60000), 0,
                                0x80000000, 0xFFFFFFFF])
            for kind, address in (('bytes', BYTES_TO_MS), ('ms', MS_TO_BYTES)):
                if channels * rate == 0 and kind == 'bytes':
                    continue  # divides by zero
                result = o.call(address, value, rate, channels)
                out.write(f'convert {kind} {value} {rate} {channels} | {result}\n')
                counts['convert'] = counts.get('convert', 0) + 1
        for _ in range(args.frequencies):
            kind = rng.choice(['static', 'stream'])
            original = rng.choice([22050, 24000, 44100, 48000, 32000, rng.randint(1, 100000), rng.getrandbits(32)])
            current = rng.choice([0, original & 0xFFFF, rng.randrange(65536)])
            factor = f32(rng.choice([1.0, rng.uniform(0.01, 3.0), rng.uniform(0.9, 1.1), 2.0, 1.5, -rng.random()]))
            o.uc.mem_write(AUDIO_CHANNEL, bytes(0x60100))
            o.write(AUDIO_CHANNEL + 0x8, '<I', DS_BUFFER)
            o.write(AUDIO_CHANNEL + 0x3C, '<I', current)
            o.write(AUDIO_CHANNEL + 0x40, '<I', original)
            o.write(AUDIO_CHANNEL + 0x60074, '<i', -3)  # a streaming channel that plays
            o.calls = []
            o.call(CHANNEL_SET_FREQUENCY_FACTOR if kind == 'static' else STREAM_SET_FREQUENCY_FACTOR, bits(factor),
                   ecx=AUDIO_CHANNEL)
            stored = o.read(AUDIO_CHANNEL + 0x3C, '<I')[0]
            calls = ' '.join(o.calls) or '-'
            out.write(f'channel_frequency {kind} {original} {current} {bits(factor):08x} | {stored} {calls}\n')
            counts['frequency_channel'] = counts.get('frequency_channel', 0) + 1
        for sequence in range(args.sequences):
            o.uc.mem_write(HARDWARE, bytes(0x3000))  # the hardware object and the stand-in channels
            channels = rng.choice([48, 48, 64, 16, 1, rng.randint(1, 64)])
            o.write(HARDWARE + INITIALISED, '<B', 1)
            o.write(HARDWARE + NUM_CHANNELS, '<H', channels)
            o.write(HARDWARE + NUM_AVAILABLE, '<H', channels)
            o.write(HARDWARE + EFFECTS_3D, '<B', 0)
            o.write(HARDWARE + BANK_LOADER, '<I', HARDWARE + 0x3C00)
            for i in range(CHANNELS):
                o.write(CHANNEL_OBJECTS + 0x40 * i, '<I', VTABLE)
                o.write(HARDWARE + CHANNEL_POINTERS + 4 * i, '<I', CHANNEL_OBJECTS + 0x40 * i)
            faders = [f32(rng.choice([1.0, 1.0, rng.random(), 0.0, rng.uniform(0, 1.5)])) for _ in range(6)]
            o.write(HARDWARE + MUSIC_MASTER, '<6f', *faders)
            out.write(f'sequence {sequence} {channels} ' + ' '.join('%08x' % bits(v) for v in faders) + '\n')
            for _ in range(args.operations):
                op = rng.choice(['allocate'] * 2 + ['volume'] * 6 + ['flags'] * 3 + ['frequency'] * 2 +
                                ['playtimes'] * 2 + ['play'] * 3 + ['rescale'] * 5 + ['pause', 'stop', 'faders'] +
                                ['scene'] * 2)
                o.calls = []
                result = ''
                channel = rng.choice([rng.randrange(CHANNELS), rng.randrange(8), 0, -1, rng.randrange(-32768, 0)])
                slot = rng.choice([0, 0, rng.randrange(8), rng.randrange(65536)])
                allocated = [(i, n) for i, n in enumerate(o.read(HARDWARE + IN_SLOT, '<64H')) if n]
                if allocated and rng.random() < 0.7:
                    channel, n = rng.choice(allocated)  # a real sound manager handle and slot
                    slot = rng.randrange(n)
                if op in ('playtimes', 'rescale', 'play'):
                    randomise_channels(o, rng)
                if op == 'allocate':
                    count = rng.choice([rng.randint(1, 8), 1, 0, rng.randint(1, 70), rng.randrange(65536)])
                    result = str(o.call(ALLOCATE, count, ecx=HARDWARE) & 0xFFFF)
                    line = f'allocate {count}'
                elif op == 'volume':
                    volume = random_volume(rng)
                    o.call(SET_VOLUME, channel & 0xFFFF, slot, bits(volume), 0, ecx=HARDWARE)
                    line = f'volume {channel} {slot} %08x' % bits(volume)
                elif op == 'flags':
                    flags = random_flags(rng)
                    o.call(SET_FLAGS, channel & 0xFFFF, slot, flags & 0xFFFF, ecx=HARDWARE)
                    line = f'flags {channel} {slot} {flags}'
                elif op == 'frequency':
                    factor = f32(rng.choice([1.0, rng.uniform(0, 2), 0.0, rng.uniform(0.5, 1.5)]))
                    o.call(SET_FREQUENCY, channel & 0xFFFF, slot, bits(factor), ecx=HARDWARE)
                    line = f'frequency {channel} {slot} %08x' % bits(factor)
                elif op == 'playtimes':
                    # Only allocated channels: with no sounds in the slot the executable's count
                    # (number - 1, unsigned) runs through the whole address space.
                    starts = [i for i, n in enumerate(o.read(HARDWARE + IN_SLOT, '<64H')) if n]
                    if not starts:
                        continue
                    channel = rng.choice(starts)
                    o.uc.mem_write(PLAY_TIMES_OUT, struct.pack('<64h', *([0x5A5A] * 64)))
                    o.call(PLAY_TIMES, channel & 0xFFFF, PLAY_TIMES_OUT, ecx=HARDWARE)
                    result = ' '.join(str(v) for v in o.read(PLAY_TIMES_OUT, '<64h'))
                    line = f'playtimes {channel}'
                elif op == 'play':
                    o.buffer = (int(rng.random() < 0.9), rng.randint(2, 200000), rng.choice([22050, 24000, 44100]),
                                rng.choice([-1, rng.randint(0, 5000)]), int(rng.random() < 0.9))
                    position = rng.choice([0, rng.randint(1, 100), rng.randint(1, 30000), -1, rng.randint(-32768, -1),
                                           rng.randint(0, 32767)])
                    flags = random_flags(rng)
                    speed = f32(rng.choice([1.0, rng.uniform(0.5, 2)]))
                    sound, bank_slot = rng.randrange(400), rng.randrange(45)
                    o.call(PLAY_SOUND, channel & 0xFFFF, slot, sound, bank_slot, position & 0xFFFF, flags & 0xFFFF,
                           bits(speed), ecx=HARDWARE)
                    line = (f'play {channel} {slot} {sound} {bank_slot} {position} {flags} %08x ' % bits(speed)
                            + ' '.join(map(str, o.buffer)))
                elif op == 'pause':
                    o.call(PAUSE_ALL, ecx=HARDWARE)
                    line = 'pause'
                elif op == 'stop':
                    o.call(STOP_SOUND, channel & 0xFFFF, slot, ecx=HARDWARE)
                    line = f'stop {channel} {slot}'
                elif op == 'scene':
                    # Every channel's volume and flags at once, as a busy frame leaves them: mostly
                    # audible levels, a few unduckable, secondary or near-end sounds.
                    volumes = [f32(rng.choice([rng.uniform(-30, 0), rng.uniform(-60, 5), -100.0, -0.0, 0.0])) for _ in range(CHANNELS)]
                    flags = [rng.choice([0, 0, 0x1, 0x2, 0x40, 0x80, 0x41, 0x21, 0x37, 0x3, 0x10, random_flags(rng)])
                             for _ in range(CHANNELS)]
                    o.write(HARDWARE + VOLUMES, '<64f', *volumes)
                    o.write(HARDWARE + FLAGS, '<64h', *flags)
                    line = ('scene ' + ' '.join('%08x' % bits(v) for v in volumes) + ' ' +
                            ' '.join(str(v) for v in flags))
                elif op == 'faders':
                    faders = [f32(rng.choice([1.0, rng.random(), 0.0, rng.uniform(0, 1.5)])) for _ in range(6)]
                    o.write(HARDWARE + MUSIC_MASTER, '<6f', *faders)
                    line = 'faders ' + ' '.join('%08x' % bits(v) for v in faders)
                else:
                    o.call(RESCALE, ecx=HARDWARE)
                    line = 'rescale'
                if op in ('playtimes', 'rescale', 'play'):
                    line += ' ; ' + ' '.join(f'{t},{n}' for t, n in zip(o.play_time, o.length))
                calls = ' '.join(o.calls) or '-'
                out.write(f'{line} | {result} | {calls} | {o.state()}\n')
                counts[op] = counts.get(op, 0) + 1
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original CAEAudioHardware and CAEAudioUtility functions, stand-in channels'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'audio hardware cases {counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--conversions', type=int, default=4000)
    parser.add_argument('--frequencies', type=int, default=3000)
    parser.add_argument('--sequences', type=int, default=40)
    parser.add_argument('--operations', type=int, default=400)
    prepare(parser.parse_args())

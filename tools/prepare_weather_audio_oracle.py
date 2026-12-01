"""Run the weather sounds of the 1.0 US executable in Unicorn for tests/weather_audio_comparison.cpp.

CAEWeatherAudioEntity's Service (0x5052F0), UpdateParameters (0x505A00) and AddAudioEvent
(0x506800, thunder) run as they are, with CAESound::Initialise, GetPiecewiseLinear (0x4D9D90),
the random helpers 0x4D9C50 / ResolveProbability 0x4D9C80 and the CRT pow. Replaced and recorded:

  A:bank,slot,result   CAEAudioHardware::IsSoundBankLoaded (answer from the step's bank set)
  B:bank,slot          CAEAudioHardware::LoadSoundBank
  E:event,count        CAESoundManager::AreSoundsOfThisEventPlayingForThisEntity
  S:...                CAESoundManager::RequestNewSound: the sound as CAESound::Initialise made it
  K                    CAESound::StopSoundAndForget
  I:loop,args / P:loop,args / U:loop,args / W:loop,result / L:loop
                       the rain twin loops (0xB6BB18 left = 0, 0xB6BBC0 right = 1): Initialise,
                       PlayTwinLoopSound, UpdateTwinLoopSound, DoSoundsSwitchThisFrame,
                       StopSoundAndForget; whether a loop is active is the step's choice
  rand                 _rand (0x821B1E) is the CRT generator with a known state, as the port's
                       CrtRandom; CCullZones::PlayerNoRain/CamNoRain answer the step's flags,
                       CWorld::FindPlayerPed answers none and ProcessLineOfSight finds nothing.

FYL2X of zero runs as the x87 does (minus infinity), see prepare_collision_audio_oracle.py.
After each step: the statics (0x8CC30C rain volume, 0x8CC310 last drop, 0x8CC2C0 gust, 0x8CC2C4
wind speed, 0xB6BAFC / 0xB6BAF8 gust volume and speed, entity +0x7C thunder variation) and, for
UpdateParameters, the sound's volume and speed. Floats are written as their bits. Only generated
oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from prepare_collision_audio_oracle import CollisionAudioOracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

SERVICE = 0x5052F0
UPDATE_PARAMETERS = 0x505A00
ADD_AUDIO_EVENT = 0x506800
FUNCTION_RANGES = ((0x5052F0, 0x505A00), (0x505A00, 0x506800), (0x506800, 0x506B10))

IS_SOUND_BANK_LOADED = 0x4D88C0
LOAD_SOUND_BANK = 0x4D88A0
EVENTS_PLAYING = 0x4EF570
REQUEST_NEW_SOUND = 0x4EFB10
SOUND_STOP_AND_FORGET = 0x4EF850
LOOP_INITIALISE = 0x4F28A0
LOOP_PLAY = 0x4F2CB0
LOOP_UPDATE = 0x4F29A0
LOOP_SWITCH = 0x4F2CA0
LOOP_STOP = 0x4F2960
CRT_RAND = 0x821B1E
PLAYER_NO_RAIN = 0x72DDC0
CAM_NO_RAIN = 0x72DDB0
FIND_PLAYER_PED = 0x56E210
LINE_OF_SIGHT = 0x56BA00

LOOPS = (0xB6BB18, 0xB6BBC0)
LOOP_ACTIVE = 0x88
RAIN, WIND_CLIPPED, LIGHTNING = 0xC81324, 0xC812EC, 0xC812C4
AREA = 0xB72914
CAMERA_MATRIX, CAMERA_PLACEMENT = 0xB6F03C, 0xB6F02C
EVENT_VOLUMES = 0xBD00F8
RAIN_VOLUME, LAST_DROP = 0x8CC30C, 0x8CC310
GUST, WIND_SPEED = 0x8CC2C0, 0x8CC2C4
GUST_VOLUME, GUST_SPEED = 0xB6BAFC, 0xB6BAF8
NOISE_STATE = (0xB6BC68, 0xB6BC6C, 0xB6BC70, 0xB6BC74)
SOUND_SIZE = 0x74
ENTITY_SIZE = 0x100
THUNDER_VARIATION = 0x7C

# Address -> bytes the callee pops (thiscall/stdcall); cdecl helpers pop nothing.
HOOKS = {IS_SOUND_BANK_LOADED: 8, LOAD_SOUND_BANK: 8, EVENTS_PLAYING: 8, REQUEST_NEW_SOUND: 4,
         SOUND_STOP_AND_FORGET: 0, LOOP_INITIALISE: 0x20, LOOP_PLAY: 0x20, LOOP_UPDATE: 0x14, LOOP_SWITCH: 0,
         LOOP_STOP: 0, CRT_RAND: 0, PLAYER_NO_RAIN: 0, CAM_NO_RAIN: 0, FIND_PLAYER_PED: 0, LINE_OF_SIGHT: 0}

BANKS = ((0x3B, 0), (0x69, 6), (0x34, 4))


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(bits):
    return f'{bits & 0xFFFFFFFF:08x}'


class WeatherAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.volumes = self.alloc(bytes(0xB160))
        self.uc.mem_write(EVENT_VOLUMES, struct.pack('<I', self.volumes))
        self.entity = self.alloc(bytes(ENTITY_SIZE))
        self.uc.mem_write(CAMERA_MATRIX, struct.pack('<I', 0))
        self.mark = self.top
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        image = self.uc.mem_read(0x400000, 0x1200000)
        for begin, end in FUNCTION_RANGES:
            for at in range(begin, end - 1):
                if image[at - 0x400000] == 0xD9 and image[at - 0x400000 + 1] == 0xF1:
                    self.uc.hook_add(UC_HOOK_CODE, self.fyl2x, begin=at, end=at)
        self.rand_state = 1

    fyl2x = CollisionAudioOracle.fyl2x

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<8I')
        result = 0
        loop = LOOPS.index(ecx) if ecx in LOOPS else -1
        if address == IS_SOUND_BANK_LOADED:
            bank, slot = struct.unpack('<hh', struct.pack('<HH', args[0] & 0xFFFF, args[1] & 0xFFFF))
            result = int((bank, slot) in self.banks)
            self.events.append(f'A:{bank},{slot},{result}')
        elif address == LOAD_SOUND_BANK:
            bank, slot = struct.unpack('<hh', struct.pack('<HH', args[0] & 0xFFFF, args[1] & 0xFFFF))
            self.events.append(f'B:{bank},{slot}')
        elif address == EVENTS_PLAYING:
            if args[1] != self.entity:
                raise RuntimeError('events of another entity')
            event = struct.unpack('<i', struct.pack('<I', args[0]))[0]
            result = self.playing.get(event, 0)
            self.events.append(f'E:{event},{result}')
        elif address == REQUEST_NEW_SOUND:
            sound = args[0]
            slot, sfx, entity, physical, event = self.read(sound, '<hhIIi')
            volume, rolloff, speed, variance = self.read(sound + 0x14, '<4I')
            x, y, z = self.read(sound + 0x24, '<3I')
            doppler, = self.read(sound + 0x50, '<I')
            delay, = self.read(sound + 0x54, '<B')
            flags, = self.read(sound + 0x56, '<H')
            playtime, = self.read(sound + 0x5C, '<h')
            if physical:
                raise RuntimeError('a weather sound held a physical entity')
            self.events.append('S:' + ','.join(map(str, (
                slot, sfx, hexf(volume), hexf(rolloff), hexf(speed), hexf(doppler), delay, flags, hexf(variance),
                playtime, event, hexf(x), hexf(y), hexf(z), int(entity == self.entity)))))
            result = self.alloc(bytes(uc.mem_read(sound, SOUND_SIZE)))
            uc.mem_write(sound + 0x8, bytes(4))
        elif address == SOUND_STOP_AND_FORGET:
            self.events.append('K')
        elif address == LOOP_INITIALISE:
            slot, a, b = (struct.unpack('<h', struct.pack('<H', v & 0xFFFF))[0] for v in args[:3])
            parent = int(args[3] == self.entity)
            swap_min, swap_max = args[4] & 0xFFFF, args[5] & 0xFFFF
            start_a, start_b = (struct.unpack('<h', struct.pack('<H', v & 0xFFFF))[0] for v in args[6:8])
            self.events.append(f'I:{loop},{slot},{a},{b},{parent},{swap_min},{swap_max},{start_a},{start_b}')
        elif address == LOOP_PLAY:
            self.events.append(f'P:{loop},' + ','.join(hexf(v) for v in args[:7]) + f',{args[7] & 0xFFFF}')
        elif address == LOOP_UPDATE:
            self.events.append(f'U:{loop},' + ','.join(hexf(v) for v in args[:5]))
        elif address == LOOP_SWITCH:
            result = int(self.switches[loop])
            self.events.append(f'W:{loop},{result}')
        elif address == LOOP_STOP:
            self.events.append(f'L:{loop}')
        elif address == CRT_RAND:
            self.rand_state = (self.rand_state * 214013 + 2531011) & 0xFFFFFFFF
            result = (self.rand_state >> 16) & 0x7FFF
        elif address == PLAYER_NO_RAIN:
            result = int(self.inputs['playerNoRain'])
        elif address == CAM_NO_RAIN:
            result = int(self.inputs['camNoRain'])
        elif address in (FIND_PLAYER_PED, LINE_OF_SIGHT):
            result = 0
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def set_statics(self, s):
        self.uc.mem_write(RAIN_VOLUME, struct.pack('<I', s['rain']))
        self.uc.mem_write(LAST_DROP, struct.pack('<h', s['drop']))
        self.uc.mem_write(GUST, bytes([int(s['gust'])]))
        self.uc.mem_write(WIND_SPEED, struct.pack('<I', s['speed']))
        self.uc.mem_write(GUST_VOLUME, struct.pack('<I', s['gustVolume']))
        self.uc.mem_write(GUST_SPEED, struct.pack('<I', s['gustSpeed']))
        self.uc.mem_write(self.entity + THUNDER_VARIATION, bytes([s['variation']]))
        for address in NOISE_STATE:
            self.uc.mem_write(address, bytes(4))

    def get_statics(self):
        rain, = self.read(RAIN_VOLUME, '<I')
        drop, = self.read(LAST_DROP, '<h')
        gust, = self.read(GUST, '<B')
        speed, = self.read(WIND_SPEED, '<I')
        gust_volume, = self.read(GUST_VOLUME, '<I')
        gust_speed, = self.read(GUST_SPEED, '<I')
        variation, = self.read(self.entity + THUNDER_VARIATION, '<B')
        return {'rain': rain, 'drop': drop, 'gust': gust, 'speed': speed, 'gustVolume': gust_volume,
                'gustSpeed': gust_speed, 'variation': variation}

    def step(self, kind, inputs, world, statics, sound=None):
        self.top = self.mark
        self.events = []
        self.inputs = inputs
        self.banks = world['banks']
        self.playing = world['playing']
        self.switches = world['switches']
        uc = self.uc
        uc.mem_write(RAIN, struct.pack('<I', inputs['rain']))
        uc.mem_write(WIND_CLIPPED, struct.pack('<I', inputs['wind']))
        uc.mem_write(LIGHTNING, struct.pack('<I', inputs['lightning']))
        uc.mem_write(AREA, struct.pack('<i', inputs['area']))
        uc.mem_write(CAMERA_PLACEMENT, struct.pack('<3I', 0, 0, inputs['cameraZ']))
        for row, value in zip((0x8D, 0x8F, 0x90), world['volumes']):
            uc.mem_write(self.volumes + row, struct.pack('<b', value))
        for index, address in enumerate(LOOPS):
            uc.mem_write(address + LOOP_ACTIVE, bytes([int(world['active'][index])]))
        self.set_statics(statics)
        tail = []
        if kind == 'service':
            self.call(SERVICE, ecx=self.entity)
        elif kind == 'thunder':
            self.call(ADD_AUDIO_EVENT, 0x8D, ecx=self.entity)
        else:
            address = self.alloc(bytes(SOUND_SIZE))
            uc.mem_write(address + 0xC, struct.pack('<i', sound['event']))
            uc.mem_write(address + 0x14, struct.pack('<I', sound['volume']))
            uc.mem_write(address + 0x1C, struct.pack('<I', sound['speed']))
            self.call(UPDATE_PARAMETERS, address, sound['position'] & 0xFFFF, ecx=self.entity)
            volume, = self.read(address + 0x14, '<I')
            speed, = self.read(address + 0x1C, '<I')
            tail.append(f'V:{hexf(volume)},{hexf(speed)}')
        statics.update(self.get_statics())
        return self.events + tail + [
            'T:' + ','.join((hexf(statics['rain']), str(statics['drop']), str(statics['gust']), hexf(statics['speed']),
                             hexf(statics['gustVolume']), hexf(statics['gustSpeed']), str(statics['variation'])))]


def pick_inputs(rng):
    return {
        'rain': f32(rng.choice([0.0, -0.0, 0.1, 0.2, 0.2000001, 0.25, 0.5, 1.0, rng.uniform(0, 1), rng.uniform(0.2, 1)])),
        'wind': f32(rng.choice([0.0, 0.3, 1.0, 1.5, -0.2, float('nan'), rng.uniform(0, 1)])),
        'lightning': rng.choice([0, 1, 19, 20, 21, 39, 40, 41, 100, 255, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF,
                                 rng.randrange(0, 60)]),
        'playerNoRain': rng.random() < 0.15,
        'camNoRain': rng.random() < 0.15,
        'area': rng.choice([0, 0, 0, 0, 1, 3]),
        'cameraZ': f32(rng.choice([0.0, -20.0, 10.0, 150.0, 149.99, 500.0, 600.0, float('nan'),
                                   rng.uniform(-50, 700)])),
    }


def pick_world(rng):
    return {
        'banks': {b for b in BANKS if rng.random() < 0.85},
        'playing': {event: rng.choice([0, 0, 1, 2]) for event in (3, 4, 5)},
        'active': [rng.random() < 0.7, rng.random() < 0.7],
        'switches': [rng.random() < 0.4, rng.random() < 0.4],
        'volumes': [rng.choice([0, -3, 5, -20, 12]) for _ in range(3)],
    }


def pick_sound(rng):
    return {
        'event': rng.choice([1, 1, 1, 2, 3, 3, 4, 4, 5, 5, 0, 7]),
        'volume': f32(rng.choice([-100.0, -50.0, -49.9, -33.0, -20.0, 0.0, 3.0, rng.uniform(-60, 10)])),
        'speed': f32(rng.choice([1.0, 0.5, 1.3, rng.uniform(0.5, 1.5)])),
        'position': rng.choice([-5, 0, 1, 2, 100, 599, 600, 601, 700, 799, 800, 801, 1000, 32767,
                                rng.randrange(1, 2000)]),
    }


def world_tokens(w):
    banks = ';'.join(f'{b},{s}' for b, s in sorted(w['banks'])) or '-'
    playing = ','.join(str(w['playing'][e]) for e in (3, 4, 5))
    return [banks, playing, ''.join(str(int(a)) for a in w['active']), ''.join(str(int(s)) for s in w['switches']),
            ','.join(map(str, w['volumes']))]


def input_tokens(i):
    return [hexf(i['rain']), hexf(i['wind']), str(i['lightning']), str(int(i['playerNoRain'])),
            str(int(i['camNoRain'])), str(i['area']), hexf(i['cameraZ'])]


def prepare(args):
    oracle = WeatherAudioOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    steps = 0
    for sequence in range(args.sequences):
        rng = random.Random(sequence)
        seed = rng.randrange(1, 1 << 31)
        oracle.rand_state = seed
        statics = {'rain': f32(rng.choice([-100.0, -50.0, -60.0, -20.0, rng.uniform(-80, 5)])),
                   'drop': rng.choice([2, 5, 11, 12]), 'gust': rng.random() < 0.5,
                   'speed': f32(rng.choice([1.0, 1.05, 0.9, rng.uniform(0.8, 1.3)])),
                   'gustVolume': f32(0.0), 'gustSpeed': f32(0.0), 'variation': rng.choice([0, 1, 2])}
        lines.append(' '.join(['sequence', str(sequence), str(seed), hexf(statics['rain']), str(statics['drop']),
                               str(int(statics['gust'])), hexf(statics['speed']), str(statics['variation'])]))
        inputs = pick_inputs(rng)
        for _ in range(args.steps):
            if rng.random() < 0.3:
                inputs = pick_inputs(rng)
            world = pick_world(rng)
            kind = rng.choice(['service', 'service', 'service', 'update', 'update', 'update', 'thunder'])
            sound = pick_sound(rng) if kind == 'update' else None
            out = oracle.step(kind, inputs, world, statics, sound)
            sound_tokens = ['-']
            if sound:
                sound_tokens = [f"{sound['event']},{hexf(sound['volume'])},{hexf(sound['speed'])},{sound['position']}"]
            lines.append(' '.join([kind] + input_tokens(inputs) + world_tokens(world) + sound_tokens + ['|'] + out))
            steps += 1
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'steps': steps,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEWeatherAudioEntity Service, UpdateParameters, '
                          'AddAudioEvent, CAESound::Initialise, GetPiecewiseLinear, GetRandomNumberInRange, '
                          'ResolveProbability, pow'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{steps} steps')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--sequences', type=int, default=400)
    parser.add_argument('--steps', type=int, default=40)
    prepare(parser.parse_args())

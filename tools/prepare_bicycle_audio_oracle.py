"""Run the bicycle sounds of the 1.0 US executable in Unicorn for tests/bicycle_audio_comparison.cpp.

Two kinds of lines:

  frame  CAEVehicleAudioEntity::ProcessPlayerBicycle (0x500040) or ProcessDummyBicycle (0x4FFDC0)
         as they are, with GetBaseVolumeForBicycleTyre (0x4F60B0), CAEAudioUtility::AudioLog10
         (0x4D9E50) and the static initialisers of their two pitch ranges (0x84D070, 0x84D090).
         Sequences of frames keep the four statics (0xB6BAC8..0xB6BAD0) and the entity's slot
         from frame to frame. Recorded: A:bank,slot,result (IsSoundBankLoaded), Q:bank,slot
         (RequestBankSlot and what it returns), P:type,slot,sfx,volume,speed (PlayBicycleSound);
         after the frame the statics, the slot and m_nEngineState.
  play   CAEVehicleAudioEntity::PlayBicycleSound (0x4F9710) as it is with CAESound::Initialise.
         Recorded: A:, R:min,max,value (GetRandomNumberInRange), S:... (RequestNewSound: the sound
         as made, and which engine sound the result lands in), U:type,volume,speed (an existing
         engine sound after the call).

Floats are written as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

PLAYER_BICYCLE = 0x500040
DUMMY_BICYCLE = 0x4FFDC0
PLAY_BICYCLE_SOUND = 0x4F9710
STATIC_INITIALISERS = (0x84D070, 0x84D090)
IS_SOUND_BANK_LOADED = 0x4D88C0
REQUEST_BANK_SLOT = 0x4F4D10
RANDOM_INT = 0x4D9C10
REQUEST_NEW_SOUND = 0x4EFB10
CLEAN_UP_OLD_REFERENCE = 0x571A00
DUMMY_SLOTS = 0xB6B9A0
CHAIN_TIMER, PREV_CRANK, PLAYER_FREEWHEEL, DUMMY_FREEWHEEL = 0xB6BACC, 0xB6BAD0, 0xB6BAC9, 0xB6BAC8
SOUND_SIZE = 0x74


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(bits):
    return f'{bits:08x}'


class BicycleOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        for address in STATIC_INITIALISERS:
            self.call(address)
        self.vehicle = self.alloc(bytes(0x900))
        self.matrix = self.alloc(bytes(0x48))
        self.uc.mem_write(self.vehicle + 0x14, struct.pack('<I', self.matrix))
        self.uc.mem_write(self.matrix + 0x30, struct.pack('<3f', 812.25, -1730.5, 13.375))
        self.transmission = self.alloc(bytes(0x100))
        self.params = self.alloc(bytes(0x40))
        self.uc.mem_write(self.params + 0x10, struct.pack('<2I', self.vehicle, self.transmission))
        self.entity = self.alloc(bytes(0x300))
        self.uc.mem_write(self.entity + 0x4, struct.pack('<I', self.vehicle))
        self.mark = self.top
        self.hooks = {}
        for address, pop in ((PLAY_BICYCLE_SOUND, 0x14), (IS_SOUND_BANK_LOADED, 8), (REQUEST_BANK_SLOT, 0),
                             (RANDOM_INT, 0), (REQUEST_NEW_SOUND, 4), (CLEAN_UP_OLD_REFERENCE, 4)):
            self.hooks[address] = pop
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        self.hook_play = True

    def hook(self, uc, address, size, _):
        if address == PLAY_BICYCLE_SOUND and not self.hook_play:
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<5I')
        result = 0
        if address == PLAY_BICYCLE_SOUND:
            self.events.append(f'P:{args[0] & 0xFFFF},{struct.unpack("<h", struct.pack("<H", args[1] & 0xFFFF))[0]},'
                               f'{args[2] & 0xFFFF},{hexf(args[3])},{hexf(args[4])}')
        elif address == IS_SOUND_BANK_LOADED:
            bank, slot = struct.unpack('<hh', struct.pack('<HH', args[0] & 0xFFFF, args[1] & 0xFFFF))
            result = int(self.loaded(bank, slot))
            self.events.append(f'A:{bank},{slot},{result}')
        elif address == REQUEST_BANK_SLOT:
            bank = struct.unpack('<h', struct.pack('<H', args[0] & 0xFFFF))[0]
            result = self.slot_answers.pop(0) if self.slot_answers else -1
            self.events.append(f'Q:{bank},{result}')
            result &= 0xFFFFFFFF
        elif address == RANDOM_INT:
            low, high = struct.unpack('<2i', struct.pack('<2I', args[0], args[1]))
            result = low + (self.rands * 7 + self.seed) % (high - low + 1)
            self.rands += 1
            self.events.append(f'R:{low},{high},{result}')
        elif address == CLEAN_UP_OLD_REFERENCE:
            raise RuntimeError('a sound held a physical entity')
        else:
            sound = args[0]
            slot, sfx, entity, _, event = self.read(sound, '<hhIIi')
            volume, rolloff, speed, variance = self.read(sound + 0x14, '<4I')
            x, y, z = self.read(sound + 0x24, '<3I')
            doppler, = self.read(sound + 0x50, '<I')
            delay, = self.read(sound + 0x54, '<B')
            flags, = self.read(sound + 0x56, '<H')
            playtime, = self.read(sound + 0x5C, '<h')
            given = not self.refuse
            if given:
                result = self.alloc(bytes(uc.mem_read(sound, SOUND_SIZE)))
            self.events.append('S:' + ','.join(map(str, (
                slot, sfx, hexf(volume), hexf(rolloff), hexf(speed), hexf(doppler), delay, flags, hexf(variance),
                playtime, event, hexf(x), hexf(y), hexf(z), int(entity == self.entity), int(given)))))
            uc.mem_write(sound, bytes([0x5A]) * SOUND_SIZE)
            uc.mem_write(sound + 0x8, bytes(4))
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.hooks[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def frame(self, player, f, statics, slots, banks):
        self.top = self.mark
        self.hook_play = True
        self.events = []
        self.loaded = lambda bank, slot: (bank, slot) in banks
        self.slot_answers = list(f['answers'])
        self.uc.mem_write(self.params + 0x1C, struct.pack('<I', f['speed']))
        self.uc.mem_write(self.transmission + 0x58, struct.pack('<I', f['max']))
        v = self.vehicle
        self.uc.mem_write(v + 0x804, bytes([f['wheels']]))
        self.uc.mem_write(v + 0x648, struct.pack('<I', f['lean']))
        self.uc.mem_write(v + 0x818, struct.pack('<I', f['pedal']))
        self.uc.mem_write(v + 0x820, struct.pack('<I', f['crank']))
        self.uc.mem_write(v + 0x834, bytes([int(f['free'])]))
        e = self.entity
        self.uc.mem_write(e + 0xD8, struct.pack('<I', f['general']))
        self.uc.mem_write(e + 0xDC, struct.pack('<3h', f['dummyBank'], f['playerBank'], statics['slot']))
        self.uc.mem_write(e + 0xA9, bytes([statics['state']]))
        self.uc.mem_write(CHAIN_TIMER, struct.pack('<2I', statics['timer'], statics['prev']))
        self.uc.mem_write(DUMMY_FREEWHEEL, bytes([int(statics['dummyFree']), int(statics['playerFree'])]))
        self.uc.mem_write(DUMMY_SLOTS, b''.join(struct.pack('<hh', bank, 1) for bank in slots))
        self.call(PLAYER_BICYCLE if player else DUMMY_BICYCLE, self.params, ecx=e)
        timer, prev = self.read(CHAIN_TIMER, '<2I')
        dummy_free, player_free = self.read(DUMMY_FREEWHEEL, '<2B')
        slot, = self.read(e + 0xE0, '<h')
        state, = self.read(e + 0xA9, '<B')
        statics.update(timer=timer, prev=prev, dummyFree=bool(dummy_free), playerFree=bool(player_free), slot=slot,
                       state=state)
        return self.events + [f'T:{hexf(timer)},{hexf(prev)},{dummy_free},{player_free},{slot},{state}']

    def play(self, c, seed):
        self.top = self.mark
        self.hook_play = False
        self.events = []
        self.seed = seed
        self.rands = 0
        self.refuse = c['refuse']
        self.loaded = lambda bank, slot: (bank, slot) in c['banks']
        e = self.entity
        self.uc.mem_write(e + 0xDC, struct.pack('<3h', c['dummyBank'], c['playerBank'], c['dummySlot']))
        sounds = {}
        for t in range(12):
            address = 0
            if t in c['present']:
                address = self.alloc(bytes(SOUND_SIZE))
                self.uc.mem_write(address + 0x14, struct.pack('<I', f32(-7.5)))
                self.uc.mem_write(address + 0x1C, struct.pack('<I', f32(0.875)))
                sounds[t] = address
            self.uc.mem_write(e + 0xE8 + t * 8 + 4 - 4, struct.pack('<I', address))
        self.call(PLAY_BICYCLE_SOUND, c['type'] & 0xFFFF, c['slot'] & 0xFFFF, c['sfx'] & 0xFFFF, c['volume'], c['speed'],
                  ecx=e)
        out = list(self.events)
        for t in range(12):
            address, = self.read(e + 0xE8 + t * 8, '<I')
            if t in sounds:
                volume, = self.read(sounds[t] + 0x14, '<I')
                speed, = self.read(sounds[t] + 0x1C, '<I')
                out.append(f'U:{t},{hexf(volume)},{hexf(speed)}')
            elif address:
                out.append(f'N:{t}')
        return out


def frame_inputs(rng):
    speed = rng.choice([0.0, -0.0, 0.00002, -0.00006, 0.00012, 0.01, -0.05, 0.2, 0.35, 0.6, -0.9, 1.4, rng.uniform(-1.2, 1.2), rng.uniform(0, 0.5)])
    return {
        'speed': f32(speed),
        'max': f32(rng.choice([0.6, 0.65, 0.8, 1.0])),
        'wheels': rng.choice([0, 1, 2, 3, 4, 4, 4]),
        'lean': f32(rng.choice([0.0, rng.uniform(-0.8, 0.8), rng.uniform(-3.5, 3.5)])),
        'pedal': f32(rng.choice([0.0, 4.9, 5.0, 5.000001, rng.uniform(0, 10)])),
        'crank': f32(rng.choice([0.0, rng.uniform(-6.3, 6.3), rng.uniform(-6.3, 6.3)])),
        'free': rng.random() < 0.5,
        'general': f32(rng.choice([-3.0, 0.0, -10.0, 2.0, rng.uniform(-20, 5)])),
        'dummyBank': rng.choice([18, 18, 19]),
        'playerBank': 19,
        'answers': [rng.choice([-1, 7, 8, 12, 16])],
    }


def frame_tokens(f):
    return [hexf(f['speed']), hexf(f['max']), str(f['wheels']), hexf(f['lean']), hexf(f['pedal']), hexf(f['crank']),
            str(int(f['free'])), hexf(f['general']), str(f['dummyBank']), str(f['playerBank']),
            ','.join(map(str, f['answers']))]


def prepare(args):
    oracle = BicycleOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    frames = plays = 0
    for sequence in range(args.sequences):
        rng = random.Random(sequence)
        player = sequence % 2 == 0
        statics = {'timer': f32(rng.choice([0.0, 0.0, 0.5, 6.0])), 'prev': f32(rng.uniform(-6, 6)),
                   'dummyFree': rng.random() < 0.5, 'playerFree': rng.random() < 0.5,
                   'slot': rng.choice([-1, 7, 8, 12, 16]), 'state': rng.choice([0, 1, 2])}
        slots = [rng.choice([-1, 18, 19, 40]) for _ in range(10)]
        loaded_slot = statics['slot'] if statics['slot'] != -1 and rng.random() < 0.8 else rng.choice([7, 8, 12, 16])
        lines.append(' '.join(['sequence', str(sequence), str(int(player)), hexf(statics['timer']), hexf(statics['prev']),
                               str(int(statics['dummyFree'])), str(int(statics['playerFree'])), str(statics['slot']),
                               str(statics['state'])] + list(map(str, slots)) + [str(loaded_slot)]))
        for _ in range(args.frames):
            f = frame_inputs(rng)
            banks = {(f['dummyBank'], loaded_slot)} if rng.random() < 0.85 else set()
            out = oracle.frame(player, f, statics, slots, banks)
            lines.append(' '.join(['frame'] + frame_tokens(f) + [str(int(bool(banks))), '|'] + out))
            frames += 1
    for case in range(args.plays):
        rng = random.Random(100000 + case)
        c = {'type': rng.choice([0, 1, 1, 2, 2, 3, 3, 4]), 'slot': rng.choice([7, 9, 15]), 'sfx': rng.choice([0, 1, 2]),
             'volume': f32(rng.uniform(-30, 5)), 'speed': f32(rng.uniform(0.3, 1.8)),
             'dummyBank': rng.choice([18, 19, -1]), 'playerBank': rng.choice([19, 20]),
             'dummySlot': rng.choice([-1, 7, 9, 15]), 'refuse': rng.random() < 0.15,
             'present': {t for t in range(12) if rng.random() < 0.25}}
        c['banks'] = {b for b in ((c['dummyBank'], c['dummySlot']), (c['playerBank'], 0x28), (0x27, 2))
                      if rng.random() < 0.8}
        seed = case % 11
        out = oracle.play(c, seed)
        bank_tokens = ';'.join(f'{b},{s}' for b, s in sorted(c['banks'])) or '-'
        lines.append(' '.join(['play', str(seed), str(c['type']), str(c['slot']), str(c['sfx']), hexf(c['volume']),
                               hexf(c['speed']), str(c['dummyBank']), str(c['playerBank']), str(c['dummySlot']),
                               str(int(c['refuse'])), ','.join(map(str, sorted(c['present']))) or '-', bank_tokens,
                               '|'] + out))
        plays += 1
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'frames': frames, 'plays': plays,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original ProcessPlayerBicycle, ProcessDummyBicycle, '
                          'GetBaseVolumeForBicycleTyre, AudioLog10, PlayBicycleSound, CAESound::Initialise'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{frames} frames, {plays} plays')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--sequences', type=int, default=300)
    parser.add_argument('--frames', type=int, default=40)
    parser.add_argument('--plays', type=int, default=3000)
    prepare(parser.parse_args())

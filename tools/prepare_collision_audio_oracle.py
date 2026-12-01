"""Run the collision sounds of the 1.0 US executable in Unicorn for
tests/collision_audio_comparison.cpp.

CAECollisionAudioEntity (Initialise 0x5B9BD0, ReportCollision 0x4DBA10 with everything it calls of
its own: GetCollisionSoundStatus, PlayOneShotCollisionSound, PlayLoopingCollisionSound,
UpdateLoopingCollisionSound, AddCollisionSoundToList, ChooseCollisionSoundID; Service 0x4DA2C0;
UpdateParameters 0x4DA370) runs as it is over generated sequences of reports, services and ended
sounds, with CAESound::Initialise, floor and _ftol. What else it calls is recorded instead:

  A:bank,slot,result      CAEAudioHardware::IsSoundBankLoaded
  F:surface,result        SurfaceInfos_c::GetFrictionEffect
  G:/W:/M:surface,result  SurfaceInfos_c::IsAudioGrass / IsAudioWater / IsAudioMetal
  R:min,max,value         CAEAudioUtility::GetRandomNumberInRange<int>
  S:...                   CAESoundManager::RequestNewSound: the sound as Initialise made it, and the
                          number the request returns (1, 2, ... in the case, 0 for a refused one)
  K:sound                 CAESound::StopSoundAndForget
  P:sound,volume,speed,x,y,z  CAESound::SetPosition after UpdateLoopingCollisionSound's writes

After each step the line holds the entity's state: N:active count, L: the entries in use, H: the
sound id history. Each step line carries its inputs, so the test replays them without this
generator. Floats are written as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FP0,
                                UC_X86_REG_FPSW)

INITIALISE = 0x5B9BD0
REPORT_COLLISION = 0x4DBA10
SERVICE = 0x4DA2C0
UPDATE_PARAMETERS = 0x4DA370
IS_SOUND_BANK_LOADED = 0x4D88C0
FRICTION_EFFECT = 0x55E650
IS_AUDIO_GRASS = 0x55EA50
IS_AUDIO_WATER = 0x55EAD0
IS_AUDIO_METAL = 0x55EAF0
RANDOM_INT = 0x4D9C10
REQUEST_NEW_SOUND = 0x4EFB10
STOP_SOUND_AND_FORGET = 0x4EF850
SET_POSITION = 0x4EF880
CLEAN_UP_OLD_REFERENCE = 0x571A00
# FYL2X of the scrape's volume (PlayLoopingCollisionSound, UpdateLoopingCollisionSound), whose
# argument can be zero.
FYL2X = (0x4DB665, 0x4DA71C)
EVENT_VOLUMES = 0xBD00F8
TIME_MS = 0xB7CB84
MODEL_INDICES = (0x8CD774, 0x8CD77C, 0x8CD6F4, 0x8CD780)  # basketball, punchbag, grasshouse, gray crate
HOOKS = {IS_SOUND_BANK_LOADED: 8, FRICTION_EFFECT: 4, IS_AUDIO_GRASS: 4, IS_AUDIO_WATER: 4, IS_AUDIO_METAL: 4,
         RANDOM_INT: 0, REQUEST_NEW_SOUND: 4, STOP_SOUND_AND_FORGET: 0, SET_POSITION: 12, CLEAN_UP_OLD_REFERENCE: 4}
BANK_BITS = {(0x27, 2): 1, (0x128, 0x1D): 2, (0xA0, 0x1D): 4, (0xE2, 0x1D): 8}
ENTITIES = 4
# Every FLOOD_EVERY-th case reports many pairs of these many entities and never services, to fill
# the 300 entries.
FLOOD_ENTITIES = 40
FLOOD_EVERY = 40
FLOOD_STEPS = 420
SOUND_SIZE = 0x74


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def from_bits(bits):
    return struct.unpack('<f', struct.pack('<I', bits))[0]


def hexf(bits):
    return f'{bits:08x}'


# The case's surface queries: functions of the surface and the case seed (the test computes them
# the same way).
def friction(seed, s):
    return (s * 5 + seed) % 4


def grass(seed, s):
    return (s * 3 + seed) % 7 == 0


def water(seed, s):
    return (s * 5 + seed) % 11 == 0


def metal(seed, s):
    return (s + seed) % 3 == 0


# The sound manager refuses some requests (no free sound): by the case's request count.
def refused(seed, count):
    return (count * 13 + seed) % 12 == 5


class CollisionAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.volumes = self.alloc(bytes(0x200))
        self.uc.mem_write(EVENT_VOLUMES, struct.pack('<I', self.volumes))
        self.entities = []
        for _ in range(FLOOD_ENTITIES):
            matrix = self.alloc(bytes(0x48))
            entity = self.alloc(bytes(0x600))
            self.uc.mem_write(entity + 0x14, struct.pack('<I', matrix))
            self.entities.append((entity, matrix))
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        for address in FYL2X:
            self.uc.hook_add(UC_HOOK_CODE, self.fyl2x, begin=address, end=address)

    def fyl2x(self, uc, address, size, _):
        """FYL2X of zero or a negative number as the x87 does it. Unicorn (QEMU 5.0's helper_fyl2x)
        leaves the stack as it is and only sets C2 there; the x87 gives -inf times the sign of ST1
        for zero (zero divide, masked) and the indefinite NaN for a negative number (invalid,
        masked), and pops. A positive argument runs as Unicorn computes it."""
        sw = uc.reg_read(UC_X86_REG_FPSW)
        top = (sw >> 11) & 7
        mantissa0, exponent0 = uc.reg_read(UC_X86_REG_FP0 + top)
        zero = mantissa0 == 0 and (exponent0 & 0x7FFF) == 0
        negative = (exponent0 & 0x8000) != 0
        if not zero and not negative:
            return
        mantissa1, exponent1 = uc.reg_read(UC_X86_REG_FP0 + ((top + 1) & 7))
        y_zero = mantissa1 == 0 and (exponent1 & 0x7FFF) == 0
        if zero and not y_zero:
            result = (0x8000000000000000, 0x7FFF | (0x8000 ^ (exponent1 & 0x8000)))
            flag = 0x4
        else:
            result = (0xC000000000000000, 0xFFFF)
            flag = 0x1
        uc.reg_write(UC_X86_REG_FP0 + ((top + 1) & 7), result)
        uc.reg_write(UC_X86_REG_FPSW, (sw & ~0x3800 & ~0x4700) | flag | (((top + 1) & 7) << 11))
        uc.reg_write(UC_X86_REG_EIP, address + 2)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        if address == SET_POSITION and ecx not in self.sounds:
            return  # CAESound::Initialise's own call runs as it is

        args = self.read(sp + 4, '<3I')
        result = 0
        seed = self.seed
        if address == IS_SOUND_BANK_LOADED:
            bank, slot = args[0] & 0xFFFF, args[1] & 0xFFFF
            result = int(bool(self.banks & BANK_BITS.get((bank, slot), 0)))
            self.events.append(f'A:{bank},{slot},{result}')
        elif address == FRICTION_EFFECT:
            s = args[0] & 0xFF
            result = friction(seed, s)
            self.events.append(f'F:{s},{result}')
        elif address in (IS_AUDIO_GRASS, IS_AUDIO_WATER, IS_AUDIO_METAL):
            s = args[0] & 0xFF
            letter, query = {IS_AUDIO_GRASS: ('G', grass), IS_AUDIO_WATER: ('W', water),
                             IS_AUDIO_METAL: ('M', metal)}[address]
            result = int(query(seed, s))
            self.events.append(f'{letter}:{s},{result}')
        elif address == RANDOM_INT:
            low, high = struct.unpack('<2i', struct.pack('<2I', args[0], args[1]))
            result = low + (self.rands * 7 + seed) % (high - low + 1)
            self.rands += 1
            self.events.append(f'R:{low},{high},{result}')
            result &= 0xFFFFFFFF
        elif address == STOP_SOUND_AND_FORGET:
            self.events.append(f'K:{self.sound_index(ecx)}')
        elif address == SET_POSITION:
            volume, = self.read(ecx + 0x14, '<I')
            speed, = self.read(ecx + 0x1C, '<I')
            self.events.append(f'P:{self.sound_index(ecx)},{hexf(volume)},{hexf(speed)},'
                               f'{hexf(args[0])},{hexf(args[1])},{hexf(args[2])}')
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
            refuse = refused(seed, self.requests)
            self.requests += 1
            index = 0
            if not refuse:
                copy = self.alloc(bytes(uc.mem_read(sound, SOUND_SIZE)))
                self.sounds.append(copy)
                index = len(self.sounds)
                result = copy
            self.events.append('S:' + ','.join(map(str, (
                slot, sfx, hexf(volume), hexf(rolloff), hexf(speed), hexf(doppler), delay, flags, hexf(variance),
                playtime, event, hexf(x), hexf(y), hexf(z), int(entity == self.this), index))))
            # The next sound starts from garbage the way a reused stack slot would.
            uc.mem_write(sound, bytes([0x5A]) * SOUND_SIZE)
            uc.mem_write(sound + 0x8, bytes(4))
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def sound_index(self, address):
        return self.sounds.index(address) + 1 if address in self.sounds else -1

    def entity_index(self, address):
        for i, (entity, _) in enumerate(self.entities):
            if entity == address:
                return i + 1
        return 0 if address == 0 else -1

    def write_body(self, index, body):
        entity, matrix = self.entities[index - 1]
        self.uc.mem_write(entity + 0x22, struct.pack('<h', body['model']))
        self.uc.mem_write(entity + 0x36, bytes([body['type']]))
        self.uc.mem_write(entity + 0x40, bytes([0x80 if body['flag80'] else 0]))
        self.uc.mem_write(entity + 0x44, struct.pack('<6I', *body['move'], *body['turn']))
        self.uc.mem_write(entity + 0x594, struct.pack('<i', 10 if body['bmx'] else 0))
        self.uc.mem_write(matrix + 0x20, struct.pack('<3I', *body['up']))

    def state(self):
        active, = self.read(self.this + 0x204, '<i')
        entries = []
        for i in range(300):
            a, b, sound, stop, status, sa_, sb = self.read(self.this + 0x208 + i * 0x14, '<4I3B')
            if a or b or sound or status:
                entries.append(f'{i}:{self.entity_index(a)},{self.entity_index(b)},{self.sound_index(sound)},'
                               f'{status},{sa_},{sb},{stop}')
        history = self.read(self.this + 0x7C, '<195h')
        used = [f'{s}={v}' for s, v in enumerate(history) if v != -1]
        return [f'N:{active}', 'L:' + (';'.join(entries) or '-'), 'H:' + (','.join(used) or '-')]

    def start_case(self, seed, banks, event_volume, models):
        self.seed = seed
        self.banks = banks
        self.rands = 0
        self.sounds = []
        self.requests = 0
        self.top_mark = self.top
        self.this = self.alloc(bytes(0x1978))
        self.call(INITIALISE, ecx=self.this)
        self.uc.mem_write(self.volumes, bytes([event_volume & 0xFF]) * 0x200)
        for address, value in zip(MODEL_INDICES, models):
            self.uc.mem_write(address, struct.pack('<h', value))

    def end_case(self):
        self.top = self.top_mark

    def report(self, time, a, b, ia, ib, sa_, sb, pos, normal, impulse, rel, one_shot, looping):
        self.uc.mem_write(TIME_MS, struct.pack('<I', time))
        self.write_body(ia, a)
        self.write_body(ib, b)
        p = self.alloc(struct.pack('<3I', *pos))
        n = self.alloc(struct.pack('<3I', *normal)) if normal is not None else 0
        self.events = []
        self.call(REPORT_COLLISION, self.entities[ia - 1][0], self.entities[ib - 1][0], sa_, sb, p, n, impulse, rel,
                  int(one_shot), int(looping), ecx=self.this)
        return self.events + self.state()

    def service(self, time):
        self.uc.mem_write(TIME_MS, struct.pack('<I', time))
        self.events = []
        self.call(SERVICE, ecx=self.this)
        return self.events + self.state()

    def end_sound(self, index, position):
        self.events = []
        self.call(UPDATE_PARAMETERS, self.sounds[index - 1], position & 0xFFFF, ecx=self.this)
        return self.events + self.state()


SPECIAL_MODELS = [0x156, 0x157, 0x158, 0x16B, 0x16C, -1]


def random_float(rng, kind):
    if kind == 'zero':
        return 0.0
    if kind == 'small':
        return rng.uniform(-0.05, 0.05)
    return rng.uniform(-1.5, 1.5)


def make_body(rng, models):
    body = {'type': rng.choice([1, 2, 2, 2, 3, 4, 4]), 'bmx': rng.random() < 0.25, 'flag80': rng.random() < 0.15}
    pick = rng.random()
    if pick < 0.2:
        body['model'] = rng.choice(SPECIAL_MODELS)
    elif pick < 0.35:
        body['model'] = rng.choice(models)
    else:
        body['model'] = rng.randint(0, 1999)
    up = (rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3), rng.choice([1.0, 0.95, 0.6, 0.5999, 0.3, -1.0]))
    if rng.random() < 0.05:
        up = (0.0, 0.0, 0.6000000238418579)
    body['up'] = tuple(f32(v) for v in up)
    move_kind = rng.choice(['zero', 'small', 'big'])
    turn_kind = rng.choice(['zero', 'small', 'big'])
    body['move'] = tuple(f32(random_float(rng, move_kind)) for _ in range(3))
    body['turn'] = tuple(f32(random_float(rng, turn_kind)) for _ in range(3))
    return body


def drift(rng, body):
    if rng.random() < 0.5:
        body['move'] = tuple(f32(from_bits(v) + rng.uniform(-0.02, 0.02)) for v in body['move'])
        body['turn'] = tuple(f32(from_bits(v) * rng.uniform(0.5, 1.2)) for v in body['turn'])


SURFACES = [0, 1, 4, 9, 13, 18, 34, 40, 42, 43, 44, 45, 50, 53, 54, 57, 61, 62, 63, 64, 65, 66, 67, 69, 101, 166,
            167, 171, 172, 175, 177, 178]


def impulse_value(rng):
    pick = rng.random()
    if pick < 0.05:
        return 0.0
    if pick < 0.1:
        return -rng.uniform(0, 1)
    if pick < 0.15:
        return rng.choice([1e30, -1e30, 3.0e9, 70000.0, 131.0, 655.37])
    # No NaN impulse: floor() of a NaN goes into the CRT's error handling (_ctrlfp, _87except),
    # which the emulation does not provide.
    if pick < 0.5:
        return rng.uniform(0, 0.02)
    return rng.uniform(0, 3.0)


def body_tokens(index, b):
    return [str(index), str(b['type']), str(b['model']), str(int(b['flag80'])), str(int(b['bmx']))] + \
        [hexf(v) for v in (*b['up'], *b['move'], *b['turn'])]


def prepare(args):
    oracle = CollisionAudioOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    counts = {'R': 0, 'S': 0, 'E': 0}
    for case in range(args.cases):
        rng = random.Random(case)
        seed = case % 13
        banks = rng.choice([1, 1, 1, 15, 15, 3, 5, 9, 0])
        event_volume = rng.randint(-40, 20)
        models = [rng.choice([-1, 1700 + i * 7, 2114]) for i in range(4)]
        oracle.start_case(seed, banks, event_volume, models)
        lines.append(' '.join(['case', str(case), str(seed), str(banks), str(event_volume)] + list(map(str, models))))
        flood = case % FLOOD_EVERY == FLOOD_EVERY - 1
        count = FLOOD_ENTITIES if flood else ENTITIES
        bodies = [make_body(rng, [m for m in models if m != -1] or [5]) for _ in range(count)]
        time = rng.randint(0, 100000)
        pairs = [(1, 2), (2, 1), (1, 3), (3, 4), (2, 4)]
        if flood:
            pairs = [(i, j) for i in range(1, count + 1) for j in range(i + 1, count + 1)]
        for step in range(FLOOD_STEPS if flood else args.steps):
            pick = 0.0 if flood else rng.random()
            time += 0 if flood else rng.choice([0, 16, 33, 33, 34, 50, 101, 140])
            if pick < 0.8:
                ia, ib = rng.choice(pairs)
                for b in (bodies[ia - 1], bodies[ib - 1]):
                    drift(rng, b)
                sa_, sb = rng.choice(SURFACES), rng.choice(SURFACES)
                pos = tuple(f32(rng.uniform(-3000, 3000)) for _ in range(3))
                normal = None
                if rng.random() < 0.9:
                    nz = rng.choice([1.0, 0.8, 0.61, 0.6, 0.2, -0.5, 0.0])
                    normal = (f32(rng.uniform(-0.5, 0.5)), f32(rng.uniform(-0.5, 0.5)), f32(nz))
                impulse = f32(impulse_value(rng))
                rel = f32(rng.choice([1.0] * 12 + [0.0, -1.0, float('nan')]))
                one_shot = rng.random() < 0.05
                looping = rng.random() < 0.08
                out = oracle.report(time, bodies[ia - 1], bodies[ib - 1], ia, ib, sa_, sb, pos, normal, impulse, rel,
                                    one_shot, looping)
                inputs = ['R', str(time)] + body_tokens(ia, bodies[ia - 1]) + body_tokens(ib, bodies[ib - 1]) + \
                    [str(sa_), str(sb)] + [hexf(v) for v in pos] + [str(int(normal is not None))] + \
                    [hexf(v) for v in (normal or (0, 0, 0))] + [hexf(impulse), hexf(rel), str(int(one_shot)),
                                                                  str(int(looping))]
                counts['R'] += 1
            elif pick < 0.92 or not oracle.sounds:
                out = oracle.service(time)
                inputs = ['S', str(time)]
                counts['S'] += 1
            else:
                index = rng.randint(1, len(oracle.sounds))
                position = rng.choice([-1, -1, 0, 120])
                out = oracle.end_sound(index, position)
                inputs = ['E', str(index), str(position)]
                counts['E'] += 1
            lines.append(' '.join(inputs + ['|'] + out))
        oracle.end_case()
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'steps': counts, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAECollisionAudioEntity Initialise, ReportCollision, '
                          'Service, UpdateParameters with CAESound::Initialise; bank, surface, random, '
                          'request, stop and position calls recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} cases, {counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=400)
    parser.add_argument('--steps', type=int, default=60)
    prepare(parser.parse_args())

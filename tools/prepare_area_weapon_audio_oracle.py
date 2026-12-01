"""Run the area-effect weapon sounds of CAEWeaponAudioEntity of the 1.0 US executable in Unicorn
for tests/area_weapon_audio_comparison.cpp.

One CAEWeaponAudioEntity lives through sequences of operations, each run by the executable's own
code:
    F type event            CAEWeaponAudioEntity::WeaponFire (0x504F80) for the flamethrower (37),
                            spraycan (41), extinguisher (42) and two types without sound here
    S ped car swim weapon   CAEPedWeaponAudioEntity::Service (0x4E6AE0) on a ped with those flags
    U sound category position volume speed
                            CAEWeaponAudioEntity::UpdateParameters (0x504B70) on a sound at a
                            handle, with m_nEvent, m_fVolume and m_fSpeed set
    R                       CAEWeaponAudioEntity::Reset (0x503490)
between which CTimer::m_snTimeInMilliseconds moves forward (and sometimes wraps near 2^32). What
these call is recorded instead of run: IsSoundBankLoaded and LoadSoundBank (bank, slot),
IsLoadingTuneActive, the fourteen arguments of CAESound::Initialise with the m_nEvent present at
RequestNewSound, StopSoundAndForget (which sound), CancelSoundsOwnedByAudioEntity and
CPedIntelligence::GetTaskSwim. RequestNewSound returns the handle the case names (or 0, no free
sound), the n-th request of one operation that handle + n * 0x100. The event volume table
(0xBD00F8) changes per sequence.

A fixture line is
    seq kind a b c d e | now bank5 bank19 tune seed handle | calls... | flame spray ext idle volume speed
with floats as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

WEAPON_FIRE = 0x504F80
SERVICE = 0x4E6AE0
UPDATE_PARAMETERS = 0x504B70
RESET = 0x503490
IS_SOUND_BANK_LOADED = 0x4D88C0
LOAD_SOUND_BANK = 0x4D88A0
IS_LOADING_TUNE_ACTIVE = 0x506D90
SOUND_INITIALISE = 0x4EFE50
REGISTER_WITH_PHYSICAL = 0x4EF820
REQUEST_NEW_SOUND = 0x4EFB10
STOP_SOUND_AND_FORGET = 0x4EF850
CANCEL_OWNED = 0x4EFCD0
GET_TASK_SWIM = 0x601070
EVENT_VOLUMES = 0xBD00F8
TIME_MS = 0xB7CB84
HARDWARE = 0xB5F8B8
SOUND_MANAGER = 0xB62CB0
HOOKS = {IS_SOUND_BANK_LOADED: 8, LOAD_SOUND_BANK: 8, IS_LOADING_TUNE_ACTIVE: 0, SOUND_INITIALISE: 56,
         REGISTER_WITH_PHYSICAL: 4, REQUEST_NEW_SOUND: 4, STOP_SOUND_AND_FORGET: 0, CANCEL_OWNED: 8,
         GET_TASK_SWIM: 0}
POSITION = (-1520.5, 2633.25, 55.75)
SOUND_SLOTS = 16


def event_volume(seed, event):
    """A signed byte that differs between neighbouring events and between seeds."""
    return (event * 53 + seed * 71 + 5) % 67 - 45


class AreaWeaponAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.entity = self.alloc(bytes(0x100))
        self.volumes = self.alloc(bytes(0x200))
        self.uc.mem_write(EVENT_VOLUMES, struct.pack('<I', self.volumes))
        self.matrix = self.alloc(bytes(0x30) + struct.pack('<3f', *POSITION) + bytes(0x10))
        self.intelligence = self.alloc(bytes(0x100))
        self.ped = self.alloc(bytes(0x800))
        self.uc.mem_write(self.ped + 0x14, struct.pack('<I', self.matrix))
        self.uc.mem_write(self.ped + 0x47C, struct.pack('<I', self.intelligence))
        self.sounds = self.alloc(bytes(0x100 * (SOUND_SLOTS + 4)))
        self.state = {}
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def handle(self, index):
        return self.sounds + 0x100 * index

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<14I')
        result = 0
        calls = self.calls
        if address == IS_SOUND_BANK_LOADED:
            if ecx != HARDWARE:
                raise RuntimeError('IsSoundBankLoaded on another object')
            calls.append(f'A{args[0] & 0xFFFF},{args[1] & 0xFFFF}')
            result = int(self.state['bank5'] if (args[1] & 0xFFFF) == 5 else self.state['bank19'])
        elif address == IS_LOADING_TUNE_ACTIVE:
            calls.append('T')
            result = int(self.state['tune'])
        elif address == LOAD_SOUND_BANK:
            if ecx != HARDWARE:
                raise RuntimeError('LoadSoundBank on another object')
            calls.append(f'L{args[0] & 0xFFFF},{args[1] & 0xFFFF}')
        elif address == SOUND_INITIALISE:
            if ecx != self.entity + 8 or args[2] != self.entity:
                raise RuntimeError('a sound other than the entity\'s m_tempSound')
            if struct.pack('<3I', *args[3:6]) != struct.pack('<3f', *POSITION):
                raise RuntimeError('the sound is not at the ped')
            self.pending = args
            # Initialise's own m_nEvent = -1 (0x4EFE50); the rest of the sound is not read.
            uc.mem_write(ecx + 0xC, struct.pack('<i', -1))
        elif address == REGISTER_WITH_PHYSICAL:
            if args[0] != self.ped:
                raise RuntimeError('the sound is registered with another entity')
            self.registered = True
        elif address == REQUEST_NEW_SOUND:
            if ecx != SOUND_MANAGER or args[0] != self.entity + 8 or not self.registered:
                raise RuntimeError('unexpected RequestNewSound')
            a = self.pending
            event, = self.read(self.entity + 8 + 0xC, '<i')
            calls.append('I' + ','.join(map(str, (
                a[0] & 0xFFFF, a[1] & 0xFFFF, f'{a[6]:08x}', f'{a[7]:08x}', f'{a[8]:08x}', f'{a[9]:08x}',
                a[10] & 0xFF, a[11] & 0xFFFF, f'{a[12]:08x}', a[13] & 0xFFFF, event))))
            base = self.state['handle']
            result = 0 if base == 0 else self.sounds + base + 0x100 * self.requests
            self.requests += 1
            self.registered = False
        elif address == STOP_SOUND_AND_FORGET:
            calls.append(f'X{ecx - self.sounds:x}' if ecx >= self.sounds else 'X?')
        elif address == CANCEL_OWNED:
            if ecx != SOUND_MANAGER or args[0] != self.entity:
                raise RuntimeError('unexpected CancelSoundsOwnedByAudioEntity')
            calls.append(f'C{args[1] & 0xFF}')
        else:  # GetTaskSwim
            if ecx != self.intelligence:
                raise RuntimeError('GetTaskSwim of another intelligence')
            calls.append('W')
            result = self.state['swim']
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def fields(self):
        flame, spray, ext = self.read(self.entity + 0x84, '<3I')
        idle, = self.read(self.entity + 0x9C, '<I')
        return flame, spray, ext, (idle - self.sounds if idle else 0)

    def run(self, kind, op, env):
        self.state = env
        self.calls, self.requests, self.registered, self.pending = [], 0, False, None
        self.uc.mem_write(TIME_MS, struct.pack('<I', env['now']))
        volume = speed = 0
        if kind == 'F':
            self.call(WEAPON_FIRE, op[0], self.ped, op[1], ecx=self.entity)
        elif kind == 'S':
            ped, car, swim, weapon, slot = op
            self.state['swim'] = 0x7000 if swim else 0
            self.uc.mem_write(self.entity + 0xA4, struct.pack('<I', self.ped if ped else 0))
            flags, = self.read(self.ped + 0x46C, '<I')
            self.uc.mem_write(self.ped + 0x46C, struct.pack('<I', (flags & ~0x100) | (0x100 if car else 0)))
            self.uc.mem_write(self.ped + 0x718, struct.pack('<b', slot))
            self.uc.mem_write(self.ped + 0x5A0 + 0x1C * slot, struct.pack('<I', weapon))
            self.call(SERVICE, ecx=self.entity)
        elif kind == 'U':
            sound, category, position, volume, speed = op
            address = self.sounds + sound
            self.uc.mem_write(address + 0xC, struct.pack('<i', category))
            self.uc.mem_write(address + 0x14, struct.pack('<I', volume))
            self.uc.mem_write(address + 0x1C, struct.pack('<I', speed))
            self.call(UPDATE_PARAMETERS, address, position & 0xFFFF, ecx=self.entity)
            volume, = self.read(address + 0x14, '<I')
            speed, = self.read(address + 0x1C, '<I')
        else:
            self.call(RESET, ecx=self.entity)
        return self.calls, (*self.fields(), volume, speed)


def random_float_bits(rng, choices):
    return bits(rng.choice(choices)) if rng.random() < 0.7 else bits(rng.uniform(-40.0, 10.0))


def sequences(rng, count):
    """Operations with the environment each runs in."""
    for seq in range(count):
        seed = rng.randrange(8)
        now = rng.choice((0, 1, 50, 1000, 0xFFFFFE00, 0x7FFFFF00, rng.randrange(1 << 32)))
        bank5 = rng.random() < 0.8
        bank19 = rng.random() < 0.7
        tune = rng.random() < 0.2
        handles = []
        ops = []
        for _ in range(rng.randrange(4, 41)):
            # Time: often a frame, sometimes past the 300 ms limit, sometimes exactly at it.
            now = (now + rng.choice((0, 16, 33, 100, 299, 300, 301, 500, 2000))) & 0xFFFFFFFF
            if rng.random() < 0.08:
                bank5, bank19, tune = rng.random() < 0.8, rng.random() < 0.7, rng.random() < 0.2
            handle = 0 if rng.random() < 0.1 else 0x100 * rng.randrange(1, SOUND_SLOTS - 1)
            env = {'now': now, 'bank5': bank5, 'bank19': bank19, 'tune': tune, 'seed': seed, 'handle': handle}
            roll = rng.random()
            if roll < 0.4:
                weapon = rng.choice((37, 37, 41, 42, 42, 0, 39))
                op = ('F', (weapon, rng.choice((0x91, 0x91, 0x9C)), 0, 0, 0))
            elif roll < 0.6:
                weapon = rng.choice((37, 37, 37, 41, 22, 0))
                op = ('S', (int(rng.random() < 0.95), int(rng.random() < 0.15), int(rng.random() < 0.15), weapon,
                            rng.randrange(13)))
            elif roll < 0.97:
                position = rng.choice((0, 0, 1, 500, 32767, -1, -1, -2))
                category = rng.choice((2, 3, 4)) if position >= 0 else rng.choice((-1, 2, 3, 4, 0))
                sound = rng.choice(handles) if handles and rng.random() < 0.6 else 0x100 * rng.randrange(1, SOUND_SLOTS)
                volume = random_float_bits(rng, (-30.0, -20.0, -14.0, -3.0, 0.0, 5.0, 2.5))
                speed = random_float_bits(rng, (0.7937, 0.84, 0.849, 0.85, 0.86, 1.0, 0.5))
                op = ('U', (sound, category, position, volume, speed))
            else:
                op = ('R', (0, 0, 0, 0, 0))
            ops.append((op, env))
            if handle:
                handles.extend((handle, handle + 0x100))
        yield seq, seed, ops


def prepare(args):
    oracle = AreaWeaponAudioOracle(args.exe)
    rng = random.Random(0x37412A)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    counts = {'sequences': 0, 'operations': 0, 'sounds': 0, 'stops': 0, 'loads': 0}
    with args.output.open('w', encoding='utf-8', newline='\n') as out:
        for seq, seed, ops in sequences(rng, args.count):
            oracle.uc.mem_write(oracle.volumes, bytes(event_volume(seed, e) & 0xFF for e in range(0x200)))
            oracle.uc.mem_write(oracle.entity, bytes(0x100))
            counts['sequences'] += 1
            for (kind, op), env in ops:
                env = dict(env)
                calls, state = oracle.run(kind, op, env)
                fields = [seq, kind, *op, '|', env['now'], int(env['bank5']), int(env['bank19']), int(env['tune']),
                          seed, env['handle'], '|', *calls, '|', *state]
                out.write(' '.join(map(str, fields)) + '\n')
                counts['operations'] += 1
                counts['sounds'] += sum(c.startswith('I') for c in calls)
                counts['stops'] += sum(c.startswith('X') for c in calls)
                counts['loads'] += sum(c.startswith('L') for c in calls)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEWeaponAudioEntity::WeaponFire (0x504F80), '
                          'UpdateParameters (0x504B70), Reset (0x503490), CAEPedWeaponAudioEntity::Service '
                          '(0x4E6AE0) with the PlayFlameThrowerSounds, PlayWeaponLoopSound, '
                          'PlayFlameThrowerIdleGasLoop and StopFlameThrowerIdleGasLoop they call; bank, sound '
                          'manager, CAESound and GetTaskSwim calls recorded instead of run'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--count', type=int, default=1500)
    prepare(parser.parse_args())

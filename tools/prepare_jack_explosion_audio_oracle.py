"""Run the car jack, car door and explosion sound decisions of the 1.0 US executable in Unicorn for
tests/jack_explosion_audio_comparison.cpp.

Functions run as they are, with what they call recorded instead of run:
  drag   CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateFirstSubTask (0x648A10): the event it
         gives CAEPedAudioEntity::AddAudioEvent and the subtask it creates, for every anim group
         0..40 and 255, five doors, player or not, driver or not.
  jack   CAEPedAudioEntity::HandlePedJacked (0x4E2350): events 0x45..0x49, both banks loaded or
         not, the loading tune on or off, times around 2^24, 2^31 and 2^32.
  pedupd CAEPedAudioEntity::UpdateParameters (0x4E1180) for sounds of events 0x3A..0x4D (not the
         swim splash events 0x4A, 0x4B): whether the delayed sound gets its speed.
  door   CAEVehicleAudioEntity::AddAudioEvent (0x4F6420) for events 0x4E..0x59 and two outside the
         switch, door types -100..100, every combination of the three banks.
  expl   CAEExplosionAudioEntity::AddAudioEvent (0x4DCBE0) with GetPositionRelativeToCamera and
         ResolveProbability replaced (GetDistanceAttenuation runs as it is).
  explupd CAEExplosionAudioEntity::UpdateParameters (0x4DCB90).

Recorded calls: IsSoundBankLoaded (A:bank,slot), LoadSoundBank (L:bank,slot), GetRandomNumberInRange
<int> (R:min,max,returned), ResolveProbability (P:argument bits), and for each requested sound the
fourteen arguments of CAESound::Initialise with the speed variance the caller wrote into the sound
before RequestNewSound and, for HandlePedJacked, the event and client variable (S:...). Floats are written as their bits. The
event volume table (0xBD00F8) holds a signed byte per event that differs between seeds. Only
generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

CREATE_FIRST_SUB_TASK = 0x648A10
HANDLE_PED_JACKED = 0x4E2350
PED_UPDATE_PARAMETERS = 0x4E1180
VEHICLE_ADD_AUDIO_EVENT = 0x4F6420
EXPLOSION_ADD_AUDIO_EVENT = 0x4DCBE0
EXPLOSION_UPDATE_PARAMETERS = 0x4DCB90

FIND_PLAYER_PED = 0x56E210
PLAYER_ABOUT_TO_EXIT = 0x4F5BA0
SET_RADIO_STATION = 0x5DFD90
CREATE_SUB_TASK = 0x648710
PED_ADD_AUDIO_EVENT = 0x4E2BB0
IS_SOUND_BANK_LOADED = 0x4D88C0
LOAD_SOUND_BANK = 0x4D88A0
IS_LOADING_TUNE_ACTIVE = 0x506D90
RANDOM_INT = 0x4D9C10
RESOLVE_PROBABILITY = 0x4D9C80
RELATIVE_TO_CAMERA = 0x4D80B0
SOUND_INITIALISE = 0x4EFE50
REGISTER_WITH_PHYSICAL = 0x4EF820
REQUEST_NEW_SOUND = 0x4EFB10
EVENT_VOLUMES = 0xBD00F8
TIME_MS = 0xB7CB84
# Bytes of arguments each hooked function removes from the stack (cdecl ones remove none).
HOOKS = {FIND_PLAYER_PED: 0, PLAYER_ABOUT_TO_EXIT: 0, SET_RADIO_STATION: 0, CREATE_SUB_TASK: 8,
         PED_ADD_AUDIO_EVENT: 28, IS_SOUND_BANK_LOADED: 8, LOAD_SOUND_BANK: 8, IS_LOADING_TUNE_ACTIVE: 0,
         RANDOM_INT: 0, RESOLVE_PROBABILITY: 0, RELATIVE_TO_CAMERA: 0, SOUND_INITIALISE: 56,
         REGISTER_WITH_PHYSICAL: 4, REQUEST_NEW_SOUND: 4}
PED_POSITION = (12.5, -340.25, 7.125)
VEHICLE_POSITION = (-1520.75, 683.5, 7.1875)
TIMES = (0, 1234, 0xFFFFFF, 0x1000001, 123456789, 0x7FFFFE00, 0x80000123, 0xFFFFFE00, 0xFFFFFFFF)


def event_volume(seed, event):
    """A signed byte that differs between neighbouring events and between seeds."""
    return (event * 37 + seed * 101 + 11) % 61 - 40


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(bits):
    return f'{bits:08x}'


class JackExplosionOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.entity = self.alloc(bytes(0x200))
        self.task = self.alloc(bytes(0x40))
        self.volumes = self.alloc(bytes(0x200))
        self.uc.mem_write(EVENT_VOLUMES, struct.pack('<I', self.volumes))
        self.matrix = self.alloc(bytes(0x30) + struct.pack('<3f', *PED_POSITION) + bytes(0x10))
        self.ped = self.alloc(bytes(0x14) + struct.pack('<I', self.matrix) + bytes(0x700))
        self.vehicle = self.alloc(bytes(4) + struct.pack('<3f', *VEHICLE_POSITION) + bytes(0x700))
        self.handling = self.alloc(bytes(0x100))
        self.position = self.alloc(bytes(0x10))
        self.sound = self.alloc(bytes(0x80))
        self.state = {}
        self.calls = []
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<14I')
        result = 0
        if address == FIND_PLAYER_PED:
            result = self.state['player']
        elif address == CREATE_SUB_TASK:
            self.calls.append(f'T:{args[0]:x}')
        elif address == PED_ADD_AUDIO_EVENT:
            if ecx != self.ped + 0x138:
                raise RuntimeError('the event goes to another entity')
            self.calls.append(f'E:{args[0]:x}')
        elif address in (PLAYER_ABOUT_TO_EXIT, SET_RADIO_STATION):
            pass
        elif address == IS_SOUND_BANK_LOADED:
            self.calls.append(f'A:{args[0]},{args[1]}')
            result = int(self.state['loaded'](args[0], args[1]))
        elif address == LOAD_SOUND_BANK:
            self.calls.append(f'L:{args[0]},{args[1]}')
        elif address == IS_LOADING_TUNE_ACTIVE:
            result = int(self.state['tune'])
        elif address == RANDOM_INT:
            low, high = struct.unpack('<2i', struct.pack('<2I', args[0], args[1]))
            result = low + (self.state['rands'] * 7 + self.state['seed']) % (high - low + 1)
            self.state['rands'] += 1
            self.calls.append(f'R:{low},{high},{result}')
            result &= 0xFFFFFFFF
        elif address == RESOLVE_PROBABILITY:
            self.calls.append(f'P:{hexf(args[0])}')
            result = self.state['prob']
        elif address == RELATIVE_TO_CAMERA:
            if args[1] != self.position:
                raise RuntimeError('relative position of another point')
            uc.mem_write(args[0], struct.pack('<3I', *self.state['relative']))
        elif address == SOUND_INITIALISE:
            self.pending = (ecx, args)
        elif address == REGISTER_WITH_PHYSICAL:
            self.registered = args[0]
        else:
            sound, init = self.pending
            if args[0] != sound:
                raise RuntimeError('a sound was requested that was not initialised')
            event, client, variance = self.read(sound + 0xC, '<iI12xI')
            (slot, sfx, entity, x, y, z, volume, rolloff, speed, doppler, delay, flags, var0, playtime) = init
            if entity != self.state['entity']:
                raise RuntimeError('the sound belongs to another entity')
            if (x, y, z) == tuple(f32(v) for v in self.state['where']):
                where = 'at'
            else:
                where = f'{hexf(x)},{hexf(y)},{hexf(z)}'
            # The executable writes the variance after Initialise for the door sounds only.
            variance = variance if self.state.get('variance_after') else var0
            registered = int(self.registered == self.state.get('register', -1))
            self.registered = 0
            # Only HandlePedJacked writes the event and client variable before RequestNewSound.
            tagged = (event, hexf(client)) if self.state.get('tags') else ('-', '-')
            self.calls.append('S:' + ','.join(map(str, (
                slot & 0xFFFF, sfx & 0xFFFF, hexf(volume), hexf(rolloff), hexf(speed), hexf(doppler), delay & 0xFF,
                flags & 0xFFFF, hexf(variance), playtime & 0xFFFF, *tagged, where, registered))))
            uc.mem_write(sound + 0xC, struct.pack('<iI', -1, f32(-1.0)))
            uc.mem_write(sound + 0x20, bytes(4))
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def volumes_for(self, seed):
        self.uc.mem_write(self.volumes, bytes(event_volume(seed, e) & 0xFF for e in range(0x200)))

    def run(self, address, *args, **state):
        self.state = {'rands': 0, 'seed': 0, 'tune': False, 'loaded': lambda b, s: True, 'prob': 0,
                      'entity': self.entity, **state}
        self.calls = []
        self.registered = 0
        self.call(address, *args, ecx=state.get('ecx', self.entity))
        return self.calls

    def drag(self, group, door, player, driver):
        self.uc.mem_write(self.handling + 0xDE, bytes([group]))
        self.uc.mem_write(self.vehicle + 0x384, struct.pack('<I', self.handling))
        self.uc.mem_write(self.vehicle + 0x460, struct.pack('<I', self.ped if driver else 0))
        self.uc.mem_write(self.ped + 0x58C, struct.pack('<I', self.vehicle))
        self.uc.mem_write(self.task + 0x10, struct.pack('<i', door))
        calls = self.run(CREATE_FIRST_SUB_TASK, self.ped, ecx=self.task, player=self.ped if player else self.vehicle)
        return [group, door, int(player), int(driver), '|'] + calls

    def jack(self, event, time, tune, weapons, feet, seed):
        self.volumes_for(seed)
        self.uc.mem_write(TIME_MS, struct.pack('<I', time))
        self.uc.mem_write(self.entity + 0x94, struct.pack('<I', self.ped))
        banks = {(0x8F, 5): weapons, (0, 0x29): feet}
        calls = self.run(HANDLE_PED_JACKED, event, tune=tune, seed=seed, loaded=lambda b, s: banks[(b, s)],
                         where=PED_POSITION, register=self.ped, tags=True)
        return [event, time, int(tune), int(weapons), int(feet), seed, '|'] + calls

    def ped_update(self, event, client, time, position):
        self.uc.mem_write(TIME_MS, struct.pack('<I', time))
        self.uc.mem_write(self.entity + 0x94, struct.pack('<I', self.ped))
        self.uc.mem_write(self.sound, struct.pack('<12xiI8xI', event, client, 0))
        self.run(PED_UPDATE_PARAMETERS, self.sound, position & 0xFFFF)
        speed, = self.read(self.sound + 0x1C, '<I')
        return [event, hexf(client), time, position, '|', hexf(speed)]

    def door(self, event, door_type, banks, seed):
        self.volumes_for(seed)
        self.uc.mem_write(self.entity + 0x4, struct.pack('<I', self.vehicle))
        self.uc.mem_write(self.vehicle + 0x14, bytes(4))
        self.uc.mem_write(self.entity + 0x98, struct.pack('<b', door_type))
        order = {(0x8A, 0x13): 1, (0x27, 2): 2, (0x1B, 3): 4}
        calls = self.run(VEHICLE_ADD_AUDIO_EVENT, event, f32(0.0), seed=seed,
                         loaded=lambda b, s: bool(banks & order[(b, s)]), where=VEHICLE_POSITION,
                         variance_after=True)
        return [event, door_type, banks, seed, '|'] + calls

    def explosion(self, event, loaded, index, volume, relative, prob, seed):
        self.volumes_for(seed)
        self.uc.mem_write(self.entity + 0x7C, struct.pack('<b', index))
        self.uc.mem_write(self.position, struct.pack('<3f', *PED_POSITION))
        calls = self.run(EXPLOSION_ADD_AUDIO_EVENT, event, self.position, f32(volume), seed=seed,
                         loaded=lambda b, s: loaded and (b, s) == (0x34, 4) or (b, s) != (0x34, 4),
                         relative=relative, prob=prob, where=PED_POSITION)
        new_index, = self.read(self.entity + 0x7C, '<b')
        return [event, int(loaded), index, hexf(f32(volume)), *map(hexf, relative), prob, seed, '|'] + calls + [
            f'I:{new_index}']

    def explosion_update(self, volume, position):
        self.uc.mem_write(self.sound + 0x14, struct.pack('<I', volume))
        self.run(EXPLOSION_UPDATE_PARAMETERS, self.sound, position & 0xFFFF)
        after, = self.read(self.sound + 0x14, '<I')
        return [hexf(volume), position, '|', hexf(after)]


def relatives():
    values = [(0.0, 0.0, 0.0), (3.0, 4.0, 12.0), (-150.5, 20.25, -3.125), (0.001, -0.002, 0.003),
              (900.0, -1200.0, 40.0), (1.0e-20, 7.0, -7.0), (35.0, 0.0, 0.0), (0.0, -0.5, 300.0)]
    return [tuple(f32(v) for v in r) for r in values]


def prepare(args):
    oracle = JackExplosionOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    lines = []

    def emit(kind, fields):
        lines.append(' '.join([kind] + list(map(str, fields))))
        counts[kind] = counts.get(kind, 0) + 1

    for group in list(range(0, 41)) + [255]:
        for door in (8, 9, 10, 11, 18):
            for player in (False, True):
                for driver in (False, True):
                    emit('drag', oracle.drag(group, door, player, driver))
    for event in range(0x45, 0x4A):
        for time in TIMES:
            for tune in (False, True):
                for weapons in (False, True):
                    for feet in (False, True):
                        for seed in (0, 1, 2):
                            emit('jack', oracle.jack(event, time, tune, weapons, feet, seed))
    clients = [f32(v) for v in (-1.0, 0.0, 500.0, 1233.0, 1234.0, 1235.0, 16777216.0, 16777218.0, 2147483648.0,
                                3.0e9, 4294967040.0, 1.5)]
    for event in [e for e in range(0x3A, 0x4E) if e not in (0x4A, 0x4B)]:
        for client in clients:
            for time in (0, 1234, 16777217, 0x80000000, 0xFFFFFFFF):
                for position in (-1, 0, 7):
                    emit('pedupd', oracle.ped_update(event, client, time, position))
    for event in list(range(0x4E, 0x5A)) + [0x30, 0x200]:
        for door_type in (-100, -1, 0, 1, 2, 3, 4, 5, 100):
            for banks in range(8):
                for seed in (0, 1):
                    emit('door', oracle.door(event, door_type, banks, seed))
    for event in (0x81, 0x80):
        for loaded in (False, True):
            # The index starts at 0 and stays 0..2; below -1 the executable reads before its table.
            for index in (-1, 0, 1, 2, 5, 127):
                for volume in (0.0, -36.0, 3.5):
                    for relative in relatives():
                        for prob in (0, 1):
                            emit('expl', oracle.explosion(event, loaded, index, volume, relative, prob, (index + prob) & 3))
    for volume in (f32(v) for v in (-3.0, 0.0, 0.25, 1.0, 1.5, 12.0, -100.0)):
        for position in (-1, 0, 1, 500):
            emit('explupd', oracle.explosion_update(volume, position))
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CreateFirstSubTask (0x648A10), HandlePedJacked '
                          '(0x4E2350), CAEPedAudioEntity::UpdateParameters (0x4E1180), CAEVehicleAudioEntity::'
                          'AddAudioEvent (0x4F6420), CAEExplosionAudioEntity::AddAudioEvent (0x4DCBE0) and '
                          'UpdateParameters (0x4DCB90); bank, random, probability, camera and sound calls recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

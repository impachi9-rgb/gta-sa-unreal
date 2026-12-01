"""Run the vehicle's ped hit sound decisions of the 1.0 US executable in Unicorn for
tests/vehicle_ped_hit_audio_comparison.cpp.

CAEVehicleAudioEntity::AddAudioEvent (0x4F6420) runs as it is for the events CPed::KillPedWithCar
raises (0x77 AE_PED_CRUNCH, 0x79 AE_PED_KNOCK_DOWN, 0x7A AE_PED_BOUNCE), for 0x78 AE_PED_DRIVE_OVER
and for neighbours outside them, with every combination of the three gate banks, the collision
bank asked again, the vehicle sound types -1..11, a 0x77 sound playing or not, and event volumes
that differ between seeds. CAESound::Initialise (0x4EFE50) and SetPosition run as they are; what
else it calls is recorded instead of run:

  A:bank,slot      CAEAudioHardware::IsSoundBankLoaded
  Q:event,entity   CAESoundManager::AreSoundsOfThisEventPlayingForThisEntity (entity 1 = this)
  R:min,max,value  CAEAudioUtility::GetRandomNumberInRange<int>
  S:...            CAESoundManager::RequestNewSound: the sound as it is then (slot, id, volume,
                   roll-off, speed, time scale, frame delay, flags, speed variance, play position,
                   event, whether it is at the vehicle, whether it belongs to this entity)
  O:...            the order of R and S calls

The same recording covers CAEPedAudioEntity::AddAudioEvent (0x4E2BB0) for 0x77 AE_PED_CRUNCH
(case 0x4E2CDA), which CTaskComplexDie::SayDeathSample (0x630100) raises on a ped dying from a
fall ("crunch" lines): caller volumes and speeds, the collision bank loaded or not, 0x77 and 0x79
sounds of the entity playing or not, the ped with or without a matrix, and a few events beside it
that the ped entity ignores or hands elsewhere ("at" is then the ped's position).

Floats are written as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

VEHICLE_ADD_AUDIO_EVENT = 0x4F6420
PED_ADD_AUDIO_EVENT = 0x4E2BB0
IS_SOUND_BANK_LOADED = 0x4D88C0
EVENT_PLAYING = 0x4EF570
RANDOM_INT = 0x4D9C10
REQUEST_NEW_SOUND = 0x4EFB10
CLEAN_UP_OLD_REFERENCE = 0x571A00
EVENT_VOLUMES = 0xBD00F8
# Bytes of arguments each hooked function removes from the stack (cdecl ones remove none).
HOOKS = {IS_SOUND_BANK_LOADED: 8, EVENT_PLAYING: 8, RANDOM_INT: 0, REQUEST_NEW_SOUND: 4, CLEAN_UP_OLD_REFERENCE: 4}
VEHICLE_POSITION = (-1520.75, 683.5, 7.1875)
GATE = {(0x8A, 0x13): 1, (0x27, 2): 2, (0x1B, 3): 4}


def event_volume(seed, event):
    """A signed byte that differs between neighbouring events and between seeds."""
    return (event * 37 + seed * 101 + 11) % 61 - 40


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(bits):
    return f'{bits:08x}'


class VehiclePedHitOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.entity = self.alloc(bytes(0x200))
        self.volumes = self.alloc(bytes(0x200))
        self.uc.mem_write(EVENT_VOLUMES, struct.pack('<I', self.volumes))
        self.vehicle = self.alloc(bytes(4) + struct.pack('<3f', *VEHICLE_POSITION) + bytes(0x700))
        self.uc.mem_write(self.entity + 0x4, struct.pack('<I', self.vehicle))
        self.state = {}
        self.calls = []
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<2I')
        result = 0
        if address == IS_SOUND_BANK_LOADED:
            self.calls.append(f'A:{args[0]},{args[1]}')
            result = int(self.state['loaded'](args[0], args[1]))
        elif address == EVENT_PLAYING:
            entity = int(args[1] == self.entity)
            self.calls.append(f'Q:{args[0]:x},{entity}')
            result = self.state['playing'](args[0])
        elif address == RANDOM_INT:
            low, high = struct.unpack('<2i', struct.pack('<2I', args[0], args[1]))
            result = low + (self.state['rands'] * 7 + self.state['seed']) % (high - low + 1)
            self.state['rands'] += 1
            self.calls.append(f'R:{low},{high},{result}')
            self.order.append('R')
            result &= 0xFFFFFFFF
        elif address == CLEAN_UP_OLD_REFERENCE:
            raise RuntimeError('the sound held a physical entity')
        else:
            sound = args[0]
            slot, sfx, entity, _, event = self.read(sound, '<hhIIi')
            volume, rolloff, speed, variance = self.read(sound + 0x14, '<4I')
            x, y, z = self.read(sound + 0x24, '<3I')
            timescale, = self.read(sound + 0x50, '<I')
            delay, = self.read(sound + 0x54, '<B')
            flags, = self.read(sound + 0x56, '<H')
            playtime, = self.read(sound + 0x5C, '<h')
            where = 'at' if (x, y, z) == tuple(f32(v) for v in VEHICLE_POSITION) else f'{hexf(x)},{hexf(y)},{hexf(z)}'
            self.calls.append('S:' + ','.join(map(str, (
                slot, sfx, hexf(volume), hexf(rolloff), hexf(speed), hexf(timescale), delay, flags, hexf(variance),
                playtime, event, where, int(entity == self.entity)))))
            self.order.append('S')
            # The next sound starts from garbage the way a reused stack slot would.
            uc.mem_write(sound, bytes([0x5A]) * 0x74)
            uc.mem_write(sound + 0x8, bytes(4))
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def case(self, event, sound_type, banks, collisions_again, playing, seed):
        self.uc.mem_write(self.volumes, bytes(event_volume(seed, e) & 0xFF for e in range(0x200)))
        self.uc.mem_write(self.entity + 0x80, struct.pack('<b', sound_type))
        self.uc.mem_write(self.vehicle + 0x14, bytes(4))
        asked = {'collisions': 0}

        def loaded(bank, slot):
            if (bank, slot) == (0x27, 2):
                asked['collisions'] += 1
                if asked['collisions'] > 1:
                    return collisions_again
            return bool(banks & GATE.get((bank, slot), 0))

        self.state = {'rands': 0, 'seed': seed, 'loaded': loaded,
                      'playing': lambda e: playing if e == 0x77 else 0}
        self.calls = []
        self.order = []
        self.call(VEHICLE_ADD_AUDIO_EVENT, event, f32(0.0), ecx=self.entity)
        return [event, sound_type, banks, int(collisions_again), playing, seed, '|'] + self.calls + [
            'O:' + (''.join(self.order) or '-')]

    def crunch(self, event, volume, speed, loaded, playing, matrix, seed):
        """CAEPedAudioEntity::AddAudioEvent(event, volume, speed, ped): the entity at self.entity
        can add events (+0x7C) and has a ped (+0x94); the ped stands at VEHICLE_POSITION, in its
        matrix (+0x14, position at +0x30) or its placement (+0x4)."""
        self.uc.mem_write(self.volumes, bytes(event_volume(seed, e) & 0xFF for e in range(0x200)))
        ped = self.vehicle
        self.uc.mem_write(self.entity + 0x7C, b'')
        self.uc.mem_write(self.entity + 0x94, struct.pack('<I', ped))
        if matrix:
            self.uc.mem_write(ped + 0x4, bytes(12))
            self.uc.mem_write(ped + 0x14, struct.pack('<I', self.matrix))
        else:
            self.uc.mem_write(ped + 0x4, struct.pack('<3f', *VEHICLE_POSITION))
            self.uc.mem_write(ped + 0x14, bytes(4))
        self.state = {'rands': 0, 'seed': seed, 'loaded': lambda bank, slot: loaded and (bank, slot) == (0x27, 2),
                      'playing': lambda e: int(bool(playing & 1)) if e == 0x77 else
                      int(bool(playing & 2)) if e == 0x79 else 0}
        self.calls = []
        self.order = []
        self.call(PED_ADD_AUDIO_EVENT, event, f32(volume), f32(speed), ped, 0, 0, 0, ecx=self.entity)
        return [event, hexf(f32(volume)), hexf(f32(speed)), int(loaded), playing, int(matrix), seed, '|'] +             self.calls + ['O:' + (''.join(self.order) or '-')]


def prepare(args):
    oracle = VehiclePedHitOracle(args.exe)
    oracle.matrix = oracle.alloc(bytes(0x30) + struct.pack('<3f', *VEHICLE_POSITION) + bytes(0x10))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    for event in (0x76, 0x77, 0x78, 0x79, 0x7A, 0x7B):
        for sound_type in range(-1, 12):
            for banks in range(8):
                for again in (False, True):
                    for playing in (0, 1, 2):
                        for seed in (0, 1, 2):
                            fields = oracle.case(event, sound_type, banks, again, playing, seed)
                            lines.append(' '.join(['hit'] + list(map(str, fields))))
    crunches = []
    for event in (0x76, 0x77, 0x78, 0x7A):
        for volume in (0.0, -3.5, 7.25):
            for speed in (1.0, 0.75):
                for loaded in (False, True):
                    for playing in range(4):
                        for matrix in (False, True):
                            for seed in (0, 1, 2):
                                fields = oracle.crunch(event, volume, speed, loaded, playing, matrix, seed)
                                crunches.append(' '.join(['crunch'] + list(map(str, fields))))
    lines += crunches
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION,
                'hit': len(lines) - len(crunches), 'crunch': len(crunches),
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEVehicleAudioEntity::AddAudioEvent (0x4F6420), '
                          'CAEPedAudioEntity::AddAudioEvent (0x4E2BB0) and '
                          'CAESound::Initialise (0x4EFE50); bank, event-playing, random and request calls recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{len(lines) - len(crunches)} hit, {len(crunches)} crunch')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

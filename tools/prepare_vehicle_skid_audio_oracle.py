"""Run the vehicle skid and engine damage sounds of the 1.0 US executable in Unicorn for
tests/vehicle_skid_audio_comparison.cpp.

Functions run as they are, with what they call recorded instead of run:
  G  CAEVehicleAudioEntity::UpdateGasPedalAudio (0x4F5EB0) on an automobile (+0x964) or a bike
     (+0x808): the revs after one call.
  D  CAEVehicleAudioEntity::ProcessEngineDamage (0x4FAE20): health, drowning, engine on, sound
     type, sounds stopped, the speed over the transmission's top speed (or no transmission), with
     engine sounds 9 and 10 held or not. Recorded: UpdateGenericVehicleSound (0x4FAD40, U:type,
     slot, bank, sfx, speed, volume, roll-off) and each held sound stopped (X:type; SetFlags
     0x4EF2B0 is checked to come before StopSound 0x4EF1C0 with flag 4 off).
  K  CAEVehicleAudioEntity::ProcessVehicleSkidding (0x4F8F10) with GetVehicleDriveWheelSkidValue
     (0x4F5F30), GetVehicleNonDriveWheelSkidValue (0x4F6000) and AudioLog10 as they are, for an
     automobile, a bike or another vehicle type. Recorded: PlaySkidSound (0x4F8360, P:sound,
     speed, volume) or nothing. SurfaceInfos_c::IsAudioGrass/LongGrass/Gravel/Sand/Water answer
     from the case's surface class.
x87 at PC=24 as RenderWare sets it. Only generated oracle data is written.
"""
import argparse
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

UPDATE_GAS_PEDAL = 0x4F5EB0
ENGINE_DAMAGE = 0x4FAE20
SKIDDING = 0x4F8F10
UPDATE_GENERIC = 0x4FAD40
SET_FLAGS = 0x4EF2B0
STOP_SOUND = 0x4EF1C0
PLAY_SKID = 0x4F8360
TIME_STEP = 0xB7CB64
SURFACE = {0x55EA50: 'grass', 0x55EB10: 'long', 0x55EA90: 'gravel', 0x55EA70: 'sand', 0x55EAD0: 'water'}
# The static initialisers that store the damage sounds' ranges (0xB6BAA0..0xB6BAAC).
STATIC_INITIALISERS = (0x84D230, 0x84D250, 0x84D270, 0x84D290)
CLASSES = ['tarmac', 'grass', 'long', 'gravel', 'sand', 'water']
# The bytes of arguments each hooked call removes.
POPS = {UPDATE_GENERIC: 28, SET_FLAGS: 8, STOP_SOUND: 0, PLAY_SKID: 12, **{a: 4 for a in SURFACE}}


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class SkidAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        for initialiser in STATIC_INITIALISERS:
            self.call(initialiser)
        self.entity = self.alloc(bytes(0x300))
        self.vehicle = self.alloc(bytes(0xA00))
        self.transmission = self.alloc(bytes(0x100))
        self.params = self.alloc(bytes(0x40))
        self.sounds = {9: self.alloc(bytes(0x80)), 10: self.alloc(bytes(0x80))}
        self.calls = []
        self.surface = 'tarmac'
        self.flags_off = None
        for address in POPS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        self.active = False

    def hook(self, uc, address, size, _):
        if not self.active:
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<7I')
        result = 0
        if address == UPDATE_GENERIC:
            kind, slot, bank, sfx = (struct.unpack('<h', struct.pack('<H', a & 0xFFFF))[0] for a in args[:4])
            self.calls.append(f'U:{kind},{slot},{bank},{sfx},{args[4]:08x},{args[5]:08x},{args[6]:08x}')
        elif address == SET_FLAGS:
            self.flags_off = (ecx, args[0], args[1])
        elif address == STOP_SOUND:
            kind = next(k for k, s in self.sounds.items() if s == ecx)
            if self.flags_off != (ecx, 4, 0):
                raise RuntimeError('a sound was stopped without SetFlags(4, 0)')
            self.flags_off = None
            self.calls.append(f'X:{kind}')
        elif address == PLAY_SKID:
            sound = struct.unpack('<h', struct.pack('<H', args[0] & 0xFFFF))[0]
            self.calls.append(f'P:{sound},{args[1]:08x},{args[2]:08x}')
        elif address in SURFACE:
            result = int(SURFACE[address] == self.surface)
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + POPS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def run(self, address, *args, ecx=None):
        self.calls = []
        self.active = True
        try:
            self.call(address, *args, ecx=ecx)
        finally:
            self.active = False
        return self.calls


def gas_case(o, rng, out):
    bike = rng.random() < 0.4
    revs = f32(rng.choice([0.0, 1.0, rng.uniform(0.0, 1.0)]))
    gas = f32(rng.choice([0.0, 1.0, -1.0, rng.uniform(-1.0, 1.0), revs + rng.uniform(-0.1, 0.1)]))
    o.uc.mem_write(o.vehicle, bytes(0xA00))
    o.uc.mem_write(o.vehicle + 0x49C, struct.pack('<f', gas))
    field = 0x808 if bike else 0x964
    o.uc.mem_write(o.vehicle + field, struct.pack('<f', revs))
    o.run(UPDATE_GAS_PEDAL, o.vehicle, 9 if bike else 0)
    after, = o.read(o.vehicle + field, '<I')
    out.write(f'G {bits(revs):08x} {bits(gas):08x} {after:08x}\n')


def damage_case(o, rng, out):
    health = f32(rng.choice([rng.uniform(-100, 1000), rng.choice([250.0, 390.0, 460.0, 650.0, 0.0, 1000.0]),
                             rng.uniform(200, 700)]))
    drowning = rng.random() < 0.15
    engine_on = rng.random() < 0.8
    sound_type = rng.choice([0, 0, 0, 1, 2])
    stopped = rng.random() < 0.1
    transmission = rng.random() < 0.9
    max_velocity = f32(rng.choice([rng.uniform(0.3, 2.0), 0.0]) if rng.random() < 0.05 else rng.uniform(0.3, 2.0))
    speed = f32(rng.choice([0.0, rng.uniform(-3.0, 3.0), rng.uniform(-0.5, 0.5)]))
    held = [rng.random() < 0.5, rng.random() < 0.5]
    o.uc.mem_write(o.entity, bytes(0x300))
    o.uc.mem_write(o.vehicle, bytes(0xA00))
    o.uc.mem_write(o.entity + 4, struct.pack('<I', o.vehicle))
    o.uc.mem_write(o.entity + 0x80, struct.pack('<b', sound_type))
    o.uc.mem_write(o.entity + 0xA8, struct.pack('<B', int(stopped)))
    for kind, h in zip((9, 10), held):
        o.uc.mem_write(o.entity + 0xE8 + 8 * kind, struct.pack('<I', o.sounds[kind] if h else 0))
    o.uc.mem_write(o.vehicle + 0x4C0, struct.pack('<f', health))
    o.uc.mem_write(o.vehicle + 0x428, struct.pack('<B', 0x10 if engine_on else 0))
    o.uc.mem_write(o.vehicle + 0x42B, struct.pack('<B', 0x40 if drowning else 0))
    o.uc.mem_write(o.transmission + 0x58, struct.pack('<f', max_velocity))
    o.uc.mem_write(o.params, bytes(0x40))
    o.uc.mem_write(o.params + 0x10, struct.pack('<I', o.vehicle))
    o.uc.mem_write(o.params + 0x14, struct.pack('<I', o.transmission if transmission else 0))
    o.uc.mem_write(o.params + 0x1C, struct.pack('<f', speed))
    calls = o.run(ENGINE_DAMAGE, o.params, ecx=o.entity)
    values = [f'{bits(health):08x}', int(drowning), int(engine_on), sound_type, int(stopped), int(transmission),
              f'{bits(speed):08x}', f'{bits(max_velocity):08x}', int(held[0]), int(held[1])]
    out.write('D ' + ' '.join(map(str, values)) + ' | ' + ' '.join(calls) + '\n')


def skid_case(o, rng, out):
    vehicle_type = rng.choice([0, 0, 0, 9, 9, 5])
    sound_type = rng.choice([0, 1, 2, 4, 5]) if vehicle_type != 9 else rng.choice([1, 2])
    contact = rng.choice([0, 1, 2, 4]) if rng.random() < 0.3 else rng.choice([2, 4])
    time_step = f32(rng.choice([1.0, 1.0, 1.0, 0.0, 0.5]))
    states = [rng.choice([0, 0, 1, 2, 2, 3]) for _ in range(4)]
    counts = [f32(rng.choice([0.0, 1.0, 4.0, rng.uniform(0, 4)])) for _ in range(4)]
    revs = f32(rng.choice([0.0, 1.0, rng.uniform(0.0, 1.0), 0.4]))
    drive = rng.choice(['4', 'F', 'R', 'F', 'R', '?'])
    speed = f32(rng.choice([0.0, 0.04, rng.uniform(-1.5, 1.5), rng.uniform(-0.1, 0.1)]))
    surface = rng.randrange(len(CLASSES))
    o.surface = CLASSES[surface]
    o.uc.mem_write(TIME_STEP, struct.pack('<f', time_step))
    o.uc.mem_write(o.entity, bytes(0x300))
    o.uc.mem_write(o.vehicle, bytes(0xA00))
    o.uc.mem_write(o.entity + 4, struct.pack('<I', o.vehicle))
    o.uc.mem_write(o.entity + 0x80, struct.pack('<b', sound_type))
    o.uc.mem_write(o.vehicle + 0xBA, struct.pack('<B', 1))
    if vehicle_type == 9:
        o.uc.mem_write(o.vehicle + 0x804, struct.pack('<B', contact))
        o.uc.mem_write(o.vehicle + 0x808, struct.pack('<f', revs))
        o.uc.mem_write(o.vehicle + 0x80C, struct.pack('<2I', *states[:2]))
        o.uc.mem_write(o.vehicle + 0x730, struct.pack('<4f', *counts))
    else:
        o.uc.mem_write(o.vehicle + 0x960, struct.pack('<B', contact))
        o.uc.mem_write(o.vehicle + 0x964, struct.pack('<f', revs))
        o.uc.mem_write(o.vehicle + 0x968, struct.pack('<4I', *states))
        o.uc.mem_write(o.vehicle + 0x7F4, struct.pack('<4f', *counts))
    o.uc.mem_write(o.transmission + 0x48, drive.encode())
    o.uc.mem_write(o.params, bytes(0x40))
    o.uc.mem_write(o.params + 4, struct.pack('<I', vehicle_type))
    o.uc.mem_write(o.params + 0x10, struct.pack('<I', o.vehicle))
    o.uc.mem_write(o.params + 0x14, struct.pack('<I', o.transmission))
    o.uc.mem_write(o.params + 0x1C, struct.pack('<f', speed))
    calls = o.run(SKIDDING, o.params, ecx=o.entity)
    values = [sound_type, vehicle_type, contact, int(time_step != 0.0), *states, *(f'{bits(c):08x}' for c in counts),
              f'{bits(revs):08x}', ord(drive), f'{bits(speed):08x}', surface]
    out.write('K ' + ' '.join(map(str, values)) + ' | ' + ' '.join(calls) + '\n')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = SkidAudioOracle(a.exe)
    rng = random.Random(0x4F8F10)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(3000):
            gas_case(o, rng, out)
        for _ in range(6000):
            damage_case(o, rng, out)
        for _ in range(12000):
            skid_case(o, rng, out)


if __name__ == '__main__':
    main()

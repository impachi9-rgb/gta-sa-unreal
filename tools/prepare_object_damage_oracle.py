"""Run the 1.0 US CObject::ObjectDamage and CAtomicModelInfo::SetAtomicModelInfoFlags in Unicorn.

ObjectDamage (0x5A0D90, through the SecuROM thunk to 0x5A0D96) runs on a synthetic CObject with
its CObjectInfo and a synthetic damager: CPhysical::CanPhysicalBeDamaged, the IsStatic test
(0x4633E0 -> 0x15619F0) and CObject::TryToExplode are original code. FindPlayerPed /
FindPlayerVehicle return the case's entities; BreakManager_c::Add, RemoveFromMovingList,
DeleteRwObject (vtable +0x20), CObject::Explode, CAudioEngine::ReportObjectDestruction and the
effect calls are Python stubs that record their calls in order. The fixture records the inputs,
the object's fields afterwards and the calls, for tests/object_damage_comparison.cpp.

SetAtomicModelInfoFlags (0x5B3B20) runs on a zeroed CAtomicModelInfo for IDE flag words; the
fixture records m_nFlags & 0x7800 (the special type that CBaseModelInfo::SwaysInWind reads).

Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_object_damage_oracle.py <gta_sa.exe> <fixture.txt> [--cases N]
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
OBJECT_DAMAGE = 0x5A0D90
SET_ATOMIC_FLAGS = 0x5B3B20
IMY_SHASH_WALL = 0x8CD748
RETURN = 0x3000000
STUBS = RETURN + 0x1000
STACK = 0x20F0000
HEAP = 0x5000000

ENTITY_FLAG_BITS = (0x1, 0x4, 0x80, 0x200, 0x40000)
PHYSICAL_FLAG_BITS = (0x2, 0x40000, 0x80000, 0x100000, 0x200000, 0x400000, 0x800000)
EFFECTS = (0, 1, 20, 21, 200, 202, 3, 255)
WEAPONS = list(range(0, 0x3A)) + [0x37] * 8 + [0x32] * 6
IDE_BITS = (0x1, 0x4, 0x80, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x80000, 0x100000, 0x400000,
            0x200000)


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)  # fs:[0], the SEH frame of ObjectDamage
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3')
        self.stubs = {
            0x56E210: lambda uc: self.ret(uc, self.player, 0),                  # FindPlayerPed (cdecl)
            0x56E0D0: lambda uc: self.ret(uc, self.player_vehicle, 0),          # FindPlayerVehicle (cdecl)
            0x59E9B0: self.break_add,                                           # BreakManager_c::Add
            0x542860: lambda uc: self.log(uc, 'remove', 0),                     # CPhysical::RemoveFromMovingList
            0x5A1340: lambda uc: self.log(uc, 'explode', 0),                    # CObject::Explode
            0x506ED0: lambda uc: self.log(uc, 'audio', 4),                      # ReportObjectDestruction
            0x49E950: lambda uc: self.log(uc, 'fxorigin', 0xC),                 # Fx_c::CreateMatFromVec
            0x4A95C0: lambda uc: self.ret(uc, 0, 0x10),                         # CreateFxSystem: none
            0x59BCF0: lambda uc: self.log(uc, 'fxoffset', 4),                   # the frame's matrix
            0x59C790: lambda uc: self.ret(uc, self.arg(uc, 0), 0),              # matrix * vector (cdecl)
            0x411A00: lambda uc: self.ret(uc, 0, 4),
            0x4A96B0: lambda uc: self.ret(uc, 0, 0x10),                         # CreateFxSystem: none
            0x59ACD0: lambda uc: self.ret(uc, 0, 0),                            # ~CMatrix
            STUBS: lambda uc: self.log(uc, 'delete', 0),                        # DeleteRwObject
        }
        self.uc.mem_write(STUBS, b'\xC3')
        for address in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.top = HEAP
        self.vtable = self.alloc(0x80)
        self.write(self.vtable + 0x20, '<I', STUBS)

    def read(self, address, f):
        return struct.unpack(f, self.uc.mem_read(address, struct.calcsize(f)))

    def write(self, address, f, *values):
        self.uc.mem_write(address, struct.pack(f, *values))

    def alloc(self, size):
        address = self.top
        self.uc.mem_write(address, bytes(size))
        self.top += (size + 15) & ~15
        return address

    def dispatch(self, uc, address, size, _):
        self.stubs[address](uc)

    def arg(self, uc, index, f='<I'):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack(f, uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def ret(self, uc, value, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def log(self, uc, text, pop):
        self.events.append(text)
        self.ret(uc, 0, pop)

    def break_add(self, uc):
        velocity = self.read(self.arg(uc, 1), '<3I')
        self.events.append('break ' + ' '.join(f'{v:08x}' for v in velocity) +
                           f' {self.arg(uc, 2):08x} {self.arg(uc, 3) & 0xFF}')
        self.ret(uc, 1, 0x10)

    def call(self, address, *args, ecx=None):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *args))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)  # x87 single precision, as RenderWare sets it
        if ecx is not None:
            self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.emu_start(address, RETURN, count=2_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)


def pick_float(rng, choices, low, high):
    return f32(rng.choice(choices + [rng.uniform(low, high)] * 3))


def damage_case(oracle, rng):
    """Builds one ObjectDamage call, runs it and returns the fixture line."""
    oracle.top = HEAP + 0x100
    oracle.events = []
    entity_flags = sum(b for b in ENTITY_FLAG_BITS if rng.random() < (0.8 if b == 0x1 else 0.3))
    physical_flags = sum(b for b in PHYSICAL_FLAG_BITS if rng.random() < 0.12)
    object_flags = rng.choice([0, 0, 0x40, 0x400, 0x100])
    effect = rng.choice(EFFECTS)
    model = rng.choice([1226, 1283, 1000, 3489, 530])
    multiplier = rng.choice([0.0, 0.5, 1.0, 1.0, 1.0, 1.5, 3.0, f32(rng.uniform(0.1, 5.0))])
    damage = pick_float(rng, [0.0, 10.0, 20.5, 30.0, 30.0001, 75.0, 149.9, 150.0, 150.1, 240.0, 1000.0, 15000.0,
                              float('nan'), -5.0], 0.0, 2000.0)
    health = pick_float(rng, [1000.0, 1000.0, 0.0, 100.0, 10.0, 150.0], 0.0, 1000.0)
    smash = rng.choice([0.0, 1.0, 2.0, 100.0, f32(rng.uniform(0.0, 10.0))])
    if rng.random() < 0.08 and multiplier != 0.0:
        smash = 1.0  # damage * multiplier == smash * 150 when damage is 150 / multiplier
        damage = f32(150.0 / multiplier)
    fx_type = rng.choice([0, 0, 0, 1, 2, 3, 4])
    fx_offset_x = rng.choice([0.0, 0.0, -500.0, -1000.0, -499.0, -501.0, f32(rng.uniform(-2, 2))])
    causes = rng.choice([0, 0, 1])
    velocity = tuple(f32(rng.uniform(-1, 1)) for _ in range(3))
    velocity_rand = f32(rng.uniform(0, 0.2))
    move = tuple(f32(rng.uniform(-1, 1)) for _ in range(6))
    shash = rng.choice([0xFFFF, 0xFFFF, 0xFFFF, model])

    info = oracle.alloc(0x50)
    oracle.write(info + 0x18, '<f', multiplier)
    oracle.write(info + 0x1F, '<B', causes)
    oracle.write(info + 0x20, '<B', fx_type)
    oracle.write(info + 0x24, '<3f', fx_offset_x, 0.0, 0.0)
    oracle.write(info + 0x34, '<f', smash)
    oracle.write(info + 0x38, '<3f', *velocity)
    oracle.write(info + 0x44, '<f', velocity_rand)

    obj = oracle.alloc(0x180)
    oracle.write(obj, '<I', oracle.vtable)
    oracle.write(obj + 0x1C, '<I', entity_flags)
    oracle.write(obj + 0x22, '<h', model)
    oracle.write(obj + 0x36, '<B', 4)
    oracle.write(obj + 0x40, '<I', physical_flags)
    oracle.write(obj + 0x44, '<6f', *move)
    oracle.write(obj + 0x140, '<I', object_flags)
    oracle.write(obj + 0x144, '<B', effect)
    oracle.write(obj + 0x148, '<B', 0xFF)
    oracle.write(obj + 0x154, '<f', health)
    oracle.write(obj + 0x160, '<I', info)
    oracle.write(IMY_SHASH_WALL, '<H', shash)

    # The damager: none, a ped (perhaps in a vehicle), a vehicle, a building or an object.
    kind = rng.choice(['none', 'ped', 'ped', 'vehicle', 'vehicle', 'building', 'object'])
    damager_model = rng.choice([0, 7, 400, 601, 530, 1226])
    in_vehicle = rng.random() < 0.5
    vehicle_model = rng.choice([-1, 601, 400, 530])
    player_kind = rng.choice(['self', 'other'])
    has_player_vehicle = rng.random() < 0.5
    damager = 0
    player = oracle.alloc(0x600)
    player_vehicle = oracle.alloc(0x600) if has_player_vehicle else 0
    if kind != 'none':
        damager = oracle.alloc(0x600)
        oracle.write(damager + 0x22, '<h', damager_model)
        oracle.write(damager + 0x36, '<B', {'building': 1, 'vehicle': 2, 'ped': 3, 'object': 4}[kind])
        if kind == 'ped':
            oracle.write(damager + 0x46C, '<I', 0x100 if in_vehicle else 0)
            if vehicle_model >= 0:
                vehicle = oracle.alloc(0x600)
                oracle.write(vehicle + 0x22, '<h', vehicle_model)
                oracle.write(damager + 0x58C, '<I', vehicle)
        if player_kind == 'self':
            if kind == 'ped':
                player = damager
            elif kind == 'vehicle':
                player_vehicle = damager
    oracle.player = player
    oracle.player_vehicle = player_vehicle
    has_origin = rng.random() < 0.8
    origin = oracle.alloc(0x20) if has_origin else 0
    weapon = rng.choice(WEAPONS)

    oracle.call(OBJECT_DAMAGE, bits(damage), origin, origin + 0x10 if origin else 0, damager, weapon, ecx=obj)

    entity_after, = oracle.read(obj + 0x1C, '<I')
    physical_after, = oracle.read(obj + 0x40, '<I')
    move_after = oracle.read(obj + 0x44, '<6I')
    object_after, = oracle.read(obj + 0x140, '<I')
    weapon_after, = oracle.read(obj + 0x148, '<B')
    health_after, = oracle.read(obj + 0x154, '<I')
    damager_text = 'none'
    if kind != 'none':
        is_player = int(damager == player)
        is_player_vehicle = int(damager == player_vehicle)
        damager_text = (f'{kind} {damager_model} {is_player} {is_player_vehicle} {int(in_vehicle)} '
                        f'{vehicle_model if kind == "ped" else -1}')
    else:
        damager_text = f'none 0 0 {int(player_vehicle == 0)} 0 -1'
    inputs = (f'{entity_flags:x} {physical_flags:x} {object_flags:x} {effect} {model} {bits(health):08x} '
              f'{" ".join(f"{bits(v):08x}" for v in move)} {bits(multiplier):08x} {causes} {fx_type} '
              f'{bits(fx_offset_x):08x} {bits(smash):08x} {" ".join(f"{bits(v):08x}" for v in velocity)} '
              f'{bits(velocity_rand):08x} {shash} {bits(damage):08x} {int(has_origin)} {weapon} {damager_text}')
    outputs = (f'{entity_after:x} {physical_after:x} {object_after:x} {weapon_after} {health_after:08x} '
               f'{" ".join(f"{v:08x}" for v in move_after)}')
    return f'damage {inputs} = {outputs} | {";".join(oracle.events)}\n'


def flags_case(oracle, rng):
    mi = oracle.alloc(0x40)
    flags = sum(b for b in IDE_BITS if rng.random() < 0.25)
    oracle.call(SET_ATOMIC_FLAGS, mi, flags)
    value, = oracle.read(mi + 0x12, '<H')
    return f'flags {flags:x} = {value & 0x7800:x}\n'


def prepare(args):
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    calls = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for _ in range(args.cases):
            line = damage_case(oracle, rng)
            for call in line.split('|', 1)[1].strip().split(';'):
                if call:
                    calls[call.split(' ')[0]] = calls.get(call.split(' ')[0], 0) + 1
            out.write(line)
        for _ in range(args.flag_cases):
            oracle.top = HEAP + 0x100
            out.write(flags_case(oracle, rng))
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': args.cases,
                'flag_cases': args.flag_cases, 'seed': args.seed,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CObject::ObjectDamage and '
                          'CAtomicModelInfo::SetAtomicModelInfoFlags'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{args.cases} ObjectDamage calls, {args.flag_cases} flag words; calls {calls}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=20000)
    parser.add_argument('--flag-cases', type=int, default=4000)
    parser.add_argument('--seed', type=int, default=0x0BDA3A6E)
    prepare(parser.parse_args())

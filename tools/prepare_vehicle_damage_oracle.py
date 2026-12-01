"""Run the 1.0 US CVehicle::InflictDamage in Unicorn and write a fixture for
tests/vehicle_damage_behavior.cpp.

Executes CVehicle::InflictDamage (0x6D7C90) on a synthetic vehicle with CanVehicleBeDamaged,
CPhysical::CanPhysicalBeDamaged, CPed::IsPlayer, the gas cap test (CVector !=, CMatrix * CVector,
Magnitude, min) and the damage manager's SetEngineStatus as original code. FindPlayerPed /
FindPlayerVehicle, CStats, rand, GetVehicleAppearance, FindTyreNearestPoint, BurstTyre, BlowUpCar,
CCrime::ReportCrime, the CEventVehicleDamageWeapon events, RegisterReference and
SetWantedLevelNoDrop are Python stubs that return the case's inputs and record their calls.
Only generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_vehicle_damage_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
INFLICT = 0x6D7C90
RETURN = 0x3000000
STUBS = RETURN + 0x1000
FLOAT_THUNK, FLOAT_VALUE = RETURN + 0x2000, RETURN + 0x2100
STACK = 0x20F0000
HEAP = 0x5000000
PLAYER_INFO = 0xB7CD98  # CWorld::Players[0]; havoc at +0x140, chase value at +0x148
MODEL_INFOS = 0xA9B0C8


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def fmt_f(value):
    return f'{bits(value):08x}'


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        self.uc.mem_map(HEAP, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3')
        # fld dword [FLOAT_VALUE]; ret: a stub's float result.
        self.uc.mem_write(FLOAT_THUNK, bytes([0xD9, 0x05]) + struct.pack('<I', FLOAT_VALUE) + bytes([0xC3]))
        self.stubs = {
            0x56E210: lambda uc: self.ret(uc, self.player, 0),
            0x56E0D0: lambda uc: self.ret(uc, self.player_vehicle, 0),
            0x5591E0: lambda uc: self.ret_float(uc, self.case['progress']),
            0x821B1E: self.rand,
            0x55C180: self.stat,
            0x6D1080: lambda uc: self.ret(uc, self.case['appearance'], 0),
            0x6D7BC0: self.nearest_tyre,
            0x571B70: lambda uc: self.ret(uc, 0, 4),
            0x532010: self.crime,
            0x61C2E0: lambda uc: self.ret(uc, uc.reg_read(UC_X86_REG_ECX), 0xC),
            0x4AB420: self.event_add,
            0x4B1990: lambda uc: self.ret(uc, 0, 0),
            0x609F30: self.wanted,
            STUBS + 0x10: self.burst_tyre,
            STUBS + 0x20: self.blow_up,
        }
        for address in self.stubs:
            if address >= STUBS:
                self.uc.mem_write(address, b'\xC3')
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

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

    def ret_float(self, uc, value):
        self.write(FLOAT_VALUE, '<f', value)
        uc.reg_write(UC_X86_REG_EIP, FLOAT_THUNK)

    def rand(self, uc):
        value = self.case['rands'][self.rand_index]
        self.rand_index += 1
        self.ret(uc, value, 0)

    def stat(self, uc):
        self.events.append(('stat', self.arg(uc, 0), self.arg(uc, 1, '<f')))
        self.ret(uc, 0, 0)

    def nearest_tyre(self, uc):
        self.events.append(('nearest', self.arg(uc, 0, '<f'), self.arg(uc, 1, '<f')))
        self.ret(uc, self.case['tyre'], 8)

    def crime(self, uc):
        self.events.append(('crime', self.arg(uc, 0)))
        self.ret(uc, 0, 0)

    def event_add(self, uc):
        intelligence = uc.reg_read(UC_X86_REG_ECX) - 0x68
        self.events.append(('event', self.seats[intelligence]))
        self.ret(uc, 0, 8)

    def wanted(self, uc):
        self.events.append(('wanted', self.arg(uc, 0)))
        self.ret(uc, 0, 4)

    def burst_tyre(self, uc):
        self.events.append(('burst', self.arg(uc, 0) & 0xFF, self.arg(uc, 1) & 0xFF))
        self.ret(uc, 0, 8)

    def blow_up(self, uc):
        self.events.append(('blowup',))
        self.ret(uc, 0, 8)

    def ped(self, ped_type, intelligence_seat=None):
        ped = self.alloc(0x800)
        self.write(ped + 0x36, '<B', 3)
        self.write(ped + 0x598, '<I', ped_type)
        if intelligence_seat is not None:
            intelligence = self.alloc(0x300)
            self.write(ped + 0x47C, '<I', intelligence)
            self.seats[intelligence] = intelligence_seat
        return ped

    def run(self, c):
        self.case, self.top, self.events, self.rand_index, self.seats = c, HEAP, [], 0, {}
        vehicle = self.alloc(0xA00)
        vtable = self.alloc(0x200)
        self.write(vtable + 0xB0, '<I', STUBS + 0x10)
        self.write(vtable + 0xA4, '<I', STUBS + 0x20)
        self.write(vehicle, '<I', vtable)
        matrix = self.alloc(0x48)
        self.write(matrix, '<16f', *c['matrix'])
        self.write(vehicle + 0x14, '<I', matrix)
        self.write(vehicle + 0x22, '<h', c['model'])
        self.write(vehicle + 0x36, '<B', (c['status'] << 3) | 2)
        self.write(vehicle + 0x40, '<I', c['physical'])
        self.write(vehicle + 0x428, '<B', int(c['law']))
        self.write(vehicle + 0x42A, '<B', 0x20 if c['canDamage'] else 0)
        self.write(vehicle + 0x42B, '<B', 0x80 if c['tyresDontBurst'] else 0)
        self.write(vehicle + 0x42C, '<B', 0x80 if c['rc'] else 0)
        self.write(vehicle + 0x42E, '<B', 0x40 if c['petrolWeak'] else 0)
        self.write(vehicle + 0x590, '<I', c['vehicleType'])
        self.write(vehicle + 0x594, '<I', c['subType'])
        self.write(vehicle + 0x4C0, '<f', c['health'])
        self.write(vehicle + 0x508, '<b', -1)
        self.write(vehicle + 0x50C, '<I', 0)
        self.write(vehicle + 0x4E0, '<I', 0)
        self.write(vehicle + 0x928, '<I', 0)
        self.write(vehicle + 0x5A4, '<B', c['engineStatus'])
        driver = self.ped(c['driverPedType'], -1) if c['hasDriver'] else 0
        self.write(vehicle + 0x460, '<I', driver)
        self.write(vehicle + 0x488, '<B', c['maxPassengers'])
        for seat, present in enumerate(c['passengers']):
            self.write(vehicle + 0x464 + 4 * seat, '<I', self.ped(4, seat) if present else 0)
        model_info = self.alloc(0x100)
        structure = self.alloc(0x100)
        self.write(structure + 0x60, '<3f', *c['gasCap'])
        self.write(model_info + 0x5C, '<I', structure)
        self.write(MODEL_INFOS + 4 * c['model'], '<I', model_info)
        # The damager: none, a ped (the player or not, maybe in a bike), or a vehicle.
        damager = 0
        if c['damager'] == 'ped':
            damager = self.ped(0 if c['damagerPlayer'] else 4)
            if c['damagerInVehicle']:
                own = self.alloc(0x600)
                self.write(own + 0x594, '<I', 9 if c['damagerInBike'] else 0)
                self.write(damager + 0x58C, '<I', own)
        elif c['damager'] == 'vehicle':
            damager = self.alloc(0x600)
            self.write(damager + 0x36, '<B', 2)
        self.player = 0
        if c['player'] == 'damager':
            self.player = damager
        elif c['player'] == 'other':
            self.player = self.ped(0)
        if self.player:
            self.write(self.player + 0xFC, '<I', vehicle if c['playerAttached'] else 0)
        self.player_vehicle = damager if c['playerVehicle'] == 'damager' else (
            self.alloc(0x600) if c['playerVehicle'] == 'other' else 0)
        self.write(0xB7CD74, '<B', 0)
        self.write(PLAYER_INFO + 0x140, '<I', 0)
        self.write(PLAYER_INFO + 0x148, '<f', 0.0)
        # The call: thiscall, args damager, weapon, intensity, x, y, z.
        sp = STACK
        self.write(sp, '<IIIffff', RETURN, damager, c['weapon'], bits(c['intensity']), *c['coords'])
        # intensity is written as raw bits above; rewrite it as a float for clarity.
        self.write(sp + 12, '<f', c['intensity'])
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, vehicle)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(INFLICT, RETURN, count=2_000_000)
        out = {
            'health': self.read(vehicle + 0x4C0, '<f')[0],
            'lastWeapon': self.read(vehicle + 0x508, '<b')[0],
            'lastDamager': self.read(vehicle + 0x50C, '<I')[0] == damager and damager != 0,
            'bombTimer': self.read(vehicle + 0x4DE, '<H')[0],
            'detonator': self.read(vehicle + 0x4E0, '<I')[0],
            'victim': self.read(vehicle + 0x928, '<I')[0],
            'engineStatus': self.read(vehicle + 0x5A4, '<B')[0],
            'havoc': self.read(PLAYER_INFO + 0x140, '<I')[0],
            'chase': self.read(PLAYER_INFO + 0x148, '<f')[0],
            'damager': damager,
        }
        return out, list(self.events), self.rand_index


def random_matrix(rng):
    import math
    h = rng.uniform(-math.pi, math.pi)
    c, s = math.cos(h), math.sin(h)
    pos = [rng.uniform(-2000, 2000), rng.uniform(-2000, 2000), rng.uniform(0, 50)]
    return [f32(v) for v in (c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *pos, 0)]


def random_case(rng):
    m = random_matrix(rng)
    gas = rng.choice([(0.0, 0.0, 0.0), (f32(-0.9), f32(-1.6), f32(0.3)), tuple(f32(rng.uniform(-2, 2)) for _ in range(3))])
    if rng.random() < 0.4 and gas != (0.0, 0.0, 0.0):
        # Aim at the cap: matrix * gas plus a small offset.
        cap = (m[8] * gas[2] + m[4] * gas[1] + m[0] * gas[0] + m[12],
               m[9] * gas[2] + m[1] * gas[0] + m[5] * gas[1] + m[13],
               m[10] * gas[2] + m[2] * gas[0] + m[6] * gas[1] + m[14])
        d = rng.choice([0.0, 0.1, 0.2, 0.3])
        coords = tuple(f32(cap[i] + rng.uniform(-d, d)) for i in range(3))
    else:
        coords = tuple(f32(m[12 + i] + rng.uniform(-3, 3)) for i in range(3))
    damager = rng.choice(['none', 'ped', 'ped', 'ped', 'vehicle'])
    return {
        'matrix': m, 'model': rng.choice([400, 523, 596, 487, 441, 522]),
        'status': rng.choice([0, 0, 1, 2, 3, 4, 5]),
        'physical': rng.choice([0, 0, 0, 0x40000, 0x80000, 0x200000, 0x400000, 0x800000, 0x100000, 0xC40000]),
        'law': rng.random() < 0.2, 'canDamage': rng.random() < 0.92, 'tyresDontBurst': rng.random() < 0.15,
        'rc': rng.random() < 0.1, 'petrolWeak': rng.random() < 0.4,
        'vehicleType': rng.choice([0, 0, 0, 9, 3, 5]), 'subType': rng.choice([0, 0, 3, 4, 9, 2]),
        'health': f32(rng.choice([1000.0, 250.0, 260.0, 255.0, 5.0, 0.0, -10.0, rng.uniform(0, 1500)])),
        'engineStatus': rng.choice([0, 100, 230]),
        'hasDriver': rng.random() < 0.6, 'driverPedType': rng.choice([4, 6, 6]),
        'maxPassengers': rng.choice([0, 1, 3]), 'passengers': [rng.random() < 0.5 for _ in range(3)],
        'gasCap': gas, 'coords': coords, 'appearance': rng.choice([1, 1, 2, 3]), 'tyre': rng.randrange(4),
        'progress': f32(rng.choice([0.0, 50.0, 100.0, 99.9, 100.5])),
        'weapon': rng.choice([0, 3, 16, 18, 22, 24, 25, 28, 30, 31, 33, 37, 38, 49, 51, 52, 53, 54, 60]),
        'intensity': f32(rng.choice([5.0, 10.0, 11.0, 25.0, 46.0, 1000.0, 1200.0, rng.uniform(0, 600)])),
        'damager': damager, 'damagerPlayer': rng.random() < 0.5, 'damagerInVehicle': rng.random() < 0.3,
        'damagerInBike': rng.random() < 0.5,
        'player': rng.choice(['damager', 'damager', 'other', 'none']), 'playerAttached': rng.random() < 0.1,
        'playerVehicle': rng.choice(['none', 'none', 'other', 'damager']),
        'rands': [rng.randrange(0, 32768) for _ in range(4)],
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261110)
    parser.add_argument('--cases', type=int, default=6000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# vehicle damage oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.cases):
            c = random_case(rng)
            if c['damager'] != 'ped' and c['player'] == 'damager' and c['damager'] == 'none':
                pass
            result, events, rands_used = oracle.run(c)
            damager_id = 7 if result['damager'] else -1
            player_is_damager = c['player'] == 'damager' and result['damager'] != 0
            player_exists = c['player'] != 'none' and not (c['player'] == 'damager' and result['damager'] == 0)
            vehicle_is_damager = c['playerVehicle'] == 'damager' and result['damager'] != 0
            vehicle_exists = c['playerVehicle'] != 'none' and not (c['playerVehicle'] == 'damager' and result['damager'] == 0)
            fields = [
                ' '.join(fmt_f(v) for v in c['matrix'][:3] + c['matrix'][4:7] + c['matrix'][8:11] + c['matrix'][12:15]),
                c['model'], c['status'], c['physical'], int(c['law']), int(c['canDamage']), int(c['tyresDontBurst']),
                int(c['rc']), int(c['petrolWeak']), c['vehicleType'], c['subType'], fmt_f(c['health']),
                c['engineStatus'], int(c['hasDriver']), c['driverPedType'], c['maxPassengers'],
                ' '.join(str(int(p)) for p in c['passengers']), ' '.join(fmt_f(v) for v in c['gasCap']),
                ' '.join(fmt_f(v) for v in c['coords']), c['appearance'], c['tyre'], fmt_f(c['progress']),
                c['weapon'], fmt_f(c['intensity']), damager_id, int(c['damager'] == 'ped'),
                int(c['damager'] == 'ped' and c['damagerPlayer']),
                int(player_is_damager), int(vehicle_is_damager),
                int(c['damager'] == 'ped' and c['damagerInVehicle'] and c['damagerInBike']),
                int(player_exists), int(vehicle_exists), int(player_exists and c['playerAttached']),
                ' '.join(str(r) for r in c['rands']), '=',
                fmt_f(result['health']), result['lastWeapon'], int(result['lastDamager']), result['bombTimer'],
                int(result['detonator'] != 0), int(result['victim'] != 0), result['engineStatus'],
                result['havoc'], fmt_f(result['chase']), rands_used, len(events),
            ]
            for e in events:
                kind = e[0]
                if kind == 'stat':
                    fields.append(f'stat {e[1]} {fmt_f(e[2])}')
                elif kind == 'nearest':
                    fields.append(f'nearest {fmt_f(e[1])} {fmt_f(e[2])}')
                elif kind == 'burst':
                    fields.append(f'burst {e[1]} {e[2]}')
                elif kind == 'crime':
                    fields.append(f'crime {e[1]}')
                elif kind == 'event':
                    fields.append(f'event {e[1]}')
                elif kind == 'wanted':
                    fields.append(f'wanted {e[1]}')
                else:
                    fields.append('blowup')
            out.write('damage ' + ' '.join(str(f) for f in fields) + '\n')
    print(f'vehicle damage oracle: {args.cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()

"""The police car functions of CCarAI in gta_sa.exe 1.0 US, run unmodified in Unicorn.

FindPoliceCarMissionForWantedLevel, FindPoliceCarSpeedForWantedLevel, MellowOutChaseSpeed,
MellowOutChaseSpeedBoat, TellCarToRam/Block/FollowOtherCar and AddPoliceCarOccupants over
generated cases. Hooked boundaries: CWorld::FindPlayerWanted/FindPlayerPed/FindPlayerCoors/
FindPlayerVehicle, rand (the MSVC LCG of the case's seed), CEntity::RegisterReference,
CCarCtrl::JoinCarWithRoadSystem, and for the occupants the ped creation and task calls, which are
recorded. The fixture is derived state only and belongs in the ignored build directory.
"""

import argparse
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

WANTED, PLAYER, PLAYER_DATA, CAR, MATRIX, HANDLING, PED = (0x2010000, 0x2011000, 0x2012000, 0x2013000,
                                                         0x2016000, 0x2017000, 0x2018000)
FUNCS = {'mission': 0x41C9D0, 'speed': 0x41CAA0, 'mellow': 0x41D3D0, 'boat': 0x41CB70, 'ram': 0x41C8A0,
         'block': 0x41C900, 'follow': 0x41C960, 'occupants': 0x41C070}


def f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


def bits(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


class PoliceCarsOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.seed = 1
        self.vehicle = 0
        self.player_pos = (0.0, 0.0, 0.0)
        self.calls = []
        self.peds = 0
        hooks = {
            0x56E230: lambda uc: self.ret(uc, WANTED),
            0x56E210: lambda uc: self.ret(uc, PLAYER),
            0x56E010: self.player_coors,
            0x56E0D0: lambda uc: self.ret(uc, self.vehicle),
            0x821B1E: self.rand,
            0x571B70: lambda uc: self.ret(uc, 0, 4),         # CEntity::RegisterReference
            0x42F5A0: lambda uc: self.record(uc, 'join', 0),  # CCarCtrl::JoinCarWithRoadSystem
            0x6D1A50: lambda uc: self.record(uc, 'driver', 0xC, self.new_ped()),       # SetUpDriver
            0x6D1AA0: self.passenger,                                                  # SetupPassenger
            0x5E89B0: lambda uc: self.record(uc, 'weapon', 8, None, this=True),        # GiveDelayedWeapon
            0x601420: lambda uc: self.record(uc, 'clear', 8, None),                    # ClearTasks
            0x61A5A0: lambda uc: self.ret(uc, 0),                                      # operator new: no task
            0x681AF0: lambda uc: self.record(uc, 'task', 0xC, None),                   # SetTask
            0x6478B0: lambda uc: self.record(uc, 'gunner', 0xC, None),
            0x647D10: lambda uc: self.record(uc, 'gunner2', 4, None),
            0x5E7CB0: lambda uc: self.record(uc, 'attach', 0x1C, None),
            0x647950: lambda uc: self.record(uc, 'gunner3', 0, None),
        }
        self.hooks = hooks
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
        self.write(PLAYER + 0x480, '<I', PLAYER_DATA)
        self.write(PLAYER_DATA, '<I', WANTED)
        # AddPoliceCarOccupants links an SEH frame through FS:[0]: the FS accesses are skipped
        # (the load from its prologue fragment 0x4011EF gives -1).
        self.hooks[0x4011EF] = self.seh_load
        self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=0x4011EF, end=0x4011EF)
        self.uc.hook_add(UC_HOOK_CODE, self.skip_fs, begin=0x41C070, end=0x41C3F0)

    def seh_load(self, uc):
        uc.reg_write(UC_X86_REG_EAX, 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, 0x41C076)

    def skip_fs(self, uc, address, size, user):
        if bytes(uc.mem_read(address, 1)) == b'd':
            uc.reg_write(UC_X86_REG_EIP, address + size)

    def dispatch(self, uc, address, size, user):
        self.hooks[address](uc)

    def arg(self, uc, i):
        return self.read(uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i, '<I')[0]

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)

    def rand(self, uc):
        self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
        self.ret(uc, (self.seed >> 16) & 0x7FFF)

    def player_coors(self, uc):
        out = self.arg(uc, 0)
        self.write(out, '<3f', *self.player_pos)
        self.ret(uc, out)

    def new_ped(self):
        self.peds += 1
        address = PED + self.peds * 0x800
        self.write(address + 0x47C, '<I', address + 0x600)
        return address

    def record(self, uc, name, pop, value=None, this=False):
        args = [self.arg(uc, i) for i in range(2)]
        if name == 'weapon':
            name = 'weapon%d-%d-%d' % ((uc.reg_read(UC_X86_REG_ECX) - PED) // 0x800, args[0], args[1])
        self.calls.append(name)
        self.ret(uc, value if value is not None else 0, pop)

    def passenger(self, uc):
        self.calls.append('passenger%d' % self.arg(uc, 0))
        self.ret(uc, self.new_ped(), 0x10)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('fixture', type=Path)
    args = p.parse_args()
    o = PoliceCarsOracle(args.exe)
    rng = random.Random(0x41C9D0)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', encoding='ascii', newline='\n') as f:
        for case in range(6000):
            op = rng.choice(list(FUNCS))
            level = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, -1]) if rng.random() < 0.1 else rng.randint(0, 6)
            o.write(WANTED + 0x2C, '<i', level)
            seed = rng.getrandbits(32)
            o.seed = seed
            o.calls = []
            o.peds = 0
            o.uc.mem_write(CAR, bytes(0x600))
            o.write(CAR + 0x14, '<I', MATRIX if rng.random() < 0.5 else 0)
            cruise = rng.randint(0, 60)
            o.write(CAR + 0x3D0, '<B', cruise)
            flags428 = rng.getrandbits(8)
            flags42d = rng.getrandbits(8)
            flags42a = rng.choice([0, 0, 0x40, 0x0F])
            o.write(CAR + 0x428, '<B', flags428)
            o.write(CAR + 0x42D, '<B', flags42d)
            o.write(CAR + 0x42A, '<B', flags42a)
            o.write(CAR + 0x3DE, '<B', 0x77)
            o.write(CAR + 0x384, '<I', HANDLING)
            maxv = f32(rng.choice([0.3, 0.44, 0.5555, rng.uniform(0.1, 1.2)]))
            o.write(HANDLING + 0x88, '<f', maxv)
            near = rng.choice([5, 15, 25, 35, 60, 200])
            player = [f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 30))]
            car = [f32(player[0] + rng.uniform(-near, near)), f32(player[1] + rng.uniform(-near, near)),
                   f32(player[2] + rng.uniform(-3, 3))]
            if rng.random() < 0.15:
                # Exactly on a threshold of MellowOutChaseSpeed.
                car = [f32(player[0] + rng.choice([10.0, 20.0, 30.0, 40.0])), player[1], player[2]]
            o.write((MATRIX + 0x30) if o.read(CAR + 0x14, '<I')[0] else (CAR + 4), '<3f', *car)
            o.player_pos = tuple(player)
            o.vehicle = 0x2019000 if rng.random() < 0.5 else 0
            speed = [f32(rng.choice([0.0, 0.01, 0.05, 0.069, 0.071, 0.2, rng.uniform(-0.1, 0.1)])) for _ in range(3)]
            o.write(PLAYER + 0x44, '<3f', *speed)
            model = rng.choice([427, 430, 432, 433, 490, 523, 596, 597, 598, 599, 400, 428, 601])
            o.write(CAR + 0x22, '<H', model)
            always = int(rng.random() < 0.3)
            distance = f32(rng.choice([0.0, 5.5, 10.0, 20.9, 255.0, 300.0, rng.uniform(0, 260)]))
            result = 0
            if op in ('mission', 'speed'):
                result = o.call(FUNCS[op], CAR)
                if op == 'mission':
                    result &= 0xFF
            elif op in ('mellow', 'boat'):
                o.call(FUNCS[op], CAR)
            elif op in ('ram', 'block'):
                o.call(FUNCS[op], CAR, 0x201A000)
            elif op == 'follow':
                o.call(FUNCS[op], CAR, 0x201A000, bits(distance))
            else:
                o.call(FUNCS[op], CAR, always)
            state = (o.read(CAR + 0x3BA, '<B')[0], o.read(CAR + 0x3D0, '<B')[0], o.read(CAR + 0x428, '<B')[0],
                     o.read(CAR + 0x3DE, '<B')[0], o.read(CAR + 0x41C, '<I')[0], o.read(CAR + 0x42A, '<B')[0])
            f.write('%s %d %x %d %x %x %x %x %d %x %s %s %s %x\n' % (
                op, level, seed, cruise, flags428, flags42d, flags42a, bits(maxv), model, always,
                ' '.join('%x' % bits(v) for v in player + car + speed), '%x %x' % (int(o.vehicle != 0), bits(distance)),
                ' '.join('%x' % v for v in state), result & 0xFFFFFFFF))
            f.write('%x %s\n' % (o.seed, ' '.join(o.calls) or '-'))


if __name__ == '__main__':
    main()

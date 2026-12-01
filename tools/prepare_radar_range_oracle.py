"""Radar range x86 oracle: CRadar::DrawMap (0x586B00) runs unmodified up to its map drawing.

The services it calls are answered by the oracle: FindPlayerVehicle, IsPlayerInRemoteMode,
FindPlayerSpeed, FindPlayerCentreOfWorldForMap and 0x441390 (false, so the centre is
FindPlayerCentreOfWorldForMap(0)); CalculateCachedSinCos returns at once and DrawRadarMap is
skipped by setting 0xB72914. Each line: inputs, then m_radarRange (0xBA8314) and the centre
(0xBAA248, 0xBAA24C) as float bits.
"""
import argparse
import random
from pathlib import Path
from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_EIP

VEHICLE = 0x4000000
MATRIX = 0x4001000
SPEED = 0x4002000


class RadarOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0x4000000, 0x10000)
        self.vehicle = 0
        self.remote = 0
        self.centre = (0.0, 0.0)
        for address in [0x583670, 0x56e0d0, 0x56dab0, 0x56e090, 0x441390, 0x56e400]:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        if address == 0x56e0d0:
            result = self.vehicle
        elif address == 0x56dab0:
            result = self.remote
        elif address == 0x56e090:
            result = SPEED
        elif address == 0x56e400:
            self.write(arg(0), '<3f', self.centre[0], self.centre[1], 0.0)
            result = arg(0)
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = RadarOracle(a.exe)
    rng = random.Random(0x586b00)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    edges = [0.0, 0.3, f32(0.3), 0.29999998, 0.30000004, 0.9, f32(0.9), 0.89999997, 0.90000004, 0.6, 1.5, -0.4]
    with a.output.open('w', encoding='ascii') as out:
        for case in range(4000):
            in_vehicle = int(case % 7 != 0)
            remote = int(case % 11 == 0)
            subtype = rng.choice([0, 3, 4, 4, 5, 9])
            model = rng.choice([411, 487, 519, 539, 593])
            zoom = rng.choice([0, 0, 0, 1, 50, 180, 255])
            if rng.random() < 0.3:
                height = rng.choice(edges)
                z = f32(height / 0.005)
            else:
                z = f32(rng.uniform(-100.0, 400.0))
            if rng.random() < 0.3:
                magnitude = rng.choice(edges)
                speed = (f32(magnitude), 0.0, 0.0)
            else:
                speed = tuple(f32(rng.uniform(-1.0, 1.0)) for _ in range(3))
            centre = (f32(rng.uniform(-3500.0, 3500.0)), f32(rng.uniform(-3500.0, 3500.0)))
            use_matrix = rng.randrange(2)
            o.uc.mem_write(VEHICLE, bytes(0x600))
            o.write(VEHICLE + 0x594, '<i', subtype)
            o.write(VEHICLE + 0x22, '<H', model)
            if use_matrix:
                o.write(VEHICLE + 0x14, '<I', MATRIX)
                o.write(MATRIX + 0x38, '<f', z)
            else:
                o.write(VEHICLE + 0xC, '<f', z)
            o.write(SPEED, '<3f', *speed)
            o.write(0xa444a3, '<B', zoom)
            o.write(0xb72914, '<I', 1)
            o.write(0xba8314, '<I', 0xdeadbeef)
            o.vehicle = VEHICLE if in_vehicle else 0
            o.remote = remote
            o.centre = centre
            o.call(0x586b00)
            result = o.read(0xba8314, '<I')[0], *o.read(0xbaa248, '<2I')
            out.write(' '.join(map(str, [in_vehicle, remote, subtype, model, bits(z), *map(bits, speed), zoom,
                                         *map(bits, centre), *result])) + '\n')
    identity(a.exe, [], a.output, {}, a.upstream)


if __name__ == '__main__':
    main()

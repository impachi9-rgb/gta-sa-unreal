"""Run the 1.0 US CWeapon::FireInstantHit of a ped shooter in Unicorn.

Usage: python tools/prepare_weapon_fire_oracle.py <gta_sa.exe> <weapon.dat> <melee.dat> <fixture> [--scenes N]

CWeaponInfo comes from the user's weapon.dat (prepare_weapon_info_oracle.py). FireInstantHit
(0x73FB10) runs unmodified with CCamera::Find3rdPersonCamTargetVector (0x514970),
TargetWeaponRangeMultiplier (0x73B380), CGeneral::GetRandomNumberInRange (0x41BD90), the vector
helpers, RwV3dTransformPoints and CPed::IsPlayer / GetWeaponSkill. Substituted and recorded:
CWorld::ProcessLineOfSight (the scene's hit), rand (the scene's numbers), CPed bone positions,
the anim hierarchy lookups of the skip-aim branch, CBirds / CShadows, the gun shot events,
CheckForShootingVehicleOccupant, DoDoomAiming, DoBulletImpact (its arguments are the result)
and the water test (CWaterLevel, splash and sound: not compared). Scenes pass muzzle = false
(no gun shells or flash) and shotguns do not hit anything (no pellets).
"""
import argparse
from pathlib import Path
import random
import struct

from prepare_weapon_oracle import WeaponOracle, PED, INTEL, PDATA, OTHER, VEC, USEGUN, CODE, NOW
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

HIT, VEH, ATTACH, MATRIX, CP, BONE = 0x600B000, 0x600C000, 0x600D000, 0x600E000, 0x600E400, 0x600E800
CAMERA, ASPECT, MULT_Y, MULT_X = 0xB6F028, 0xC3EFA4, 0xB6EC10, 0xB6EC14
IGNORE, DEAD_PEDS, TYRES, BIKERS, SHOTGUN_SPREAD = 0xB7CD68, 0xB7CD6F, 0xB7CD70, 0xB7CD71, 0xB7CD64
IDS = {PED: 1, OTHER: 2, HIT: 3, VEH: 4, ATTACH: 5, 0: -1}


class FireOracle(WeaponOracle):
    def __init__(self, exe, weapon, melee):
        super().__init__(exe, weapon, melee)
        stubs = {0x56BA00: 0, 0x712E40: 0, 0x707550: 0, 0x4AC610: 0x20, 0x4ABA50: 0, 0x4AB420: 8, 0x4B1FD0: 0x10,
                 0x602590: 8, 0x4B2070: 0, 0x4AC720: 0, 0x6E61B0: 0, 0x73B550: 0x18, 0x73F480: 0, 0x5631C0: 0,
                 0x821B1E: 0, 0x5E01C0: 0xC, 0x5E4280: 0xC, 0x734A40: 0, 0x7C51A0: 0, 0x7C5120: 0, 0x73CDC0: 0,
                 0x4A10E0: 4, 0x506EC0: 0x10, 0x7EDD90: 0}
        self.fire_pops = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.fire_stub, begin=address, end=address)

    def stub(self, uc, address, size, user):
        if address == 0x73FB10:
            return  # the function under test runs
        super().stub(uc, address, size, user)

    def vec(self, address):
        return self.read(address, '<3f')

    def hexvec(self, values):
        return ','.join('%08x' % bits(v) for v in values)

    def fire_stub(self, uc, address, size, user):
        s = self.scene
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        if address == 0x56BA00:
            start, end = self.vec(arg(0)), self.vec(arg(1))
            ignore, = self.read(IGNORE, '<I')
            flags = self.read(DEAD_PEDS, '<B')[0], self.read(TYRES, '<B')[0], self.read(BIKERS, '<B')[0]
            self.calls.append('los:%s:%s:%d:%d%d%d' % (self.hexvec(start), self.hexvec(end), IDS.get(ignore, 99), *flags))
            if s['hit']:
                uc.mem_write(arg(2), self.read_bytes(CP, 0x2C))
                self.write(arg(3), '<I', HIT)
                result = 1
            else:
                self.write(arg(3), '<I', 0)
        elif address == 0x4AC610:
            silenced = arg(7) & 0xFF
            self.calls.append('gunshot:%d:%s:%s:%d' % (IDS.get(arg(0), 99), self.hexvec(struct.unpack('<3f', struct.pack('<3I', arg(1), arg(2), arg(3)))),
                                                       self.hexvec(struct.unpack('<3f', struct.pack('<3I', arg(4), arg(5), arg(6)))), silenced))
        elif address == 0x4ABA50:
            result = 0x600F000
        elif address == 0x4B1FD0:
            self.calls.append('whizzed:%s:%s:%d' % (self.hexvec(self.vec(arg(1))), self.hexvec(self.vec(arg(2))), arg(3) & 0xFF))
        elif address == 0x73B550:
            self.calls.append('impact:%d:%d:%s:%s:%s:%d' % (IDS.get(arg(0), 99), IDS.get(arg(1), 99), self.hexvec(self.vec(arg(2))),
                                                          self.hexvec(self.vec(arg(3))), self.hexvec(self.vec(arg(4))), arg(5)))
        elif address == 0x73F480:
            self.calls.append('occupant')
        elif address == 0x821B1E:
            result = s['rand'][self.rands % len(s['rand'])]
            self.rands += 1
        elif address in (0x5E01C0, 0x5E4280):
            self.write(arg(0), '<3f', *s['aimPoint'])
            self.calls.append('bone:%d' % arg(1))
        elif address == 0x734A40:
            result = 0x600F100
        elif address == 0x7C51A0:
            result = 0
        elif address == 0x7C5120:
            result = BONE
        elif address == 0x73CDC0:
            self.calls.append('doom')
        elif address == 0x7EDD90:
            # RwV3dTransformPoints(out, in, count, matrix) through RwEngineInstance (not
            # initialised here): x*right + y*up + z*at + pos per component in single precision.
            out, src, count, m = arg(0), arg(1), arg(2), arg(3)
            for i in range(count):
                x, y, z = self.vec(src + 12 * i)
                r, u, a, p = (self.vec(m + 0x10 * k) for k in range(4))
                self.write(out + 12 * i, '<3f', *[f32(f32(f32(f32(x * r[c]) + f32(y * u[c])) + f32(z * a[c])) + p[c])
                                                  for c in range(3)])
            result = out
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.fire_pops[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def read_bytes(self, address, size):
        return bytes(self.uc.mem_read(address, size))


INSTANT = [22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 38]


def unit(rng):
    v = [rng.uniform(-1, 1) for _ in range(3)]
    n = sum(x * x for x in v) ** 0.5 or 1
    return [x / n for x in v]


def scene(rng):
    weapon = rng.choice(INSTANT)
    branch = rng.choice(['skip', 'entity', 'entity', 'point', 'free', 'free', 'free', 'forward'])
    s = {
        'weapon': weapon, 'skill': rng.choice([0, 1, 1, 2]), 'branch': branch,
        'pedType': rng.choice([0, 0, 0, 1, 4, 7]) if branch != 'free' else rng.choice([0, 0, 1]),
        'playerData': rng.random() < 0.8, 'accuracy': rng.choice([95, 100, 100, 50, rng.randrange(256)]),
        'ducking': rng.random() < 0.2, 'doomAim': rng.random() < 0.5, 'inVehicle': rng.random() < 0.15,
        'vehicle': rng.random() < 0.5, 'vehBit': rng.random() < 0.3, 'attached': rng.choice([0, 0, 0, 2, 4]),
        'attBit': rng.random() < 0.3, 'pointed': rng.random() < 0.7, 'pointedArg': rng.random() < 0.2,
        'recoil': rng.choice([0.0, 1.0, 2.5, rng.uniform(0, 20)]),
        'origin': [rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(0, 30)],
        'muzzle': [rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(0, 30)],
        'forward': unit(rng),
        'targetKind': rng.choice([3, 3, 2, 4, 1]), 'targetPlayer': rng.random() < 0.3,
        'targetBike': rng.random() < 0.3, 'targetInCar': rng.random() < 0.2,
        'targetPos': [rng.uniform(-80, 80), rng.uniform(-80, 80), rng.uniform(-5, 40)],
        'targetSpeed': [rng.uniform(-0.5, 0.5) for _ in range(3)],
        'aimPoint': [rng.uniform(-80, 80), rng.uniform(-80, 80), rng.uniform(-5, 40)],
        'camMode': rng.choice([0x35, 0x35, 0x37, 0x41, 4, 0x35]), 'cam0Mode': rng.choice([0x35, 0x37, 4, 0x41]),
        'fov': rng.choice([70.0, 50.0, rng.uniform(20, 90)]), 'front': unit(rng), 'up': unit(rng),
        'front0': unit(rng), 'up0': unit(rng), 'source': [rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(0, 30)],
        'aspect': rng.choice([4 / 3, 16 / 9, 1.25]), 'multX': rng.choice([0.53, 0.5, rng.uniform(0, 1)]),
        'multY': rng.choice([0.4, 0.5, rng.uniform(0, 1)]),
        'time': rng.choice([0, 1000, rng.randrange(1, 1 << 31), rng.randrange(1 << 31, 1 << 32)]),
        'hit': rng.random() < 0.7, 'hitKind': rng.choice([1, 1, 2, 3, 4]), 'hitBike': rng.random() < 0.3,
        'hitInCar': rng.random() < 0.2,
        'cpPoint': [rng.uniform(-80, 80), rng.uniform(-80, 80), rng.uniform(-5, 40)],
        'cpNormal': unit(rng), 'cpPiece': rng.choice([0, 3, 9, 13, 14]),
        'rand': [rng.randrange(32768) for _ in range(4)],
        'bone': [unit(rng), unit(rng), unit(rng), [rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(0, 30)]],
    }
    if weapon in (25, 26, 27):
        s['hit'] = False
    if s['pedType'] in (0, 1):
        s['playerData'] = True  # players always have CPlayerPedData
    return s


def run(o, s):
    o.scene = s
    common = {'pos': tuple(s['origin']), 'pedType': s['pedType'], 'pedSkill': 0, 'now': s['time'], 'prev': s['time'],
              'activeTask': -1, 'stat': [0.0, 40.0, 1000.0][s['skill']] if s['skill'] < 3 else 0.0,
              'useGun': s['branch'] == 'skip', 'playerData': s['playerData'], 'inVehicle': s['inVehicle'],
              'ducking': s['ducking'], 'focus': 1, 'slots': [[s['weapon'], 0, 10, 100, 0, False]],
              'targetPos': tuple(s['targetPos']), 'targetType': s['targetKind']}
    o.scene = dict(s, **common)
    o.ped(o.scene)
    o.calls = []
    o.rands = 0
    w = o.write
    w(PED + 0x14, '<I', MATRIX)
    w(MATRIX + 0x10, '<3f', *s['forward'])
    w(MATRIX + 0x30, '<3f', *s['origin'])
    w(PED + 0x71A, '<B', s['accuracy'])
    w(PED + 0x470, '<I', 0x2000000 if s['doomAim'] else 0)
    w(PED + 0x528, '<B', 1 if s['pointed'] else 0)
    w(PED + 0x58C, '<I', VEH if s['vehicle'] else 0)
    w(VEH + 0x36, '<B', 2)
    w(VEH + 0x42D, '<B', 4 if s['vehBit'] else 0)
    w(VEH + 0x590, '<I', 0)
    w(PED + 0xFC, '<I', ATTACH if s['attached'] else 0)
    w(ATTACH + 0x36, '<B', s['attached'])
    w(ATTACH + 0x42D, '<B', 4 if s['attBit'] else 0)
    w(ATTACH + 0x590, '<I', 0)
    w(PDATA + 0x2C, '<f', s['recoil'])
    w(USEGUN + 0xE, '<B', 1)
    for i, row in enumerate(s['bone']):
        w(BONE + 0x10 * i, '<3f', *row)
    # The target entity.
    w(OTHER + 0x36, '<B', s['targetKind'])
    w(OTHER + 0x14, '<I', 0)
    w(OTHER + 0x4, '<3f', *s['targetPos'])
    w(OTHER + 0x44, '<3f', *s['targetSpeed'])
    w(OTHER + 0x598, '<I', 0 if s['targetPlayer'] else 7)
    w(OTHER + 0x590, '<I', 9 if s['targetBike'] else 0)
    w(OTHER + 0x58C, '<I', VEH if s['targetInCar'] else 0)
    # The hit entity.
    w(HIT + 0x36, '<B', s['hitKind'])
    w(HIT + 0x590, '<I', 9 if s['hitBike'] else 0)
    w(HIT + 0x58C, '<I', VEH if s['hitInCar'] else 0)
    w(HIT + 0x598, '<I', 7)
    w(CP, '<3f', *s['cpPoint'])
    w(CP + 0x10, '<3f', *s['cpNormal'])
    w(CP + 0x24, '<B', s['cpPiece'])
    # TheCamera: Cams[0] is the active camera unless the active one is cam 1.
    w(CAMERA + 0x59, '<B', 0)
    w(CAMERA + 0x174 + 0xC, '<H', s['camMode'])
    w(CAMERA + 0x174 + 0xB4, '<f', s['fov'])
    w(CAMERA + 0x174 + 0x190, '<3f', *s['front'])
    w(CAMERA + 0x174 + 0x19C, '<3f', *s['source'])
    w(CAMERA + 0x174 + 0x1B4, '<3f', *s['up'])
    if s['cam0Mode'] != s['camMode']:
        # Cams[1] active: cams[0] carries the sway axes.
        w(CAMERA + 0x59, '<B', 1)
        w(CAMERA + 0x174 + 0x238 + 0xC, '<H', s['camMode'])
        w(CAMERA + 0x174 + 0x238 + 0xB4, '<f', s['fov'])
        w(CAMERA + 0x174 + 0x238 + 0x190, '<3f', *s['front'])
        w(CAMERA + 0x174 + 0x238 + 0x19C, '<3f', *s['source'])
        w(CAMERA + 0x174 + 0x238 + 0x1B4, '<3f', *s['up'])
        w(CAMERA + 0x174 + 0xC, '<H', s['cam0Mode'])
        w(CAMERA + 0x174 + 0x190, '<3f', *s['front0'])
        w(CAMERA + 0x174 + 0x1B4, '<3f', *s['up0'])
    w(ASPECT, '<f', s['aspect'])
    w(MULT_X, '<f', s['multX'])
    w(MULT_Y, '<f', s['multY'])
    w(IGNORE, '<I', 0x600FF00)
    w(DEAD_PEDS, '<3B', 0, 0, 0)
    w(SHOTGUN_SPREAD, '<f', -1.0)
    w(VEC + 0x40, '<3f', *s['origin'])
    w(VEC + 0x50, '<3f', *s['muzzle'])
    branch = s['branch']
    target_ent = OTHER if branch == 'entity' else 0
    target_pos = VEC if branch == 'point' else 0
    # The point the exe reads from targetPosn is VEC (written by ped()) = targetPos.
    o.call(0x73FB10, PED, VEC + 0x40, VEC + 0x50, target_ent, target_pos, 0, 1 if s['pointedArg'] else 0, 0,
           this=PED + 0x5A0)
    spread, = o.read(SHOTGUN_SPREAD, '<I')
    recoil, = o.read(PDATA + 0x2C, '<I')
    calls = [c for c in o.calls if not c.startswith('audio')]
    return ['spread=%08x' % spread, 'recoilOut=%08x' % recoil, 'rands=%d' % o.rands, 'calls=' + ('|'.join(calls) or '-')]


def encode(s, out):
    fields = []
    for key in ['weapon', 'skill', 'pedType', 'playerData', 'accuracy', 'ducking', 'doomAim', 'inVehicle', 'vehicle',
                'vehBit', 'attached', 'attBit', 'pointed', 'pointedArg', 'targetKind', 'targetPlayer', 'targetBike',
                'targetInCar', 'camMode', 'cam0Mode', 'time', 'hit', 'hitKind', 'hitBike', 'hitInCar', 'cpPiece']:
        fields.append('%s=%d' % (key, int(s[key])))
    fields.append('branch=' + s['branch'])
    for key in ['recoil', 'fov', 'aspect', 'multX', 'multY']:
        fields.append('%s=%08x' % (key, bits(s[key])))
    for key in ['origin', 'muzzle', 'forward', 'targetPos', 'targetSpeed', 'aimPoint', 'front', 'up', 'front0', 'up0',
                'source', 'cpPoint', 'cpNormal']:
        fields.append('%s=%s' % (key, ','.join('%08x' % bits(v) for v in s[key])))
    fields.append('bone=' + ','.join('%08x' % bits(v) for row in s['bone'] for v in row))
    fields.append('rand=' + ','.join(str(v) for v in s['rand']))
    return ' '.join(fields + out)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('weapon', type=Path)
    parser.add_argument('melee', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--scenes', type=int, default=4000)
    args = parser.parse_args()
    o = FireOracle(args.exe, args.weapon.read_bytes(), args.melee.read_bytes())
    rng = random.Random(0x73FB10)
    lines = []
    for _ in range(args.scenes):
        s = scene(rng)
        out = run(o, s)
        for key in ['recoil', 'fov', 'aspect', 'multX', 'multY']:
            s[key] = f32(s[key])
        for key in ['origin', 'muzzle', 'forward', 'targetPos', 'targetSpeed', 'aimPoint', 'front', 'up', 'front0',
                    'up0', 'source', 'cpPoint', 'cpNormal']:
            s[key] = [f32(v) for v in s[key]]
        s['bone'] = [[f32(v) for v in row] for row in s['bone']]
        lines.append(encode(s, out))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    identity(args.exe, [args.weapon, args.melee], args.fixture, {}, None)
    print('weapon fire oracle: %d scenes -> %s' % (len(lines), args.fixture))


if __name__ == '__main__':
    main()

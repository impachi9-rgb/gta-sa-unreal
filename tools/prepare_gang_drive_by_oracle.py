"""Run the 1.0 US CTaskSimpleGangDriveBy geometry in Unicorn.

Usage: python tools/prepare_gang_drive_by_oracle.py <gta_sa.exe> <weapon.dat> <melee.dat> <fixture> [--scenes N]

CWeaponInfo comes from the user's weapon.dat (prepare_weapon_info_oracle.py). Four kinds of
scene, each running an unmodified function of the executable on a synthetic task, ped, vehicle
and target:

- npc: SetupStaticAnimForNPC (0x627600) with CheckIfThereNoObstaclesForFiring (0x621B10),
  operator*(CMatrix, CVector) and __ftol. Substituted: rand and CWorld::GetIsLineOfSightClear
  (the scene's numbers; the line is recorded).
- player: SetupStaticAnimForPlayer (0x621960). Substituted: CGameLogic::IsCoopGameGoingOn,
  CCamera::SetNewPlayerWeaponMode (recorded) and GetPlayerInfoForThisPlayerPed. Camera mode 49
  (the two-player game, whose aim vector is not ported) is left out of every scene.
- fire: FireGun (0x627CC0) with CCamera::Find3rdPersonCamTargetVector and CVector::Normalise.
  Substituted: the right hand's bone lookups (the scene's matrix), RwV3dTransformPoints (single
  precision), CWeapon::Fire and CPed::DoGunFlash (recorded).
- aim: ProcessAiming (0x628350) with Find3rdPersonCamTargetVector, GetRadianAngleBetweenPoints
  and asin. Substituted: CPed::GetBonePosition (the scene's points) and
  CPedIK::PointGunInDirection (recorded).

Each fixture line is one scene: inputs and outputs as key=value pairs, floats by their bits.
"""
import argparse
import math
from pathlib import Path
import random
import struct

from prepare_weapon_oracle import WeaponOracle, PED, PDATA, NOW, INFO
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

EXTRA = 0x6100000
TASK, VEH, VMAT, TGT, TMAT, ASSOC, BONE, MI, COL = (
    EXTRA, EXTRA + 0x1000, EXTRA + 0x2000, EXTRA + 0x3000, EXTRA + 0x3800, EXTRA + 0x4000, EXTRA + 0x5000,
    EXTRA + 0x6000, EXTRA + 0x6100)
FRAME = EXTRA + 0x7000
CAMERA, ASPECT, MULT_Y, MULT_X = 0xB6F028, 0xC3EFA4, 0xB6EC10, 0xB6EC14
CAM0 = CAMERA + 0x174
MODEL_PTRS, MODEL = 0xA9B0C8, 400
ANIMS = [0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE]
WEAPONS = [22, 24, 25, 28, 29, 30, 31, 32]


class GangDriveByOracle(WeaponOracle):
    def __init__(self, exe, weapon, melee):
        super().__init__(exe, weapon, melee)
        self.uc.mem_map(EXTRA, 0x10000)
        stubs = {0x56A490: 0, 0x821B1E: 0, 0x50BFB0: 0xC, 0x513E40: 4, 0x734A40: 0, 0x7C51A0: 0, 0x7C5120: 0,
                 0x7EDD90: 0, 0x742300: 0x18, 0x5DF340: 8, 0x5E4280: 0xC, 0x5FDC00: 0x10}
        self.gd_pops = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.gd_stub, begin=address, end=address)

    def vec(self, address):
        return self.read(address, '<3f')

    def gd_stub(self, uc, address, size, user):
        s = self.scene
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        argf = lambda i: self.read(sp + 4 + 4 * i, '<f')[0]
        result = 0
        if address == 0x56A490:
            self.calls.append('los:%s:%s' % (hexv(self.vec(arg(0))), hexv(self.vec(arg(1)))))
            result = s['los']
        elif address == 0x821B1E:
            result = s['rand']
        elif address == 0x50BFB0:
            self.calls.append('mode:%d' % arg(0))
        elif address == 0x734A40:
            result = 0x6109F00
        elif address == 0x7C51A0:
            result = 0
        elif address == 0x7C5120:
            result = BONE
        elif address == 0x7EDD90:
            out, src, count, m = arg(0), arg(1), arg(2), arg(3)
            for i in range(count):
                x, y, z = self.vec(src + 12 * i)
                r, u, a, p = (self.vec(m + 0x10 * k) for k in range(4))
                self.write(out + 12 * i, '<3f', *[f32(f32(f32(f32(x * r[c]) + f32(y * u[c])) + f32(z * a[c])) + p[c])
                                                  for c in range(3)])
            result = out
        elif address == 0x742300:
            target, pos = arg(3), arg(4)
            self.calls.append('fire:%s:%s:%d:%s:%s' % (hexv(self.vec(arg(1))), hexv(self.vec(arg(2))),
                                                        1 if target else 0, hexv(self.vec(pos)) if pos else '-',
                                                        hexv(self.vec(arg(5)))))
            result = 1
        elif address == 0x5DF340:
            self.calls.append('flash:%d' % arg(0))
        elif address == 0x5E4280:
            this = self.uc.reg_read(UC_X86_REG_ECX)
            point = s['targetSpine'] if this == TGT else s['bone']
            self.write(arg(0), '<3f', *point)
            self.calls.append('bone:%d:%d' % (1 if this == TGT else 0, arg(1)))
            result = arg(0)
        elif address == 0x5FDC00:
            self.calls.append('point:%08x:%08x:%d:%08x' % (bits(argf(0)), bits(argf(1)), arg(2) & 0xFF,
                                                           bits(argf(3))))
            result = 1
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.gd_pops[address])
        uc.reg_write(UC_X86_REG_EIP, ret)


def hexv(values):
    return ','.join('%08x' % bits(v) for v in values)


def unit(rng):
    v = [rng.uniform(-1, 1) for _ in range(3)]
    n = sum(x * x for x in v) ** 0.5 or 1
    return [x / n for x in v]


def rotation(rng):
    # A vehicle's axes: a heading and a small tilt, sometimes upside down or on its side.
    h = rng.uniform(-math.pi, math.pi)
    tilt = rng.choice([0.0, 0.0, rng.uniform(-0.3, 0.3), rng.uniform(-3, 3)])
    roll = rng.choice([0.0, rng.uniform(-0.3, 0.3)])
    ch, sh, ct, st, cr, sr = math.cos(h), math.sin(h), math.cos(tilt), math.sin(tilt), math.cos(roll), math.sin(roll)
    forward = [-sh * ct, ch * ct, st]
    right = [ch * cr + sh * st * sr, sh * cr - ch * st * sr, -ct * sr]
    up = [right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2],
          right[0] * forward[1] - right[1] * forward[0]]
    return right, forward, up


def scene(rng):
    op = rng.choice(['npc', 'npc', 'player', 'fire', 'fire', 'aim', 'aim'])
    origin = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(0, 100)]
    right, forward, up = rotation(rng)
    s = {
        'op': op, 'weapon': rng.choice(WEAPONS), 'now': rng.choice([5000, rng.randrange(1, 1 << 24)]),
        'player': op == 'player' or (op in ('fire', 'aim') and rng.random() < 0.4),
        'vright': right, 'vforward': forward, 'vup': up, 'vpos': origin,
        # FireGun and the bike's ProcessAiming read the matrix without checking it.
        'vmatrix': op in ('fire', 'aim') or rng.random() < 0.9, 'vheading': rng.uniform(-4, 4),
        'pos': [o + rng.uniform(-1.5, 1.5) for o in origin],
        'style': rng.randrange(-1, 10), 'seatRhs': rng.random() < 0.5,
        'anim': rng.choice([0xBF, 0xBF] + ANIMS), 'reached': rng.random() < 0.3,
        'abort': rng.choice([0.0, 5.0, 20.0, 50.0, 100.0, rng.uniform(0, 80)]),
        'losTime': rng.choice([0, 1, 4999, 5000, 5001, rng.randrange(1 << 24)]), 'losBlocked': rng.random() < 0.5,
        'target': rng.random() < 0.6, 'targetKind': rng.choice([3, 3, 2]),
        'targetHealth': rng.choice([100.0, 1.0, 0.0, -5.0, 1000.0]),
        'coords': rng.choice([[0.0, 0.0, 0.0], [rng.uniform(-60, 60), rng.uniform(-60, 60), rng.uniform(-5, 5)]]),
        'los': rng.choice([0, 1]), 'rand': rng.randrange(32768), 'coop': rng.random() < 0.1,
        # Not 49 (MODE_TWOPLAYER_IN_CAR_AND_SHOOTING): the two-player aim vector is not ported.
        'camMode': rng.choice([0x37, 0x37, 0x37, 4, 18]), 'front': unit(rng), 'camUp': unit(rng),
        'camSource': [o + rng.uniform(-8, 8) for o in origin], 'fov': rng.choice([70.0, 70.0, rng.uniform(20, 90)]),
        'aspect': rng.choice([4 / 3, 16 / 9]), 'multX': rng.choice([0.53, 0.5]), 'multY': rng.choice([0.4, 0.5]),
        'assoc': rng.random() < 0.8, 'fake': rng.choice([-1, -1, 1, 2, 3, 0]),
        'hand': [unit(rng), unit(rng), unit(rng), [o + rng.uniform(-1.5, 1.5) for o in origin]],
        'bmin': [rng.uniform(-1.5, -0.5), rng.uniform(-3, -1.5), rng.uniform(-1, 0)],
        'bmax': [rng.uniform(0.5, 1.5), rng.uniform(1.5, 3), rng.uniform(0.5, 2)],
        'bike': rng.random() < 0.3, 'lean': rng.uniform(-0.8, 0.8),
        'bone': [o + rng.uniform(-1.5, 1.5) for o in origin],
        'pikFlags': rng.choice([0, 1, 4, 5, 0x10]), 'counter': rng.uniform(0, 5),
    }
    trot = rotation(rng)
    s['tright'], s['tforward'], s['tup'] = trot
    s['tpos'] = [o + rng.uniform(-40, 40) for o in origin[:2]] + [origin[2] + rng.uniform(-5, 5)]
    s['targetSpine'] = [s['tpos'][0], s['tpos'][1], s['tpos'][2] + 0.4]
    if rng.random() < 0.2:
        s['front'] = [f * rng.choice([1, -1]) for f in forward]  # the camera along the car's axis
    return s


FLOAT_KEYS = ['vright', 'vforward', 'vup', 'vpos', 'pos', 'coords', 'front', 'camUp', 'camSource', 'bmin', 'bmax',
              'bone', 'tright', 'tforward', 'tup', 'tpos', 'targetSpine']
SCALAR_FLOATS = ['vheading', 'abort', 'targetHealth', 'fov', 'aspect', 'multX', 'multY', 'lean', 'counter']


def run(o, s):
    base = {'pedType': 0 if s['player'] else 7, 'pedSkill': 0, 'prev': s['now'], 'activeTask': -1, 'stat': 0.0,
            'focus': 1, 'slots': [], 'inVehicle': 1, 'pflags': 0, 'counter': s['counter']}
    o.scene = dict(s, **{k: v for k, v in base.items() if k not in s})
    o.ped(o.scene)
    o.uc.mem_write(EXTRA, bytes(0x10000))
    o.calls = []
    w = o.write
    info = o.call(0x743C60, s['weapon'], 1)
    # The task (0x44 bytes).
    w(TASK + 0x0A, '<B', int(s['seatRhs']))
    w(TASK + 0x0B, '<B', 0x5A)  # overwritten by every function under test
    w(TASK + 0x0C, '<B', 0x5A)
    w(TASK + 0x0D, '<B', int(s['reached']))
    w(TASK + 0x0F, '<b', 1)
    w(TASK + 0x12, '<b', s['style'])
    w(TASK + 0x14, '<b', s['fake'])
    w(TASK + 0x18, '<I', s['losTime'])
    w(TASK + 0x1C, '<B', int(s['losBlocked']))
    w(TASK + 0x20, '<f', s['abort'])
    w(TASK + 0x24, '<I', s['anim'])
    w(TASK + 0x28, '<I', 0x48)
    w(TASK + 0x2C, '<I', ASSOC if s['assoc'] else 0)
    w(ASSOC + 0x2C, '<h', s['anim'] if s['anim'] != 0xBF else 0xE9)
    w(TASK + 0x30, '<I', info)
    w(TASK + 0x34, '<I', TGT if s['target'] else 0)
    w(TASK + 0x38, '<3f', *s['coords'])
    # The vehicle.
    w(VEH + 0x14, '<I', VMAT if s['vmatrix'] else 0)
    w(VEH + 0x10, '<f', s['vheading'])
    w(VEH + 0x22, '<H', MODEL)
    w(VEH + 0x590, '<I', 9 if s['bike'] else 0)
    w(VEH + 0x648, '<f', s['lean'])
    w(VMAT, '<3f', *s['vright'])
    w(VMAT + 0x10, '<3f', *s['vforward'])
    w(VMAT + 0x20, '<3f', *s['vup'])
    w(VMAT + 0x30, '<3f', *s['vpos'])
    w(MODEL_PTRS + 4 * MODEL, '<I', MI)
    w(MI + 0x14, '<I', COL)
    w(COL, '<3f', *s['bmin'])
    w(COL + 0xC, '<3f', *s['bmax'])
    # The target.
    w(TGT + 0x14, '<I', TMAT)
    w(TGT + 0x34, '<I', s['targetKind'] << 16)
    w(TGT + 0x540, '<f', s['targetHealth'])
    w(TGT + 0x4C0, '<f', s['targetHealth'])
    w(TMAT, '<3f', *s['tright'])
    w(TMAT + 0x10, '<3f', *s['tforward'])
    w(TMAT + 0x20, '<3f', *s['tup'])
    w(TMAT + 0x30, '<3f', *s['tpos'])
    # The ped.
    w(PED + 0x58C, '<I', VEH)
    w(PED + 0x4A0, '<I', FRAME)
    w(FRAME + 0x14, '<I', 6)
    w(PED + 0x528, '<I', s['pikFlags'])
    for i, row in enumerate(s['hand']):
        w(BONE + 0x10 * i, '<3f', *row)
    w(PDATA + 0x2C, '<f', s['counter'])
    w(INFO + 0x153, '<B', 1)
    # The camera: Cams[0] active.
    w(CAMERA + 0x59, '<B', 0)
    w(CAM0 + 0xC, '<H', s['camMode'])
    w(CAM0 + 0xB4, '<f', s['fov'])
    w(CAM0 + 0x190, '<3f', *s['front'])
    w(CAM0 + 0x19C, '<3f', *s['camSource'])
    w(CAM0 + 0x1B4, '<3f', *s['camUp'])
    w(ASPECT, '<f', s['aspect'])
    w(MULT_X, '<f', s['multX'])
    w(MULT_Y, '<f', s['multY'])
    w(NOW, '<I', s['now'])
    op = s['op']
    fn = {'npc': 0x627600, 'player': 0x621960, 'fire': 0x627CC0, 'aim': 0x628350}[op]
    o.call(fn, PED, this=TASK)
    calls = [c for c in o.calls if c != 'playerinfo']
    out = ['task=%d,%d,%d,%d,%x,%d,%d' % (o.read(TASK + 0x0B, '<B')[0], o.read(TASK + 0x0C, '<B')[0],
                                          o.read(TASK + 0x0D, '<B')[0], o.read(TASK + 0x0F, '<b')[0],
                                          o.read(TASK + 0x24, '<I')[0], o.read(TASK + 0x18, '<I')[0],
                                          o.read(TASK + 0x1C, '<B')[0]),
           'pik=%x' % o.read(PED + 0x528, '<I')[0], 'pflags=%x' % o.read(PDATA + 0x34, '<I')[0],
           'canDriveBy=%d' % o.read(INFO + 0x153, '<B')[0], 'counter=%08x' % o.read(PDATA + 0x2C, '<I')[0],
           'calls=' + ('|'.join(calls) or '-')]
    return out


def encode(s, out):
    fields = ['op=' + s['op']]
    for key in ['weapon', 'now', 'player', 'vmatrix', 'style', 'seatRhs', 'anim', 'reached', 'losTime',
                'losBlocked', 'target', 'targetKind', 'los', 'rand', 'coop', 'camMode', 'assoc', 'fake', 'bike',
                'pikFlags']:
        fields.append('%s=%d' % (key, int(s[key])))
    for key in FLOAT_KEYS:
        fields.append('%s=%s' % (key, hexv(s[key])))
    for key in SCALAR_FLOATS:
        fields.append('%s=%08x' % (key, bits(s[key])))
    fields.append('hand=' + hexv([v for row in s['hand'] for v in row]))
    return ' '.join(fields + out)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('weapon', type=Path)
    parser.add_argument('melee', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--scenes', type=int, default=8000)
    args = parser.parse_args()
    o = GangDriveByOracle(args.exe, args.weapon.read_bytes(), args.melee.read_bytes())
    rng = random.Random(0x62D3B0)
    lines = []
    for _ in range(args.scenes):
        s = scene(rng)
        for key in FLOAT_KEYS:
            s[key] = [f32(v) for v in s[key]]
        for key in SCALAR_FLOATS:
            s[key] = f32(s[key])
        s['hand'] = [[f32(v) for v in row] for row in s['hand']]
        lines.append(encode(s, run(o, s)))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    identity(args.exe, [args.weapon, args.melee], args.fixture, {}, None)
    print('gang drive-by oracle: %d scenes -> %s' % (len(lines), args.fixture))


if __name__ == '__main__':
    main()

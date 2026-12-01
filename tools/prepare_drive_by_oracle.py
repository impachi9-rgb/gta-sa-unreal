"""Run the 1.0 US driver's drive-by functions in Unicorn.

Usage: python tools/prepare_drive_by_oracle.py <gta_sa.exe> <weapon.dat> <melee.dat> <fixture> [--scenes N]

CWeaponInfo comes from the user's weapon.dat (prepare_weapon_info_oracle.py). Three kinds of
scene, each running an unmodified function of the executable:

- line: CWeapon::FireInstantHitFromCar (0x73EC40) with DoDriveByAutoAiming (0x73D720),
  CCollision::DistToLine (0x417610) and CVehicle::GetPlaneGunsAutoAimAngle (0x6D3E00).
  Substituted: rand (the scene's numbers), the driver's hand bone lookups (the scene's
  matrix), RwV3dTransformPoints (single precision, RwEngineInstance is not initialised),
  CWorld::FindObjectsInRange (the scene's candidates), FindPlayerPed and
  FireInstantHitFromCar2, whose start and end are the result.
- fire: CWeapon::FireFromCar (0x73FA20) with GetWeaponReloadTime. Substituted:
  FireInstantHitFromCar (the scene's result), AddAudioEvent, CStats::GetPercentageProgress.
- shoot: CVehicle::DoDriveByShootings (0x741FD0). Substituted: GetPlayerInfoForThisPlayerPed,
  GetPadFromPlayer, CPad::GetCarGunFired / GetLookLeft / GetLookRight, the vehicle's
  GetRideAnimData (vtable +0xBC), CWeapon::Update, RpAnimBlendClumpGetAssociation and
  CAnimManager::BlendAnimation (the scene's associations), FireFromCar and DoGunFlash.

Each fixture line is one scene: inputs and outputs as key=value pairs, floats by their bits.
"""
import argparse
from pathlib import Path
import random
import struct

from prepare_weapon_oracle import WeaponOracle, PED, PAD, CLUMP, NOW, ACTIVE_CAM, CAMS, INFINITE_AMMO, INFO
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

EXTRA = 0x6100000
CAND, VEH, MATRIX, BONE, FRAME, RIDE, VTABLE, VFUNC = (
    EXTRA, EXTRA + 0x8000, EXTRA + 0x9000, EXTRA + 0x9100, EXTRA + 0x9200, EXTRA + 0x9300, EXTRA + 0x9400,
    EXTRA + 0x9500)
ASSOCS, BLENDRET = EXTRA + 0xA000, EXTRA + 0xB000
TIMESTEP, OBBE = 0xB7CB5C, 0xB6F057
LOOK_LEFT, LOOK_RIGHT = 0xB6F1A4, 0xB6F1A5
ANIM_IDS = [0x4A, 0x4B, 0x4C, 0x4D, 0xCA, 0xCB, 0xCC]
DRIVE_BY_WEAPONS = [28, 29, 32]  # the slot 4 weapons
OTHER_WEAPONS = [22, 24, 25, 30, 31, 0, 33]


class DriveByOracle(WeaponOracle):
    def __init__(self, exe, weapon, melee):
        super().__init__(exe, weapon, melee)
        self.uc.mem_map(EXTRA, 0x10000)
        stubs = {0x821B1E: 0, 0x734A40: 0, 0x7C51A0: 0, 0x7C5120: 0, 0x7EDD90: 0, 0x564A20: 0, 0x73CBA0: 0x20,
                 0x73EC40: 0xC, 0x609560: 0, 0x53FF90: 0, 0x53FDD0: 0, 0x53FE10: 0, 0x73DB40: 4, 0x4D4610: 0,
                 0x73FA20: 0xC, 0x5DF340: 8}
        self.db_pops = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.db_stub, begin=address, end=address)

    def stub(self, uc, address, size, user):
        s = self.scene
        op = s.get('op')
        if address == 0x4D68B0 and op == 'shoot':
            sp = uc.reg_read(UC_X86_REG_ESP)
            anim, = self.read(sp + 8, '<I')
            self.calls.append('get:%x' % anim)
            present = anim in ANIM_IDS and s['assoc'][ANIM_IDS.index(anim)][0]
            self.ret(uc, sp, ASSOCS + 0x40 * ANIM_IDS.index(anim) if present else 0, 0)
            return
        if address == 0x609FF0 and op == 'shoot':
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.ret(uc, sp, INFO if s['info'] else 0, 0)
            return
        if address == 0x56E210 and op == 'line':
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.ret(uc, sp, PED if s['player'] else 0, 0)
            return
        super().stub(uc, address, size, user)

    def ret(self, uc, sp, value, pops):
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pops)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def vec(self, address):
        return self.read(address, '<3f')

    def db_stub(self, uc, address, size, user):
        s = self.scene
        if (address, s.get('op')) in ((0x73EC40, 'line'), (0x73FA20, 'fire'), (0x741FD0, 'shoot')):
            return  # the function under test runs
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        argf = lambda i: self.read(sp + 4 + 4 * i, '<f')[0]
        result = 0
        if address == 0x821B1E:
            result = s['rand'][self.rands % len(s['rand'])]
            self.rands += 1
        elif address == 0x734A40:
            result = 0x6109F00
        elif address == 0x7C51A0:
            self.calls.append('node:%d' % arg(1))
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
        elif address == 0x564A20:
            count_ptr, maximum, out = arg(3), arg(4), arg(5)
            peds = arg(8) & 0xFF
            n = min(len(s['cands']), maximum) if peds else 0
            self.write(count_ptr, '<h', n)
            for i in range(n):
                self.write(out + 4 * i, '<I', PED if s['cands'][i]['player'] else CAND + 0x800 * i)
            self.calls.append('find:%08x:%d' % (bits(argf(1)), arg(2) & 0xFF))
        elif address == 0x73CBA0:
            self.calls.append('car2:%s:%s' % (','.join('%08x' % bits(argf(i)) for i in range(3)),
                                              ','.join('%08x' % bits(argf(i)) for i in range(3, 6))))
        elif address == 0x73EC40:
            self.calls.append('instant:%d%d' % (arg(1) & 0xFF, arg(2) & 0xFF))
            result = s['instant']
        elif address == 0x609560:
            result = PAD if s['pad'] else 0
        elif address == 0x53FF90:
            result = s['gun']
        elif address == 0x53FDD0:
            result = s['padLeft']
        elif address == 0x53FE10:
            result = s['padRight']
        elif address == 0x73DB40:
            self.calls.append('update:%d' % arg(0))
        elif address == 0x4D4610:
            self.calls.append('blend:%d:%x:%08x' % (arg(1), arg(2), arg(3)))
            result = BLENDRET
        elif address == 0x73FA20:
            self.calls.append('fire:%d%d' % (arg(1) & 0xFF, arg(2) & 0xFF))
        elif address == 0x5DF340:
            self.calls.append('flash:%d' % arg(0))
        self.ret(uc, sp, result, self.db_pops[address])


def unit(rng):
    v = [rng.uniform(-1, 1) for _ in range(3)]
    n = sum(x * x for x in v) ** 0.5 or 1
    return [x / n for x in v]


def point(rng, spread=40):
    return [rng.uniform(-spread, spread), rng.uniform(-spread, spread), rng.uniform(-5, 15)]


def scene(rng):
    op = rng.choice(['line', 'line', 'fire', 'shoot', 'shoot', 'shoot'])
    weapon = rng.choice(DRIVE_BY_WEAPONS if rng.random() < 0.8 else OTHER_WEAPONS)
    s = {'op': op, 'weapon': weapon, 'now': rng.choice([5000, 10000, rng.randrange(1, 1 << 20)])}
    if op == 'line':
        origin = point(rng, 20)
        s.update({
            'bike': rng.random() < 0.3, 'left': rng.random() < 0.4, 'right': rng.random() < 0.4,
            'model': rng.choice([400, 411, 0x1A9, 0x1BF, 0x1D0, 0x1DC, 0x208, 0x234, 0x240, 522]),
            'vclass': rng.choice([0, 0, 0, 3, 4, 5]),
            'vright': unit(rng), 'vforward': unit(rng), 'vup': unit(rng), 'vpos': origin,
            'speed': [rng.uniform(-1, 1) for _ in range(3)], 'ts': rng.choice([1.0, 0.5, rng.uniform(0.2, 3)]),
            'hand': [unit(rng), unit(rng), unit(rng), [o + rng.uniform(-1, 1) for o in origin]],
            'player': rng.random() < 0.9, 'playerPos': [o + rng.uniform(-1, 1) for o in origin],
            'rand': [rng.randrange(32768) for _ in range(3)],
        })
        cands = []
        for _ in range(rng.choice([0, 1, 2, 3, 5, 8, 16, 18])):
            near = rng.random() < 0.6
            pos = [o + rng.uniform(-8, 8) for o in origin] if near else point(rng, 60)
            cands.append({'pos': pos, 'player': rng.random() < 0.05, 'ped': rng.random() < 0.9,
                          'state': rng.choice([1, 1, 1, 0x36, 0x37]), 'attached': rng.random() < 0.05})
        s['cands'] = cands
    elif op == 'fire':
        s.update({
            'state': rng.choice([0, 0, 1, 1, 2, 3]), 'clip': rng.choice([0, 1, 2, 30, rng.randrange(100)]),
            'total': rng.choice([0, 1, 2, 50, 24999, 25000, 99999, rng.randrange(500), 0xFFFFFFF0]),
            'next': rng.randrange(20000), 'instant': rng.choice([1, 1, 1, 0]), 'driver': rng.random() < 0.9,
            'cheat': rng.random() < 0.1, 'status': rng.choice([0, 0, 0, 4, 2]),
            'progress': rng.choice([0.0, 50.0, 99.9, 100.0]),
            'left': rng.random() < 0.5, 'right': rng.random() < 0.5,
        })
    else:
        s.update({
            'info': rng.random() < 0.95, 'driveBy': rng.random() < 0.9, 'pad': rng.random() < 0.97,
            'gun': rng.choice([0, 1, 1, 2, 2]), 'bmx': rng.random() < 0.1, 'ride': rng.random() < 0.3,
            'rideGroup': rng.choice([0x2B, 0x2C, 0x2D]), 'low': rng.random() < 0.3,
            'camMode': rng.choice([18, 18, 18, 1, 49, 4, 0x37]), 'obbe': rng.random() < 0.1,
            'padLeft': rng.random() < 0.3, 'padRight': rng.random() < 0.3,
            'camLeft': rng.random() < 0.3, 'camRight': rng.random() < 0.3,
            'clip': rng.choice([0, 1, 30, rng.randrange(60)]),
            'total': rng.choice([0, 1, 30, 200, 200, rng.randrange(500), 0x80000000]),
            'next': rng.choice([0, 4000, 5000, 9999, rng.randrange(20000)]),
            'assoc': [[rng.random() < 0.6, rng.choice([0.0, 0.5, 0.99, 1.0, 1.0, 1.0, rng.uniform(0, 1)]),
                       rng.choice([0.0, 0.0, 4.0, -8.0, 16.0, -1.0]), rng.choice([0, 0, 4, 1, 5])] for _ in ANIM_IDS],
            'blendRet': [rng.choice([0.0, 0.99, 1.0, 1.0]), rng.choice([16.0, 0.0]), rng.choice([1, 0, 4, 5])],
        })
    return s


def run(o, s):
    base = {'pos': tuple(s.get('playerPos', (0.0, 0.0, 0.0))), 'pedType': 0, 'pedSkill': 0, 'now': s['now'],
            'prev': s['now'], 'activeTask': -1, 'stat': 0.0, 'focus': 1, 'slots': []}
    o.scene = dict(s, **{k: v for k, v in base.items() if k not in s})
    o.ped(o.scene)
    o.uc.mem_write(EXTRA, bytes(0x10000))
    o.calls = []
    o.rands = 0
    w = o.write
    w(VEH + 0x14, '<I', MATRIX)
    w(VEH + 0x460, '<I', PED)
    w(PED + 0x18, '<I', CLUMP)
    w(PED + 0x4A0, '<I', FRAME)
    w(FRAME + 0x14, '<I', 6)
    w(PED + 0x718, '<b', 0)
    op = s['op']
    if op == 'line':
        w(VEH + 0x22, '<H', s['model'])
        w(VEH + 0x590, '<I', 9 if s['bike'] else 0)
        w(VEH + 0x594, '<I', s['vclass'])
        w(VEH + 0x44, '<3f', *s['speed'])
        w(MATRIX, '<3f', *s['vright'])
        w(MATRIX + 0x10, '<3f', *s['vforward'])
        w(MATRIX + 0x20, '<3f', *s['vup'])
        w(MATRIX + 0x30, '<3f', *s['vpos'])
        for i, row in enumerate(s['hand']):
            w(BONE + 0x10 * i, '<3f', *row)
        w(TIMESTEP, '<f', s['ts'])
        for i, c in enumerate(s['cands'][:16]):
            a = CAND + 0x800 * i
            w(a + 0x36, '<B', 3 if c['ped'] else 2)
            w(a + 0x4, '<3f', *c['pos'])
            w(a + 0x530, '<I', c['state'])
            w(a + 0xFC, '<I', VEH if c['attached'] else 0)
        w(PED + 0x5A0, '<5I', s['weapon'], 0, 10, 100, 0)
        o.call(0x73EC40, VEH, int(s['left']), int(s['right']), this=PED + 0x5A0)
        return ['rands=%d' % o.rands, 'calls=' + ('|'.join(o.calls) or '-')]
    if op == 'fire':
        w(VEH + 0x36, '<B', (s['status'] << 3) | 2)
        w(VEH + 0x460, '<I', PED if s['driver'] else 0)
        w(INFINITE_AMMO, '<B', int(s['cheat']))
        w(PED + 0x5A0, '<5I', s['weapon'], s['state'], s['clip'], s['total'], s['next'])
        r = o.call(0x73FA20, VEH, int(s['left']), int(s['right']), this=PED + 0x5A0)
        t, st, clip, total, nxt = o.read(PED + 0x5A0, '<5I')
        return ['ret=%d' % (r & 0xFF), 'out=%d,%d,%d,%d,%d' % (t, st, clip, total, nxt),
                'calls=' + ('|'.join(o.calls) or '-')]
    # shoot
    w(VEH, '<I', VTABLE)
    w(VTABLE + 0xBC, '<I', VFUNC)
    o.uc.mem_write(VFUNC, b'\xb8' + struct.pack('<I', RIDE if s['ride'] else 0) + b'\xc3')
    w(RIDE, '<I', s['rideGroup'])
    w(VEH + 0x594, '<I', 10 if s['bmx'] else 0)
    w(VEH + 0x429, '<B', 8 if s['low'] else 0)
    w(INFO + 0x153, '<B', int(s['driveBy']))
    w(ACTIVE_CAM, '<B', 0)
    w(CAMS, '<H', s['camMode'])
    w(LOOK_LEFT, '<B', int(s['camLeft']))
    w(LOOK_RIGHT, '<B', int(s['camRight']))
    w(OBBE, '<B', int(s['obbe']))
    for i, (present, amount, delta, flags) in enumerate(s['assoc']):
        a = ASSOCS + 0x40 * i
        w(a + 0x18, '<f', amount)
        w(a + 0x1C, '<f', delta)
        w(a + 0x2E, '<H', flags)
    w(BLENDRET + 0x18, '<f', s['blendRet'][0])
    w(BLENDRET + 0x1C, '<f', s['blendRet'][1])
    w(BLENDRET + 0x2E, '<H', s['blendRet'][2])
    w(PED + 0x5A0, '<5I', s['weapon'], 0, s['clip'], s['total'], s['next'])
    o.call(0x741FD0, this=VEH)
    t, st, clip, total, nxt = o.read(PED + 0x5A0, '<5I')
    deltas = ','.join('%08x' % o.read(ASSOCS + 0x40 * i + 0x1C, '<I')[0] for i in range(len(ANIM_IDS)))
    return ['out=%d,%d,%d,%d,%d' % (t, st, clip, total, nxt), 'deltas=' + deltas,
            'calls=' + ('|'.join(o.calls) or '-')]


def hexv(values):
    return ','.join('%08x' % bits(v) for v in values)


def encode(s, out):
    fields = ['op=' + s['op'], 'weapon=%d' % s['weapon'], 'now=%d' % s['now']]
    if s['op'] == 'line':
        for key in ['bike', 'left', 'right', 'model', 'vclass', 'player']:
            fields.append('%s=%d' % (key, int(s[key])))
        for key in ['vright', 'vforward', 'vup', 'vpos', 'speed', 'playerPos']:
            fields.append('%s=%s' % (key, hexv(s[key])))
        fields.append('ts=%08x' % bits(s['ts']))
        fields.append('hand=' + hexv([v for row in s['hand'] for v in row]))
        fields.append('rand=' + ','.join(str(v) for v in s['rand']))
        fields.append('cands=' + (';'.join('%s:%d:%d:%d:%d' % (hexv(c['pos']), c['player'], c['ped'], c['state'],
                                                                 c['attached']) for c in s['cands']) or '-'))
    elif s['op'] == 'fire':
        for key in ['state', 'clip', 'total', 'next', 'instant', 'driver', 'cheat', 'status', 'left', 'right']:
            fields.append('%s=%d' % (key, int(s[key])))
        fields.append('progress=%08x' % bits(s['progress']))
    else:
        for key in ['info', 'driveBy', 'pad', 'gun', 'bmx', 'ride', 'rideGroup', 'low', 'camMode', 'obbe',
                    'padLeft', 'padRight', 'camLeft', 'camRight', 'clip', 'total', 'next']:
            fields.append('%s=%d' % (key, int(s[key])))
        fields.append('assoc=' + ';'.join('%d:%08x:%08x:%d' % (p, bits(a), bits(d), f) for p, a, d, f in s['assoc']))
        fields.append('blendRet=%08x:%08x:%d' % (bits(s['blendRet'][0]), bits(s['blendRet'][1]), s['blendRet'][2]))
    return ' '.join(fields + out)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('weapon', type=Path)
    parser.add_argument('melee', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--scenes', type=int, default=6000)
    args = parser.parse_args()
    o = DriveByOracle(args.exe, args.weapon.read_bytes(), args.melee.read_bytes())
    rng = random.Random(0x741FD0)
    lines = []
    for _ in range(args.scenes):
        s = scene(rng)
        if s['op'] == 'line':
            for key in ['vright', 'vforward', 'vup', 'vpos', 'speed', 'playerPos']:
                s[key] = [f32(v) for v in s[key]]
            s['ts'] = f32(s['ts'])
            s['hand'] = [[f32(v) for v in row] for row in s['hand']]
            for c in s['cands']:
                c['pos'] = [f32(v) for v in c['pos']]
        out = run(o, s)
        lines.append(encode(s, out))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    identity(args.exe, [args.weapon, args.melee], args.fixture, {}, None)
    print('drive-by oracle: %d scenes -> %s' % (len(lines), args.fixture))


if __name__ == '__main__':
    main()

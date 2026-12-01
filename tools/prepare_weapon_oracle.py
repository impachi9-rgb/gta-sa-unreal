"""Run the 1.0 US CWeapon state machine and a ped's weapon slots in Unicorn.

Usage: python tools/prepare_weapon_oracle.py <gta_sa.exe> <weapon.dat> <melee.dat> <fixture> [--scenes N]

CWeaponInfo::Initialise loads the user's weapon.dat first (as prepare_weapon_info_oracle.py).
Then, on a synthetic CPed, these run unmodified: CWeapon::Update (0x73DB40), Fire (0x742300),
Reload, Initialise, Shutdown, HasWeaponAmmoToBeUsed, CPed::GetWeaponSkill (0x5E3B60),
GiveWeapon (0x5E6080), SetCurrentWeapon (0x5E61F0 / 0x5E6280), ClearWeapon (0x5E62B0),
ClearWeapons (0x5E6320), CPlayerPed::ProcessWeaponSwitch (0x60D850),
MakeChangesForNewWeapon (0x60B460), RemoveWeaponWhenEnteringVehicle (0x5E6370) and
ReplaceWeaponWhenExitingVehicle (0x5E6490). Substituted and recorded: the fire paths (FireInstantHit,
FireSniper, FireM16_1stPerson, FireProjectile with its force, FireAreaEffect, TakePhotograph,
CWorld::UseDetonator), AddAudioEvent, CPed::Say, CStats::GetStatValue / GetPercentageProgress /
IncrementStat, CPad (GetPad, Clear, the cycle buttons, GetWeapon), FindPlayerPed, the task
lookups (GetActiveTask, GetTaskUseGun, GetTaskJetPack), GetPlayerInfoForThisPlayerPed, RpAnimBlendClumpGetAssociation, the
FX kill, Add/RemoveWeaponModel, RemoveGogglesModel, RemoveWeaponAnims,
ClearPlayerWeaponMode, ClearWeaponTarget and the game-state checks 0x43D1F0 / 0x441390.

Each fixture line is one scene: its inputs and every output as key=value pairs. The fixture is
derived data and stays in the build directory.
"""
import argparse
from pathlib import Path
import random
import struct

from prepare_weapon_info_oracle import LoaderOracle
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

PED, INTEL, PDATA, TASK, ASSOC, HIER, CLUMP, PAD, OTHER, VEC = (
    0x6000000, 0x6001000, 0x6002000, 0x6003000, 0x6004000, 0x6004100, 0x6005000, 0x6006000, 0x6007000, 0x6008000)
USEGUN = 0x6009000
CODE = 0x600A000
NOW, PREV = 0xB7CB84, 0xB7CB78
PLAYER_IN_FOCUS, PLAYERS = 0xB7CD74, 0xB7CD98
WEAPON_MODE, ACTIVE_CAM, CAMS = 0xB6F858, 0xB6F081, 0xB6F1A8
INFINITE_AMMO = 0x969178
INFO = OTHER + 0x400  # the CPlayerInfo GetPlayerInfoForThisPlayerPed returns


class WeaponOracle(LoaderOracle):
    def __init__(self, exe, weapon, melee):
        super().__init__(exe)
        self.uc.mem_map(0x6000000, 0x10000)
        self.uc.mem_map(0, 0x1000)
        self.scene = {}
        self.calls = []
        # (address, bytes popped by the callee, handler name)
        stubs = {
            0x73FB10: 0x20, 0x73AAC0: 0xC, 0x741C00: 4, 0x741360: 0x14, 0x73E800: 0x10, 0x73C1F0: 8, 0x5660B0: 0,
            0x4E69F0: 4, 0x5EFFE0: 0x18, 0x558E40: 0, 0x5591E0: 0, 0x55C180: 0, 0x53FB70: 0, 0x541A70: 8,
            0x56E210: 0, 0x681720: 0, 0x600F70: 0, 0x601110: 0, 0x4D68B0: 0, 0x4AA3F0: 0, 0x5E5ED0: 4,
            0x5E3990: 4, 0x5DF170: 0, 0x5F0250: 8, 0x50AB10: 0, 0x609C80: 0, 0x43D1F0: 0, 0x441390: 0,
            0x540640: 0, 0x540610: 0, 0x540180: 4, 0x609FF0: 0,
        }
        self.pops = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        # Inside Fire, the satchel's GiveWeapon(DETONATOR) and SetCurrentWeapon(DETONATOR) are
        # recorded; the slot scenes run them.
        for address in (0x5E6080, 0x5E6280):
            self.uc.hook_add(UC_HOOK_CODE, self.fire_calls, begin=address, end=address)
        # fld dword [CODE+0x100]; ret  -- the float results of the stat stubs
        self.uc.mem_write(CODE, b'\xd9\x05' + struct.pack('<I', CODE + 0x100) + b'\xc3')
        self.feed(weapon)
        self.reset()
        self.call(0x5BF750)
        self.feed(melee)
        self.call(0x5BEDC0)

    def fire_calls(self, uc, address, size, user):
        if self.scene.get('op') != 'fire':
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = self.read(sp, '<I')
        self.calls.append(('give:%x' if address == 0x5E6080 else 'setcurrent:%x') % self.read(sp + 4, '<I')[0])
        uc.reg_write(UC_X86_REG_EAX, 0)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + (0xC if address == 0x5E6080 else 4))
        uc.reg_write(UC_X86_REG_EIP, ret)

    def stub(self, uc, address, size, user):
        s = self.scene
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        argf = lambda i: self.read(sp + 4 + 4 * i, '<f')[0]
        result = 0
        floating = None
        if address == 0x73FB10:
            self.calls.append('instant'); result = s['pathResult']
        elif address == 0x73AAC0:
            self.calls.append('sniper'); result = s['pathResult']
        elif address == 0x741C00:
            self.calls.append('m16'); result = s['pathResult']
        elif address == 0x741360:
            self.calls.append('projectile:%08x' % bits(argf(4))); result = s['pathResult']
        elif address == 0x73E800:
            self.calls.append('area'); result = s['pathResult']
        elif address == 0x73C1F0:
            self.calls.append('photo'); result = s['pathResult']
        elif address == 0x5660B0:
            self.calls.append('detonate')
        elif address == 0x4E69F0:
            self.calls.append('audio:%x' % arg(0))
        elif address == 0x5EFFE0:
            self.calls.append('say:%x' % arg(0))
        elif address == 0x558E40:
            floating = s['stat']
        elif address == 0x5591E0:
            floating = s['progress']
        elif address == 0x55C180:
            self.calls.append('stat:%x' % arg(0))
        elif address == 0x53FB70:
            result = PAD
        elif address == 0x541A70:
            self.calls.append('padclear')
        elif address == 0x56E210:
            result = PED if s['focus'] else OTHER
        elif address == 0x681720:
            result = TASK if s['activeTask'] >= 0 else 0
        elif address == 0x600F70:
            result = USEGUN if s['useGun'] else 0
        elif address == 0x601110:
            result = INTEL + 0x200 if s.get('jetpack') else 0
        elif address == 0x4D68B0:
            result = ASSOC if s.get('anim') else 0
        elif address == 0x4AA3F0:
            self.calls.append('fxkill')
        elif address == 0x5E5ED0:
            self.calls.append('addmodel:%d' % struct.unpack('<i', struct.pack('<I', arg(0)))[0])
        elif address == 0x5E3990:
            self.calls.append('removemodel:%d' % struct.unpack('<i', struct.pack('<I', arg(0)))[0])
        elif address == 0x5DF170:
            self.calls.append('goggles')
        elif address == 0x5F0250:
            self.calls.append('removeanims')
        elif address == 0x50AB10:
            self.calls.append('clearmode')
        elif address == 0x609C80:
            self.calls.append('cleartarget')
        elif address == 0x43D1F0:
            result = s.get('blocked', 0)
        elif address == 0x441390:
            result = s.get('coop', 0)
        elif address == 0x540640:
            result = s.get('right', 0)
        elif address == 0x540610:
            result = s.get('left', 0)
        elif address == 0x540180:
            # CPad::GetWeapon(ped): the fire button (the key is an old name; the port calls it firing)
            result = s.get('targeting', 0)
        elif address == 0x609FF0:
            self.calls.append('playerinfo')
            result = INFO
        ret, = self.read(sp, '<I')
        if floating is not None:
            self.write(CODE + 0x100, '<f', floating)
            uc.reg_write(UC_X86_REG_EIP, CODE)
            return
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + self.pops[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def ped(self, s):
        self.uc.mem_write(0x6000000, bytes(0xA000))
        self.uc.mem_write(CODE + 0x20, b'\xdb\xe3')
        self.uc.emu_start(CODE + 0x20, CODE + 0x22)
        self.uc.mem_write(0, bytes(4))
        self.write(PED + 0x36, '<B', 3)
        self.write(PED + 0x4, '<3f', *s['pos'])
        self.write(PED + 0x18, '<I', CLUMP)
        self.write(PED + 0xFC, '<I', 0x6000F00 if s.get('attached') else 0)
        self.write(PED + 0x46C, '<I', (0x100 if s.get('inVehicle') else 0) | (0x4000000 if s.get('ducking') else 0))
        self.write(PED + 0x47C, '<I', INTEL)
        self.write(PED + 0x480, '<I', PDATA if s.get('playerData', 1) else 0)
        self.write(PED + 0x530, '<I', s.get('pedState', 1))
        self.write(PED + 0x598, '<I', s['pedType'])
        self.write(PED + 0x71C, '<I', 0x6000F80 if s.get('targetedObject') else 0)
        self.write(PED + 0x72C, '<B', s['pedSkill'])
        self.write(PDATA + 0x20, '<b', s.get('chosen', 0))
        self.write(PDATA + 0x2C, '<f', s.get('counter', 0.0))
        self.write(PDATA + 0x34, '<I', s.get('pflags', 0))
        self.write(PDATA + 0x85, '<B', s.get('pd85', 0))
        self.write(TASK, '<I', TASK + 0x100)
        self.write(TASK + 0x110, '<I', TASK + 0x200)
        self.uc.mem_write(TASK + 0x200, b'\xb8' + struct.pack('<I', s['activeTask'] & 0xffffffff) + b'\xc3')
        self.write(USEGUN + 0x10, '<B', s.get('useGunCmd', 0))
        self.write(USEGUN + 0x2C, '<I', 0x6000F40 if s.get('useGunTarget') else 0)
        self.write(ASSOC + 0x14, '<I', HIER)
        self.write(HIER + 0x10, '<f', s.get('animLen', 1.0))
        self.write(ASSOC + 0x20, '<f', s.get('animTime', 0.0))
        self.write(ASSOC + 0x28, '<f', s.get('animStep', 0.0))
        self.write(OTHER + 0x36, '<B', s.get('targetType', 3))
        self.write(OTHER + 0x4, '<3f', *s.get('targetPos', (0, 0, 0)))
        self.write(VEC, '<3f', *s.get('targetPos', (0, 0, 0)))
        self.write(VEC + 0x10, '<3f', *s['pos'])
        self.write(NOW, '<I', s['now'])
        self.write(PREV, '<I', s['prev'])
        self.write(PLAYER_IN_FOCUS, '<B', 0)
        self.write(PLAYERS + 0x14D, '<B', s.get('fastReload', 0))
        self.write(WEAPON_MODE, '<H', s.get('mode', 0))
        self.write(ACTIVE_CAM, '<B', 0)
        self.write(CAMS, '<H', s.get('camMode', 0))
        self.write(INFINITE_AMMO, '<B', s.get('cheat', 0))
        for i, w in enumerate(s.get('slots', [])):
            self.write(PED + 0x5A0 + 0x1C * i, '<5I', *w[:5])
            self.write(PED + 0x5A0 + 0x1C * i + 0x18, '<I', 0x6000E00 if w[5] else 0)
        self.write(PED + 0x718, '<b', s.get('active', 0))
        self.write(PED + 0x70C, '<I', s.get('saved', 0x37))
        self.write(INFO + 0x153, '<B', s.get('driveBy', 1))

    def slots_out(self):
        out = []
        for i in range(13):
            t, st, clip, total, nxt = self.read(PED + 0x5A0 + 0x1C * i, '<5I')
            fx, = self.read(PED + 0x5A0 + 0x1C * i + 0x18, '<I')
            out.append('%d,%d,%d,%d,%d,%d' % (t, st, clip, total, nxt, 1 if fx else 0))
        return ';'.join(out)


TYPES = list(range(0, 47))


def weapon_tuple(rng, type_=None):
    t = rng.choice(TYPES) if type_ is None else type_
    state = rng.choice([0, 0, 1, 1, 2, 2, 3, 4, rng.randrange(5)])
    clip = rng.choice([0, 1, 2, 17, 30, rng.randrange(200)])
    total = rng.choice([0, 1, 2, 5, 30, 100, 24999, 25000, 99999, rng.randrange(1000), 0xFFFFFFF0])
    nxt = rng.choice([0, 1000, 5000, 5100, rng.randrange(0, 20000)])
    return [t, state, clip, total, nxt, rng.random() < 0.3]


def common(rng):
    now = rng.choice([5000, 5100, 10000, rng.randrange(1, 20000)])
    return {
        'pos': (rng.uniform(-5, 5), rng.uniform(-5, 5), rng.uniform(-1, 1)),
        'pedType': rng.choice([0, 0, 0, 1, 4, 6, 7]),
        'pedSkill': rng.randrange(4),
        'stat': rng.choice([0.0, 39.0, 40.0, 199.0, 200.0, 999.0, 1000.0, rng.uniform(0, 1000)]),
        'progress': rng.choice([0.0, 50.0, 99.9, 100.0]),
        'focus': rng.random() < 0.7,
        'activeTask': rng.choice([-1, 0x190, 0x3FE, 0x3FE]),
        'useGun': rng.random() < 0.3,
        'useGunCmd': rng.randrange(6),
        'useGunTarget': rng.random() < 0.5,
        'inVehicle': rng.random() < 0.2,
        'ducking': rng.random() < 0.3,
        'fastReload': rng.random() < 0.2,
        'anim': rng.random() < 0.5,
        'animLen': rng.choice([1.0, 1.5, 0.8]),
        'animTime': rng.uniform(0, 1.5),
        'animStep': rng.uniform(0, 0.1),
        'now': now,
        'prev': max(0, now - rng.choice([0, 16, 33, 100, 500])),
        'mode': rng.choice([0, 0, 4, 7, 0x22, 0x2D, 0x2E, 0x35, 0x27, 0x2A, 0x33, 0x34, 8, 0x28]),
        'camMode': rng.choice([0, 4, 0x2E]),
        'cheat': rng.random() < 0.1,
        'pathResult': rng.random() < 0.8,
        'counter': rng.uniform(0, 30),
        'targetEnt': rng.choice([0, 0, 1]),
        'targetType': rng.choice([3, 3, 2, 4]),
        'targetPosn': rng.choice([0, 1]),
        'targetPos': (rng.uniform(-30, 30), rng.uniform(-30, 30), rng.uniform(-3, 3)),
    }


def run_update(o, rng):
    s = common(rng)
    w = weapon_tuple(rng)
    s['slots'] = [w]
    s['owner'] = rng.random() < 0.9
    o.scene = s
    o.ped(s)
    o.calls = []
    o.call(0x73DB40, PED if s['owner'] else 0, this=PED + 0x5A0)
    return s, ['op=update', 'out=' + o.slots_out().split(';')[0]]


def run_fire(o, rng):
    s = common(rng)
    w = weapon_tuple(rng)
    s['slots'] = [w]
    s['op'] = 'fire'
    o.scene = s
    o.ped(s)
    o.calls = []
    target_ent = OTHER if s['targetEnt'] else 0
    target_pos = VEC if s['targetPosn'] else 0
    result = o.call(0x742300, PED, VEC + 0x10, VEC + 0x20, target_ent, target_pos, 0, this=PED + 0x5A0)
    return s, ['op=fire', 'ret=%d' % (result & 0xFF), 'out=' + o.slots_out().split(';')[0]]


def run_slots(o, rng):
    s = common(rng)
    s['slots'] = []
    for i in range(13):
        if rng.random() < 0.5:
            s['slots'].append([0, 0, 0, 0, 0, False])
        else:
            t = rng.choice(TYPES)
            slot, = o.read(0xC8AAB8 + 0x70 * t + 0x14, '<i')
            if slot != i:
                s['slots'].append([0, 0, 0, 0, 0, False])
            else:
                s['slots'].append(weapon_tuple(rng, t))
    s['active'] = rng.randrange(13)
    s['chosen'] = s['active']
    s.update({'blocked': rng.random() < 0.05, 'attached': rng.random() < 0.05, 'jetpack': rng.random() < 0.05,
              'targetedObject': rng.random() < 0.1, 'pd85': rng.choice([0, 0, 0, 1]),
              'pflags': rng.choice([0, 0, 8, 0x800, rng.getrandbits(16)]), 'right': rng.random() < 0.4,
              'left': rng.random() < 0.3, 'targeting': rng.random() < 0.3, 'coop': rng.random() < 0.1,
              'pedState': rng.choice([1, 1, 12])})
    op = rng.choice(['give', 'give', 'set', 'settype', 'clear', 'clearall', 'switch', 'switch', 'switch'])
    s['opType'] = rng.choice(TYPES)
    s['opAmmo'] = rng.choice([0, 1, 10, 50, 99999, rng.randrange(500)])
    s['opSlot'] = rng.choice([-1, rng.randrange(13)])
    o.scene = s
    o.ped(s)
    o.calls = []
    result = 0
    if op == 'give':
        result = o.call(0x5E6080, s['opType'], s['opAmmo'], 1, this=PED)
    elif op == 'set':
        o.call(0x5E61F0, s['opSlot'] & 0xffffffff, this=PED)
    elif op == 'settype':
        o.call(0x5E6280, s['opType'], this=PED)
    elif op == 'clear':
        o.call(0x5E62B0, s['opType'], this=PED)
    elif op == 'clearall':
        o.call(0x5E6320, this=PED)
    else:
        o.call(0x60D850, PAD, this=PED)
    active, = o.read(PED + 0x718, '<b')
    chosen, = o.read(PDATA + 0x20, '<b')
    counter, = o.read(PDATA + 0x2C, '<I')
    pflags, = o.read(PDATA + 0x34, '<I')
    return s, ['op=' + op, 'ret=%d' % result, 'out=' + o.slots_out(), 'activeOut=%d' % active, 'chosenOut=%d' % chosen,
               'counter=%08x' % counter, 'pflagsOut=%d' % pflags]


def run_vehicle(o, rng):
    # CPed::RemoveWeaponWhenEnteringVehicle / ReplaceWeaponWhenExitingVehicle on slots that favour
    # the weapons the entry checks (Micro SMG, Tec-9, MP5, sawn-off, pistol) and their ammo.
    s = common(rng)
    s['slots'] = []
    favoured = {2: [22, 22, 23, 24], 3: [26, 26, 25, 27], 4: [28, 32, 29, 29]}
    for i in range(13):
        t = None
        if i in favoured and rng.random() < 0.8:
            t = rng.choice(favoured[i])
        elif rng.random() < 0.5:
            c = rng.choice(TYPES)
            slot, = o.read(0xC8AAB8 + 0x70 * c + 0x14, '<i')
            t = c if slot == i else None
        if t is None:
            s['slots'].append([0, 0, 0, 0, 0, False])
        else:
            w = weapon_tuple(rng, t)
            w[3] = rng.choice([0, 0, 1, 30, 0xFFFFFFF0, w[3]])
            s['slots'].append(w)
    s['active'] = rng.randrange(13)
    s['chosen'] = s['active']
    s['playerData'] = rng.random() < 0.85
    s['pflags'] = rng.choice([0, 0x800, 8, rng.getrandbits(16)])
    s['driveBy'] = rng.random() < 0.8
    s['saved'] = rng.choice([0x37, 0x37, 0x37, rng.choice(TYPES)])
    op = rng.choice(['enter', 'enter', 'exit'])
    s['opSlot'] = rng.choice([0, 0, 0, 1])  # the entry's mode argument
    o.scene = s
    o.ped(s)
    o.calls = []
    if op == 'enter':
        o.call(0x5E6370, s['opSlot'], this=PED)
    else:
        o.call(0x5E6490, this=PED)
    active, = o.read(PED + 0x718, '<b')
    chosen, = o.read(PDATA + 0x20, '<b')
    pflags, = o.read(PDATA + 0x34, '<I')
    saved, = o.read(PED + 0x70C, '<I')
    return s, ['op=' + op, 'out=' + o.slots_out(), 'activeOut=%d' % active, 'chosenOut=%d' % chosen,
               'pflagsOut=%d' % pflags, 'savedOut=%d' % saved]


def encode(s, extra, calls):
    fields = []
    for key in ['pedType', 'pedSkill', 'focus', 'activeTask', 'useGun', 'useGunCmd', 'useGunTarget', 'inVehicle',
                'ducking', 'fastReload', 'anim', 'now', 'prev', 'mode', 'camMode', 'cheat', 'pathResult',
                'targetEnt', 'targetType', 'targetPosn', 'owner', 'active', 'chosen', 'blocked', 'attached',
                'jetpack', 'targetedObject', 'pd85', 'pflags', 'right', 'left', 'targeting', 'coop', 'pedState',
                'opType', 'opAmmo', 'opSlot', 'playerData', 'driveBy', 'saved']:
        if key in s:
            fields.append('%s=%d' % (key, int(s[key])))
    for key in ['stat', 'progress', 'animLen', 'animTime', 'animStep', 'counterIn']:
        if key in s:
            fields.append('%s=%08x' % (key, bits(s[key])))
    fields.append('counterIn=%08x' % bits(s['counter']))
    fields.append('pos=%s' % ','.join('%08x' % bits(v) for v in s['pos']))
    fields.append('targetPos=%s' % ','.join('%08x' % bits(v) for v in s['targetPos']))
    fields.append('slots=' + ';'.join('%d,%d,%d,%d,%d,%d' % (w[0], w[1], w[2], w[3], w[4], 1 if w[5] else 0)
                                      for w in s['slots']))
    fields.extend(extra)
    fields.append('calls=' + (','.join(calls) if calls else '-'))
    return ' '.join(fields)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('weapon', type=Path)
    parser.add_argument('melee', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--scenes', type=int, default=6000)
    args = parser.parse_args()
    o = WeaponOracle(args.exe, args.weapon.read_bytes(), args.melee.read_bytes())
    rng = random.Random(0x742300)
    lines = []
    for index in range(args.scenes):
        kind = index % 4
        s, extra = (run_update, run_fire, run_slots, run_vehicle)[kind](o, rng)
        for key in ['pos', 'targetPos']:
            s[key] = tuple(f32(v) for v in s[key])
        for key in ['stat', 'progress', 'animLen', 'animTime', 'animStep', 'counter']:
            s[key] = f32(s[key])
        lines.append(encode(s, extra, o.calls))
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(lines) + '\n', encoding='ascii')
    identity(args.exe, [args.weapon, args.melee], args.fixture, {}, None)
    print('weapon oracle: %d scenes -> %s' % (len(lines), args.fixture))


if __name__ == '__main__':
    main()

"""Run the 1.0 US damage calculation of a ped hurt by the world in Unicorn.

Usage: python tools/prepare_ped_damage_oracle.py <gta_sa.exe> <fixture> [--upstream DIR]

What CPed::ProcessEntityCollision (0x5E2F23..0x5E2FAC) and CPlayerPed::HandlePlayerBreath do with a
CEventDamage whose source is not a ped (a fall onto a building or object, drowning): the real
CEventDamage constructor (0x4AD830), CEventDamage::AffectsPed (0x4B35A0), the
CPedDamageResponseCalculator constructor (0x4AD3F0) and ComputeDamageResponse (0x4B5AC0, with
AccountForPedDamageStats 0x4AD430, AccountForPedArmour 0x4AD550, ComputeWillForceDeath 0x4AD610 and
ComputeWillKillPed 0x4B3210) run unmodified on a synthetic CPed. Substituted: CEntity::
RegisterReference (0x571B70, the reference pool), CPlayerPed::AnnoyPlayerPed (0x60A040, recorded),
CAEPedSpeechAudioEntity via CPed::Say (0x5EFFE0, recorded) and CPedIntelligence::GetTaskJetPack
(0x601110, a scene input). CWeaponInfo::Initialise leaves m_nWeaponFire 0 for the damage-only
weapon types (no weapon.dat row), so the bullet-proof vest test reads that.

Scenes with another ped as the source (source 5) add an attacker: a ped or player with its
type, the focus player or not, its fighting task (CPedIntelligence::GetTaskFighting 0x600F30), its
kill task (CTaskManager::FindActiveTaskByType 0x681740), its player data's target bone and free aim,
and stub CPedGroups::IsInPlayersGroup? (0x601D10), rand (0x821B1E), CLocalisation's knock-down flag
(0x56D2C0) and the player group report (0x5F6A10, recorded). Those lines carry 16 more fields.

Each line of the fixture holds the scene and every field the code writes: AffectsPed, the
response, health, armour, the ped's last damage fields, the bleeding counter, CPlayerInfo's
havoc / armour-lost / energy-lost fields and the substituted calls. The fixture is derived data
and stays in the build directory.
"""
import argparse
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, identity, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

SOURCES = {
    'Events/EventDamage.cpp': '42aaea96b55148f175c882d8c44f36fcb2ecdc17b9f56796a308bc20e9780661',
    'PedDamageResponseCalculator.cpp': 'c1434ff8831298d48c8f948c78c449ee077f55723732da720fb9dd6bda6c800d',
}

PED, INTEL, PLAYER_DATA, STATS, SOURCE, EVENT, CALC, OTHER = (
    0x6000000, 0x6001000, 0x6002000, 0x6003000, 0x6004000, 0x6005000, 0x6005800, 0x6006000)
ATTACKER, ATTACKER_INTEL, ATTACKER_DATA, FIGHT_TASK, KILL_TASK, VEHICLE = (
    0x6007000, 0x6008000, 0x6009000, 0x600A000, 0x600A800, 0x600B000)
PLAYERS, PLAYER_IN_FOCUS, PLAYER_INFO_SIZE = 0xB7CD98, 0xB7CD74, 0x190
CHEAT_INFINITE_HEALTH, CHEAT_MEGA_PUNCH = 0x96916D, 0x969173
TIME_MS = 0xB7CB84
WEAPON_INFO, WEAPON_INFO_SIZE = 0xC8AAB8, 0x70


class DamageOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0x6000000, 0x10000)
        # The thread information block the SEH frames link into: fs:[0] with a zero FS base. Only
        # the exception list head (the first dword) may change; run() checks the rest stays zero.
        self.uc.mem_map(0, 0x1000)
        self.calls = []
        self.jetpack = 0
        self.same_group = 0
        self.attacker = None
        self.rands = []
        # The ret sizes: thiscall arguments popped by the callee, cdecl ones by the caller.
        stubs = {0x571B70: 4, 0x60A040: 4, 0x5EFFE0: 0x18, 0x601110: 0, 0x5F7F40: 0, 0x60A110: 4,
                 0x681740: 4, 0x600F30: 0, 0x821B1E: 0, 0x56D2C0: 0, 0x601D10: 0, 0x5F6A10: 4}
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address, user_data=stubs[address])

    def stub(self, uc, address, size, pop):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        if address == 0x60A040:
            self.calls.append('annoy')
        elif address == 0x5EFFE0:
            self.calls.append('say%x' % arg(0))
        elif address == 0x601110:
            result = self.jetpack
        elif address == 0x5F7F40:
            result = self.same_group
        elif address == 0x60A110:
            self.calls.append('group')
        elif address == 0x681740:
            result = KILL_TASK if self.attacker and self.attacker['killTask'] else 0
        elif address == 0x600F30:
            result = FIGHT_TASK if self.attacker and self.attacker['fighting'] else 0
        elif address == 0x821B1E:
            result = self.rands.pop(0) if self.rands else 0
            self.rand_used += 1
        elif address == 0x56D2C0:
            result = int(self.attacker['knockDown']) if self.attacker else 1
        elif address == 0x601D10:
            result = int(self.attacker['inPlayersGroup']) if self.attacker else 0
        elif address == 0x5F6A10:
            self.calls.append('report')
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)


def scene(rng, index):
    weapon = rng.choice([0x36] * 6 + [0x35] * 3 + [0x00, 0x01, 0x2E])
    health = rng.choice([100.0, 100.0, 50.0, 5.0, 1.0, 0.5, 0.0, -3.0, 176.0,
                         rng.uniform(0.0, 200.0), rng.uniform(0.9, 1.1)])
    damage = rng.choice([500.0, 15.0, 5555.55, 0.0, 3.0, 9.0,
                         rng.uniform(0.0, 600.0), rng.uniform(0.0, 30.0)])
    return {
        'weapon': weapon,
        'health': health,
        'armour': rng.choice([0.0, 0.0, 100.0, 20.0, rng.uniform(0.0, 150.0)]),
        'damage': damage,
        'pedType': rng.choice([0, 1, 4, 7, 0, 0]),
        'focus': rng.choice([0, 0, 0, 1, 2]),   # FindPlayerPed(): this ped, another ped, none
        'pedState': rng.choice([1, 1, 1, 0, 0x36, 0x37, 0x3F]),
        'physicalFlags': rng.choice([0x10000002, 0x10000002, 0x10100002, 0x10400002, 0x10200002,
                                     0x10500002, rng.getrandbits(32)]),
        'pedFlags1': rng.choice([0, 0x100000, 0x1000, 0x101000, rng.getrandbits(32)]),
        'pedFlags3': rng.choice([0, 1, 0, rng.getrandbits(32)]),
        'attached': rng.random() < 0.1,
        'jetpack': rng.random() < 0.1,
        'canBeDamaged': rng.random() < 0.9,
        'fireProof': rng.random() < 0.2,
        'infiniteHealth': rng.random() < 0.15,
        'megaPunch': rng.random() < 0.15,
        'defendWeakness': rng.choice([1.0, 0.5, 1.5, rng.uniform(0.2, 3.0)]),
        'source': rng.choice([1, 1, 4, 4, 0, 3, 3]),   # building, object, none, the ped itself
        'sameGroup': rng.random() < 0.7,
        'piece': rng.choice([3, 3, 3, 4, 9]),
        'direction': rng.randrange(4),
        'speak': rng.random() < 0.3,
        'calcSpeak': rng.random() < 0.3,
        'time': rng.randrange(1, 1 << 31),
        'weaponFire': rng.choice([0, 0, 0, 1]),
        'createdBy': rng.choice([1, 2]),
    }


def attacker_scene(rng, index):
    """Another ped as the source: weapons, pieces and attackers of fights and shootings."""
    s = scene(rng, index)
    s['source'] = 5
    s['weapon'] = rng.choice([0, 1, 4, 8, 8, 8, 16, 22, 24, 25, 28, 30, 31, 33, 34, 34, 35, 38, 0x33])
    s['piece'] = rng.choice([3, 3, 4, 9, 9, 5, 6])
    s['focus'] = rng.choice([0, 0, 1, 2, 3, 3])   # 3: the attacker is the focus player
    s['pedType'] = rng.choice([0, 4, 7, 8, 0])
    s['pedFlags1'] = rng.choice([0, 0, 0x1000, 0x100000])
    s['damage'] = rng.choice([30.0, 46.0, 140.0, 8.0, 2.0, 5.0, rng.uniform(0.0, 200.0)])
    s['attacker'] = {
        'pedType': rng.choice([0, 1, 4, 7, 8, 8]), 'killTask': rng.random() < 0.5,
        'killTarget': rng.random() < 0.7, 'fighting': rng.random() < 0.6, 'fightMove': rng.choice([11, 11, 3, 0]),
        'fightHit': rng.choice([2, 2, 1, 0]), 'targetBone': rng.choice([5, 5, 3, 2]), 'freeAim': rng.random() < 0.4,
        'inPlayersGroup': rng.random() < 0.3, 'knockDown': rng.random() < 0.8,
        'rands': [rng.randrange(0, 32768) for _ in range(4)],
    }
    s['inVehicle'] = rng.random() < 0.2
    return s


def run(o, s):
    o.uc.mem_write(0x6000000, bytes(0x10000))
    o.uc.mem_write(0, bytes(4))
    o.calls = []
    a = s.get('attacker')
    o.attacker = a
    o.rands = list(a['rands']) if a else []
    o.rand_used = 0
    o.jetpack = INTEL + 0x100 if s['jetpack'] else 0
    o.same_group = 1 if s['sameGroup'] else 0
    o.write(TIME_MS, '<I', s['time'])
    o.write(PLAYER_IN_FOCUS, '<B', 0)
    o.uc.mem_write(PLAYERS, bytes(PLAYER_INFO_SIZE))
    o.write(PLAYERS, '<I', [PED, OTHER, 0, ATTACKER][s['focus']])
    o.write(OTHER + 0x36, '<B', 3)
    o.write(OTHER + 0x598, '<I', 0)
    o.write(PLAYERS + 0x14E, '<B', 1 if s['fireProof'] else 0)   # m_bFireProof (0xB7CEE6)
    o.write(CHEAT_INFINITE_HEALTH, '<B', 1 if s['infiniteHealth'] else 0)
    o.write(CHEAT_MEGA_PUNCH, '<B', 1 if s['megaPunch'] else 0)
    o.write(WEAPON_INFO + WEAPON_INFO_SIZE * s['weapon'], '<I', s['weaponFire'])
    # The ped: entity type 3, its matrix pointer null, the fields the code reads.
    o.write(PED + 0x36, '<B', 3)
    o.write(PED + 0x40, '<I', s['physicalFlags'])
    o.write(PED + 0xFC, '<I', SOURCE + 0x400 if s['attached'] else 0)
    o.write(PED + 0x470, '<I', s['pedFlags1'])
    o.write(PED + 0x478, '<I', s['pedFlags3'])
    o.write(PED + 0x47C, '<I', INTEL)
    o.write(PED + 0x480, '<I', PLAYER_DATA)
    o.write(PED + 0x484, '<B', s['createdBy'])
    o.write(PED + 0x530, '<I', s['pedState'])
    o.write(PED + 0x540, '<f', s['health'])
    o.write(PED + 0x548, '<f', s['armour'])
    o.write(PED + 0x598, '<I', s['pedType'])
    o.write(PED + 0x59C, '<I', STATS)
    o.write(PED + 0x760, '<B', 0xFF)
    o.write(INTEL, '<I', PED)
    o.write(PLAYER_DATA + 0x34, '<B', 0x10 if s['canBeDamaged'] else 0)
    o.write(STATS + 0x2C, '<f', s['defendWeakness'])
    source = {0: 0, 3: PED, 5: ATTACKER}.get(s['source'], SOURCE)
    if s['source'] != 5:
        o.write(SOURCE + 0x36, '<B', s['source'])
    if a:
        o.write(ATTACKER + 0x36, '<B', 3)
        o.write(ATTACKER + 0x598, '<I', a['pedType'])
        o.write(ATTACKER + 0x47C, '<I', ATTACKER_INTEL)
        o.write(ATTACKER + 0x480, '<I', ATTACKER_DATA)
        o.write(ATTACKER_DATA + 0x70, '<I', a['targetBone'])
        o.write(ATTACKER_DATA + 0x34, '<B', 0x18 if a['freeAim'] else 0x10)
        o.write(FIGHT_TASK + 0x24, '<BB', a['fightMove'], a['fightHit'])
        o.write(KILL_TASK + 0x10, '<I', PED if a['killTarget'] else OTHER)
        if s['inVehicle']:
            o.write(PED + 0x46C, '<I', 0x100)
            o.write(PED + 0x58C, '<I', VEHICLE)
    o.call(0x4AD830, source, s['time'], s['weapon'], s['piece'], s['direction'], 0, 0, this=EVENT)
    affects = o.call(0x4B35A0, PED, this=EVENT) & 0xFF
    if affects:
        o.call(0x4AD3F0, source, bits(s['damage']), s['weapon'], s['piece'], 1 if s['calcSpeak'] else 0, this=CALC)
        o.call(0x4B5AC0, PED, EVENT + 0x38, 1 if s['speak'] else 0, this=CALC)
    if bytes(o.uc.mem_read(4, 0xFFC)) != bytes(0xFFC):
        raise RuntimeError('a null pointer was written through')
    response = o.read(EVENT + 0x38, '<IIBBBB')
    player = o.read(PLAYERS + 0xE4, '<I')[0], o.read(PLAYERS + 0xE8, '<I')[0], o.read(PLAYERS + 0x140, '<I')[0]
    out = [affects, '%08x' % response[0], '%08x' % response[1], *response[2:],
           '%08x' % o.read(PED + 0x540, '<I')[0], '%08x' % o.read(PED + 0x548, '<I')[0],
           o.read(PED + 0x760, '<B')[0], '%x' % o.read(PED + 0x764, '<I')[0], o.read(PED + 0x768, '<I')[0],
           o.read(PED + 0x72F, '<B')[0], *player, ','.join(o.calls) or '-']
    if a:
        out.append(o.rand_used)
    return out


def prepare(args):
    o = DamageOracle(args.exe)
    rng = random.Random(0x44414D47)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        for index in range(args.count + args.attackers):
            s = scene(rng, index) if index < args.count else attacker_scene(rng, index)
            fields = [s['weapon'], '%08x' % bits(s['health']), '%08x' % bits(s['armour']), '%08x' % bits(s['damage']),
                      s['pedType'], s['focus'], s['pedState'], '%08x' % s['physicalFlags'],
                      '%08x' % s['pedFlags1'], '%08x' % s['pedFlags3'], int(s['attached']), int(s['jetpack']),
                      int(s['canBeDamaged']), int(s['fireProof']), int(s['infiniteHealth']), int(s['megaPunch']),
                      '%08x' % bits(s['defendWeakness']), s['source'], s['piece'], s['direction'], int(s['speak']),
                      int(s['calcSpeak']), s['time'], s['weaponFire'], s['createdBy'], int(s['sameGroup'])]
            if 'attacker' in s:
                a = s['attacker']
                fields += [a['pedType'], int(a['killTask'] and a['killTarget']), int(a['fighting']), a['fightMove'],
                           a['fightHit'], a['targetBone'], int(a['freeAim']), int(a['inPlayersGroup']),
                           int(a['knockDown']), int(s['inVehicle']), *a['rands']]
            output.write(' '.join(map(str, fields + run(o, s))) + '\n')
    identity(args.exe, [], args.output, SOURCES, args.upstream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--count', type=int, default=20000)
    parser.add_argument('--attackers', type=int, default=20000)
    parser.add_argument('--upstream', type=Path)
    prepare(parser.parse_args())

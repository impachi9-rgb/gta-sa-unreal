"""Run the 1.0 US helicopter searchlight and police gunner in Unicorn and write a fixture for
tests/heli_searchlight_comparison.cpp.

Executes CHeli::ProcessControl (0x6C7050) from its start to 0x6C77EC (before SendDownSwat):
the horn switch, the light's choice of target, the one-second target history, the intensity,
the gunner's wait, line-of-sight check and shot, as original code (with CMatrix * CVector,
CVector::Normalise, GetUp/GetForward and CPad::GetPad). Replaced by Python stubs that return
the case's inputs and record their arguments: CAutomobile::ProcessControl, CPad::HornJustDown,
CCullZones::PlayerNoRain / NoPolice, CWorld::FindPlayerVehicle / Entity / Ped / Wanted,
CWorld::GetIsLineOfSightClear, rand, CGeneral::GetRandomNumberInRange,
CWeapon::FireOneInstantHitRound, CAudioEngine::SayPedless and ReportWeaponEvent. Only
generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_heli_searchlight_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
import math
from pathlib import Path
import random
import struct

from prepare_follow_camera_oracle import EXE_HASH, HEAP, RETURN, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW, UC_X86_REG_MXCSR

PROCESS_CONTROL, STOP = 0x6C7050, 0x6C77EC
UNIT_STUB = RETURN + 0x300      # FLD dword [UNIT_VALUE]; RET
UNIT_VALUE = RETURN + 0x340
TIME_MS, PREVIOUS_MS = 0xB7CB84, 0xB7CB78

# (name, kind): f float, v vector, i int, b bool
INPUTS = [('timeMs', 'i'), ('previousMs', 'i'), ('horn', 'b'), ('physicalFlags', 'i'), ('noRain', 'b'),
          ('heliType', 'i'), ('model', 'i'), ('status', 'i'), ('followFlag', 'b'), ('hasFollow', 'b'),
          ('followPosition', 'v'), ('followSpeed', 'v'), ('right', 'v'), ('forward', 'v'), ('up', 'v'),
          ('position', 'v'), ('moveSpeed', 'v'), ('playerVehicleSubType', 'i'), ('playerPosition', 'v'),
          ('playerSpeed', 'v'), ('wantedLevel', 'i'), ('wantedFlags', 'i'), ('noPolice', 'b'),
          ('lineOfSight', 'b'), ('rand0', 'i'), ('rand1', 'i'), ('rand2', 'i'), ('unit', 'f')]
STATE = [('enabled', 'b', 0xA11), ('intensity', 'f', 0xA00)] + \
    [(f'historyX{i}', 'f', 0x9C0 + 4 * i) for i in range(6)] + \
    [(f'historyY{i}', 'f', 0x9D8 + 4 * i) for i in range(6)] + \
    [('historyTime', 'i', 0x9F0), ('target', 'v', 0x9F4), ('lastSightTime', 'i', 0xA04),
     ('nextShotTime', 'i', 0x504), ('closeTime', 'i', 0xA08)]
OUTPUTS = [('sayPedless', 'b'), ('fired', 'b'), ('shotStart', 'v'), ('shotEnd', 'v'), ('sightChecked', 'b'),
           ('sightFrom', 'v'), ('sightTo', 'v'), ('rands', 'i')]


def fmt(kind, value):
    if kind == 'f':
        return f'{bits(value):08x}'
    if kind == 'v':
        return ' '.join(f'{bits(c):08x}' for c in value)
    return str(int(value) & 0xFFFFFFFF if kind == 'i' else int(value))


class LightOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.uc.mem_write(UNIT_STUB, b'\xD9\x05' + struct.pack('<I', UNIT_VALUE) + b'\xC3')
        extra = {
            0x6B1880: lambda uc: self.ret(uc, 0, 0),
            0x53FF30: lambda uc: self.ret(uc, int(self.c['horn']), 0),
            0x72DDC0: lambda uc: self.ret(uc, int(self.c['noRain']), 0),
            0x72DD50: lambda uc: self.ret(uc, int(self.c['noPolice']), 0),
            0x56E0D0: lambda uc: self.ret(uc, self.player_vehicle, 0),
            0x56E120: lambda uc: self.ret(uc, self.player_vehicle or self.player_ped, 0),
            0x56E210: lambda uc: self.ret(uc, self.player_ped, 0),
            0x56E230: lambda uc: self.ret(uc, self.wanted, 0),
            0x5073C0: lambda uc: self.record(uc, 'say', 0x20),
            0x56A490: self.sight,
            0x821B1E: self.rand,
            0x73AF00: self.fire,
            0x506F40: lambda uc: self.record(uc, 'report', 0xC),
            0x41BD90: self.unit,
        }
        for address, handler in extra.items():
            fresh = address not in self.stubs
            self.stubs[address] = handler
            if fresh:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    def sight(self, uc):
        self.sight_args = (self.read(self.arg(uc, 0), '<3f'), self.read(self.arg(uc, 1), '<3f'))
        if (self.arg(uc, 2), self.arg(uc, 3), self.arg(uc, 4)) != (1, 0, 0):
            raise RuntimeError('unexpected line of sight flags')
        self.ret(uc, int(self.c['lineOfSight']), 0)

    def rand(self, uc):
        values = (self.c['rand0'], self.c['rand1'], self.c['rand2'])
        if self.rands >= 3:
            raise RuntimeError('more than 3 rand calls')
        value = values[self.rands]
        self.rands += 1
        self.ret(uc, value, 0)

    def fire(self, uc):
        if self.arg(uc, 2) != 0x14:
            raise RuntimeError('unexpected FireOneInstantHitRound damage')
        self.shot = (self.read(self.arg(uc, 0), '<3f'), self.read(self.arg(uc, 1), '<3f'))
        self.ret(uc, 0, 0)

    def unit(self, uc):
        if (self.arg(uc, 0, '<f'), self.arg(uc, 1, '<f')) != (0.0, 1.0):
            raise RuntimeError('unexpected GetRandomNumberInRange range')
        self.write(UNIT_VALUE, '<f', self.c['unit'])
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EIP, UNIT_STUB)

    def entity(self, position, speed):
        e = self.alloc(0x600)
        m = self.alloc(0x48)
        self.write(m, '<3f', 1.0, 0.0, 0.0)
        self.write(m + 0x10, '<3f', 0.0, 1.0, 0.0)
        self.write(m + 0x20, '<3f', 0.0, 0.0, 1.0)
        self.write(m + 0x30, '<3f', *position)
        self.write(e + 0x14, '<I', m)
        self.write(e + 0x44, '<3f', *speed)
        return e

    def step(self, c, state):
        self.c = c
        self.top, self.events = HEAP, {}
        self.rands, self.shot, self.sight_args = 0, None, None
        heli = self.alloc(0xA40)
        m = self.alloc(0x48)
        for offset, name in ((0, 'right'), (0x10, 'forward'), (0x20, 'up'), (0x30, 'position')):
            self.write(m + offset, '<3f', *c[name])
        self.write(heli + 0x14, '<I', m)
        self.write(heli + 0x22, '<h', c['model'])
        self.write(heli + 0x36, '<B', 2 | (c['status'] << 3))
        self.write(heli + 0x40, '<I', c['physicalFlags'])
        self.write(heli + 0x44, '<3f', *c['moveSpeed'])
        self.write(heli + 0x3BA, '<B', c['heliType'])
        self.write(heli + 0x428, '<B', 0x10)  # no FxSystem to kill
        if c['hasFollow']:
            self.write(heli + 0x41C, '<I', self.entity(c['followPosition'], c['followSpeed']))
        self.write(heli + 0x988, '<B', 2 if c['followFlag'] else 0)
        for name, kind, offset in STATE:
            v = state[name]
            if kind == 'b':
                self.write(heli + offset, '<B', int(v))
            elif kind == 'f':
                self.write(heli + offset, '<f', v)
            elif kind == 'i':
                self.write(heli + offset, '<I', v & 0xFFFFFFFF)
            else:
                self.write(heli + offset, '<3f', *v)
        self.player_ped = self.entity(c['playerPosition'], c['playerSpeed'])
        self.player_vehicle = 0
        if c['playerVehicleSubType'] != -1:
            self.player_vehicle = self.entity(c['playerPosition'], c['playerSpeed'])
            self.write(self.player_vehicle + 0x594, '<i', c['playerVehicleSubType'])
        player_data = self.alloc(0x40)
        self.wanted = self.alloc(0x40)
        self.write(self.wanted + 0x2C, '<i', c['wantedLevel'])
        self.write(self.wanted + 0x1E, '<B', c['wantedFlags'])
        self.write(player_data, '<I', self.wanted)
        self.write(self.player_ped + 0x480, '<I', player_data)
        self.write(TIME_MS, '<I', c['timeMs'] & 0xFFFFFFFF)
        self.write(PREVIOUS_MS, '<I', c['previousMs'] & 0xFFFFFFFF)
        sp = 0x20F0000 - 0x40
        self.uc.mem_write(sp, struct.pack('<I', RETURN))
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.uc.reg_write(UC_X86_REG_ECX, heli)
        self.uc.emu_start(PROCESS_CONTROL, STOP, count=2_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != STOP:
            raise RuntimeError('did not reach 0x6C77EC')
        after = {}
        for name, kind, offset in STATE:
            if kind == 'b':
                after[name] = self.read(heli + offset, '<B')[0]
            elif kind == 'f':
                after[name] = self.read(heli + offset, '<f')[0]
            elif kind == 'i':
                after[name] = self.read(heli + offset, '<I')[0]
            else:
                after[name] = self.read(heli + offset, '<3f')
        if self.shot and 'report' not in self.events:
            raise RuntimeError('shot without a weapon event')
        outputs = {'sayPedless': 'say' in self.events, 'fired': self.shot is not None,
                   'shotStart': self.shot[0] if self.shot else (0.0, 0.0, 0.0),
                   'shotEnd': self.shot[1] if self.shot else (0.0, 0.0, 0.0),
                   'sightChecked': self.sight_args is not None,
                   'sightFrom': self.sight_args[0] if self.sight_args else (0.0, 0.0, 0.0),
                   'sightTo': self.sight_args[1] if self.sight_args else (0.0, 0.0, 0.0),
                   'rands': self.rands}
        return after, outputs


def rotation(rng):
    h, p, r = rng.uniform(-math.pi, math.pi), rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5)
    ch, sh, cp, sp, cr, sr = math.cos(h), math.sin(h), math.cos(p), math.sin(p), math.cos(r), math.sin(r)
    forward = (-sh * cp, ch * cp, sp)
    right0, up0 = (ch, sh, 0.0), (sh * sp, -ch * sp, cp)
    right = tuple(right0[k] * cr - up0[k] * sr for k in range(3))
    up = tuple(right0[k] * sr + up0[k] * cr for k in range(3))
    return tuple(tuple(f32(c) for c in v) for v in (right, forward, up))


def vec(rng, scale):
    return tuple(f32(rng.uniform(-scale, scale)) for _ in range(3))


def random_case(rng, time_ms, heli_position=None, player_position=None):
    right, forward, up = rotation(rng)
    position = heli_position or (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)),
                                 f32(rng.uniform(20, 150)))
    near = rng.choice([5.0, 20.0, 45.0, 55.0, 70.0])
    player = player_position or (f32(position[0] + rng.uniform(-near, near)),
                                 f32(position[1] + rng.uniform(-near, near)), f32(position[2] - rng.uniform(10, 60)))
    heli_type = rng.choice([0x28, 0x28, 0x28, 0x27, 0x27, 0, 3])
    return {
        'timeMs': time_ms, 'previousMs': (time_ms - rng.choice([20, 33, 50, 1000, 3000])) & 0xFFFFFFFF,
        'horn': rng.random() < 0.15, 'physicalFlags': rng.choice([0, 0, 0, 0, 0x100, 0x20000000, 0x4]),
        'noRain': rng.random() < 0.05, 'heliType': heli_type, 'model': rng.choice([0x1F1, 0x1F1, 0x1E7, 0x1D5]),
        'status': rng.choice([0, 0, 4]), 'followFlag': rng.random() < 0.7, 'hasFollow': rng.random() < 0.7,
        'followPosition': (f32(position[0] + rng.uniform(-50, 50)), f32(position[1] + rng.uniform(-50, 50)),
                           f32(position[2] - 30)),
        'followSpeed': vec(rng, 0.5), 'right': right, 'forward': forward, 'up': up, 'position': position,
        'moveSpeed': vec(rng, 0.6), 'playerVehicleSubType': rng.choice([-1, -1, -1, 0, 3, 4, 9]),
        'playerPosition': player, 'playerSpeed': vec(rng, 0.4) if rng.random() < 0.6 else (0.0, 0.0, 0.0),
        'wantedLevel': rng.choice([0, 1, 2, 3, 4, 5, 6, 6, 6]), 'wantedFlags': rng.choice([0, 0, 0, 0, 1, 4, 8]),
        'noPolice': rng.random() < 0.1, 'lineOfSight': rng.random() < 0.8,
        'rand0': rng.randrange(0x8000), 'rand1': rng.randrange(0x8000), 'rand2': rng.randrange(0x8000),
        'unit': f32(rng.random()),
    }


def random_state(rng, case):
    t = case['timeMs']
    p = case['playerPosition']
    spread = rng.choice([0.5, 3.0, 30.0])
    return {
        'enabled': int(rng.random() < 0.5), 'intensity': f32(rng.choice([0.0, 1.0, rng.random()])),
        **{f'historyX{i}': f32(p[0] + rng.uniform(-spread, spread)) for i in range(6)},
        **{f'historyY{i}': f32(p[1] + rng.uniform(-spread, spread)) for i in range(6)},
        'historyTime': (t - rng.choice([0, 500, 999, 1000, 1001, 1999, 2500, 7000])) & 0xFFFFFFFF,
        'target': vec(rng, 100), 'lastSightTime': (t - rng.choice([0, 1000, 2100, 3600, 5100, 10100, 20000])) & 0xFFFFFFFF,
        'nextShotTime': (t + rng.choice([-500, -1, 0, 1, 300])) & 0xFFFFFFFF,
        'closeTime': (t + rng.choice([-1, 0, 1, 2000])) & 0xFFFFFFFF,
    }


def line(case, before, after, outputs):
    def join(spec, values):
        return ' '.join(fmt(kind, values[name]) for name, kind in spec)
    state = [(n, k) for n, k, _ in STATE]
    return f'step {join(INPUTS, case)} | {join(state, before)} | {join(state, after)} | {join(OUTPUTS, outputs)}\n'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261124)
    parser.add_argument('--random', type=int, default=6000)
    parser.add_argument('--sequences', type=int, default=30)
    parser.add_argument('--steps', type=int, default=400)
    args = parser.parse_args()
    oracle = LightOracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    count = 0
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# heli searchlight oracle: exe sha256 {EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        for _ in range(args.random):
            case = random_case(rng, rng.randrange(1 << 31))
            before = random_state(rng, case)
            after, outputs = oracle.step(case, before)
            out.write(line(case, before, after, outputs))
            count += 1
        # A police helicopter hovering over a wanted player who walks about: the history fills,
        # the light follows a second or two behind, the gunner waits and fires.
        for _ in range(args.sequences):
            time_ms = rng.randrange(1 << 30)
            heli = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(40, 90)))
            player = [f32(heli[0] + rng.uniform(-30, 30)), f32(heli[1] + rng.uniform(-30, 30)), f32(heli[2] - 40)]
            speed = rng.choice([0.0, 0.01, 0.03, 0.15])
            walk = (f32(rng.uniform(-speed, speed)), f32(rng.uniform(-speed, speed)), 0.0)
            state = None
            for _ in range(args.steps):
                time_ms += rng.choice([33, 33, 20, 50])
                player = [f32(player[0] + walk[0]), f32(player[1] + walk[1]), player[2]]
                case = random_case(rng, time_ms, heli, tuple(player))
                case.update({'heliType': 0x28, 'physicalFlags': 0, 'noRain': False, 'playerVehicleSubType': -1,
                             'playerSpeed': walk, 'wantedFlags': 0, 'previousMs': (time_ms - 33) & 0xFFFFFFFF})
                if state is None:
                    state = random_state(rng, case)
                    state['historyTime'] = time_ms
                after, outputs = oracle.step(case, state)
                out.write(line(case, state, after, outputs))
                count += 1
                state = after
    print(f'heli searchlight oracle: {count} steps -> {args.fixture}')


if __name__ == '__main__':
    main()

"""Run the 1.0 US blood and shadow-list code in Unicorn and write a fixture for
tests/blood_comparison.cpp (docs/notes/blood.ru.md).

Executes as original code:
- Fx_c::AddBlood (0x49EB00) with the real FxPrtMult_c constructor and CShadows::AddPermanentShadow;
  CLocalisation::Blood, rand and FxSystem_c::AddParticle are stubs (AddParticle records its
  arguments and takes one rand, as the real one does first);
- CShadows::AddPermanentShadow (0x706F60) on a list of 48 filled at random;
- CShadows::UpdatePermanentShadows (0x70C950) with the real CShadows::StoreStaticShadow;
- CShadows::StoreStaticShadow (0x70BA00) on a static list filled at random, and
  CShadows::UpdateStaticShadows (0x707F40) after it.
CShadows::GeneratePolysForStaticShadow is a stub that gives the slot a poly bunch or none from the
case's sequence; CStaticShadow::Free runs as original code. The camera is TheCamera's matrix-less
position (0xB6F02C). Only generated data is written; no executable bytes are stored.
Needs unicorn and capstone.

Usage: python tools/prepare_blood_oracle.py <gta_sa.exe> <fixture.txt> [--seed N]
"""
import argparse
from pathlib import Path
import random
import struct

import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f, RETURN, STACK, HEAP
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP, UC_X86_REG_FPCW

ADD_BLOOD = 0x49EB00
ADD_PERMANENT = 0x706F60
UPDATE_PERMANENT = 0x70C950
STORE_STATIC = 0x70BA00
UPDATE_STATIC = 0x707F40
FX = 0xA9AE00
TIME = 0xB7CB84
FRAME = 0xB7CB4C
CAMERA_MATRIX = 0xB6F03C
CAMERA_POSITION = 0xB6F02C
BLOOD_TEXTURE = 0xC40400
PERMANENT = 0xC4AC30   # 48 * 0x38
STATIC = 0xC4A030      # 48 * 0x40
POOL_FREE = 0xC403D8
TEXTURE = 0x00ABCDEF   # gpBloodPoolTex's value; the port's shadow_texture::BloodPool
OTHER_TEXTURE = 0x00111111

PERMANENT_FMT = '<3f6fIIIhBBBB'
STATIC_FMT = '<III3f6fIhBBBBBxB'


class Oracle(base.Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        handlers = {
            0x56D230: lambda uc: self.ret(uc, int(self.case['blood']), 0),   # CLocalisation::Blood
            0x821B1E: self.rand,
            0x4AA440: self.add_particle,
            0x70B730: self.generate_polys,
        }
        for address, handler in handlers.items():
            if address not in self.stubs:
                self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)
            self.stubs[address] = handler
        self.uc.mem_map(0x6000000, 0x400000)

    def rand(self, uc):
        value = self.rng.randrange(0x8000)
        self.rands.append(value)
        self.ret(uc, value, 0)

    def add_particle(self, uc):
        pos = self.read(self.arg(uc, 0), '<3f')
        vel = self.read(self.arg(uc, 1), '<3f')
        mult = self.read(self.arg(uc, 3), '<7f')
        since, rot, bright, light = (self.arg(uc, i, '<f') for i in (2, 4, 5, 6))
        local = self.arg(uc, 7) & 0xFF
        self.particles.append(' '.join(fmt_f(v) for v in (*pos, *vel, since, *mult, rot, bright, light)) + f' {local}')
        value = self.rng.randrange(0x8000)
        self.rands.append(value)
        self.ret(uc, 0, 0x20)

    def generate_polys(self, uc):
        slot = self.arg(uc, 0) & 0xFFFF
        give = self.polys[self.poly_index] if self.poly_index < len(self.polys) else True
        self.poly_index += 1
        self.poly_calls.append(f'{slot}:{int(give)}')
        if give:
            self.write(STATIC + slot * 0x40 + 4, '<I', self.bunch())
        self.ret(uc, 0, 0)

    def bunch(self):
        address = self.next_bunch
        self.uc.mem_write(address, bytes(0x60))
        self.next_bunch += 0x60
        return address

    # --- lists ---------------------------------------------------------------------------------

    def write_permanent(self, slots):
        self.uc.mem_write(PERMANENT, bytes(48 * 0x38))
        for i, s in slots.items():
            self.write(PERMANENT + i * 0x38, PERMANENT_FMT, *s)

    def read_permanent(self):
        return [self.read(PERMANENT + i * 0x38, PERMANENT_FMT) for i in range(48)]

    def write_static(self, slots):
        self.uc.mem_write(STATIC, bytes(48 * 0x40))
        for i, s in slots.items():
            values = list(s)
            if values[1]:
                values[1] = self.bunch()
            self.write(STATIC + i * 0x40, STATIC_FMT, *values)

    def read_static(self):
        return [self.read(STATIC + i * 0x40, STATIC_FMT) for i in range(48)]

    def begin(self, case):
        self.case, self.top = case, HEAP
        self.rng = random.Random(case['seed'])
        self.rands, self.particles, self.poly_calls = [], [], []
        self.polys, self.poly_index = case.get('polys', []), 0
        self.next_bunch = 0x6000000
        self.write(TIME, '<I', case['time'])
        self.write(FRAME, '<I', 1)  # UpdatePermanentShadows' petrol part runs when the counter & 3 == 0
        self.write(CAMERA_MATRIX, '<I', 0)
        self.write(CAMERA_POSITION, '<3f', *case['camera'])
        self.write(BLOOD_TEXTURE, '<I', TEXTURE)
        self.write(POOL_FREE, '<I', 0)

    def call(self, address, args, ecx=0):
        data = b''.join(struct.pack('<f', v) if isinstance(v, float) else struct.pack('<I', v & 0xFFFFFFFF)
                        for v in args)
        self.uc.mem_write(STACK, struct.pack('<I', RETURN) + data)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, RETURN, count=5_000_000)


def fmt_permanent(i, s):
    x, y, z, fx, fy, sx, sy, zd, sc, ct, lt, tex, inten, typ, r, g, b = s
    return (f'{i} ' + ' '.join(fmt_f(v) for v in (x, y, z, fx, fy, sx, sy, zd, sc)) +
            f' {ct} {lt} {tex} {inten} {typ} {r} {g} {b}')


def fmt_static(i, s):
    ident, polys, time, x, y, z, fx, fy, sx, sy, zd, sc, tex, inten, typ, r, g, b, rendered, temporary = s
    return (f'{i} {ident} {int(polys != 0)} {time} ' + ' '.join(fmt_f(v) for v in (x, y, z, fx, fy, sx, sy, zd, sc)) +
            f' {tex} {inten} {typ} {r} {g} {b} {rendered} {temporary}')


def changed(before, after, fmt, compare=None):
    out = []
    for i, (a, b) in enumerate(zip(before, after)):
        if (compare or (lambda u, v: u != v))(a, b):
            out.append(fmt(i, b))
    return out


def static_differs(a, b):
    # The poly bunch's address is the emulator's: compare whether there is one.
    return a[:1] + (a[1] != 0,) + a[2:] != b[:1] + (b[1] != 0,) + b[2:]


def random_float(rng, choices):
    return f32(rng.choice(choices) if rng.random() < 0.5 else rng.uniform(min(choices), max(choices)))


def random_permanent(rng, time, full):
    slots = {}
    count = 48 if full else rng.randrange(0, 6)
    indices = list(range(48)) if full else rng.sample(range(48), count)
    for i in indices:
        size = random_float(rng, [0.1, 0.2, 0.45, 0.5, 0.6, 0.75000006])
        side = random_float(rng, [-0.1, -0.2, -0.5, -0.75000006, 0.6])
        slots[i] = (*[f32(rng.uniform(-20, 20)) for _ in range(2)], f32(rng.uniform(0, 20)),
                    size, f32(rng.choice([0.0, 0.0, 0.3])), f32(rng.choice([0.0, 0.0, -0.2])), side,
                    f32(4.0), f32(1.0), (time - rng.choice([1000, 1000, rng.randrange(0, 60000)])) & 0xFFFFFFFF,
                    rng.choice([2000, 4000, 8000, 10000, 40000, rng.randrange(1, 50000)]),
                    rng.choice([TEXTURE, OTHER_TEXTURE]), rng.choice([255, 200, 100]),
                    rng.choice([1, 1, 1, 2, 3]), rng.choice([200, 255, 0]), rng.choice([0, 100]), rng.choice([0, 50]))
    return slots


def random_static(rng, time):
    slots = {}
    for i in rng.sample(range(48), rng.choice([0, 3, 10, 48])):
        ident = rng.choice([PERMANENT + rng.randrange(48) * 0x38, 0x7000 + rng.randrange(8), 0x9000 + i])
        slots[i] = (ident, int(rng.random() < 0.85), (time - rng.randrange(0, 9000)) & 0xFFFFFFFF,
                    f32(rng.uniform(-20, 20)), f32(rng.uniform(-20, 20)), f32(rng.uniform(0, 10)),
                    f32(rng.choice([0.1, 0.45, 0.75])), 0.0, 0.0, f32(rng.choice([-0.1, -0.45, -0.75])),
                    f32(4.0), f32(1.0), rng.choice([TEXTURE, OTHER_TEXTURE]), rng.choice([255, 120]), 1, 200, 0, 0,
                    rng.randrange(2), rng.randrange(2))
    return slots


def random_camera(rng):
    return tuple(f32(v) for v in (rng.choice([0.0, rng.uniform(-60, 60)]), rng.choice([0.0, rng.uniform(-60, 60)]),
                                  rng.uniform(0, 20)))


def run_blood(oracle, rng, index):
    time = rng.randrange(1 << 32)
    case = {'seed': index, 'time': time, 'camera': random_camera(rng), 'blood': rng.random() < 0.9}
    oracle.begin(case)
    permanent = random_permanent(rng, time, rng.random() < 0.3)
    oracle.write_permanent(permanent)
    pools = rng.choice([0, 1, 4, 7, rng.randrange(1 << 32)])
    oracle.write(FX + 0x50, '<I', pools)
    point = tuple(f32(rng.uniform(-30, 30)) if rng.random() < 0.8 else f32(rng.uniform(-5, 5)) for _ in range(3))
    direction = tuple(f32(v) for v in rng.choice([(0.0, 0.0, 2.0), (0.0, 0.0, 0.0),
                                                  (rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))]))
    count = rng.choice([0, 1, 8, 16, rng.randrange(0, 20)])
    brightness = f32(rng.choice([0.0, 0.3, 0.6, 1.0, rng.uniform(0, 1.5)]))
    point_at, dir_at = HEAP + 0x1000, HEAP + 0x1010
    oracle.write(point_at, '<3f', *point)
    oracle.write(dir_at, '<3f', *direction)
    before = oracle.read_permanent()
    oracle.call(ADD_BLOOD, [point_at, dir_at, count, brightness], ecx=FX)
    after = oracle.read_permanent()
    pools_after, = oracle.read(FX + 0x50, '<I')
    head = (f"blood {time} {' '.join(fmt_f(v) for v in case['camera'])} {int(case['blood'])} {pools} "
            f"{' '.join(fmt_f(v) for v in point)} {' '.join(fmt_f(v) for v in direction)} {count} {fmt_f(brightness)}")
    return (head + ' | ' + ' ; '.join(fmt_permanent(i, s) for i, s in sorted(permanent.items())) +
            ' | ' + ' '.join(str(r) for r in oracle.rands) +
            ' = ' + str(pools_after) + ' | ' + ' ; '.join(oracle.particles) +
            ' | ' + ' ; '.join(changed(before, after, fmt_permanent)))


def run_add(oracle, rng, index):
    time = rng.randrange(1 << 32)
    case = {'seed': index, 'time': time, 'camera': (0.0, 0.0, 0.0), 'blood': True}
    oracle.begin(case)
    permanent = random_permanent(rng, time, rng.random() < 0.7)
    oracle.write_permanent(permanent)
    position = tuple(f32(rng.uniform(-20, 20)) for _ in range(3))
    at = HEAP + 0x1000
    oracle.write(at, '<3f', *position)
    size = random_float(rng, [0.1, 0.2, 0.75000006, 0.4])
    args = [rng.choice([1, 2, 3]), rng.choice([TEXTURE, OTHER_TEXTURE]), at, size, 0.0, 0.0, f32(-size),
            rng.choice([255, 200]), rng.choice([200, 0]), 0, rng.choice([0, 30]), f32(4.0),
            rng.choice([40000, 2000 + rng.randrange(0x1000), 8000 + rng.randrange(0x1000)]), f32(1.0)]
    before = oracle.read_permanent()
    oracle.call(ADD_PERMANENT, args)
    after = oracle.read_permanent()
    shown = [a if not isinstance(a, float) else fmt_f(a) for a in args]
    shown[2] = ' '.join(fmt_f(v) for v in position)
    return (f'add {time} ' + ' '.join(str(a) for a in shown) + ' | ' +
            ' ; '.join(fmt_permanent(i, s) for i, s in sorted(permanent.items())) +
            ' = ' + ' ; '.join(changed(before, after, fmt_permanent)))


def run_update(oracle, rng, index):
    time = rng.randrange(1 << 32)
    camera = random_camera(rng)
    polys = [rng.random() < 0.85 for _ in range(48)]
    case = {'seed': index, 'time': time, 'camera': camera, 'blood': True, 'polys': polys}
    oracle.begin(case)
    permanent = random_permanent(rng, time, rng.random() < 0.5)
    oracle.write_permanent(permanent)
    static = random_static(rng, time) if rng.random() < 0.5 else {}
    oracle.write_static(static)
    before_p, before_s = oracle.read_permanent(), oracle.read_static()
    oracle.call(UPDATE_PERMANENT, [])
    after_p, after_s = oracle.read_permanent(), oracle.read_static()
    return (f"update {time} {' '.join(fmt_f(v) for v in camera)} {''.join(str(int(p)) for p in polys)} | " +
            ' ; '.join(fmt_permanent(i, s) for i, s in sorted(permanent.items())) + ' | ' +
            ' ; '.join(fmt_static(i, s) for i, s in sorted(static.items())) +
            ' = ' + ' '.join(oracle.poly_calls) + ' | ' + ' ; '.join(changed(before_p, after_p, fmt_permanent)) +
            ' | ' + ' ; '.join(changed(before_s, after_s, fmt_static, static_differs)))


def run_store(oracle, rng, index):
    time = rng.randrange(1 << 32)
    camera = random_camera(rng)
    polys = [rng.random() < 0.8 for _ in range(4)]
    case = {'seed': index, 'time': time, 'camera': camera, 'blood': True, 'polys': polys}
    oracle.begin(case)
    static = random_static(rng, time)
    oracle.write_static(static)
    used = [s for s in static.values() if s[1]]
    if used and rng.random() < 0.6:
        s = rng.choice(used)
        ident = s[0]
        nudge = rng.choice([0.0, 0.01, 0.04, 0.06, 1.0])
        position = (f32(s[3] + nudge), f32(s[4] - rng.choice([0.0, nudge])), f32(s[5] + rng.choice([0.0, 1.0, 3.0])))
        front = (s[6], s[7], s[8], s[9]) if rng.random() < 0.5 else rng.choice([
            (f32(rng.choice([0.1, 0.45, 0.3])), 0.0, 0.0, f32(-0.3)), (s[6], f32(0.2), s[8], s[9]),
            (s[6], s[7], f32(0.2), s[9]), (s[6], s[7], s[8], f32(-0.2))])
    else:
        ident = rng.choice([0x7000 + rng.randrange(8), 0x8000 + rng.randrange(100)])
        position = tuple(f32(rng.uniform(-50, 50)) if k < 2 else f32(rng.uniform(0, 10)) for k in range(3))
        front = (f32(rng.choice([0.1, 0.45, 0.75])), 0.0, 0.0, f32(rng.choice([-0.1, -0.45, -0.75])))
    at = HEAP + 0x1000
    oracle.write(at, '<3f', *position)
    draw = f32(rng.choice([40.0, 40.0, 0.0, 15.0]))
    up = f32(rng.choice([0.0, 0.0, 0.03, 2.0]))
    args = [ident, rng.choice([1, 2]), rng.choice([TEXTURE, OTHER_TEXTURE]), at, *front, rng.choice([255, 120, 300]),
            rng.choice([200, 255]), rng.choice([0, 10]), rng.choice([0, 20]), f32(4.0), f32(rng.choice([1.0, 0.5])),
            draw, rng.randrange(2), up]
    before = oracle.read_static()
    oracle.call(STORE_STATIC, args)
    result = oracle.uc.reg_read(base.UC_X86_REG_EAX) & 0xFF
    update_time = 0
    if rng.random() < 0.5:
        update_time = (time + rng.choice([0, 100, 5001, 6000])) & 0xFFFFFFFF
        oracle.write(TIME, '<I', update_time)
        oracle.call(UPDATE_STATIC, [])
    after = oracle.read_static()
    shown = [fmt_f(a) if isinstance(a, float) else str(a) for a in args]
    shown[3] = ' '.join(fmt_f(v) for v in position)
    return (f"store {time} {' '.join(fmt_f(v) for v in camera)} {''.join(str(int(p)) for p in polys)} {update_time} "
            + ' '.join(shown) + ' | ' + ' ; '.join(fmt_static(i, s) for i, s in sorted(static.items())) +
            f' = {result} ' + ' '.join(oracle.poly_calls) + ' | ' +
            ' ; '.join(changed(before, after, fmt_static, static_differs)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261116)
    parser.add_argument('--cases', type=int, default=2000)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# blood oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        index = 0
        for run in (run_blood, run_add, run_update, run_store):
            for _ in range(args.cases):
                out.write(run(oracle, rng, index) + '\n')
                index += 1
    print(f'blood oracle: {4 * args.cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()

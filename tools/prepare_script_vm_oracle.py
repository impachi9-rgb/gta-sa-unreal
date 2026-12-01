"""Run generated mission scripts through the 1.0 US script VM in Unicorn.

Usage: python tools/prepare_script_vm_oracle.py <gta_sa.exe> <fixture> [--count N] [--upstream DIR]

Each scenario is a random SCM program of control-flow, variable, maths, timer and text-label
commands (with arrays, ANDOR chains, NOT flags, GOSUB, SWITCH, START_NEW_SCRIPT and
TERMINATE_THIS_SCRIPT). The executable's own CTheScripts::Process (0x46A000) runs it frame by
frame over the real CRunningScript::Process (0x469F00), the 27 command handlers and the
parameter readers. Substituted: the per-frame work Process does before and after the scripts
(UpsideDownCars 0x4655E0, StuckCars 0x465680, MissionCleanUp 0x4652D0, DrawScriptSpheres
0x4810E0, ProcessAllSearchLights 0x4939F0, ProcessWaitingForScriptBrainArray 0x46CF00 and
CLoadingScreen::NewChunkLoaded 0x590D00) return at once and the ped pool is empty.

The fixture holds each program, the frame times and steps, and after every frame a 64-bit
FNV-1a digest of the script state (tests/ScriptVmState.h defines the layout). It is derived
data and stays in the build directory.
"""
import argparse
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, identity, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

SOURCES = {
    'Scripts/RunningScript.cpp': 'b5e916d500a0f7dc3d53255c7d215020a9adb37fd7528dfc9b07234b3adc18ef',
    'Scripts/TheScripts.cpp': '2163a438514bc95414cbb37790535c3e27170bd72420caf734476f5cabde4503',
}

SCRIPT_SPACE = 0xA49960
SCRIPTS = 0xA8B430
SCRIPT_SIZE = 0xE0
ACTIVE, IDLE = 0xA8B42C, 0xA8B428
PARAMS = 0xA43C78
MISSION_LOCALS = 0xA48960
SWITCH_TABLE, SWITCH_COUNT, SWITCH_STILL, SWITCH_VALUE, SWITCH_HAS_DEFAULT, SWITCH_DEFAULT = (
    0xA43CF8, 0xA43F50, 0xA43F60, 0xA43F5C, 0xA43F58, 0xA43F54)
COMMANDS_EXECUTED, SCRIPTS_UPDATED = 0xA447F4, 0xA447F8
TIME_MS, TIME_STEP, TIME_STEP_NON_CLIPPED = 0xB7CB84, 0xB7CB5C, 0xB7CB58
PED_POOL = 0xB74490
SCRATCH = 0x6000000
CRT_RAND = 0x821B1E
STUBS = [0x4655E0, 0x465680, 0x4652D0, 0x4810E0, 0x4939F0, 0x46CF00, 0x590D00]
STATE_SPACE = 0x3000
CODE = 0x1000

# Variable pools: separate integer, float, index and string areas so that random maths never
# turns an array index into an out-of-range one.
G_INT = list(range(8, 200, 4))
G_FLOAT = list(range(200, 400, 4))
G_INDEX = [400, 404, 408, 412]
G_INT_ARRAY, G_FLOAT_ARRAY = 420, 452
G_STRING = 500
L_INT = list(range(0, 6))
L_FLOAT = list(range(6, 12))
L_INDEX = [12, 13]
L_ARRAY = 14
L_STRING = 22


class Asm:
    def __init__(self, origin):
        self.origin = origin
        self.out = bytearray()
        self.fixups = []

    def here(self):
        return self.origin + len(self.out)

    def op(self, opcode, negate=False):
        self.out += struct.pack('<H', opcode | (0x8000 if negate else 0))

    def raw(self, data):
        self.out += data

    def label(self, name):
        self.out += b'\x01'
        self.fixups.append((len(self.out), name))
        self.out += b'\0\0\0\0'

    def resolve(self, labels):
        for at, name in self.fixups:
            self.out[at:at + 4] = struct.pack('<i', labels[name])


class Gen:
    def __init__(self, rng):
        self.r = rng

    def i8(self, v): return struct.pack('<Bb', 4, v)
    def i16(self, v): return struct.pack('<Bh', 5, v)
    def i32(self, v): return struct.pack('<Bi', 1, v)
    def f(self, v): return struct.pack('<Bf', 6, v)
    def g(self, o): return struct.pack('<BH', 2, o)
    def l(self, i): return struct.pack('<BH', 3, i)

    def array(self, kind, base, size=8, elem=0):
        r = self.r
        if r.random() < 0.5:
            return struct.pack('<BHHBB', kind, base, r.choice(G_INDEX), size, elem | 0x80)
        return struct.pack('<BHHBB', kind, base, r.choice(L_INDEX), size, elem)

    def int_value(self):
        r = self.r
        v = r.choice([r.randint(-128, 127), r.randint(-30000, 30000), r.randint(-100000, 100000),
                      r.choice([0, 1, -1, 0x7FFFFFFF, -0x80000000])])
        if -128 <= v <= 127 and r.random() < 0.6:
            return self.i8(v)
        if -32768 <= v <= 32767 and r.random() < 0.6:
            return self.i16(v)
        return self.i32(v)

    def float_value(self):
        r = self.r
        return self.f(r.choice([r.uniform(-1000, 1000), r.uniform(-2, 2), float(r.randint(-50, 50)), 0.0, -0.0]))

    def int_var(self):
        r = self.r
        k = r.random()
        if k < 0.45:
            return self.g(r.choice(G_INT))
        if k < 0.8:
            return self.l(r.choice(L_INT))
        if k < 0.9:
            return self.array(7, G_INT_ARRAY)
        return self.array(8, L_ARRAY)

    def float_var(self):
        r = self.r
        k = r.random()
        if k < 0.45:
            return self.g(r.choice(G_FLOAT))
        if k < 0.85:
            return self.l(r.choice(L_FLOAT))
        return self.array(7, G_FLOAT_ARRAY)

    def int_param(self):
        return self.int_value() if self.r.random() < 0.5 else self.int_var()

    def float_param(self):
        return self.float_value() if self.r.random() < 0.5 else self.float_var()

    def text(self, size):
        # A 16-byte label read from an 8-byte source copies stale bytes of the handler's stack
        # buffer when the source has no NUL (ReadTextLabelFromScript fills only 8 bytes and the
        # strncpy goes on): not reproducible, so such sources keep a NUL or are not used.
        r = self.r
        word = ''.join(r.choice('ABCDEFGHIJabc_0123') for _ in range(r.randint(0, size)))
        k = r.random()
        if k < 0.3:
            return bytes([9]) + word.encode()[:8 if size == 8 else 7].ljust(8, b'\0')
        if k < 0.6:
            return bytes([14, len(word)]) + word.encode()
        if k < 0.75:
            return bytes([15]) + word.encode()[:16].ljust(16, b'\0')
        if size == 16:
            return bytes([14, len(word)]) + word.encode()
        return self.string_var(size)

    def string_var(self, size):
        r = self.r
        if r.random() < 0.6:
            return struct.pack('<BH', 10 if size == 8 else 16, G_STRING + 8 * r.randint(0, 6))
        return struct.pack('<BH', 11 if size == 8 else 17, L_STRING + 2 * r.randint(0, 2))

    def instruction(self, a, names, allow_flow=True):
        """One random instruction (or a short sequence) into a."""
        r = self.r
        k = r.random()
        if k < 0.18:
            # var = value, var op= value
            op = r.choice([0x04, 0x06, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12, 0x14, 0x16])
            is_float = r.random() < 0.5
            a.op(op + (1 if is_float else 0))
            if is_float:
                a.raw(self.float_var())
                a.raw(self.f(r.choice([2.0, -0.5, 3.0, 0.25])) if op >= 0x14 else self.float_param())
            else:
                a.raw(self.int_var())
                a.raw(self.i8(r.choice([2, 3, -7, 5])) if op >= 0x14 else self.int_param())
        elif k < 0.3:
            op = r.randrange(0x58, 0x70)
            a.op(op)
            if op % 2 == 0:
                a.raw(self.int_var()); a.raw(self.int_var())
            else:
                a.raw(self.float_var()); a.raw(self.float_var())
        elif k < 0.36:
            op = r.randrange(0x78, 0x84)
            a.op(op)
            a.raw(self.float_var())
            k2 = op - (0x7E if op >= 0x7E else 0x78)
            a.raw(self.float_param() if k2 < 2 else self.float_var())
        elif k < 0.44:
            op = r.randrange(0x84, 0x94)
            a.op(op)
            if op < 0x8C:
                both = self.int_var if r.random() < 0.5 else self.float_var
                a.raw(both()); a.raw(both())
            elif op % 2 == 0:
                a.raw(self.int_var()); a.raw(self.float_var())
            else:
                a.raw(self.float_var()); a.raw(self.int_var())
        elif k < 0.46:
            # GENERATE_RANDOM_FLOAT_IN_RANGE / GENERATE_RANDOM_INT_IN_RANGE through the CRT rand
            # stub, with ranges wide enough to overflow the float form and the int conversion.
            if r.random() < 0.5:
                a.op(0x0208)
                wide = lambda: self.f(r.choice([3e38, -3e38, 1e30, -1e-30]))
                a.raw(wide() if r.random() < 0.15 else self.float_param())
                a.raw(wide() if r.random() < 0.15 else self.float_param())
                a.raw(self.float_var())
            else:
                a.op(0x0209)
                a.raw(self.int_param())
                a.raw(self.int_param())
                a.raw(self.int_var())
        elif k < 0.48:
            op = r.randrange(0x94, 0x98)
            a.op(op)
            a.raw(self.int_var() if op < 0x96 else self.float_var())
        elif k < 0.54:
            op = r.choice([0x05A9, 0x05AA, 0x06D1, 0x06D2])
            size = 8 if op < 0x06D1 else 16
            a.op(op)
            a.raw(self.string_var(size))
            a.raw(self.text(size))
        elif k < 0.56:
            a.op(0x03A4)
            a.raw(self.text(8) if r.random() < 0.7 else bytes([9]) + b'MAINLOOP')
        elif k < 0.58:
            a.op(0x0000)
        elif k < 0.6:
            # Index variables only take 0..7.
            if r.random() < 0.5:
                a.op(0x0004); a.raw(self.g(r.choice(G_INDEX)))
            else:
                a.op(0x0006); a.raw(self.l(r.choice(L_INDEX)))
            a.raw(self.i8(r.randint(0, 7)))
        elif allow_flow and k < 0.82:
            self.condition(a, names)
        elif allow_flow and k < 0.88 and names.get('subs'):
            a.op(0x0050)
            a.label(r.choice(names['subs']))
        elif allow_flow and k < 0.92:
            self.switch(a, names)
        elif k < 0.97:
            a.op(0x0001)
            a.raw(self.i8(r.randint(0, 60)) if r.random() < 0.7 else self.int_var())
        else:
            a.op(0x003D)  # no case in the executable: the frame ends

    def condition(self, a, names):
        r = self.r
        n = r.choice([1, 1, 2, 3])
        kind = r.choice(['and', 'or']) if n > 1 else 'single'
        a.op(0x00D6)
        a.raw(self.i8(0 if n == 1 else (n - 1 if kind == 'and' else 20 + n - 1)))
        for _ in range(n):
            op = r.choice(list(range(0x18, 0x3D)) + list(range(0x42, 0x47)) + [0x05AD, 0x05AE])
            a.op(op, r.random() < 0.3)
            if op in (0x05AD, 0x05AE):
                a.raw(self.string_var(8)); a.raw(self.text(8))
                continue
            if op <= 0x37:
                kk = (op - (0x18 if op <= 0x27 else 0x28))
                is_float, j = kk >= 8, kk % 8
            elif op <= 0x3C:
                is_float, j = False, 0 if op <= 0x39 else 4
            else:
                is_float, j = True, 0 if op <= 0x43 else 4
            var = self.float_var if is_float else self.int_var
            par = self.float_param if is_float else self.int_param
            if j < 2:
                a.raw(var()); a.raw(par())
            elif j < 4:
                a.raw(par()); a.raw(var())
            else:
                a.raw(var()); a.raw(var())
        a.op(0x004D)
        a.label(names['next']())

    def switch(self, a, names):
        r = self.r
        cases = sorted(r.sample(range(-20, 40), r.randint(1, 12)))
        a.op(0x0871)
        # A literal half the time: the first and the last case (the two ends UseSwitchJumpTable
        # tests after its search), any case, or a value between or outside them.
        literal = r.choice([cases[0], cases[-1], r.choice(cases), r.randint(-25, 45)])
        a.raw(self.int_var() if r.random() < 0.5 else self.i8(literal))
        a.raw(self.i8(len(cases)))
        has_default = r.random() < 0.6
        a.raw(self.i8(1 if has_default else 0))
        a.label(names['next']())
        entries = [(c, names['next']()) for c in cases]
        chunks = [entries[:7]] + [entries[7 + 9 * k:7 + 9 * (k + 1)] for k in range((max(0, len(entries) - 7) + 8) // 9)]
        for index, chunk in enumerate(chunks):
            if index:
                a.op(0x0872)
            width = 7 if index == 0 else 9
            for c, target in chunk:
                a.raw(self.i8(c)); a.label(target)
            for _ in range(width - len(chunk)):
                a.raw(self.i8(-1)); a.raw(self.i8(0))


def program(rng):
    """Main loop, children and subroutines with forward-only jumps inside each body."""
    g = Gen(rng)
    a = Asm(CODE)
    labels = {}
    pending = []
    counter = [0]

    def fresh():
        counter[0] += 1
        name = f'f{counter[0]}'
        pending.append(name)
        return name

    def place_pending(names_at):
        # Labels created so far point to this boundary or a later one.
        for name in list(pending):
            if rng.random() < 0.5 or names_at:
                labels[name] = a.here()
                pending.remove(name)

    subs = [f'sub{k}' for k in range(rng.randint(0, 3))]
    children = [f'child{k}' for k in range(rng.randint(0, 3))]
    names = {'subs': subs, 'next': fresh}

    def body(length, allow_flow=True):
        for _ in range(length):
            place_pending(False)
            g.instruction(a, names, allow_flow)
        place_pending(True)

    # Prologue: index variables, then the children.
    for v in G_INDEX:
        a.op(0x0004); a.raw(g.g(v)); a.raw(g.i8(rng.randint(0, 7)))
    for v in L_INDEX:
        a.op(0x0006); a.raw(g.l(v)); a.raw(g.i8(rng.randint(0, 7)))
    for child in children:
        a.op(0x004F)
        a.label(child)
        for _ in range(rng.randint(0, 5)):
            a.raw(g.int_value() if rng.random() < 0.7 else g.int_var())
        a.raw(b'\0')
    labels['loop'] = a.here()
    body(rng.randint(8, 40))
    a.op(0x0001); a.raw(g.i8(rng.randint(0, 40)))
    a.op(0x0002); a.label('loop')
    for child in children:
        labels[child] = a.here()
        # Children see their arguments in locals 0..4; their own index locals first.
        for v in L_INDEX:
            a.op(0x0006); a.raw(g.l(v)); a.raw(g.i8(rng.randint(0, 7)))
        start = a.here()
        body(rng.randint(3, 15))
        a.op(0x0001); a.raw(g.i8(rng.randint(0, 50)))
        if rng.random() < 0.5:
            a.op(0x004E)
        else:
            a.op(0x0002); a.raw(struct.pack('<Bi', 1, start))
    for sub in subs:
        labels[sub] = a.here()
        names_backup = names['subs']
        names['subs'] = []
        body(rng.randint(1, 8))
        names['subs'] = names_backup
        a.op(0x0051)
    for name in pending:
        labels[name] = a.here()
    a.op(0x0001); a.raw(g.i8(0))
    a.op(0x0002); a.label('loop')
    a.resolve(labels)
    return bytes(a.out)


class ScriptOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(SCRATCH, 0x10000)
        self.uc.mem_map(0, 0x1000)
        for address in STUBS:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_CODE, self.rand, begin=CRT_RAND, end=CRT_RAND)
        self.holdrand = 0

    def rand(self, uc, address, size, user):
        # The MSVC CRT rand() (0x821B1E reads its seed from the thread data): the same LCG
        # the comparison seeds with the scenario number.
        self.holdrand = (self.holdrand * 214013 + 2531011) & 0xFFFFFFFF
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, (self.holdrand >> 16) & 0x7FFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def stub(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, 0)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def reset(self):
        self.uc.mem_write(SCRIPT_SPACE, bytes(269000))
        self.uc.mem_write(MISSION_LOCALS, bytes(4096))
        self.uc.mem_write(PARAMS, bytes(128))
        self.uc.mem_write(SWITCH_TABLE, bytes(75 * 8))
        for address, fmt in [(SWITCH_COUNT, '<H'), (SWITCH_STILL, '<H'), (SWITCH_VALUE, '<i'),
                             (SWITCH_HAS_DEFAULT, '<B'), (SWITCH_DEFAULT, '<i'),
                             (COMMANDS_EXECUTED, '<H'), (SCRIPTS_UPDATED, '<H')]:
            self.write(address, fmt, 0)
        self.uc.mem_write(SCRIPTS, bytes(96 * SCRIPT_SIZE))
        self.write(0xA43088, '<B', 0)   # CReplay::Mode
        self.write(0xA44B67, '<B', 0)   # UseTextCommands
        self.write(0xA444B0, '<B', 0)   # FailCurrentMission
        self.uc.mem_write(SCRATCH, bytes(0x100))
        self.write(PED_POOL, '<I', SCRATCH)
        # CTheScripts::Init's list: CRunningScript::Init on each, ScriptsArray[95] at the head.
        nxt = 0
        for i in range(96):
            s = SCRIPTS + SCRIPT_SIZE * i
            self.call(0x4648E0, this=s)
            self.write(s + 4, '<I', 0)
            self.write(s, '<I', nxt)
            if nxt:
                self.write(nxt + 4, '<I', s)
            nxt = s
        self.write(ACTIVE, '<I', 0)
        self.write(IDLE, '<I', nxt)

    def state(self):
        out = bytearray(self.uc.mem_read(SCRIPT_SPACE, STATE_SPACE))
        out += bytes(self.uc.mem_read(MISSION_LOCALS, 64 * 4))
        out += bytes(self.uc.mem_read(PARAMS, 32 * 4))
        index = lambda p: -1 if p == 0 else (p - SCRIPTS) // SCRIPT_SIZE
        address = lambda p: 0 if p == 0 else (p - SCRIPT_SPACE) & 0xFFFFFFFF
        out += struct.pack('<ii', index(self.read(ACTIVE, '<I')[0]), index(self.read(IDLE, '<I')[0]))
        out += struct.pack('<HHiBi', self.read(SWITCH_COUNT, '<H')[0], self.read(SWITCH_STILL, '<H')[0],
                           self.read(SWITCH_VALUE, '<i')[0], self.read(SWITCH_HAS_DEFAULT, '<B')[0],
                           self.read(SWITCH_DEFAULT, '<i')[0])
        out += bytes(self.uc.mem_read(SWITCH_TABLE, 75 * 8))
        out += struct.pack('<HH', self.read(COMMANDS_EXECUTED, '<H')[0], self.read(SCRIPTS_UPDATED, '<H')[0])
        for i in range(96):
            s = bytes(self.uc.mem_read(SCRIPTS + SCRIPT_SIZE * i, SCRIPT_SIZE))
            nxt, prv = struct.unpack_from('<II', s, 0)
            out += struct.pack('<ii', index(nxt), index(prv))
            out += s[8:16]
            out += struct.pack('<II', address(struct.unpack_from('<I', s, 0x10)[0]), address(struct.unpack_from('<I', s, 0x14)[0]))
            for k in range(8):
                out += struct.pack('<I', address(struct.unpack_from('<I', s, 0x18 + 4 * k)[0]))
            out += s[0x38:0x3A] + s[0x3C:0xC4] + s[0xC4:0xCA]
            out += s[0xCC:0xD0] + s[0xD0:0xD5] + s[0xD8:0xDC] + s[0xDC:0xDD]
        return bytes(out)


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def prepare(args):
    o = ScriptOracle(args.exe)
    rng = random.Random(0x53434D56)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        for index in range(args.count):
            code = program(rng)
            o.reset()
            o.holdrand = index + 1
            o.uc.mem_write(SCRIPT_SPACE + CODE, code)
            o.call(0x464C20, SCRIPT_SPACE + CODE)
            frames = rng.randint(5, 40)
            output.write(f'scenario {index} {CODE:x} {code.hex()}\n')
            time = rng.randint(0, 5000)
            frame_index = 0
            for _ in range(frames):
                time += rng.randint(0, 60)
                step = rng.choice([1.0, 0.8, 1.6, rng.uniform(0.01, 3.0)])
                step_nc = step if rng.random() < 0.7 else rng.uniform(0.01, 3.0)
                o.write(TIME_MS, '<I', time)
                o.write(TIME_STEP, '<f', step)
                o.write(TIME_STEP_NON_CLIPPED, '<f', step_nc)
                o.call(0x46A000)
                if bytes(o.uc.mem_read(4, 0xFFC)) != bytes(0xFFC):
                    raise RuntimeError('a null pointer was written through')
                state = o.state()
                if args.dump and args.dump == [index, frame_index]:
                    Path(f'{args.output}.{index}.{frame_index}.state').write_bytes(state)
                frame_index += 1
                output.write(f'frame {time} {bits(step):08x} {bits(step_nc):08x} {fnv(state):016x}\n')
    identity(args.exe, [], args.output, SOURCES, args.upstream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--count', type=int, default=2000)
    parser.add_argument('--upstream', type=Path)
    parser.add_argument('--dump', type=int, nargs=2, metavar=('SCENARIO', 'FRAME'),
                        help='also write the state bytes of that frame next to the fixture')
    prepare(parser.parse_args())

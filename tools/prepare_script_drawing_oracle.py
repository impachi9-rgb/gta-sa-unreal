"""Run generated scripts of the script text and sprite commands through gta_sa.exe 1.0 US.

Usage: python tools/prepare_script_drawing_oracle.py <gta_sa.exe> <fixture> [--count N] [--upstream DIR]

Each scenario is a script of DISPLAY_TEXT(_WITH_NUMBER/_2_NUMBERS), the SET_TEXT_* styles,
DRAW_SPRITE, DRAW_RECT, DRAW_SPRITE_WITH_ROTATION, DRAW_WINDOW, SET_SPRITES_DRAW_BEFORE_FADE,
USE_TEXT_COMMANDS, LIMIT_ANGLE and DO_2D_RECTANGLES_COLLIDE with random operands, at a random
screen size (RsGlobal.maximumWidth/Height). The executable's own CTheScripts::Process (0x46A000)
runs it frame by frame (the per-frame work around the scripts is stubbed as in
prepare_script_vm_oracle.py), then CHud::DrawScriptText (0x58C080) draws both passes (1, then 0
as CHud::Draw and DrawAfterFade do) over the real CTheScripts::DrawScriptSpritesAndRectangles.

The CRT's _stricmp (0x8229B6) is the "C" locale's. The drawing primitives are recorded instead of run: CMenuManager::DrawWindow (0x573EE0),
CSprite2d::DrawRect (0x727B60), CSprite2d::Draw of a rect (0x728350) and of four corners
(0x728520), the CFont setters, CText::Get (it returns an empty string), CMessages::
InsertNumberInString (0x69DE90), InsertPlayerControlKeysInString (0x69E160) and
CFont::PrintString (0x71A700). After every frame the fixture holds FNV-1a digests of
IntroTextLines with its count, IntroRectangles with its count, the script's locals and compare
flag, and the recorded calls (tests/script_drawing_comparison.cpp builds the same).
It is derived data and stays in the build directory.
"""
import argparse
from pathlib import Path
import random
import struct

from prepare_script_vm_oracle import ScriptOracle, SCRIPT_SPACE, SCRIPTS, TIME_MS, TIME_STEP, TIME_STEP_NON_CLIPPED, fnv
from surfaces_handling_oracle import identity, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

SOURCES = {}

CODE = 0x1000
LINES, LINE_SIZE, LINE_COUNT = 0xA913E8, 0x44, 0xA44B68
RECTS, RECT_SIZE, RECT_COUNT = 0xA92D68, 0x3C, 0xA44B5C
SPRITES = 0xA94B68
WIDTH, HEIGHT = 0xC17044, 0xC17048
TEXT_BUFFER = 0x6000800
STRICMP = 0x8229B6

# Recorded functions: name, stack dwords to record, callee clean-up (thiscall) in bytes.
RECORDED = {
    0x573EE0: ('window', 6, 0x18),
    0x727B60: ('rect', 2, 0),
    0x728350: ('sprite', 2, 8),
    0x728520: ('quad', 9, 0x24),
    0x719380: ('scale', 2, 0),
    0x719430: ('colour', 1, 0),
    0x719600: ('justify', 1, 0),
    0x719610: ('orientation', 1, 0),
    0x7194D0: ('wrapx', 1, 0),
    0x7194E0: ('centresize', 1, 0),
    0x7195C0: ('background', 2, 0),
    0x7195E0: ('bgcolour', 1, 0),
    0x7195B0: ('proportional', 1, 0),
    0x719510: ('dropcolour', 1, 0),
    0x719590: ('edge', 1, 0),
    0x719570: ('shadow', 1, 0),
    0x719490: ('font', 1, 0),
    0x6A0050: ('get', 1, 4),
    0x69DE90: ('numbers', 8, 0),
    0x69E160: ('keys', 1, 0),
    0x71A700: ('print', 3, 0),
}


class DrawingOracle(ScriptOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.calls = []
        for address in RECORDED:
            self.uc.hook_add(UC_HOOK_CODE, self.record, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_CODE, self.stricmp, begin=STRICMP, end=STRICMP)

    def stricmp(self, uc, address, size, user):
        # The CRT's _stricmp reads the locale from the thread data: the "C" locale's comparison of
        # ASCII lower case instead.
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, a, b = self.read(sp, '<III')
        result = 0
        while True:
            x, = self.read(a, '<B')
            y, = self.read(b, '<B')
            x += 0x20 if 0x41 <= x <= 0x5A else 0
            y += 0x20 if 0x41 <= y <= 0x5A else 0
            if x != y or x == 0:
                result = x - y
                break
            a += 1
            b += 1
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def record(self, uc, address, size, user):
        name, count, cleanup = RECORDED[address]
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, *args = self.read(sp, '<I' + 'I' * count)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        if name == 'window':
            rect = self.read(args[0], '<4I')
            title = bytes(self.uc.mem_read(args[1], 10)).split(b'\0')[0].hex()
            # rect, title, colour, style byte
            self.calls.append(f'window {" ".join(f"{v:08x}" for v in rect)} {title or "-"} {args[3]:08x} {args[4] & 0xFF}')
        elif name == 'rect':
            rect = self.read(args[0], '<4I')
            colour, = self.read(args[1], '<I')
            self.calls.append(f'rect {" ".join(f"{v:08x}" for v in rect)} {colour:08x}')
        elif name == 'sprite':
            rect = self.read(args[0], '<4I')
            colour, = self.read(args[1], '<I')
            index = (ecx - SPRITES) // 4
            self.calls.append(f'sprite {index} {" ".join(f"{v:08x}" for v in rect)} {colour:08x}')
        elif name == 'quad':
            colour, = self.read(args[8], '<I')
            index = (ecx - SPRITES) // 4
            self.calls.append(f'quad {index} {" ".join(f"{v:08x}" for v in args[:8])} {colour:08x}')
        elif name == 'get':
            key = bytes(self.uc.mem_read(args[0], 8)).split(b'\0')[0].hex()
            self.calls.append(f'get {key or "-"}')
            self.uc.mem_write(TEXT_BUFFER, b'\0')
            uc.reg_write(UC_X86_REG_EAX, TEXT_BUFFER)
        elif name == 'numbers':
            self.calls.append(f'numbers {args[1]:08x} {args[2]:08x}')
            self.uc.mem_write(args[7], b'\0')
        elif name == 'keys':
            pass
        elif name == 'print':
            self.calls.append(f'print {args[0]:08x} {args[1]:08x}')
        elif name in ('scale',):
            self.calls.append(f'{name} {args[0]:08x} {args[1]:08x}')
        elif name == 'background':
            self.calls.append(f'{name} {args[0] & 0xFF} {args[1] & 0xFF}')
        elif name in ('colour', 'bgcolour', 'dropcolour', 'wrapx', 'centresize'):
            self.calls.append(f'{name} {args[0]:08x}')
        else:
            self.calls.append(f'{name} {args[0] & 0xFF}')
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + cleanup)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def reset_drawing(self):
        # CTheScripts::Init's rectangles (0x4691A2) and Process's line defaults: the oracle starts
        # from a frame cleared by USE_TEXT_COMMANDS.
        for i in range(128):
            r = RECTS + RECT_SIZE * i
            self.uc.mem_write(r, bytes(RECT_SIZE))
            self.write(r + 6, '<h', -1)
            self.write(r + 0x1C, '<4B', 255, 255, 255, 255)
            self.write(r + 0x38, '<i', 3)
        self.uc.mem_write(LINES, bytes(LINE_SIZE * 96))
        self.write(LINE_COUNT, '<H', 0)
        self.write(RECT_COUNT, '<H', 0)
        self.write(0xA44B67, '<B', 1)
        self.call(0x46A000)
        self.write(0xA44B67, '<B', 0)


class Gen:
    def __init__(self, rng):
        self.rng = rng
        self.out = bytearray()

    def op(self, opcode, negate=False):
        self.out += struct.pack('<H', opcode | (0x8000 if negate else 0))

    def i(self, v): self.out += struct.pack('<Bi', 1, v)
    def i8(self, v): self.out += struct.pack('<Bb', 4, v)
    def f(self, v): self.out += struct.pack('<Bf', 6, v)
    def l(self, i): self.out += struct.pack('<BH', 3, i)

    def text(self, t):
        self.out += b'\x09' + t.encode('ascii').ljust(8, b'\0')[:8]

    def coord(self, span):
        r = self.rng
        return r.choice([r.uniform(-50, span + 50), float(r.randint(0, span)), r.uniform(0, span) * 1.0001])

    def size(self):
        r = self.rng
        return r.choice([r.uniform(0, 200), float(r.randint(1, 64)), -r.uniform(0, 30), r.uniform(0, 640)])

    def colour(self):
        for _ in range(4):
            self.i(self.rng.choice([self.rng.randint(0, 255), self.rng.randint(-300, 600)]))

    def key(self):
        r = self.rng
        return r.choice(['DUAL_A', 'NUM', 'ABC1234', 'X', 'dummy', 'DUMMY', 'MONK_01', 'BEE'])

    def command(self):
        r = self.rng
        k = r.randrange(22)
        if k == 0:
            self.op(0x033F); self.f(r.uniform(-1, 3)); self.f(r.uniform(-1, 4))
        elif k == 1:
            self.op(0x0340); self.colour()
        elif k in (2, 3, 4, 5, 6, 7, 8):
            opcode = [0x0341, 0x0342, 0x0345, 0x0348, 0x03E0, 0x03E4, 0x0349][k - 2]
            self.op(opcode); self.i(r.choice([0, 1, 2, -1, 256, 3]))
        elif k == 9:
            self.op(r.choice([0x0343, 0x0344])); self.f(r.uniform(-100, 700))
        elif k == 10:
            self.op(r.choice([0x060D, 0x081C])); self.i(r.choice([0, 1, 2, 3, 300])); self.colour()
        elif k in (11, 12):
            self.op(0x033E); self.f(self.coord(640)); self.f(self.coord(448)); self.text(self.key())
        elif k == 13:
            self.op(0x045A); self.f(self.coord(640)); self.f(self.coord(448)); self.text(self.key())
            self.i(r.randint(-100000, 100000))
        elif k == 14:
            self.op(0x045B); self.f(self.coord(640)); self.f(self.coord(448)); self.text(self.key())
            self.i(r.randint(-1000, 1000)); self.i(r.randint(-1000, 1000))
        elif k == 15:
            self.op(0x038D); self.i(r.randint(1, 20)); self.f(self.coord(640)); self.f(self.coord(448))
            self.f(self.size()); self.f(self.size()); self.colour()
        elif k == 16:
            self.op(0x038E); self.f(self.coord(640)); self.f(self.coord(448)); self.f(self.size()); self.f(self.size())
            self.colour()
        elif k == 17:
            self.op(0x074B); self.i(r.randint(1, 20)); self.f(self.coord(640)); self.f(self.coord(448))
            self.f(self.size()); self.f(self.size())
            self.f(r.choice([r.uniform(-720, 720), 0.0, 90.0, 180.0, 45.0, r.uniform(-1e5, 1e5)]))
            self.colour()
        elif k == 18:
            self.op(0x0937); self.f(self.coord(640)); self.f(self.coord(448)); self.f(self.coord(640))
            self.f(self.coord(448)); self.text(self.key()); self.i(r.randint(0, 300))
        elif k == 19:
            self.op(0x03E3); self.i(r.choice([0, 1, 7]))
        elif k == 20:
            self.op(0x0656)
            self.f(r.choice([r.uniform(-2000, 2000), 360.0, 0.0, -0.0, -360.0, 720.0, r.uniform(-1e6, 1e6),
                             r.uniform(359.9, 360.1)]))
            self.l(r.randrange(8))
        else:
            self.op(0x05A5)
            if r.random() < 0.5:
                for _ in range(2):
                    self.f(r.uniform(-50, 50)); self.f(r.uniform(-50, 50))
                    self.f(r.choice([r.uniform(0, 60), 0.0, -r.uniform(0, 20)]))
                    self.f(r.choice([r.uniform(0, 60), 0.0, -r.uniform(0, 20)]))
            else:
                # Integer boxes: edges that touch exactly are common.
                for _ in range(2):
                    self.f(float(r.randint(-6, 6))); self.f(float(r.randint(-6, 6)))
                    self.f(float(r.choice([0, 2, 4, 6]))); self.f(float(r.choice([0, 2, 4, 6])))


def program(rng):
    g = Gen(rng)
    frames = rng.randint(1, 4)
    for _ in range(frames):
        if rng.random() < 0.6:
            g.op(0x03F0); g.i(rng.choice([0, 1, 2]))
        for _ in range(rng.randint(0, 30)):
            g.command()
        g.op(0x0001); g.i8(0)
    idle = CODE + len(g.out)
    g.op(0x0001); g.i8(0)
    g.op(0x0002); g.i(idle)
    return bytes(g.out)


def prepare(args):
    o = DrawingOracle(args.exe)
    rng = random.Random(0x44524157)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        for index in range(args.count):
            code = program(rng)
            width, height = rng.choice([(640, 448), (1920, 1080), (1280, 720), (2560, 1440), (800, 600),
                                        (rng.randint(1, 4000), rng.randint(1, 3000))])
            o.reset()
            o.write(WIDTH, '<i', width)
            o.write(HEIGHT, '<i', height)
            o.reset_drawing()
            o.uc.mem_write(SCRIPT_SPACE + CODE, code)
            o.call(0x464C20, SCRIPT_SPACE + CODE)
            script = o.read(0xA8B42C, '<I')[0]
            output.write(f'scenario {index} {width} {height} {CODE:x} {code.hex()}\n')
            time = 0
            for frame in range(6):
                time += 33
                o.write(TIME_MS, '<I', time)
                o.write(TIME_STEP, '<f', 1.0)
                o.write(TIME_STEP_NON_CLIPPED, '<f', 1.0)
                o.call(0x46A000)
                o.calls = []
                o.call(0x58C080, 1)
                o.call(0x58C080, 0)
                lines = bytes(o.uc.mem_read(LINES, LINE_SIZE * 96)) + bytes(o.uc.mem_read(LINE_COUNT, 2))
                rects = bytes(o.uc.mem_read(RECTS, RECT_SIZE * 128)) + bytes(o.uc.mem_read(RECT_COUNT, 2))
                locals_ = bytes(o.uc.mem_read(script + 0x3C, 8 * 4)) + bytes(o.uc.mem_read(script + 0xC5, 1))
                calls = '\n'.join(o.calls).encode('ascii')
                if args.dump and args.dump == [index, frame]:
                    Path(f'{args.output}.{index}.{frame}.calls').write_bytes(calls)
                    Path(f'{args.output}.{index}.{frame}.lines').write_bytes(lines)
                    Path(f'{args.output}.{index}.{frame}.rects').write_bytes(rects)
                output.write(f'frame {time} {fnv(lines):016x} {fnv(rects):016x} {fnv(locals_):016x} '
                             f'{fnv(calls):016x} {len(o.calls)}\n')
    identity(args.exe, [], args.output, SOURCES, args.upstream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--count', type=int, default=600)
    parser.add_argument('--upstream', type=Path)
    parser.add_argument('--dump', type=int, nargs=2, metavar=('SCENARIO', 'FRAME'),
                        help='also write the calls, lines and rectangles of that frame next to the fixture')
    prepare(parser.parse_args())

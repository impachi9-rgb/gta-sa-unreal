"""CFont x86 oracle: the 1.0 US text layout and font buffer run unmodified in Unicorn.

Every case sets the font through the executable's own setters (0x719380..0x719610) on random
proportional widths, a random screen and a random text (words, HUD colour tokens, ~h~, ~n~ and
button symbols), then runs one of

    W  CFont::GetStringWidth (0x71A0E0)           the width, with and without `full`
    N  CFont::GetNumberLines (0x71A5E0)           the line count (ProcessCurrentString 0x71A220)
    R  CFont::GetTextRect (0x71A620)              the four rectangle floats
    P  CFont::PrintString (0x71A700)              queued in s_RenderFontBuffer
    B  CFont::PrintStringFromBottom (0x71A820)
    D  CFont::DrawFonts (0x71A210)                the queue as CSprite2d quads (RenderFontBuffer
                                                  0x719840, PrintChar 0x718A10)

and records what the call returned and every quad it drew: CSprite2d::DrawRect (0x727B60, the
text background, also through CMenuManager::DrawWindow 0x573EE0), CSprite2d::AddToBuffer
(0x728200, one glyph) and CSprite2d::Draw (0x728350, a button symbol). Only generated data is
written: the fixture holds no bytes of the executable.

    F <case> <screen w> <screen h> <font data hex (2 x 210 bytes)>
    S <setter> <arguments...>                      one setter call, decimal / float bits
    W|N|R|P|B|D <arguments...> | <results...> <quad count>
    Q <texture> <left> <bottom> <right> <top> <colour> <8 uv>   a quad, as the help box oracle
    X <symbol> <left> <bottom> <right> <top> <colour>           a button symbol (not ported)
"""
import argparse
import random
from pathlib import Path

from prepare_help_box_oracle import HelpOracle
from surfaces_handling_oracle import bits, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

SET_SCALE, SET_SLANT_REF, SET_SLANT, SET_COLOR, SET_STYLE = 0x719380, 0x719400, 0x719420, 0x719430, 0x719490
SET_WRAPX, SET_CENTRE, SET_RIGHT_WRAP, SET_ALPHA_FADE, SET_DROP_COLOR = 0x7194D0, 0x7194E0, 0x7194F0, 0x719500, 0x719510
SET_DROP_POSITION, SET_EDGE, SET_PROPORTIONAL, SET_BACKGROUND = 0x719570, 0x719590, 0x7195B0, 0x7195C0
SET_BACKGROUND_COLOR, SET_JUSTIFY, SET_ORIENTATION = 0x7195E0, 0x719600, 0x719610
INIT_PER_FRAME, GET_STRING_WIDTH, GET_NUMBER_LINES = 0x719800, 0x71A0E0, 0x71A5E0
GET_TEXT_RECT, PRINT_STRING, PRINT_FROM_BOTTOM, DRAW_FONTS = 0x71A620, 0x71A700, 0x71A820, 0x71A210
BUTTON_DRAW = 0x728350
CASES = 1000
TEXT = 0x4001000
RECT = 0x4002000

TOKENS = ['~r~', '~g~', '~b~', '~y~', '~p~', '~l~', '~w~', '~s~', '~h~', '~R~', '~Y~', '~n~', '~N~',
          '~u~', '~d~', '~<~', '~>~', '~a~', '~o~', '~x~', '~e~', '~f~', '~z~']
SYMBOLS = {'~u~', '~d~', '~<~', '~>~', '~a~', '~o~', '~x~'}


class FontOracle(HelpOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.buttons = []
        self.uc.hook_add(UC_HOOK_CODE, self.button, begin=BUTTON_DRAW, end=BUTTON_DRAW)

    def button(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        rect = self.read(self.read(sp + 4, '<I')[0], '<4I')
        colour = self.read(self.read(sp + 8, '<I')[0], '<I')[0]
        symbol = (uc.reg_read(UC_X86_REG_ECX) - 0xC71AD8) // 4
        self.draws.append(('X', symbol, *rect, colour))
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_ESP, sp + 12)
        uc.reg_write(UC_X86_REG_EIP, ret)


def random_text(rng):
    words = []
    for _ in range(rng.randrange(1, 28)):
        kind = rng.random()
        if kind < 0.18:
            token = rng.choice(TOKENS)
            # a symbol stands alone or touches a word, as in "~u~ jump" and "Press~<~"
            words.append(token if rng.random() < 0.6 else token + 'go')
        elif kind < 0.22:
            words.append(''.join(chr(rng.randrange(0x80, 0xC0)) for _ in range(rng.randrange(1, 4))))
        else:
            alphabet = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,!?\'-$:()%/?'
            words.append(''.join(rng.choice(alphabet) for _ in range(rng.randrange(1, 12))))
    text = ''
    for word in words:
        text += word + (' ' if rng.random() < 0.85 else '')
    if rng.random() < 0.3:
        text = text.rstrip(' ')
    if rng.random() < 0.03:
        text = '*' + text
    return text.encode('latin-1')[:300]


def setters(o, rng, out):
    """A random font through the executable's setters, written so the port repeats them."""
    def call(name, address, *args):
        o.call(address, *args)
        out.write('S ' + name + ' ' + ' '.join(map(str, args)) + '\n')

    scale = rng.choice([0.3, 0.5, 0.8, 1.0, 1.2, 2.0])
    call('scale', SET_SCALE, bits(scale * rng.choice([0.5, 0.8, 1.0])), bits(scale * rng.choice([1.0, 1.5, 2.0])))
    call('style', SET_STYLE, rng.randrange(4))
    call('colour', SET_COLOR, rng.getrandbits(32))
    if rng.random() < 0.3:
        call('fade', SET_ALPHA_FADE, bits(rng.choice([0.0, 100.0, 128.5, 254.0, 255.0, rng.uniform(0, 255), rng.uniform(0, 255)])))
        call('colour', SET_COLOR, rng.getrandbits(32))
    call('wrapx', SET_WRAPX, bits(rng.choice([100.0, 300.0, 500.0, 640.0, 1000.0, rng.uniform(50, 1200)])))
    call('centre', SET_CENTRE, bits(rng.choice([80.0, 200.0, 400.0, 640.0, rng.uniform(10, 900)])))
    call('rightwrap', SET_RIGHT_WRAP, bits(rng.choice([0.0, 20.0, 100.0, 300.0])))
    call('orientation', SET_ORIENTATION, rng.randrange(3))
    call('justify', SET_JUSTIFY, int(rng.random() < 0.3))
    call('proportional', SET_PROPORTIONAL, int(rng.random() < 0.8))
    call('dropcolour', SET_DROP_COLOR, rng.getrandbits(32))
    shadow = rng.random()
    if shadow < 0.3:
        call('drop', SET_DROP_POSITION, rng.randrange(1, 4))
    elif shadow < 0.55:
        call('edge', SET_EDGE, rng.randrange(1, 3))
    elif shadow < 0.65:
        call('drop', SET_DROP_POSITION, 0)
    call('background', SET_BACKGROUND, int(rng.random() < 0.35), int(rng.random() < 0.4))
    call('backcolour', SET_BACKGROUND_COLOR, rng.getrandbits(32))
    if rng.random() < 0.2:
        call('slantref', SET_SLANT_REF, bits(rng.uniform(0, 640)), bits(rng.uniform(0, 448)))
        call('slant', SET_SLANT, bits(rng.choice([0.0, -0.15, 0.1, 0.3])))
    else:
        call('slant', SET_SLANT, bits(0.0))


def draws(o, out):
    out.write(str(len(o.draws)) + '\n')
    for draw in o.draws:
        if draw[0] == 'X':
            out.write('X ' + ' '.join(map(str, draw[1:])) + '\n')
        else:
            out.write('Q ' + ' '.join(map(str, draw)) + '\n')
    o.draws.clear()


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = FontOracle(a.exe)
    rng = random.Random(0x71A220)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        for case in range(CASES):
            w, h = rng.choice([(640, 448), (800, 600), (1280, 720), (1365, 767), (1920, 1080), (1366, 768), (1600, 900),
                               (1024, 768), (2560, 1440), (1777, 999), (rng.randrange(320, 3000), rng.randrange(240, 2000))])
            o.font(w, h)
            data = bytes(rng.randrange(4, 40) for _ in range(420))
            o.uc.mem_write(0xC718B0, data)
            o.call(INIT_PER_FRAME)
            o.write(0xC71ACC, '<h', 0)
            o.draws.clear()
            o.buttons.clear()
            out.write(f'F {case} {w} {h} {data.hex()}\n')
            setters(o, rng, out)
            for _ in range(rng.randrange(2, 7)):
                text = random_text(rng)
                o.uc.mem_write(TEXT, text + b'\0')
                hexed = text.hex() or '-'
                x = rng.choice([0.0, 20.0, 100.0, 320.0, 600.0, rng.uniform(-50, 700), rng.uniform(0, 640)])
                y = rng.choice([0.0, 30.0, 200.0, 440.0, rng.uniform(-50, 500)])
                op = rng.choice('WNRPPPBD')
                if op == 'W':
                    full = rng.randrange(2)
                    width = o.floating(GET_STRING_WIDTH, TEXT, full, 0)
                    out.write(f'W {hexed} {full} | {width} ')
                elif op == 'N':
                    lines = o.call(GET_NUMBER_LINES, bits(x), bits(y), TEXT) & 0xFFFF
                    out.write(f'N {hexed} {bits(x)} {bits(y)} | {lines} ')
                elif op == 'R':
                    o.write(RECT, '<4I', 0, 0, 0, 0)
                    o.call(GET_TEXT_RECT, RECT, bits(x), bits(y), TEXT)
                    rect = o.read(RECT, '<4I')
                    out.write(f'R {hexed} {bits(x)} {bits(y)} | ' + ' '.join(map(str, rect)) + ' ')
                elif op in 'PB':
                    o.call(PRINT_STRING if op == 'P' else PRINT_FROM_BOTTOM, bits(x), bits(y), TEXT)
                    out.write(f'{op} {hexed} {bits(x)} {bits(y)} | ')
                else:
                    o.call(DRAW_FONTS)
                    out.write('D - | ')
                draws(o, out)
                if rng.random() < 0.25:
                    setters(o, rng, out)
            o.call(DRAW_FONTS)
            out.write('D - | ')
            draws(o, out)
    sources = {}
    identity(a.exe, [], a.output, sources, None)


if __name__ == '__main__':
    main()

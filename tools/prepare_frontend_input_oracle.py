"""Run the pause menu's input and item placement of the 1.0 US executable in Unicorn for
tests/frontend_input_comparison.cpp.

Three kinds of cases run unmodified code on FrontEndMenuManager (0xBA6748) with aScreens
(0x8CE008) written out as the image holds it:

    map   CMenuManager::AdditionalOptionInput (0x5773D0) on the map page: the waypoint, zoom,
          keyboard and mouse panning, the marker kept in view and the map kept on the frame.
          CRadar::InitFrontEndMap (0x585960), TransformRealWorldPointToRadarSpace (0x583530),
          LimitRadarPoint (0x5832F0) and TransformRadarPointToScreenSpace (0x583480) run as
          they are.
    user  CMenuManager::UserInput (0x57FD70): the mouse over the rows, Enter (Resume on its
          release), the click on a row (on the button's release), Escape, held left/right
          repeating after 200 ms, the wheel and the options pages' click sound, down to the
          arguments it passes to ProcessUserInput (0x57B480), which is recorded instead of run.
    place CMenuManager::DrawStandardMenus (0x5794A0) with CFont, CText and the other drawing
          answered by stubs: where it puts rows that have no position yet (the table is
          written back) and what it does to the mission pack rows.

The keyboard and mouse are CPad's static states (NewKeyState 0xB73190, OldKeyState 0xB72F20,
NewMouseControllerState 0xB73418, OldMouseControllerState 0xB7342C); the pad (GetPad) is all
zero, as the port reads no pad in the menu. Only generated data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_frontend_menu_oracle import (MENU, SCREENS, SCREEN_SIZE, SCREEN_COUNT, MenuOracle, EXE_HASH,
                                          F_PAGE, F_ENTRY, F_TARGET_BLIP, F_NOT_LOADED)
from unicorn import __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

ADDITIONAL_OPTION_INPUT, USER_INPUT, DRAW_STANDARD_MENUS = 0x5773D0, 0x57FD70, 0x5794A0
INIT_FRONT_END_MAP, PROCESS_USER_INPUT, CHECK_SLIDER = 0x585960, 0x57B480, 0x573440
GET_STRING_WIDTH = 0x71A0E0
NEW_KEYS, OLD_KEYS = 0xB73190, 0xB72F20
NEW_MOUSE, OLD_MOUSE = 0xB73418, 0xB7342C
SCREEN_W, SCREEN_H = 0xC17044, 0xC17048
TIME_PAUSE = 0xB7CB7C            # CTimer::m_snTimeInMillisecondsPauseMode
MAP_ACTION_TIME = 0xBA8280       # the map's 20 ms pan and zoom clock
SLIDE_LEFT_TIME, SLIDE_RIGHT_TIME = 0xBA82B0, 0xBA82B4
SLOT_STATES = 0xC16EB8           # CGenericGameStorage::ms_Slots, read from row 1 as [row]

# CKeyboardState offsets (12 function keys, 256 standard keys, then the named keys).
KEY = {'esc': 0x218, 'pgup': 0x222, 'pgdn': 0x224, 'up': 0x226, 'down': 0x228, 'left': 0x22A, 'right': 0x22C,
       'enter': 0x23C, 'T': (12 + 0x54) * 2, 'L': (12 + 0x4C) * 2}
MOUSE = {'lmb': 0, 'rmb': 1, 'wheelup': 3, 'wheeldown': 4}

# CMenuManager fields.
F_SYS_MENU, F_LEGEND, F_DRAWING_MAP, F_STREAMING = 0x30, 0x4A, 0x59, 0x5B
F_ZOOM, F_ORIGIN, F_MOUSE_WORLD = 0x64, 0x68, 0x70
F_SHOW_MOUSE, F_MOUSE_X, F_MOUSE_Y, F_WIN_X, F_WIN_Y = 0xB8, 0xBC, 0xC0, 0xE0, 0xE4
F_STANDARD_INPUT = 0xE9
F_OLD_X, F_OLD_Y, F_HOVER, F_MOUSE_OPTION = 0x1AF8, 0x1AFC, 0x1B00, 0x1B04

# Functions that run as they are, besides MenuOracle's (begin, end). Some of them keep a few
# instructions in the image's thunk area (a jump out and back).
NATIVE = [
    (0x5773D0, 0x578D60),   # AdditionalOptionInput
    (0x57FD70, 0x580628),   # UserInput
    (0x573840, 0x5739F8),   # CheckFrontEndUp/Down/Left/RightInput
    (0x540950, 0x540A07),   # CPad::GetAnaloguePadUp/Down/Left/Right
    (0x57C400, 0x57C438),   # CPad::IsMouseWheelUpPressed / DownPressed
    (0x572E70, 0x572E88),   # CPad::IsMouseRButtonPressed
    (0x53FC90, 0x53FD56),   # CPad::GetPedWalkLeftRight
    (0x5733E0, 0x573434),   # CMenuManager::StretchX / StretchY
    (0x583530, 0x583599), (0x5832F0, 0x583360), (0x583480, 0x583523),   # CRadar transforms
    (0x585960, 0x5859E1), (0x583670, 0x5836D0),   # InitFrontEndMap, CalculateCachedSinCos
    (0x7170C0, 0x7170E0),   # CRGBA::CRGBA
    (0x4410E0, 0x4410E5), (0x15667A0, 0x15667B7),   # the pad's d-pad right just pressed, moved
    (0x5794A0, 0x57B480),   # DrawStandardMenus
    (0x57C4F0, 0x57C51E),   # CMenuManager::CheckHover
]


class InputOracle(MenuOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.native += NATIVE
        self.processed = None
        self.last, self.thunk = None, 0
        self.blips = []
        self.sliders = []
        self.dummy_text = self.alloc(b'TEXT\0')
        self.empty_text = self.alloc(b'\0\0')
        self.width_zero = self.alloc(b'\xd9\xee\xc3')   # FLDZ; RET: GetStringWidth answers 0.0
        arg = lambda index: self.read(self.uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * index, '<I')[0]
        nothing = lambda: None

        def coord_blip():
            # SetCoordBlip(type, CVector by value, colour, display, scriptName)
            self.blips.append(('set', arg(0), arg(1), arg(2), arg(3), arg(4), arg(5)))
            return 0x1234

        def clear_blip():
            self.blips.append(('clear', arg(0)))

        def process():
            self.processed = tuple(arg(i) & 0xFF for i in range(5))

        def slider():
            self.sliders.append(arg(0))

        self.stubs.update({
            0x583820: (0, coord_blip), 0x583D70: (0, nothing), 0x587CE0: (0, clear_blip),
            PROCESS_USER_INPUT: (20, process), CHECK_SLIDER: (4, slider),
            0x57EF50: (8, nothing),                   # RedefineScreenUserInput
            0x6A0050: (4, lambda: self.dummy_text),   # CText::Get
        })
        self.native = [r for r in self.native if not r[0] <= PROCESS_USER_INPUT < r[1]
                       and not r[0] <= CHECK_SLIDER < r[1]]

    def native_at(self, address):
        return any(begin <= address < end for begin, end in self.native)

    def step(self, uc, address, size, data):
        if address == GET_STRING_WIDTH:
            uc.reg_write(UC_X86_REG_EIP, self.width_zero)
            self.last = None
            return
        # The image moved single instructions of some functions out to a thunk that jumps back
        # (0x540950 -> 0x407271 -> 0x540956): a few instructions entered by a JMP from a function
        # that runs as it is run too, up to the jump back.
        if self.native_at(address) or address >= 0x3000000:
            self.thunk = 0
        elif self.thunk or (self.last is not None and self.native_at(self.last)
                            and bytes(uc.mem_read(self.last, 1))[0] in (0xE9, 0xEB)):
            self.thunk += 1
            if self.thunk > 8:
                self.error = f'thunk at {address:#x} does not jump back'
                uc.emu_stop()
            self.last = address
            return
        self.last = address
        super().step(uc, address, size, data)

    def keys(self, state):
        self.uc.mem_write(NEW_KEYS, bytes(0x270))
        self.uc.mem_write(OLD_KEYS, bytes(0x270))
        self.uc.mem_write(NEW_MOUSE, bytes(0x14))
        self.uc.mem_write(OLD_MOUSE, bytes(0x14))
        for name, (new, old) in state.items():
            if name in KEY:
                self.write(NEW_KEYS + KEY[name], '<H', 255 * new)
                self.write(OLD_KEYS + KEY[name], '<H', 255 * old)
            else:
                self.write(NEW_MOUSE + MOUSE[name], '<B', new)
                self.write(OLD_MOUSE + MOUSE[name], '<B', old)

    def map_state(self):
        r = lambda offset, fmt: self.read(MENU + offset, fmt)[0]
        return [r(F_ZOOM, '<I'), r(F_ORIGIN, '<I'), r(F_ORIGIN + 4, '<I'), r(F_MOUSE_WORLD, '<I'),
                r(F_MOUSE_WORLD + 4, '<I'), r(F_TARGET_BLIP, '<i'), r(F_LEGEND, '<B')]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def key_state(rng, names, chance):
    """(new, old) per key: held, just pressed, just released or up."""
    state = {}
    for name in names:
        if rng.random() < chance:
            state[name] = rng.choice([(1, 0), (1, 0), (1, 1), (0, 1)])
    return state


def write_common(o, rng, page, out_values):
    w, h = rng.choice([(640, 448), (800, 600), (1280, 720), (1366, 768), (1920, 1080), (1024, 768)])
    o.write(SCREEN_W, '<ii', w, h)
    now = rng.randrange(1000, 1 << 31)
    o.write(TIME_PAUSE, '<I', now)
    return w, h, now


def map_case(o, rng, out):
    o.start({'not_loaded': 0, 'page': 5, 'entry': rng.randrange(3), 'only_save': 0, 'active': 1,
             'blip': rng.choice([0, 0, 0x55]), 'slots': [0] * 8, 'cheated': 0, 'scroll': (0, 0, 0)})
    w, h, now = write_common(o, rng, 5, out)
    delay = rng.choice([0, 5, 20, 21, 33, 100, 5000])
    o.write(MAP_ACTION_TIME, '<I', (now - delay) & 0xFFFFFFFF)
    zoom = f32(rng.choice([300.0, 301.5, 307.0, 500.0, 700.25, 1093.0, 1099.0, 1100.0, rng.uniform(300, 1100)]))
    origin = (f32(rng.uniform(-600, 1200)), f32(rng.uniform(-600, 1100)))
    marker = (f32(rng.choice([rng.uniform(-3200, 3200), 0.0, 2999.5, -3000.0])),
              f32(rng.choice([rng.uniform(-3200, 3200), 0.0, -2999.5, 3000.0])))
    show = int(rng.random() < 0.5)
    inside = rng.random() < 0.7
    mx = rng.randrange(0, w + 1) if not inside else rng.randrange(int(w * 60 / 640) + 1, int(w * 580 / 640))
    my = rng.randrange(0, h + 1) if not inside else rng.randrange(int(h * 60 / 448) + 1, int(h * 388 / 448))
    if rng.random() < 0.2:
        mx = rng.choice([w // 2, w // 2 - 1, w // 2 + 1])
    if rng.random() < 0.2:
        my = rng.choice([h // 2, h // 2 - 1, h // 2 + 1])
    o.write(MENU + F_ZOOM, '<3f', zoom, *origin)
    o.write(MENU + F_MOUSE_WORLD, '<2f', *marker)
    o.write(MENU + F_SHOW_MOUSE, '<B', show)
    o.write(MENU + F_MOUSE_X, '<ii', mx, my)
    o.write(MENU + F_SYS_MENU, '<b', -99)
    o.write(MENU + F_LEGEND, '<B', rng.randrange(2))
    state = key_state(rng, ['up', 'down', 'left', 'right', 'pgup', 'pgdn', 'T', 'L'], 0.25)
    state.update(key_state(rng, ['lmb', 'rmb'], 0.35))
    for wheel in ('wheelup', 'wheeldown'):
        if rng.random() < 0.2:
            state[wheel] = (1, 0)
    o.keys(state)
    o.write(MENU + F_DRAWING_MAP, '<B', 1)   # as PrintMap calls it: no camera for the sin and cos
    o.call(INIT_FRONT_END_MAP)
    o.write(MENU + F_DRAWING_MAP, '<B', 0)
    flags = o.alloc(bytes(4))
    o.audio, o.blips = [], []
    before = o.map_state()
    o.call(ADDITIONAL_OPTION_INPUT, flags, flags + 1, ecx=MENU)
    up, down = o.read(flags, '<2B')
    keys = ','.join(f'{k}={n}{p}' for k, (n, p) in sorted(state.items())) or '-'
    out.write(f'map {w} {h} {now} {delay} {show} {mx} {my} {keys} ' + ' '.join(map(str, before)) + '\n')
    blips = ';'.join(','.join(map(str, b)) for b in o.blips) or '-'
    audio = ','.join(map(str, o.audio)) or '-'
    out.write('result ' + ' '.join(map(str, o.map_state())) + f' {up} {down} {audio} {blips}\n')


def user_case(o, rng, out):
    page = rng.choice([5, 41, 34, 33, 3, 4, 27, 36, 39, 26, 9, 16, 2, 1, 5, rng.randrange(43)])
    if page == 38:
        page = 36   # the control redefinition screen (RedefineScreenUserInput) is not ported
    rows = [o.table[SCREEN_SIZE * page + 0xA + 0x12 * row] for row in range(12)]
    count = max(1, sum(1 for action in rows if action))
    entry = rng.randrange(count)
    not_loaded = rng.randrange(2)
    o.start({'not_loaded': not_loaded, 'page': page, 'entry': entry, 'only_save': 0, 'active': 1,
             'blip': 0, 'slots': [0] * 8, 'cheated': 0, 'scroll': (0, 0, 0)})
    w, h, now = write_common(o, rng, page, out)
    # Row positions as DrawStandardMenus leaves them (it fills rows without one).
    ys = []
    y = rng.choice([97, 130, 150])
    for row in range(12):
        y += rng.choice([20, 30, 30, 26, 25])
        ys.append(y)
        o.write(SCREENS + SCREEN_SIZE * page + 0x18 + 0x12 * row, '<h', y)
    delay_left, delay_right = rng.choice([0, 150, 200, 201, 5000]), rng.choice([0, 150, 200, 201, 5000])
    o.write(SLIDE_LEFT_TIME, '<II', (now - delay_left) & 0xFFFFFFFF, (now - delay_right) & 0xFFFFFFFF)
    map_delay = rng.choice([0, 100])
    o.write(MAP_ACTION_TIME, '<I', (now - map_delay) & 0xFFFFFFFF)
    show = int(rng.random() < 0.5)
    # The mouse often on a row, at its edges, or still.
    if rng.random() < 0.6:
        row_y = rng.choice(ys)
        sy = row_y if h == 448 else f32(f32(h * f32(1 / 448)) * row_y)
        sy26 = (row_y + 26) if h == 448 else f32(f32(h * f32(1 / 448)) * (row_y + 26))
        my = rng.choice([int(sy), int(sy) + 1, int(sy26), int(sy26) - 1, int((sy + sy26) / 2)])
    else:
        my = rng.randrange(0, h + 1)
    mx = rng.randrange(0, w + 1)
    old = rng.choice([(0, 0), (mx, my), (mx + 3, my), (rng.randrange(1, w), rng.randrange(1, h))])
    temp = rng.choice([(mx, my), (mx + 5, my - 7), (-4, my), (w + 9, h + 3), (rng.randrange(w), rng.randrange(h))])
    hover = rng.choice([0, 0, 2])
    o.write(MENU + F_SHOW_MOUSE, '<B', show)
    o.write(MENU + F_MOUSE_X, '<ii', mx, my)
    o.write(MENU + F_OLD_X, '<ii', *old)
    o.write(MENU + F_WIN_X, '<ii', *temp)
    o.write(MENU + F_HOVER, '<i', hover)
    o.write(MENU + F_SYS_MENU, '<b', -99)
    o.write(MENU + F_ZOOM, '<3f', 300.0, 320.0, 224.0)
    marker = (f32(rng.uniform(-100, 100)), f32(rng.uniform(-100, 100)))
    o.write(MENU + F_MOUSE_WORLD, '<2f', *marker)
    state = key_state(rng, ['esc', 'enter', 'up', 'down', 'left', 'right'], 0.22)
    state.update(key_state(rng, ['lmb'], 0.4))
    for wheel in ('wheelup', 'wheeldown'):
        if rng.random() < 0.15:
            state[wheel] = (1, 0)
    o.keys(state)
    o.write(MENU + F_DRAWING_MAP, '<B', 1)   # as PrintMap calls it: no camera for the sin and cos
    o.call(INIT_FRONT_END_MAP)
    o.write(MENU + F_DRAWING_MAP, '<B', 0)
    o.audio, o.blips, o.sliders, o.processed = [], [], [], None
    o.call(USER_INPUT, ecx=MENU)
    keys = ','.join(f'{k}={n}{p}' for k, (n, p) in sorted(state.items())) or '-'
    out.write(f'user {w} {h} {now} {page} {entry} {not_loaded} {map_delay} {show} {mx} {my} {old[0]} {old[1]} {temp[0]} {temp[1]} '
              f'{hover} {delay_left} {delay_right} {bits(marker[0])} {bits(marker[1])} {keys} '
              + ','.join(map(str, ys)) + '\n')
    r = lambda offset, fmt: o.read(MENU + offset, fmt)[0]
    processed = ','.join(map(str, o.processed)) if o.processed else '-'
    audio = ','.join(map(str, o.audio)) or '-'
    left, right = o.read(SLIDE_LEFT_TIME, '<II')
    out.write('result ' + ' '.join(map(str, [
        processed, r(F_SHOW_MOUSE, '<B'), r(F_ENTRY, '<i'), r(F_HOVER, '<i'), r(F_MOUSE_X, '<i'), r(F_MOUSE_Y, '<i'),
        r(F_OLD_X, '<i'), r(F_OLD_Y, '<i'), int(left == now), int(right == now), audio, len(o.sliders),
        *o.map_state()[:5]])) + '\n')


NL = chr(10)
FONT_CALLS = [0x7195C0, 0x7195B0, 0x719610, 0x7194D0, 0x7194F0, 0x7194E0, 0x719490, 0x719380, 0x719430, 0x719510,
              0x7193A0, 0x719590, 0x71A700]


def place_stubs(o):
    """DrawStandardMenus draws nothing here: CFont, CText and the pages it calls are answered."""
    arg = lambda index: o.read(o.uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * index, '<I')[0]
    nothing = lambda: None
    stubs = {address: (0, nothing) for address in FONT_CALLS}
    stubs.update({
        0x71A5E0: (0, lambda: 1),                     # CFont::GetNumberLines
        0x58FEA0: (8, lambda: arg(0)),                # CHudColours::GetRGB(out, colour)
        0x5746F0: (0, nothing), 0x576320: (0, nothing), 0x574900: (0, nothing),   # the pages
        0x57D8D0: (4, nothing),                       # DrawControllerScreenExtraText
        0x6A0050: (4, lambda: o.empty_text),          # CText::Get: every text empty here
        0x5D0F40: (0, lambda: o.dummy_text),          # the slot's name: TEXT
        0x718690: (0, lambda: 4),                     # GxtStrlen
        0x718630: (0, nothing), 0x718600: (0, nothing),   # GxtStrcpy, AsciiToGxtChar
        0x618D00: (0, lambda: o.dummy_text),          # GetSavedGameDateAndTime
        0x821BB5: (0, lambda: 0),                     # sprintf
        0x507000: (4, lambda: o.dummy_text),          # GetRadioStationName
        0x72F460: (0, lambda: o.alloc(bytes(256))), 0x72F430: (0, nothing),   # Calloc, Free
        0x576860: (28, lambda: 0),                    # DisplaySlider
        0x57E240: (4, nothing),                       # DisplayHelperText
        0x728350: (8, nothing),                       # CSprite2d::Draw
    })
    return stubs


def place_case(o, rng, out):
    page = rng.choice([7, 7, 1, 4, 6, 9, 10, 11, 16, 27, 33, 34, 35, 36, 39, 41, 5, rng.randrange(1, 43)])
    if page in (0, 2, 3, 38):
        page = 41
    slots = [rng.choice([0, 1, 2]) for _ in range(8)]
    o.start({'not_loaded': rng.randrange(2), 'page': page, 'entry': rng.randrange(4), 'only_save': 0,
             'active': 1, 'blip': 0, 'slots': slots, 'cheated': 0, 'scroll': (0, 0, 0)})
    w, h, now = write_common(o, rng, page, out)
    base = SCREENS + SCREEN_SIZE * page + 0xA
    # Some rows already placed (a page drawn before), some not. The mission pack rows (type 9) are
    # page 7's own: a type 9 row in row 1 would read the pack table one entry before its start.
    placed = []
    for row in range(12):
        if rng.random() < 0.3:
            x, y = rng.choice([(0, 0), (320, 130), (80, 150), (rng.randrange(1, 600), rng.randrange(1, 440))])
            o.write(base + 0x12 * row + 0xC, '<hh', x, y)
        placed.append(o.read(base + 0x12 * row, '<b8xbbxhhb'))
    o.write(MENU + 0xE8 + 1, '<B', 0)
    saved_stubs = dict(o.stubs)
    o.stubs.update(place_stubs(o))
    try:
        o.call(DRAW_STANDARD_MENUS, 1, ecx=MENU)
    finally:
        o.stubs = saved_stubs
    rows = [o.read(base + 0x12 * row, '<b8xbbxhhb') for row in range(12)]
    notl = o.read(MENU + F_NOT_LOADED, '<B')[0]
    out.write(f'place {w} {h} {page} {notl} ' + ','.join(map(str, slots)) + ' ' + ';'.join(','.join(map(str, r)) for r in placed) + NL)
    out.write('result ' + ';'.join(','.join(map(str, r)) for r in rows) + NL)


def prepare(args):
    oracle = InputOracle(args.exe)
    rng = random.Random(0x5773D0)
    counts = {'map': 0, 'user': 0, 'place': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        out.write('screens ' + oracle.table.hex() + '\n')
        for _ in range(args.cases):
            map_case(oracle, rng, out)
            counts['map'] += 1
        for _ in range(args.cases):
            user_case(oracle, rng, out)
            counts['user'] += 1
        for _ in range(args.cases // 4):
            place_case(oracle, rng, out)
            counts['place'] += 1
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original CMenuManager::AdditionalOptionInput (0x5773D0), UserInput '
                          '(0x57FD70) and CRadar map transforms; ProcessUserInput, CheckSliderMovement, '
                          'blips, audio and CText recorded or answered by stubs'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=600)
    prepare(parser.parse_args())

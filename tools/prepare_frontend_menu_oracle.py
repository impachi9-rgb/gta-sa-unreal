"""Run CMenuManager of the 1.0 US executable in Unicorn for tests/frontend_menu_comparison.cpp.

The screen table aScreens (0x8CE008) is written out as it is in the image. The functions that
move between screens run as they are: ProcessUserInput (0x57B480), ProcessMenuOptions
(0x576FE0), ProcessPCMenuOptions (0x57CD50), ProcessMissionPackNewGame (0x57D520),
SwitchToNewScreen (0x573680), DoSettingsBeforeStartingAGame (0x573330),
JumpToGenericMessageScreen (0x576AE0), ProcessFileActions (0x578D60), CheckSliderMovement
(0x573440), GetNumberOfMenuOptions (0x573E70), CheckForMenuClosing (0x576B70), Initialise
(0x5744D0) and DrawFrontEnd (0x57C290) up to DrawBackground. Every call that leaves them is
answered by a named stub; a call to anything else stops the run, so nothing runs unnoticed.
C_PcSave::PopulateSlotInfo (0x619140) runs over slot files held in memory, with CFileMgr,
CText::Get and sprintf answered here.

Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

MENU = 0xBA6748           # FrontEndMenuManager
MENU_SIZE = 0x1B78
SCREENS = 0x8CE008        # aScreens: 44 screens of 0xE2 bytes
SCREEN_SIZE, SCREEN_COUNT = 0xE2, 44
SLOTS = 0xC16EBC          # CGenericGameStorage::ms_Slots
SLOT_NAMES, SLOT_DATES = 0xC16368, 0xC16138   # ms_SlotFileName (0x104 each), ms_SlotSaveDate (0x46 each)
MISSION_PACK = 0xB72910
HAS_CHEATED = 0x96918C
OPTIONS_PAGE, OPTIONS_COUNT = 0x8CDFF0, 0xBA8269   # GetNumberOfMenuOptions' cache
FILE_WAIT = 0xBA8284      # ProcessFileActions' three "drawn once" flags
ESC_NEW, ESC_OLD = 0xB733A8, 0xB73138

# CMenuManager fields.
F_TARGET_BLIP, F_SHUT_DOWN, F_START_UP, F_RADIO = 0x2C, 0x32, 0x33, 0x52
F_ENTRY, F_ACTIVE, F_RESTART, F_SAVE_MENU, F_LOAD = 0x54, 0x5C, 0x5D, 0x5F, 0x60
F_AA, F_AA_SHOWN, F_NOT_LOADED, F_ONLY_SAVE = 0xC8, 0xCC, 0xE9, 0xF4
F_PAGE, F_PREVIOUS, F_SELECTED, F_NOT_RETUNING = 0x15D, 0x15E, 0x15F, 0x1AE9
F_SCROLL_DIR, F_SCROLL_SPEED, F_BRIEF_ROW = 0x0, 0x4, 0x8   # the stats scroll and the Brief row

PROCESS_USER_INPUT, SWITCH, FILE_ACTIONS, CLOSING, DRAW_FRONT_END = 0x57B480, 0x573680, 0x578D60, 0x576B70, 0x57C290
POPULATE_SLOT_INFO = 0x619140

# The functions that run as they are (begin, end).
NATIVE = [
    (0x573330, 0x5733E0), (0x573440, 0x573680), (0x573680, 0x573840), (0x573E70, 0x573EE0),
    (0x5744D0, 0x574630), (0x576AE0, 0x576B70), (0x576B70, 0x576FE0), (0x576FE0, 0x5773D0),
    (0x578D60, 0x578F50), (0x57B480, 0x57B750), (0x57C290, 0x57C490), (0x57CD10, 0x57CD50),
    (0x57CD50, 0x57D520), (0x57D520, 0x57D720),
    (0x821F40, 0x822064),   # strncpy
    (0x821B40, 0x821BB5),   # _ftol
    # Single instructions of these functions that the image keeps elsewhere (a jump out and back).
    (0x4022F1, 0x4022FC), (0x4067CC, 0x4067D8),
]
# PopulateSlotInfo, CMessages::InsertNumberInString, AsciiToGxtChar, GxtCharToAscii (0x69F8C0), strncmp.
POPULATE_NATIVE = [(0x619140, 0x6193A2), (0x69DE90, 0x69E02C), (0x718600, 0x71861E), (0x69F8C0, 0x69F90E),
                   (0x8214D0, 0x821509)]

AUDIO_STOP_RADIO, AUDIO_START_RADIO, AUDIO_RESET = -1, -2, -3


class MenuOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.native = list(NATIVE)
        self.error = None
        self.audio, self.saves, self.calls = [], 0, []
        self.config = {'valid': 1, 'delete': 1, 'save': 1, 'retune': 0}
        self.files, self.text, self.handles, self.corrupt = {}, {}, {}, set()
        self.table = bytes(self.uc.mem_read(SCREENS, SCREEN_SIZE * SCREEN_COUNT))
        self.statics = {address: bytes(self.uc.mem_read(address, size))
                        for address, size in ((OPTIONS_PAGE, 4), (OPTIONS_COUNT, 1))}
        self.pad = self.alloc(bytes(0x200))
        self.ped = self.alloc(bytes(0x800))
        self.modes = self.alloc(struct.pack('<10I', *([self.alloc(b'640x480x32\0')] * 10))) + 4
        self.scratch = self.alloc(bytes(0x400))
        arg = lambda index: self.read(self.uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * index, '<I')[0]
        sound = lambda value: (lambda: self.audio.append(value))
        note = lambda name: (lambda: self.calls.append(name))
        nothing = lambda: None
        # address: (bytes the callee pops, answer). Callers of cdecl functions pop for themselves.
        self.stubs = {
            # CAudioEngine.
            0x506EA0: (12, lambda: self.audio.append(arg(0))),      # ReportFrontendAudioEvent
            0x506F70: (8, sound(AUDIO_STOP_RADIO)), 0x507DC0: (8, sound(AUDIO_START_RADIO)),
            0x507A90: (0, sound(AUDIO_RESET)), 0x507750: (0, nothing), 0x506FF0: (0, lambda: self.config['retune']),
            0x506F90: (4, nothing), 0x506F80: (4, nothing), 0x506DE0: (4, nothing), 0x506E10: (4, nothing),
            0x507040: (0, lambda: 7),
            # CMenuManager functions outside the transitions.
            0x57C660: (0, self.count_save), 0x57E4D0: (0, lambda: 0), 0x573AE0: (4, note('defaults')),
            0x573260: (4, nothing), 0x573A00: (4, nothing), 0x57C520: (0, nothing), 0x574630: (0, nothing),
            0x572EC0: (0, nothing), 0x57B750: (0, nothing), 0x573A60: (0, nothing),
            # Saves.
            0x619060: (4, self.save_slot), 0x6190D0: (4, self.delete_slot), 0x619140: (0, note('populate')),
            0x5D1380: (0, lambda: self.config['valid']),
            # The rest of the game.
            0x4D9C10: (0, lambda: 7), 0x587CE0: (0, note('clearblip')), 0x55BC50: (0, nothing),
            0x588BB0: (0, nothing), 0x50BF00: (12, nothing), 0x50AC20: (8, nothing), 0x50B5D0: (0, nothing),
            0x538860: (0, nothing), 0x821BB5: (0, nothing), 0x538900: (0, lambda: 0), 0x5389D0: (0, nothing),
            0x53FB70: (0, lambda: self.pad), 0x7F84E0: (0, lambda: 4), 0x7F8A90: (0, nothing),
            0x7F3530: (0, nothing), 0x745AF0: (0, lambda: self.modes), 0x49EA50: (0, lambda: 0),
            0x49EA40: (4, nothing), 0x747200: (8, nothing), 0x745CA0: (0, lambda: 0),
            0x56E210: (0, lambda: self.ped), 0x53D690: (0, nothing), 0x53D840: (0, nothing),
            0x531F20: (0, nothing), 0x541A70: (8, nothing), 0x53F1E0: (0, nothing), 0x541BD0: (0, nothing),
            0x561B00: (0, nothing), 0x561B10: (0, nothing), 0x561AF0: (0, nothing), 0x580750: (0, nothing),
            0x719500: (0, nothing), 0x727350: (0, nothing), 0x719800: (0, nothing), 0x734750: (0, nothing),
            0x585B20: (0, nothing), 0x541D70: (0, nothing), 0x5387D0: (0, nothing), 0x745C70: (0, nothing),
            0x7046D0: (0, nothing), 0x745A70: (0, lambda: 8),
        }
        self.uc.hook_add(UC_HOOK_CODE, self.step)

    def count_save(self):
        self.saves += 1

    def selected(self):
        return self.read(MENU + F_SELECTED, '<B')[0]

    def save_slot(self):
        # C_PcSave::SaveSlot returns 0 when the game was written.
        if self.config['save']:
            self.write(SLOTS + 4 * (self.selected() & 7), '<i', 0)
            return 0
        return 2

    def delete_slot(self):
        if self.config['delete']:
            self.write(SLOTS + 4 * (self.selected() & 7), '<i', 1)
            return 1
        return 0

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def cstring(self, address, limit=256):
        return bytes(self.uc.mem_read(address, limit)).split(b'\0')[0]

    def step(self, uc, address, _size, _data):
        if address >= 0x3000000 or any(begin <= address < end for begin, end in self.native):
            return
        stub = self.stubs.get(address)
        if stub is None:
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.error = f'call to {address:#x} (from {self.read(sp, "<I")[0]:#x}) has no stub'
            uc.emu_stop()
            return
        try:
            result = stub[1]()
        except Exception as error:  # Unicorn does not pass a hook's exception on
            self.error = f'stub {address:#x}: {error!r}'
            uc.emu_stop()
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        if isinstance(result, int):
            uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + stub[0])

    def call(self, address, *args, ecx=None):
        self.error = None
        try:
            return super().call(address, *args, ecx=ecx)
        except Exception:
            if self.error:
                raise RuntimeError(self.error) from None
            raise

    # --- transitions -------------------------------------------------------------------------

    def start(self, case):
        self.uc.mem_write(SCREENS, self.table)
        for address, data in self.statics.items():
            self.uc.mem_write(address, data)
        self.uc.mem_write(FILE_WAIT, bytes(3))
        self.uc.mem_write(MENU, bytes(MENU_SIZE))
        self.uc.mem_write(self.pad, bytes(0x200))
        self.write(MENU + F_NOT_LOADED, '<B', case['not_loaded'])
        self.write(MENU + F_PAGE, '<b', case['page'])
        self.write(MENU + F_ENTRY, '<i', case['entry'])
        self.write(MENU + F_ONLY_SAVE, '<B', case['only_save'])
        self.write(MENU + F_ACTIVE, '<B', case['active'])
        self.write(MENU + F_NOT_RETUNING, '<B', 1)
        self.write(MENU + F_AA, '<ii', 1, 1)
        self.write(MENU + F_TARGET_BLIP, '<i', case['blip'])
        self.write(SLOTS, '<8i', *case['slots'])
        self.write(MISSION_PACK, '<B', 0)
        self.write(HAS_CHEATED, '<B', case['cheated'])
        self.write(ESC_NEW, '<H', 0)
        self.write(ESC_OLD, '<H', 0)
        direction, speed, row = case['scroll']
        self.write(MENU + F_SCROLL_DIR, '<b', direction)
        self.write(MENU + F_SCROLL_SPEED, '<I', speed)
        self.write(MENU + F_BRIEF_ROW, '<B', row)

    def run(self, operation):
        self.audio, self.saves, self.calls = [], 0, []
        kind = operation[0]
        if kind == 'input':
            self.call(PROCESS_USER_INPUT, *operation[1:5], operation[5] & 0xFF, ecx=MENU)
        elif kind == 'switch':
            self.call(SWITCH, operation[1] & 0xFF, ecx=MENU)
        elif kind == 'files':
            self.config.update(valid=operation[1], delete=operation[2], save=operation[3])
            self.call(FILE_ACTIONS, ecx=MENU)
        elif kind == 'closing':
            self.write(ESC_NEW, '<H', 255 if operation[1] else 0)
            self.config['retune'] = operation[2]
            self.call(CLOSING, ecx=MENU)
            self.config['retune'] = 0
        elif kind == 'draw':
            self.call(DRAW_FRONT_END, ecx=MENU)
        elif kind == 'startup':    # WinMain's state 6 (0x748C6B): both flags
            self.write(MENU + F_START_UP, '<B', 1)
            self.write(MENU + F_NOT_LOADED, '<B', 1)
        elif kind == 'loaded':     # WinMain's state 8 (0x748D0F)
            self.write(MENU + F_NOT_LOADED, '<B', 0)
        elif kind == 'savemenu':   # the script command that opens the save menu
            self.write(MENU + F_SAVE_MENU, '<B', 1)
        else:
            raise ValueError(kind)

    def state(self):
        one = lambda offset, fmt: self.read(MENU + offset, fmt)[0]
        page = one(F_PAGE, '<b')
        row = SCREENS + SCREEN_SIZE * page if 0 <= page < SCREEN_COUNT else None
        text = lambda address: (self.cstring(address, 8).decode('latin-1') or '-') if row is not None else '?'
        target = self.read(row + 0x26, '<b')[0] if row is not None else 0
        return ' '.join(map(str, [
            page, one(F_ENTRY, '<i'), one(F_PREVIOUS, '<b'), one(F_ACTIVE, '<B'), one(F_SHUT_DOWN, '<B'),
            one(F_START_UP, '<B'), one(F_RESTART, '<B'), one(F_LOAD, '<B'), one(F_SELECTED, '<b'),
            one(F_ONLY_SAVE, '<B'), one(F_SAVE_MENU, '<B'), one(F_NOT_LOADED, '<B'), one(F_TARGET_BLIP, '<i'),
            self.read(MISSION_PACK, '<B')[0], self.read(HAS_CHEATED, '<B')[0],
            text(row), text(row + 0xB) if row is not None else '?', target,
            ','.join(map(str, self.read(SLOTS, '<8i'))),
            ','.join(str(value if value < 0x80000000 else value - (1 << 32)) for value in self.audio) or '-',
            self.saves, ','.join(self.calls) or '-',
            one(F_SCROLL_DIR, '<b'), f"{one(F_SCROLL_SPEED, '<I'):x}", one(F_BRIEF_ROW, '<B')]))

    # --- slot listing ------------------------------------------------------------------------

    def populate(self, files, corrupt, text):
        """C_PcSave::PopulateSlotInfo over files (slot -> bytes or None)."""
        self.files, self.corrupt, self.text, self.handles = files, corrupt, text, {}
        saved_native, saved_stubs = self.native, dict(self.stubs)
        self.native = list(POPULATE_NATIVE)
        arg = lambda index: self.read(self.uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * index, '<I')[0]
        self.strings = {}

        def sprintf():
            fmt = self.cstring(arg(1)).decode('ascii')
            if fmt == '%d':
                out = b'%d' % struct.unpack('<i', struct.pack('<I', arg(2)))[0]
            elif fmt == '%s%i%s':
                out = f'slot{arg(3)}'.encode()
            elif fmt == '%02d %s %04d %02d:%02d:%02d':
                month = self.cstring(arg(3)) if arg(3) else b'(null)'
                out = b'%02d %s %04d %02d:%02d:%02d' % (arg(2), month, arg(4), arg(5), arg(6), arg(7))
            else:
                raise RuntimeError(f'sprintf format {fmt!r}')
            self.uc.mem_write(arg(0), out + b'\0')
            return len(out)

        def open_file():
            name = self.cstring(arg(0)).decode('ascii')
            data = self.files.get(int(name[4:]) - 1)
            if data is None:
                return 0
            handle = 0x1000 + len(self.handles)
            self.handles[handle] = [data, 0]
            return handle

        def seek():
            self.handles[arg(0)][1] = arg(1)
            return 0

        def read():
            data, position = self.handles[arg(0)]
            chunk = data[position:position + arg(2)]
            self.uc.mem_write(arg(1), chunk)
            self.handles[arg(0)][1] += len(chunk)
            return len(chunk)

        def get_text():
            key = self.cstring(arg(0)).decode('ascii')
            if key not in self.strings:
                self.strings[key] = self.alloc(self.text[key] + b'\0')
            return self.strings[key]

        self.stubs = {0x821BB5: (0, sprintf), 0x538900: (0, open_file), 0x538950: (0, read), 0x538990: (0, seek),
                      0x5389D0: (0, lambda: 0), 0x6A0050: (4, get_text),
                      # CheckDataNotCorrupt(slot, file name): answered per slot.
                      0x5D1170: (0, lambda: 0 if arg(0) in self.corrupt else 1)}
        try:
            self.call(POPULATE_SLOT_INFO, ecx=0xC17034)
        finally:
            self.native, self.stubs = saved_native, saved_stubs
        rows = []
        for slot in range(8):
            rows.append((self.read(SLOTS + 4 * slot, '<i')[0], self.cstring(SLOT_NAMES + 0x104 * slot),
                         self.cstring(SLOT_DATES + 0x46 * slot)))
        return rows


ACTIONS = ['input']


def screen_rows(table, page):
    """The actions of a screen's twelve rows."""
    return [table[SCREEN_SIZE * page + 0xA + 0x12 * row] for row in range(12)]


def random_slots(rng):
    return [rng.choice([0, 0, 1, 1, 1, 2]) for _ in range(8)]


def safe(operation, page):
    """Back on a screen without a parent (-1) leaves the table; the menu never does it."""
    if page in (16, 34, 41) or not 0 <= page < SCREEN_COUNT:
        if operation[0] == 'input' and operation[4]:
            return False
        if operation[0] == 'switch' and operation[1] == -2:
            return False
    return 0 <= page < SCREEN_COUNT or operation[0] not in ('input', 'switch', 'draw', 'files')


SPEEDS = [0, 0x43160000, 0x41A00000, 0x42970000]   # 0, 150, 20, 75.5


def random_scroll(rng):
    return (rng.randrange(2), rng.choice(SPEEDS), rng.randrange(3, 20))


def write_transitions(oracle, out, rng, count):
    counts = {'cases': 0, 'operations': 0}
    cases = []
    # Every row of every screen with every key, before a game exists and during one.
    for not_loaded in (0, 1):
        for page in range(SCREEN_COUNT - 1):
            rows = screen_rows(oracle.table, page)
            for entry in range(12):
                if entry and not rows[entry]:
                    break
                for keys in ((1, 0, 0, 0, 0), (0, 1, 0, 0, 0), (0, 0, 1, 0, 0), (0, 0, 0, 1, 0),
                             (0, 0, 0, 0, -1), (0, 0, 0, 0, 1)):
                    cases.append(({'not_loaded': not_loaded, 'page': page, 'entry': entry,
                                   'only_save': int(rng.random() < 0.15), 'active': 1, 'blip': rng.choice([0, 0, 5]),
                                   'slots': random_slots(rng), 'cheated': rng.randrange(2),
                                   'scroll': random_scroll(rng)},
                                  [('input', *keys), ('files', 1, 1, 1), ('files', 1, 1, 1)]))
    # Sequences.
    for _ in range(count):
        start = {'not_loaded': rng.randrange(2), 'page': rng.choice([34, 41, 42, 1, 9, 10, 16, rng.randrange(43)]),
                 'entry': 0, 'only_save': int(rng.random() < 0.1), 'active': int(rng.random() < 0.85),
                 'blip': rng.choice([0, 0, 5]), 'slots': random_slots(rng), 'cheated': int(rng.random() < 0.3),
                 'scroll': random_scroll(rng)}
        rows = screen_rows(oracle.table, start['page'])
        start['entry'] = rng.randrange(max(1, sum(1 for action in rows if action)))
        operations = []
        for _ in range(rng.randrange(3, 14)):
            kind = rng.random()
            if kind < 0.55:
                key = rng.choice(['down', 'down', 'up', 'enter', 'enter', 'enter', 'back', 'left', 'right', 'mixed'])
                operations.append(('input', int(key == 'down'), int(key == 'up'), int(key == 'enter'),
                                   int(key == 'back'), {'left': -1, 'right': 1}.get(key, 0))
                                  if key != 'mixed' else
                                  ('input', rng.randrange(2), rng.randrange(2), rng.randrange(2), rng.randrange(2),
                                   rng.choice([-1, 0, 1])))
            elif kind < 0.63:
                operations.append(('switch', rng.choice([-2, -2, 0, 0, rng.randrange(1, 44)])))
            elif kind < 0.78:
                operations.append(('files', int(rng.random() < 0.8), int(rng.random() < 0.8), int(rng.random() < 0.8)))
            elif kind < 0.86:
                operations.append(('draw',))
            elif kind < 0.95:
                operations.append(('closing', int(rng.random() < 0.5), int(rng.random() < 0.1)))
            elif kind < 0.97:
                operations.append(('startup',))
            elif kind < 0.985:
                operations.append(('loaded',))
            else:
                operations.append(('savemenu',))
        cases.append((start, operations))
    for start, operations in cases:
        oracle.start(start)
        out.write('case {not_loaded} {page} {entry} {only_save} {active} {blip} {cheated} '.format(**start)
                  + ','.join(map(str, start['slots'])) + ' {} {:x} {}\n'.format(*start['scroll']))
        for operation in operations:
            page = oracle.read(MENU + F_PAGE, '<b')[0]
            if not safe(operation, page):
                continue
            entry = oracle.read(MENU + F_ENTRY, '<i')[0]
            if not 0 <= entry < 12:
                break
            oracle.run(operation)
            out.write('op ' + ' '.join(map(str, operation)) + '\n')
            out.write('state ' + oracle.state() + '\n')
            counts['operations'] += 1
        counts['cases'] += 1
    return counts


def slot_file(rng, name, time):
    """The start of a save: "BLOCK", then the simple variables (0x138 bytes)."""
    variables = bytearray(rng.randbytes(0x138))
    variables[4:4 + 100] = (name + b'\0' * 100)[:100]
    variables[0x11E:0x11E + 16] = struct.pack('<8H', *time)
    data = b'BLOCK' + bytes(variables) + rng.randbytes(64)
    return data


def write_slots(oracle, out, rng, count):
    text = {f'MONTH{month}': name for month, name in enumerate(
        (b'Jan', b'Feb', b'Mar', b'Apr', b'May', b'Jun', b'Jul', b'Aug', b'Sep', b'Oct', b'Nov', b'Dec'), 1)}
    text['FEC_SLC'] = b'Slot ~1~ is corrupted'
    out.write('text ' + ' '.join(f'{key}={value.hex()}' for key, value in sorted(text.items())) + '\n')
    names = [b'Ryder', b'In the Beginning', b'Big Smoke', b'Sweet & Kendl', b'THIS FILE IS NOT VALID YET',
             b'THIS FILE IS NOT VALID YET and more', b'THIS FILE IS NOT', b'', b'A' * 23, b'B' * 24, b'C' * 25,
             b'D' * 60, b'E' * 99, bytes(range(0x80, 0xC0)), b'Reuniting the Families']
    for _ in range(count):
        files, corrupt = {}, set()
        for slot in range(8):
            if rng.random() < 0.3:
                files[slot] = None
                continue
            month = rng.choice([1, 2, 6, 10, 11, 12, 12, 0, 13, 255, rng.randrange(1, 13)])
            time = (rng.randrange(1990, 2040), month, rng.randrange(7), rng.randrange(1, 32), rng.randrange(24),
                    rng.randrange(60), rng.randrange(60), rng.randrange(1000))
            files[slot] = slot_file(rng, rng.choice(names), time)
            if rng.random() < 0.2:
                corrupt.add(slot)
        rows = oracle.populate(files, corrupt, text)
        out.write('slots\n')
        for slot in range(8):
            data = files[slot]
            out.write(f'file {int(slot in corrupt)} ' + (data.hex() if data is not None else '-') + '\n')
            state, name, date = rows[slot]
            out.write(f'slot {state} {name.hex() or "-"} {date.hex() or "-"}\n')
    return {'slot_listings': count}


def prepare(args):
    oracle = MenuOracle(args.exe)
    rng = random.Random(0x4D454E55)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        out.write('screens ' + oracle.table.hex() + '\n')
        counts = write_transitions(oracle, out, rng, args.cases)
        counts.update(write_slots(oracle, out, rng, args.listings))
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; aScreens (0x8CE008) from the image; original CMenuManager::ProcessUserInput '
                          '(0x57B480), ProcessMenuOptions, ProcessPCMenuOptions, ProcessMissionPackNewGame, '
                          'SwitchToNewScreen, DoSettingsBeforeStartingAGame, JumpToGenericMessageScreen, '
                          'ProcessFileActions, CheckSliderMovement, CheckForMenuClosing, Initialise, DrawFrontEnd '
                          'up to DrawBackground and C_PcSave::PopulateSlotInfo (0x619140); calls leaving them '
                          'answered by stubs (audio calls and SaveSettings recorded)'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=3000)
    parser.add_argument('--listings', type=int, default=300)
    prepare(parser.parse_args())

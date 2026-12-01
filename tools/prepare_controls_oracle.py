"""Run the 1.0 US player controls in Unicorn and write a fixture for tests/controls_comparison.cpp.

These run unmodified: CControllerConfigManager::InitDefaultControlConfiguration (0x530640),
InitDefaultControlConfigMouse (0x52F6F0), SetControllerKeyAssociatedWithAction (0x530490),
SetMouseButtonAssociatedWithAction (0x52F590), ClearSettingsAssociatedWithAction (0x52FD70),
ResetSettingOrder (0x52F5F0), MakeControllerActionsBlank (0x530500), LoadSettings (0x530530),
SaveSettings (0x52D200), GetIsKeyboardKeyDown (0x52DDB0), GetIsMouseButtonDown / Up (0x52EF30,
0x52F020), AffectPadFromKeyBoard (0x531140) and AffectPadFromMouse (0x5314A0) with the
AffectControllerStateOn_ButtonDown_* functions they call, CPad::Update (0x541C40) with
ReconcileTwoControllersInput (0x53F530), CPlayerInfo::EvaluateCarPosition (0x56DAD0) with
CGeneral::GetATanOfXY, and the CPad queries listed in PAD_QUERIES.

Substituted: CFileMgr::Read / Write / Seek (a Python buffer), CWorld::FindPlayerVehicle and
FindPlayerPed (the case's pointers; the ped has only its state at +0x530) and
Win::GTATranslateShiftKey (does nothing: the shift keys are part of the case's keyboard state).

The keyboard state is written through a map from key code to CKeyboardState field that the
script measures with GetIsKeyboardKeyDown itself. Only generated data is written; no
executable bytes are stored. Needs unicorn.

Usage: python tools/prepare_controls_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
import hashlib
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN, STACK, SCRATCH = 0x3000000, 0x20F0000, 0x3080000

CONFIG = 0xB70198
ACTIONS, CHECKERS, MOUSE_FOUND = CONFIG + 0xB70, CONFIG + 0x12D0, CONFIG + 0x12E0
ACTION_COUNT, NULL_KEY = 59, 0x420
PAD = 0xB73458
NEW, OLD, TEMP_KEY, TEMP_JOY, TEMP_MOUSE = PAD, PAD + 0x30, PAD + 0x78, PAD + 0xA8, PAD + 0xD8
MODE, DISABLE = PAD + 0x10A, PAD + 0x10E
KEYS, KEY_FIELDS = 0xB73190, 0x138   # CPad::NewKeyState: int16 fields up to CPad::padNumber
MOUSE = 0xB73418                      # CPad::NewMouseControllerState
PAD_NUMBER, MENU_ACTIVE, CONTROL_METHOD, LANGUAGE = 0xB73400, 0xBA67A4, 0xBA6818, 0xBA67C8
CAMERA_ACTIVE, CAMERA_MODE = 0xB6F081, 0xB6F1A8
FAKE_PED, FAKE_VEHICLE = SCRATCH + 0x1000, SCRATCH + 0x2000

INIT_DEFAULT, INIT_MOUSE = 0x530640, 0x52F6F0
SET_KEY, SET_MOUSE, CLEAR, BLANK = 0x530490, 0x52F590, 0x52FD70, 0x530500
LOAD, SAVE = 0x530530, 0x52D200
KEY_DOWN, MOUSE_DOWN, MOUSE_UP = 0x52DDB0, 0x52EF30, 0x52F020
AFFECT_KEYBOARD, AFFECT_MOUSE, PAD_UPDATE = 0x531140, 0x5314A0, 0x541C40
EVALUATE_CAR = 0x56DAD0
CAR_ENTITY, PED_ENTITY, CAR_MATRIX, PED_MATRIX, BEST = (SCRATCH + 0x3000, SCRATCH + 0x3400, SCRATCH + 0x3800,
                                                    SCRATCH + 0x3C00, SCRATCH + 0x4000)

# (address, result: b bool, c int8, h int16, argument: '' none, 'f' the case's flag, 'z' a null ped)
PAD_QUERIES = [(0x540610, 'b', ''), (0x540640, 'b', ''), (0x5400D0, 'b', ''), (0x540340, 'c', 'f'),
               (0x540390, 'c', 'f'), (0x5406B0, 'b', ''), (0x540850, 'b', ''), (0x540880, 'b', ''),
               (0x5408B0, 'b', 'z'), (0x540B30, 'b', ''), (0x540B80, 'b', ''), (0x541190, 'b', ''),
               (0x5411B0, 'b', ''), (0x5411D0, 'b', ''), (0x541200, 'b', ''), (0x541230, 'b', ''),
               (0x541260, 'b', ''), (0x540530, 'b', ''), (0x53FF30, 'b', ''), (0x53FF70, 'b', ''),
               (0x53FC10, 'h', ''), (0x53FC50, 'h', ''), (0x53FF90, 'h', ''), (0x53FFE0, 'h', '')]

CODES = list(range(-2, 258)) + list(range(996, 1062)) + [2000]
CAMERA_MODES = [4, 4, 4, 0x10, 7, 8, 0x33, 0x22, 0x2E, 18, 53, 3]


class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
        image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(RETURN, 0x100000)
        for va, size, raw in image.sections:
            self.uc.mem_write(va, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\xC3' * 0x100)
        self.file, self.at, self.written = b'', 0, bytearray()
        self.vehicle = self.ped = 0
        self.stubs = {0x538950: self.file_read, 0x538970: self.file_write, 0x538990: self.file_seek,
                      0x56E0D0: lambda uc: self.ret(uc, self.vehicle), 0x56E210: lambda uc: self.ret(uc, self.ped),
                      0x747CD0: lambda uc: self.ret(uc, 0)}
        for address in self.stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=address, end=address)

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def dispatch(self, uc, address, size, _):
        self.stubs[address](uc)

    def ret(self, uc, value):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4)

    def arg(self, uc, index):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack('<I', uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def file_read(self, uc):
        buffer, size = self.arg(uc, 1), self.arg(uc, 2)
        data = self.file[self.at:self.at + size]
        if data:
            uc.mem_write(buffer, data)
        self.at += len(data)
        self.ret(uc, len(data))

    def file_write(self, uc):
        buffer, size = self.arg(uc, 1), self.arg(uc, 2)
        self.written += uc.mem_read(buffer, size)
        self.ret(uc, size)

    def file_seek(self, uc):
        offset, origin = self.arg(uc, 1), self.arg(uc, 2)
        self.at = offset if origin == 0 else self.at + offset
        self.ret(uc, 0)

    def call(self, address, *args, ecx=CONFIG):
        self.uc.mem_write(STACK, struct.pack('<' + 'I' * (len(args) + 1), RETURN, *(a & 0xFFFFFFFF for a in args)))
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.reg_write(UC_X86_REG_ECX, ecx)
        self.uc.reg_write(UC_X86_REG_EAX, 0)
        self.uc.emu_start(address, RETURN, count=2_000_000)
        if self.uc.reg_read(UC_X86_REG_EIP) != RETURN:
            raise RuntimeError(f'{address:#x} did not return')
        return self.uc.reg_read(UC_X86_REG_EAX)

    # --- the action table -----------------------------------------------------------------
    def table(self):
        return list(self.read(ACTIONS, f'<{ACTION_COUNT * 8}i'))

    def set_table(self, values):
        self.write(ACTIONS, f'<{ACTION_COUNT * 8}i', *values)

    def checkers(self):
        return list(self.read(CHECKERS, '<16B'))

    def blank(self):
        self.call(BLANK)
        self.write(CHECKERS, '<17B', *([0] * 17))

    # --- devices --------------------------------------------------------------------------
    def measure_keys(self):
        """code -> field index of CKeyboardState, measured with GetIsKeyboardKeyDown."""
        index = {code: 0 for code in CODES}
        for bit in range(9):
            self.uc.mem_write(KEYS, bytes(KEY_FIELDS * 2))
            for field in range(KEY_FIELDS):
                if ((field + 1) >> bit) & 1:
                    self.write(KEYS + field * 2, '<h', 1)
            for code in CODES:
                if code >= 0 and self.call(KEY_DOWN, code) & 0xFF:
                    index[code] |= 1 << bit
        fields = {code: value - 1 for code, value in index.items() if value}
        if len(set(fields.values())) != len(fields):
            raise RuntimeError('two key codes read one field')
        for code, field in fields.items():  # each code reads its field alone
            self.uc.mem_write(KEYS, bytes(KEY_FIELDS * 2))
            self.write(KEYS + field * 2, '<h', 1)
            down = [other for other in fields if self.call(KEY_DOWN, other) & 0xFF]
            if down != [code]:
                raise RuntimeError(f'key {code}: {down}')
        self.key_fields = fields
        return fields

    def set_keys(self, down):
        self.uc.mem_write(KEYS, bytes(KEY_FIELDS * 2))
        for code in down:
            self.write(KEYS + self.key_fields[code] * 2, '<h', 255)

    def measure_mouse(self):
        """button -> field index of CMouseControllerState (-1: none), and the buttons that read up."""
        buttons = {}
        for button in range(-1, 10):
            found = -1
            for field in range(7):
                self.uc.mem_write(MOUSE, bytes(7))
                self.write(MOUSE + field, '<B', 1)
                if self.call(MOUSE_DOWN, button) & 0xFF:
                    if found != -1 or self.call(MOUSE_UP, button) & 0xFF:
                        raise RuntimeError('mouse button reads two fields')
                    found = field
            self.uc.mem_write(MOUSE, bytes(7))
            buttons[button] = (found, self.call(MOUSE_UP, button) & 0xFF)
        return buttons

    def context(self, case):
        self.write(PAD_NUMBER, '<B', case['padNumber'])
        self.write(MENU_ACTIVE, '<B', case['menu'])
        self.write(CONTROL_METHOD, '<B', case['method'])
        self.write(CAMERA_ACTIVE, '<B', 0)
        self.write(CAMERA_MODE, '<h', case['camera'])
        self.write(DISABLE, '<h', case['disable'])
        self.vehicle = FAKE_VEHICLE if case['vehicle'] else 0
        self.ped = FAKE_PED if case['ped'] else 0
        self.write(FAKE_PED + 0x530, '<i', case['pedState'])


def numbers(values):
    return ' '.join(str(v) for v in values)


def random_state(rng, busy):
    """A CControllerState: 24 int16."""
    if rng.random() >= busy:
        return [0] * 24
    return [rng.choice([0, 0, 0, 255, 128, -128, 1, -1, rng.randrange(-200, 256)]) for _ in range(24)]


def random_context(rng):
    return {'padNumber': int(rng.random() < 0.04), 'menu': int(rng.random() < 0.06),
            'method': int(rng.random() < 0.3), 'camera': rng.choice(CAMERA_MODES),
            'disable': int(rng.random() < 0.15), 'vehicle': int(rng.random() < 0.6),
            'ped': int(rng.random() < 0.95), 'pedState': rng.choice([0x32, 0x32, 0x32, 1, 0x3F])}


def context_text(case):
    driving = int(case['vehicle'] and case['ped'] and case['pedState'] == 0x32)
    return numbers([case['padNumber'], case['menu'], driving, case['disable'], case['camera'], case['method']])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('executable', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261115)
    parser.add_argument('--cases', type=int, default=1500)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    oracle = Oracle(args.executable)
    out = []

    # The keys and mouse buttons the executable knows.
    fields = oracle.measure_keys()
    out.append('keys ' + numbers(sorted(fields)))
    mouse = oracle.measure_mouse()
    out.append('mouse ' + numbers(v for button in sorted(mouse) for v in (button, *mouse[button])))
    valid = sorted(fields)

    # Defaults for every language and set of mouse buttons.
    for language in (0, 1, 2, 3):
        for mask in (0, 0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b00111):
            oracle.blank()
            oracle.write(LANGUAGE, '<B', language)
            oracle.call(INIT_DEFAULT)
            oracle.uc.mem_write(SCRATCH, bytes((mask >> bit) & 1 for bit in range(5)) + bytes(3))
            oracle.call(INIT_MOUSE, SCRATCH)
            out.append(f'defaults {language} {mask} {oracle.read(MOUSE_FOUND, "<B")[0]} ' + numbers(oracle.table()))
    oracle.write(LANGUAGE, '<B', 0)

    # Rebinding: SetControllerKeyAssociatedWithAction, the mouse variant and clearing.
    for _ in range(args.cases // 5):
        oracle.blank()
        defaults = int(rng.random() < 0.5)
        if defaults:
            oracle.call(INIT_DEFAULT)
        operations = []
        for _ in range(rng.randrange(1, 14)):
            action = rng.randrange(0, 6) if rng.random() < 0.7 else rng.randrange(ACTION_COUNT)
            kind = rng.choice('sssmc')
            if kind == 's':
                key = rng.choice(valid) if rng.random() < 0.9 else NULL_KEY
                # The executable writes any type; types 2 and 3 with a zero key are blank.
                op = (0, action, key if rng.random() < 0.9 else 0, rng.randrange(4))
                oracle.call(SET_KEY, op[1], op[2], op[3])
            elif kind == 'm':
                op = (1, action, rng.randrange(0, 8), 0)
                oracle.call(SET_MOUSE, op[1], op[2])
            else:
                op = (2, action, 0, rng.randrange(4))
                oracle.call(CLEAR, op[1], op[3])
            operations.extend(op)
        out.append(f'edit {defaults} {len(operations) // 4} {numbers(operations)} {numbers(oracle.table())}')

    # gta_sa.set: LoadSettings and SaveSettings.
    def settings_file(rng, table):
        body = bytearray(struct.pack('<i', 6))
        for kind in range(4):
            for action in range(ACTION_COUNT):
                body += struct.pack('<3i', action, table[action * 8 + kind * 2], table[action * 8 + kind * 2 + 1])
        return body

    for index in range(60):
        oracle.blank()
        oracle.call(INIT_DEFAULT)
        if index % 10 == 6:  # a binding a short file leaves partly read
            edited = oracle.table()
            edited[-2:] = [rng.randrange(1, 9), rng.randrange(1, 5)]
            oracle.set_table(edited)
        before = oracle.table()
        table = [rng.choice(valid + [NULL_KEY, 0, 1, 2, 3, 4, 5]) if i % 2 == 0 else rng.randrange(0, 5)
                 for i in range(ACTION_COUNT * 8)]
        data = settings_file(rng, table) + bytes(rng.randrange(256) for _ in range(40))
        kind = index % 10
        if kind == 1:
            struct.pack_into('<i', data, 0, rng.choice([5, 0, -1, 7]))
        elif kind == 2:
            struct.pack_into('<i', data, 4 + 12 * rng.randrange(4 * ACTION_COUNT), 77)
        elif kind == 3:
            data = bytearray(b'THIS FILE IS NOT VALID YET' + bytes(8))
        elif kind == 4:
            data = data[:rng.randrange(0, 4 + 12 * 4 * ACTION_COUNT)]
        elif kind == 5:
            data = bytearray()
        elif kind == 6:  # cut inside the last binding: every id is still there
            data = data[:4 + 12 * 4 * ACTION_COUNT - rng.randrange(1, 9)]
        oracle.file, oracle.at = bytes(data), 0
        result = oracle.call(LOAD, 1) & 0xFF
        oracle.written = bytearray()
        oracle.call(SAVE, 1)
        if bytes(oracle.written) != bytes(settings_file(rng, oracle.table())[4:]):
            raise RuntimeError('SaveSettings wrote something else than the table')
        out.append(f'load {result} {len(data)} {bytes(data).hex() or "-"} {numbers(before)} {numbers(oracle.table())}')

    # The keyboard and the mouse as controller states.
    pool = [ord(c) for c in 'WASDQEFGHRVCXZYN 24'] + [1019, 1020, 1021, 1022, 1045, 1046, 1049, 1050, 1051, 1043,
                                                       1044, 1014, 1013, 1016, 1028, 1029, 1031, 1034, 1036, 1038,
                                                       1039, 1027, 1025, 1005, 1017, 1018, 1015, 0x5B, 0x5D, 0x5C, 0x23]
    for index in range(args.cases):
        oracle.blank()
        style = rng.random()
        if style < 0.5:
            oracle.write(LANGUAGE, '<B', rng.choice([0, 0, 0, 1, 2]))
            oracle.call(INIT_DEFAULT)
            oracle.uc.mem_write(SCRATCH, bytes([1, 1, 1, 1, 1, 0, 0, 0]))
            oracle.call(INIT_MOUSE, SCRATCH)
            table = oracle.table()
            for _ in range(rng.choice([0, 0, 1, 3, 8])):
                action, kind = rng.randrange(ACTION_COUNT), rng.randrange(3)
                table[action * 8 + kind * 2] = rng.randrange(1, 8) if kind == 2 else rng.choice(pool)
        else:
            small = rng.sample(pool, rng.choice([6, 12, 24]))
            table = []
            for action in range(ACTION_COUNT):
                table += [rng.choice(small + [NULL_KEY]), 1, rng.choice(small + [NULL_KEY] * 3), 2,
                          rng.choice([0, 0, 0, 1, 2, 3, 4, 5, 6, 7]), 3, 0, 0]
        oracle.set_table(table)
        bound = sorted({table[a * 8 + k * 2] for a in range(ACTION_COUNT) for k in (0, 1)} - {NULL_KEY})
        checkers = [int(rng.random() < 0.5) for _ in range(16)] if rng.random() < 0.15 else [0] * 16
        oracle.write(CHECKERS, '<16B', *checkers)
        case = random_context(rng)
        oracle.context(case)
        keys_only = [table[a * 8 + k * 2] for a in range(ACTION_COUNT) for k in (0, 1, 2)]
        if index % 2 == 0:
            count = rng.choice([0, 1, 1, 2, 2, 3, 5, 9, len(bound)])
            down = sorted(rng.sample(bound, min(count, len(bound))) + rng.sample(valid, rng.choice([0, 0, 2])))
            oracle.set_keys(down)
            state = random_state(rng, 0.2)
            oracle.write(TEMP_KEY, '<24h', *state)
            oracle.call(AFFECT_KEYBOARD)
            out.append(f'keyboard {context_text(case)} {numbers(keys_only)} {numbers(checkers)} {numbers(state)} '
                       f'{len(down)} {numbers(down)} {numbers(oracle.read(TEMP_KEY, "<24h"))} {numbers(oracle.checkers())}')
        else:
            buttons = [int(rng.random() < 0.3) for _ in range(7)]
            oracle.write(MOUSE, '<7B', *buttons)
            state = random_state(rng, 0.2)
            oracle.write(TEMP_MOUSE, '<24h', *state)
            oracle.call(AFFECT_MOUSE)
            out.append(f'mousepad {context_text(case)} {numbers(keys_only)} {numbers(checkers)} {numbers(state)} '
                       f'{numbers(buttons)} {numbers(oracle.read(TEMP_MOUSE, "<24h"))} {numbers(oracle.checkers())}')

    # CPad::Update: the three device states into NewState, the previous NewState into OldState.
    for _ in range(args.cases):
        states = [random_state(rng, 0.8) for _ in range(4)]
        if rng.random() < 0.5:
            for state in states:
                for axis in range(4):
                    state[axis] = rng.choice([0, 0, 128, -128, 1, -1, 60, -60])
        for address, state in zip((TEMP_KEY, TEMP_JOY, TEMP_MOUSE, NEW), states):
            oracle.write(address, '<24h', *state)
        oracle.write(DISABLE, '<h', 0)
        oracle.call(PAD_UPDATE, ecx=PAD)
        if list(oracle.read(OLD, '<24h')) != states[3]:
            raise RuntimeError('CPad::Update: OldState is not the previous NewState')
        out.append('update ' + ' '.join(numbers(state) for state in states[:3]) + ' ' + numbers(oracle.read(NEW, '<24h')))

    # CPlayerInfo::EvaluateCarPosition: entities with a matrix (forward at +0x10, position at +0x30).
    def f32(value):
        return struct.unpack('<f', struct.pack('<f', value))[0]

    for _ in range(args.cases):
        px, py = f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000))
        cx, cy = f32(px + rng.uniform(-12, 12)), f32(py + rng.uniform(-12, 12))
        if rng.random() < 0.05:
            cx, cy = px, py
        heading = rng.uniform(-3.5, 3.5)
        fx, fy = (f32(rng.choice([0.0, 1.0, -1.0])), f32(rng.choice([0.0, 1.0, -1.0]))) if rng.random() < 0.1 else \
            (f32(-__import__('math').sin(heading)), f32(__import__('math').cos(heading)))
        distance = f32(rng.choice([rng.uniform(0, 10), 10.0, 0.0]))
        best = f32(rng.choice([0.0, 0.0, rng.uniform(0, 10), -1.0]))
        oracle.write(CAR_ENTITY + 0x14, '<I', CAR_MATRIX)
        oracle.write(PED_ENTITY + 0x14, '<I', PED_MATRIX)
        oracle.write(CAR_MATRIX + 0x30, '<3f', cx, cy, 0.0)
        oracle.write(PED_MATRIX + 0x10, '<3f', fx, fy, 0.0)
        oracle.write(PED_MATRIX + 0x30, '<3f', px, py, 0.0)
        oracle.write(BEST, '<fI', best, 0)
        oracle.call(EVALUATE_CAR, CAR_ENTITY, PED_ENTITY, struct.unpack('<I', struct.pack('<f', distance))[0], BEST, BEST + 4)
        after, chosen = oracle.read(BEST, '<fI')
        bits = lambda v: struct.unpack('<i', struct.pack('<f', v))[0]  # signed: the test reads int32
        out.append(f'evaluate {numbers(bits(v) for v in (fx, fy, px, py, cx, cy, distance, best))} {bits(after)} '
                   f'{int(chosen == CAR_ENTITY)}')

    # The CPad queries.
    for _ in range(args.cases * 2):
        new, old = random_state(rng, 1.0), random_state(rng, 1.0)
        for i in range(24):
            if rng.random() < 0.3:
                old[i] = new[i]
        mode = rng.choice([0, 0, 0, 1, 2, 3, 4, -1])
        disable = int(rng.random() < 0.12)
        flags = [int(rng.random() < 0.15) for _ in range(4)]  # +0x119, +0x11C, +0x11D, +0x11F
        flag = int(rng.random() < 0.5)
        oracle.write(NEW, '<24h', *new)
        oracle.write(OLD, '<24h', *old)
        oracle.write(MODE, '<h', mode)
        oracle.write(DISABLE, '<h', disable)
        for offset, value in zip((0x119, 0x11C, 0x11D, 0x11F), flags):
            oracle.write(PAD + offset, '<B', value)
        results = []
        for address, kind, argument in PAD_QUERIES:
            call_args = {'': (), 'f': (flag,), 'z': (0,)}[argument]
            value = oracle.call(address, *call_args, ecx=PAD)
            if kind == 'h':
                results.append(struct.unpack('<h', struct.pack('<H', value & 0xFFFF))[0])
            elif kind == 'c':
                results.append(struct.unpack('<b', struct.pack('<B', value & 0xFF))[0])
            else:
                results.append(int(value & 0xFF != 0))
        out.append(f'pad {numbers(new)} {numbers(old)} {mode} {disable} {numbers(flags)} {flag} {numbers(results)}')

    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    args.fixture.write_text('\n'.join(out) + '\n', encoding='ascii')
    print(f'{len(out)} fixture lines written to {args.fixture}')


if __name__ == '__main__':
    main()

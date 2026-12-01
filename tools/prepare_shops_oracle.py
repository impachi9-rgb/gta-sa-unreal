"""Run CShopping and CMenuSystem of the 1.0 US executable in Unicorn for tests/shops_behavior.cpp.

CShopping::Init (LoadStats), LoadShop/LoadPrices on the player's own data/shopping.dat, GetPrice
at every level, AddPriceModifier/RemovePriceModifier and Buy run as they are. Their file reads
(CFileMgr::OpenFile, ReadLine as fgets), CModelInfo::GetModelInfo (a deterministic index per
name, written to the fixture), IsValidModForVehicle, CStats::ModifyStat, CPed::GiveWeapon,
GetWeaponSlot, SetCurrentWeapon and CWanted::ClearWantedLevelAndGoOnParole are hooks that record
what they are given. CPedClothesDesc::SetTextureAndModel runs as it is.

CMenuSystem::CreateNewMenu, InsertMenu, InsertOneMenuItemWithNumber, ActivateItems,
ActivateOneItem, HighlightOneItem, SetActiveMenuItem, SetColumnOrientation, SetColumnWidth,
CheckForAccept/Selected, InputStandardMenu (with CPad 0 state written into memory) and
SwitchOffMenu run as they are over random sequences; the menu state is read back after each step.
operator new hands out zeroed memory (see ShopsOracle.new).

Only generated oracle data is written.
"""
import argparse
import random
import struct
import zlib
from pathlib import Path

from prepare_collision_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

# CShopping
INIT = 0x49C290
LOAD_PRICES = 0x49B8D0
LOAD_SHOP = 0x49BBE0
GET_PRICE = 0x49AD50
ADD_PRICE_MODIFIER = 0x49BDD0
REMOVE_PRICE_MODIFIER = 0x49ACD0
BUY = 0x49BF70
STORE_CLOTHES = 0x49B200
RESTORE_CLOTHES = 0x49B240
KEYS, HAS_BOUGHT, STAT_MODIFIERS = 0xA97D90, 0xA972A0, 0xA974D0
PRICE_MODIFIERS, PRICES, NUM_BUYABLE = 0xA98650, 0xA986F0, 0xA9A310
SHOP_CONTENTS, SECTION_LOADED, NUM_PRICES = 0xA9A318, 0xA9A7C8, 0xA9A7CC
NUM_PRICE_MODIFIERS, SHOP_LOADED, NUM_ITEMS_IN_SHOP = 0xA9A7D0, 0xA9A7D8, 0xA9A7F0
CLOTHES_STORED = 0xA97298
CURR_LEVEL = 0xBA6718
PLAYERS, PLAYER_IN_FOCUS, MONEY, MAX_ARMOUR = 0xB7CD98, 0xB7CD74, 0xB7CE50, 0xB7CEE8

# CMenuSystem
CREATE_NEW_MENU = 0x582300
INSERT_MENU = 0x581E00
INSERT_WITH_NUMBER = 0x581D70
ACTIVATE_ITEMS = 0x581990
ACTIVATE_ONE = 0x581B30
HIGHLIGHT_ONE = 0x581C10
SET_ACTIVE = 0x5820C0
SET_ORIENTATION = 0x582080
SET_WIDTH = 0x582050
CHECK_ACCEPT = 0x5807C0
CHECK_SELECTED = 0x5807E0
INPUT_STANDARD = 0x580800
SWITCH_OFF = 0x580750
MENU_NUMBER, MENU_IN_USE, CURRENT_MENU, NUM_MENUS = 0xBA82D8, 0xBA82E0, 0xBA82E2, 0xBA82E3
PAD = 0xB73458
USER_PAUSE, CODE_PAUSE = 0xB7CB49, 0xB7CB48
KEY_ENTER, KEY_ENTER_OLD = 0xB733EA, 0xB7317A
KEY_UP, KEY_UP_OLD, KEY_DOWN, KEY_DOWN_OLD = 0xB733B6, 0xB73146, 0xB733B8, 0xB73148
PAD_OLD = (0xB736F0, 0xB736F4, 0xB736F8, 0xB736FC)

LABELS = ['', 'AMMU1', 'MNU_A', 'X', 'LONGKEY7', 'BUY', 'EXIT', 'P2', 'CLO_HAT', 'DUMMYX']


def text_at(oracle, address, size):
    return bytes(oracle.uc.mem_read(address, size)).split(b'\0')[0].decode('latin-1')


class ShopsOracle(Oracle):
    def __init__(self, executable, shopping):
        super().__init__(executable)
        self.handles = []
        self.token_next = 0
        self.events = []
        self.models = {}
        self.valid_mods = {}
        self.ped = self.alloc(bytes(0x800))
        self.player_data = self.alloc(bytes(0x40))
        self.clothes = self.alloc(bytes(0x80))
        self.wanted = self.alloc(bytes(0x40))
        self.write(self.ped + 0x480, '<I', self.player_data)
        self.write(self.player_data, '<II', self.wanted, self.clothes)
        self.write(PLAYERS, '<I', self.ped)
        self.write(PLAYER_IN_FOCUS, '<B', 0)
        self.data = shopping
        self.text = shopping.replace(b'\r\n', b'\n')
        self.scratch = self.alloc(bytes(256))
        event = self.events.append
        hooks = {
            0x538900: (2, False, lambda a, c: self.open_file()),
            0x5389D0: (1, False, lambda a, c: 0),
            0x5389B0: (3, False, lambda a, c: self.read_line(a[0], a[1], a[2])),
            0x5619D0: (0, False, lambda a, c: 0),
            0x561A00: (0, False, lambda a, c: 0),
            0x4D3990: (1, False, lambda a, c: 0xFFFFFFFF),
            0x409C10: (1, False, lambda a, c: 0),
            0x4087E0: (2, False, lambda a, c: 0),
            0x40EA10: (1, False, lambda a, c: 0),
            0x4C5940: (2, False, lambda a, c: self.model_info(a[0], a[1])),
            0x56E0D0: (2, False, lambda a, c: 0),
            0x49B010: (2, False, lambda a, c: self.valid_mod(a[0])),
            0x55D090: (2, False, lambda a, c: event(f'stat {a[0]} {a[1]:08x}')),
            0x56E230: (1, False, lambda a, c: self.wanted),
            0x5625A0: (0, True, lambda a, c: event('parole')),
            0x5E6080: (3, True, lambda a, c: event(f'give {a[0]} {a[1]}')),
            0x5DF200: (1, True, lambda a, c: a[0]),  # CPed::GetWeaponSlot, thiscall: the slot is the type here
            0x5E61F0: (1, True, lambda a, c: event(f'current {a[0]}')),  # CPed::SetCurrentWeapon(slot)
            0x49B0E0: (0, False, lambda a, c: event('carmod')),
            0x82119A: (1, False, lambda a, c: self.new(a[0])),
            0x8214BD: (1, False, lambda a, c: 0),
            0x53FB70: (1, False, lambda a, c: PAD),
            # CRT strtok keeps its position in the thread's data (TlsGetValue); run in Python.
            0x82244B: (2, False, lambda a, c: self.strtok(a[0], a[1])),
            # _stricmp and atol read the thread's locale the same way; "C" locale ASCII here.
            0x8229B6: (2, False, lambda a, c: self.stricmp(a[0], a[1])),
            0x82258E: (1, False, lambda a, c: self.atol(a[0])),
            0x823A0E: (1, False, lambda a, c: a[0] - 32 if 0x61 <= a[0] <= 0x7A else a[0]),  # toupper
            0x506EA0: (3, True, lambda a, c: event(f'sound {a[0]}')),
        }
        for address, (count, pops, handler) in hooks.items():
            self.hook(address, count, pops, handler)
        # GetNextSection (0x156B920) pushes strtok's delimiters through a protection stub at
        # 0x156B978 (call 0xCB73E0, result swapped onto the stack); it is " \t" (0x85A510), the
        # delimiters gta-reversed reads and the ones FindSection passes.
        def delimiters(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP) - 4
            uc.mem_write(sp, struct.pack('<I', 0x85A510))
            uc.reg_write(UC_X86_REG_ESP, sp)
            uc.reg_write(UC_X86_REG_EIP, 0x156B990)
        self.uc.hook_add(UC_HOOK_CODE, delimiters, begin=0x156B978, end=0x156B978)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, count, pops, handler):
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            words = struct.unpack(f'<{count + 1}I', uc.mem_read(sp, 4 * (count + 1)))
            result = handler(words[1:], uc.reg_read(UC_X86_REG_ECX))
            if isinstance(result, int):
                uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + (4 * count if pops else 0))
            uc.reg_write(UC_X86_REG_EIP, words[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def open_file(self):
        # A new FILE: LoadShop's file stays open while LoadPrices opens its own.
        self.handles.append(0)
        return len(self.handles)

    def read_line(self, handle, buffer, size):
        # fgets in text mode: "\r\n" reads as "\n"; a line up to and with '\n', size - 1 at most.
        data = self.text
        at = self.handles[handle - 1]
        if at >= len(data):
            return 0
        end = data.find(b'\n', at)
        end = len(data) if end < 0 else end + 1
        end = min(end, at + size - 1)
        self.handles[handle - 1] = end
        self.uc.mem_write(buffer, data[at:end] + b'\0')
        return 1

    def strtok(self, string, delimiters):
        delims = bytes(self.uc.mem_read(delimiters, 16)).split(b'\0')[0]
        at = string if string else self.token_next
        if not at:
            return 0
        while True:
            c = self.uc.mem_read(at, 1)[0]
            if c == 0:
                self.token_next = 0
                return 0
            if c not in delims:
                break
            at += 1
        start = at
        while True:
            c = self.uc.mem_read(at, 1)[0]
            if c == 0:
                self.token_next = at
                return start
            if c in delims:
                self.uc.mem_write(at, b'\0')
                self.token_next = at + 1
                return start
            at += 1

    def atol(self, address):
        # The CRT's atol: white space, a sign, decimal digits; the total wraps at 32 bits.
        text = bytes(self.uc.mem_read(address, 64)).split(b'\0')[0] if address else b''
        at = 0
        while at < len(text) and text[at] in b' \t\n\v\f\r':
            at += 1
        negative = at < len(text) and text[at] == ord('-')
        if at < len(text) and text[at] in b'+-':
            at += 1
        total = 0
        while at < len(text) and 0x30 <= text[at] <= 0x39:
            total = (total * 10 + text[at] - 0x30) & 0xFFFFFFFF
            at += 1
        return (-total if negative else total) & 0xFFFFFFFF

    def stricmp(self, a, b):
        x = bytes(self.uc.mem_read(a, 256)).split(b'\0')[0].lower()
        y = bytes(self.uc.mem_read(b, 256)).split(b'\0')[0].lower()
        return 0 if x == y else (-1 if x < y else 1)

    def model_info(self, name_address, index_address):
        name = text_at(self, name_address, 64)
        crc = zlib.crc32(name.lower().encode('latin-1'))
        if crc % 5 == 0:
            self.models[name] = -1
            return 0
        index = 400 + crc % 18000
        self.models[name] = index
        if index_address:
            self.write(index_address, '<i', index)
        return 0x100

    def valid_mod(self, key):
        valid = zlib.crc32(struct.pack('<I', key)) % 3 != 0
        self.valid_mods[key] = valid
        return int(valid)

    def new(self, size):
        # Zeroed: the menu walks read a byte before the row arrays (m_szTitle[9] and
        # m_anUsedCarColors) that CreateNewMenu leaves as the heap had them; with other bytes a
        # row of -1 can count as usable. The port reads those bytes as zero.
        return self.alloc(bytes(size))

    def label(self, text):
        self.uc.mem_write(self.scratch, text.encode('latin-1') + b'\0')
        return self.scratch

    def shop_state(self):
        section, prices, modifiers = self.read(SECTION_LOADED, '<iii')
        items, = self.read(NUM_ITEMS_IN_SHOP, '<i')
        rows = [f'state {section} {prices} {modifiers} {items} {text_at(self, SHOP_LOADED, 24) or "-"}']
        for i in range(prices):
            key, price, e1, e2 = self.read(PRICES + 0x18 * i, '<Iiii')
            tag = bytes(self.uc.mem_read(PRICES + 0x18 * i + 16, 8)).split(b'\0')[0].decode('latin-1') or '-'
            rows.append(f'price {key} {price} {e1} {e2} {tag}')
        rows.append('contents ' + ' '.join(str(k) for k in self.read(SHOP_CONTENTS, f'<{items}I')))
        return rows

    def menu_state(self, menu):
        if not self.read(MENU_IN_USE + menu, '<B')[0]:
            return f'menu {menu} off'
        base, = self.read(MENU_NUMBER + 4 * menu, '<I')
        rows, cols = self.read(base + 0x3F6, '<BB')
        selected, accepted = self.read(base + 0x415, '<bb')
        parts = [f'menu {menu} {rows} {cols} {selected} {accepted}',
                 bytes(self.uc.mem_read(base + 0x3D6, 12)).hex(), bytes(self.uc.mem_read(base + 0x3E2, 12)).hex(),
                 bytes(self.uc.mem_read(base + 0x3EE, 8)).hex(),
                 ' '.join(f'{v:08x}' for v in self.read(base + 0x3FC, '<4I'))]
        for c in range(4):
            for r in range(12):
                title = text_at(self, base + 0x41 + (c * 12 + r) * 10, 10)
                if title:
                    n1, = self.read(base + 0x224 + (c * 12 + r) * 4, '<i')
                    n2, = self.read(base + 0x2E4 + (c * 12 + r) * 4, '<i')
                    parts.append(f'{c}.{r}={title}:{n1}:{n2}')
        return ' '.join(parts)


def section_names(data):
    names = []
    inside = False
    for raw in data.decode('latin-1').splitlines():
        line = raw.strip()
        if line.startswith('section shops'):
            inside = True
            continue
        if inside and line.startswith('section'):
            names.append(line.split()[1])
    return names


def shopping_cases(oracle, rng, out, count):
    oracle.call(INIT)
    buyable, = oracle.read(NUM_BUYABLE, '<I')
    out.write(f'stats {buyable}\n')
    for i in range(buyable):
        key, = oracle.read(KEYS + 4 * i, '<I')
        m = oracle.read(STAT_MODIFIERS + 4 * i, '<bbbb')
        out.write(f'item {key} {m[0]} {m[1]} {m[2]} {m[3]}\n')
    shops = section_names(oracle.data)
    sections = ['CarMods', 'Clothes', 'Haircuts', 'Tattoos', 'Food', 'Weapons', 'Gifts', 'Furniture', 'Property']
    for case in range(count):
        out.write(f'case {case}\n')
        oracle.events.clear()
        for _ in range(rng.randrange(0, 4)):
            count, = oracle.read(NUM_PRICE_MODIFIERS, '<i')
            if (rng.random() < 0.7 or not count) and count < 20:
                # Past 20 modifiers AddPriceModifier writes into ms_prices; the port keeps 20.
                key = oracle.read(KEYS + 4 * rng.randrange(buyable), '<I')[0]
                price = rng.randrange(0, 5000)
                oracle.call(ADD_PRICE_MODIFIER, key, price)
                out.write(f'op addmod {key} {price}\n')
            else:
                key = oracle.read(PRICE_MODIFIERS + 8 * rng.randrange(oracle.read(NUM_PRICE_MODIFIERS, '<i')[0]), '<I')[0]
                oracle.call(REMOVE_PRICE_MODIFIER, key)
                out.write(f'op removemod {key}\n')
        kind = rng.random()
        if kind < 0.6:
            name = rng.choice(shops)
            if rng.random() < 0.2:
                name = name.upper()
            oracle.call(LOAD_SHOP, oracle.label(name))
            out.write(f'op shop {name}\n')
        elif kind < 0.8:
            name = rng.choice(sections)
            oracle.call(LOAD_PRICES, oracle.label(name))
            out.write(f'op prices {name}\n')
        else:
            oracle.call(LOAD_SHOP, oracle.label('bought'))
            out.write('op shop bought\n')
        for row in oracle.shop_state():
            out.write(row + '\n')
        prices, = oracle.read(NUM_PRICES, '<i')
        for i in range(prices):
            key, = oracle.read(PRICES + 0x18 * i, '<I')
            values = []
            for level in range(4):
                oracle.write(CURR_LEVEL, '<i', level)
                values.append(str(oracle.call(GET_PRICE, key)))
            out.write(f'getprice {key} {" ".join(values)}\n')
        # Buy a few items with a random player.
        for _ in range(rng.randrange(0, 4) if prices else 0):
            key, = oracle.read(PRICES + 0x18 * rng.randrange(prices), '<I')
            level = rng.randrange(4)
            money = rng.randrange(-1000, 100000)
            armour = rng.randrange(0, 256)
            clothes = [rng.choice([0, 0, rng.getrandbits(32)]) for _ in range(30)]
            if rng.random() < 0.5:
                # A texture of the player that is a buyable item: the old item's stats are undone.
                clothes[10 + rng.randrange(18)] = oracle.read(KEYS + 4 * rng.randrange(buyable), '<I')[0]
            oracle.write(CURR_LEVEL, '<i', level)
            oracle.write(MONEY, '<i', money)
            oracle.write(MAX_ARMOUR, '<B', armour)
            oracle.write(oracle.clothes, '<30I', *clothes)
            store = rng.random() < 0.3
            if store:
                oracle.call(STORE_CLOTHES)
                swapped = [rng.getrandbits(32) for _ in range(30)]
                oracle.write(oracle.clothes, '<30I', *swapped)
            oracle.events.clear()
            oracle.call(BUY, key, 0)
            after = oracle.read(oracle.clothes, '<30I')
            out.write(f'buy {key} {level} {money} {armour} {int(store)} {" ".join(map(str, clothes))}'
                      + (f' stored {" ".join(map(str, swapped))}' if store else '') + '\n')
            out.write(f'bought {oracle.read(MONEY, "<i")[0]} {oracle.read(oracle.ped + 0x548, "<I")[0]:08x} '
                      f'{" ".join(map(str, after))}\n')
            out.write('events ' + ';'.join(oracle.events) + '\n')
            if store:
                oracle.call(RESTORE_CLOTHES)
            oracle.write(oracle.ped + 0x548, '<I', 0)
        flags = bytes(oracle.uc.mem_read(HAS_BOUGHT, buyable))
        out.write(f'hasbought {flags.hex()}\n')
        if rng.random() < 0.15:
            oracle.call(INIT)
            out.write('op init\n')


def write_pad(oracle, pad):
    data = bytearray(0x60)
    struct.pack_into('<hh', data, 0, pad['sx'], pad['sy'])
    for offset, old, name in ((0x10, 0x40, 'dup'), (0x12, 0x42, 'ddown'), (0x1E, 0x4E, 'tri'), (0x20, 0x50, 'cross')):
        value = pad[name]
        struct.pack_into('<h', data, offset, 255 if value in (1, 3) else 0)
        struct.pack_into('<h', data, old, 255 if value in (2, 3) else 0)
    oracle.uc.mem_write(PAD, bytes(data))
    oracle.write(USER_PAUSE, '<B', pad['pause'])
    oracle.write(CODE_PAUSE, '<B', 0)
    for new, old, name in ((KEY_ENTER, KEY_ENTER_OLD, 'enter'), (KEY_UP, KEY_UP_OLD, 'up'),
                           (KEY_DOWN, KEY_DOWN_OLD, 'down')):
        value = pad[name]
        oracle.write(new, '<h', 255 if value in (1, 3) else 0)
        oracle.write(old, '<h', 255 if value in (2, 3) else 0)


def menu_cases(oracle, rng, out, count):
    for case in range(count):
        out.write(f'mcase {case}\n')
        # A clean CMenuSystem: no menus, current 0, the analogue pad memory reset.
        oracle.uc.mem_write(MENU_IN_USE, bytes(4))
        for address in PAD_OLD:
            oracle.write(address, '<h', 0)
        for step in range(rng.randrange(4, 40)):
            used, = oracle.read(NUM_MENUS, '<B')
            live = [m for m in range(2) if oracle.read(MENU_IN_USE + m, '<B')[0]]
            kind = rng.random()
            if not live or (kind < 0.08 and used < 2):
                if used >= 2:
                    break
                cols = rng.randrange(0, 6)
                x, y, w = (rng.uniform(0, 400) for _ in range(3))
                interactive = rng.randrange(2)
                background = rng.randrange(2)
                alignment = rng.randrange(3)
                title = rng.choice(LABELS)
                menu = oracle.call(CREATE_NEW_MENU, 0, oracle.label(title), struct.unpack('<I', struct.pack('<f', x))[0],
                                   struct.unpack('<I', struct.pack('<f', y))[0], struct.unpack('<I', struct.pack('<f', w))[0],
                                   cols, interactive, background, alignment) & 0xFF
                out.write(f'op create {menu} {title or "-"} {struct.pack("<f", x).hex()} {struct.pack("<f", y).hex()} '
                          f'{struct.pack("<f", w).hex()} {cols} {interactive} {background} {alignment}\n')
            else:
                menu = rng.choice(live)
                if kind < 0.25:
                    column = rng.randrange(4)
                    header = rng.choice(LABELS)
                    rows = [rng.choice(LABELS) if rng.random() < 0.7 else '' for _ in range(12)]
                    if rng.random() < 0.5:
                        cut = rng.randrange(13)
                        rows = rows[:cut] + [''] * (12 - cut)
                    addresses = []
                    for text in [header] + rows:
                        addresses.append(oracle.alloc(text.encode('latin-1') + b'\0') if text else 0)
                    oracle.call(INSERT_MENU, menu, column, *addresses)
                    out.write(f'op insert {menu} {column} {header or "-"} {" ".join(r or "-" for r in rows)}\n')
                elif kind < 0.35:
                    column, row = rng.randrange(4), rng.randrange(12)
                    text = rng.choice(LABELS)
                    n1, n2 = rng.randrange(-5, 99999), rng.choice([-1, rng.randrange(100)])
                    oracle.call(INSERT_WITH_NUMBER, menu, column, row, oracle.label(text), n1 & 0xFFFFFFFF, n2 & 0xFFFFFFFF)
                    out.write(f'op number {menu} {column} {row} {text or "-"} {n1} {n2}\n')
                elif kind < 0.42:
                    flags = [rng.randrange(2) for _ in range(12)]
                    oracle.call(ACTIVATE_ITEMS, menu, *flags)
                    out.write(f'op activate {menu} {"".join(map(str, flags))}\n')
                elif kind < 0.5:
                    row, on = rng.randrange(12), rng.randrange(2)
                    oracle.call(ACTIVATE_ONE, menu, row, on)
                    out.write(f'op activateone {menu} {row} {on}\n')
                elif kind < 0.55:
                    row, on = rng.randrange(12), rng.randrange(2)
                    oracle.call(HIGHLIGHT_ONE, menu, row, on)
                    out.write(f'op highlight {menu} {row} {on}\n')
                elif kind < 0.6:
                    row = rng.randrange(-1, 12)
                    oracle.call(SET_ACTIVE, menu, row & 0xFF)
                    out.write(f'op setactive {menu} {row}\n')
                elif kind < 0.64:
                    column, value = rng.randrange(4), rng.randrange(3)
                    oracle.call(SET_ORIENTATION, menu, column, value)
                    out.write(f'op orientation {menu} {column} {value}\n')
                elif kind < 0.68:
                    column, value = rng.randrange(4), rng.randrange(65536)
                    oracle.call(SET_WIDTH, menu, column, value)
                    out.write(f'op width {menu} {column} {value}\n')
                elif kind < 0.95:
                    pad = {'sx': rng.choice([0, 0, -128, 128, -10, 20]), 'sy': rng.choice([0, 0, -128, 128, -16, 16, 4, -4]),
                           'dup': rng.randrange(4), 'ddown': rng.randrange(4), 'tri': rng.randrange(4),
                           'cross': rng.randrange(4), 'pause': int(rng.random() < 0.2), 'enter': rng.randrange(4),
                           'up': rng.randrange(4), 'down': rng.randrange(4)}
                    if rng.random() < 0.6:
                        for name in ('dup', 'ddown', 'tri', 'cross', 'enter', 'up', 'down'):
                            pad[name] = rng.choice([0, 0, 0, pad[name]])
                    write_pad(oracle, pad)
                    oracle.events.clear()
                    oracle.call(INPUT_STANDARD, menu)
                    out.write('op input {} {} {} {} {} {} {} {} {} {} {}\n'.format(
                        menu, pad['sx'], pad['sy'], pad['dup'], pad['ddown'], pad['tri'], pad['cross'], pad['pause'],
                        pad['enter'], pad['up'], pad['down']))
                    out.write('events ' + ';'.join(oracle.events) + '\n')
                else:
                    oracle.call(SWITCH_OFF, menu)
                    out.write(f'op off {menu}\n')
            current, used = oracle.read(CURRENT_MENU, '<bB')
            accept = [oracle.call(CHECK_ACCEPT, m) & 0xFF for m in range(2)]
            select = [oracle.call(CHECK_SELECTED, m) & 0xFF for m in range(2)]
            out.write(f'global {current} {used} {accept[0]} {accept[1]} {select[0]} {select[1]}\n')
            for m in range(2):
                out.write(oracle.menu_state(m) + '\n')
        for m in range(2):
            if oracle.read(MENU_IN_USE + m, '<B')[0]:
                oracle.call(SWITCH_OFF, m)
        oracle.uc.mem_write(MENU_IN_USE, bytes(4))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('shopping', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=400)
    parser.add_argument('--menus', type=int, default=600)
    args = parser.parse_args()
    oracle = ShopsOracle(args.exe, args.shopping.read_bytes())
    rng = random.Random(0x53484F50)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    body = []

    class Sink:
        def write(self, text):
            body.append(text)
    shopping_cases(oracle, rng, Sink(), args.cases)
    menu_cases(oracle, rng, Sink(), args.menus)
    with args.output.open('w', encoding='latin-1', newline='\n') as out:
        for name, index in sorted(oracle.models.items()):
            out.write(f'model {name} {index}\n')
        for key, valid in sorted(oracle.valid_mods.items()):
            out.write(f'validmod {key} {int(valid)}\n')
        out.write(''.join(body))
    print(f'{args.cases} shopping cases, {args.menus} menu cases, {len(oracle.models)} model names')


if __name__ == '__main__':
    main()

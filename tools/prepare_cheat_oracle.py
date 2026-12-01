"""Run CCheat of the 1.0 US executable in Unicorn for tests/cheat_comparison.cpp.

CCheat::AddToCheatString (0x438480), the script entry 0x438370, CCheat::ResetCheats (0x438450)
and CCheat::DoCheats (0x439AF0) run as they are, with every function of m_aCheatFunctions
(0x8A5B58). What they call outside CCheat is recorded as an event line instead of being run;
what they write (flags, string, time scale, clock, weather, player and vehicle fields) is read
back after each case. A case is random start state, then keys, DoCheats frames, script calls
and resets.

Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP

ADD_TO_CHEAT_STRING = 0x438480
APPLY_CHEAT = 0x438370
RESET_CHEATS = 0x438450
DO_CHEATS = 0x439AF0
MATCHED = 0x438530  # AddToCheatString with the matched row in esi

CHEAT_STRING = 0x969110
CHEATS_ACTIVE = 0x969130
HAS_CHEATED = 0x96918C
HASH_KEYS = 0x8A5CC8
COUNT = 92
CUTSCENE_RUNNING = 0xB5F851
TIME_SCALE = 0xB7CB64
CLOCK_SECONDS, CLOCK_MINUTES, CLOCK_HOURS = 0xB70150, 0xB70152, 0xB70153
RAIN, WIND = 0xC81324, 0xC812F0
PLAYER_INDEX = 0xB7CD74
PLAYER_MONEY = 0xB7CE50
MAX_HEALTH, MAX_ARMOUR = 0xB7CEE7, 0xB7CEE8
ONLY_GANG_MEMBERS = 0xC0FCB3
HEAT_HAZE = 0xC402BA
PED_POOL, VEHICLE_POOL = 0xB74490, 0xB74494
TRAILER_LOAD_STATE = 0x8E7A70
NEW_KEYS, OLD_KEYS = 0xB731A8, 0xB72F38

# The public key strings (letters as the keyboard's standard keys give them); the exe holds only
# their CRC-32 keys.
STRINGS = """LXGIWYL KJKSZPJ UZUMYMW HESOYAM OSRBLHH ASNAEB AFZLLQLL ICIKPYH ALNSFMZO AUIFRVQS CFVFGMJ
YSOHNUL PPGWJHT LIYOAAY AJLOJYQY BAGOWPG FOOOXFT AIWPRTON CQZIJMB JQNTDMH PDNEJOH VPJTQWV AQTBCODX KRIJEBR
UBHYZHQ RZHSUEW CPKTNWT XICWMD PGGOMOY SZCMAWO ZEIIVG YLTEICZ LLQPFBN IOWDLAC AFSNMSMW BTCDBCB JYSDSOD
KVGYZQK ASBHGRB BGLUAWML CIKGCGX MROEMZH BIFBUZZ AFPHULTL BEKKNQV BGKGTJH GUSNHDE RIPAZHA JHJOECW JUMPJET
KGGGDKP JCNRUAD COXEFGU BSXSGGC XJVSNAJ OFVIAC MGHXYRM CWJXUOC LFGMHAL BAGUVIX CVWKXAM AIYPWZQP YECGAA
AEZAKMI LJSPQK IAVENJQ AEDUWNV IOJUFZN PRIEBJ MUNASEF WANRLTW OUIQDMW THGLOJ FVTMNBZ SJMAHPE BMTPWHR
ZSOXFSQ OGXSDAG EHIBXQS VKYPQCF NCSGDAG VQIMAHA OHDUDE AKJJYGLC AMOMHRER EEGCYXT URKQSRK AGBDLCID
THUGSARMOURY PROFESSIONALSKIT NUTTERSTOYS INEEDSOMEHELP TURNUPTHEHEAT TURNDOWNTHEHEAT PLEASANTLYWARM
TOODAMNHOT DULLDULLDAY STAYINANDWATCHTV CANTSEEWHEREIMGOING TIMEJUSTFLIESBY SPEEDITUP SLOWITDOWN
ROUGHNEIGHBOURHOOD STOPPICKINGONME SURROUNDEDBYNUTTERS TIMETOKICKASS OLDSPEEDDEMON NOTFORPUBLICROADS
JUSTTRYANDSTOPME WHERESTHEFUNERAL CELEBRITYSTATUS TRUEGRIME ALLCARSGOBOOM WHEELSONLYPLEASE STICKLIKEGLUE
GOODBYECRUELWORLD DONTTRYANDSTOPME ALLDRIVERSARECRIMINALS PINKISTHENEWCOOL SOLONGASITSBLACK FLYINGFISH
WHOATEALLTHEPIES BUFFMEUP LEANANDMEAN BLUESUEDESHOES ATTACKOFTHEVILLAGEPEOPLE LIFESABEACH ONLYHOMIESALLOWED
BETTERSTAYINDOORS NINJATOWN LOVECONQUERSALL EVERYONEISPOOR EVERYONEISRICH CHITTYCHITTYBANGBANG CJPHONEHOME
IWANTTOHOVER TOUCHMYCARYOUDIE SPEEDFREAK BUBBLECARS NIGHTPROWLER DONTBRINGONTHENIGHT SCOTTISHSUMMER
SANDINMYEARS KANGAROO NOONECANHURTME MANFROMATLANTIS LETSGOBASEJUMPING ROCKETMAN IDOASIPLEASE BRINGITON
STINGLIKEABEE IAMNEVERHUNGRY STATEOFEMERGENCY CRAZYTOWN TAKEACHILLPILL FULLCLIP IWANNADRIVEBY GHOSTTOWN
HICKSVILLE WANNABEINMYGANG NOONECANSTOPUS ROCKETMAYHEM WORSHIPME HELLOLADIES ICANGOALLNIGHT
PROFESSIONALKILLER NATURALTALENT FOURWHEELFUN HITTHEROADJACK ITSALLBULL FLYINGTOSTUNT MONSTERMASH
VROCKPOKEY""".split()

STATE_FIELDS = ('flags', 'string', 'cheated', 'scale', 'hours', 'minutes', 'seconds', 'rain', 'wind', 'money',
                'health', 'armour', 'vehicle_health', 'gang', 'haze', 'player_flags', 'wanted')
SETUP_FIELDS = ('cutscene', 'max_health', 'max_armour', 'driving', 'slot4', 'player2', 'vehicle_type', 'vehicle_ok',
                'trailer_loaded')


class CheatOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.events = []
        self.fired = []
        self.setup = {}
        zero = lambda size: self.alloc(bytes(size))
        # The player: CPlayerPed, CPlayerPedData, CWanted and the clothes description.
        self.player = zero(0x800)
        self.player_data = zero(0x100)
        self.wanted = zero(0x40)
        self.clothes = zero(0x80)
        self.write(self.player + 0x480, '<I', self.player_data)
        self.write(self.player_data, '<II', self.wanted, self.clothes)
        self.player2 = zero(0x800)
        self.write(self.player2 + 0x480, '<I', self.player_data)
        # The player's vehicle, the trailer and the pools: one ped that is not a player, one car.
        self.fix_stub, self.blow_up_stub, self.tow_stub = (self.alloc(b'\xc3' * 16) for _ in range(3))
        vtable = zero(0x200)
        self.write(vtable + 0xC8, '<I', self.fix_stub)
        self.write(vtable + 0xA4, '<I', self.blow_up_stub)
        self.write(vtable + 0xF4, '<I', self.tow_stub)
        self.vehicle = zero(0xA20)
        self.trailer = zero(0xA20)
        pool_ped = zero(0x7C4)
        pool_car = zero(0xA18)
        for entity in (self.vehicle, self.trailer, pool_car):
            self.write(entity, '<I', vtable)
        for pool, entity in ((PED_POOL, pool_ped), (VEHICLE_POOL, pool_car)):
            self.write(pool, '<I', self.alloc(struct.pack('<III', entity, self.alloc(bytes(16)), 1)))
        self.write(PLAYER_INDEX, '<B', 0)

        event = self.events.append
        text = lambda address: bytes(self.uc.mem_read(address, 32)).split(b'\0')[0].decode('ascii') if address else '-'
        # address: (stack arguments, callee pops them, handler(args, ecx, return address)).
        hooks = {
            0x56E210: (1, False, lambda a, c, r: self.find_player(a[0])),
            0x56E0D0: (2, False, lambda a, c, r: self.vehicle if self.setup['vehicle_type'] >= 0 else 0),
            0x609F50: (1, True, lambda a, c, r: self.cheat_wanted_level(a[0])),
            0x72A4F0: (1, False, lambda a, c, r: event(f'weather {a[0]}')),
            0x72A510: (0, False, lambda a, c, r: event('release')),
            0x55A070: (2, False, lambda a, c, r: event(f'stat {a[0]} {a[1]:08x}')),
            0x55C180: (2, False, lambda a, c, r: event(f'statinc {a[0]} {a[1]:08x}')),
            0x5A82C0: (2, False, lambda a, c, r: self.rebuild(a)),
            0x40BDA0: (1, False, lambda a, c, r: event('peds ' + ' '.join(map(str, self.read(a[0], '<8i'))))),
            0x5A8080: (3, True, lambda a, c, r: self.set_clothes(a, c, text)),
            0x40AFA0: (0, False, lambda a, c, r: event('reclassify')),
            0x4564F0: (2, False, lambda a, c, r: event('adrenaline')),
            0x4087E0: (2, False, lambda a, c, r: event(f'request {a[0]} {a[1]}')),
            0x40EA10: (1, False, lambda a, c, r: event('load')),
            0x409C10: (1, False, lambda a, c, r: event(f'deletable {a[0]}')),
            0x5E6080: (3, True, lambda a, c, r: self.give_weapon(a, c)),
            0x5E6280: (1, True, lambda a, c, r: event(f'current {a[0]}')),
            0x5E89B0: (2, True, lambda a, c, r: event(f'delayed {a[0]} {a[1]}')),
            0x6A0050: (1, True, lambda a, c, r: a[0]),
            0x588BE0: (4, False, lambda a, c, r: self.help_message(a, text)),
            # CPedType::SetPedTypeAsAcquaintance: the first of Mayhem's nineteen calls.
            0x608E20: (3, False, lambda a, c, r: event('mayhem') if a == (4, 4, 0xFFFFF) else None),
            # CPed::IsPlayer in the pool walk of EverybodyAttacksPlayerCheat (0x439C70 .. 0x439D80).
            0x5DF8F0: (0, True, lambda a, c, r: self.is_player(r)),
            0x608830: (1, False, lambda a, c, r: 0),
            0x608DA0: (2, True, lambda a, c, r: 0),
            0x5FFF20: (0, True, lambda a, c, r: 0),
            0x4AF820: (1, True, lambda a, c, r: c),
            0x4AB420: (2, True, lambda a, c, r: 0),
            0x4AF890: (0, True, lambda a, c, r: 0),
            self.blow_up_stub: (2, True, lambda a, c, r: event('blowup')),
            self.fix_stub: (0, True, lambda a, c, r: event('fix')),
            # The tanker's trailer: operator new, CTrailer::CTrailer, SetPosn, SetOrientation
            # (0x439A80), CWorld::Add and the trailer's SetTowLink.
            0x6E2D50: (1, False, lambda a, c, r: self.trailer),
            0x6D03A0: (2, True, lambda a, c, r: self.new_trailer(a, c)),
            0x4241C0: (1, True, lambda a, c, r: 0),
            0x439A80: (3, True, lambda a, c, r: self.trailer_orientation(a)),
            0x563220: (1, False, lambda a, c, r: event('trailer')),
            self.tow_stub: (2, True, lambda a, c, r: 0),
            # Whole functions whose bodies belong to systems outside CCheat.
            0x43A0B0: (1, False, lambda a, c, r: self.vehicle_cheat(a[0])),
            0x438FF0: (0, False, lambda a, c, r: event('suicide')),
            0x439600: (0, False, lambda a, c, r: event('jetpack')),
        }
        for address, (count, pops, handler) in hooks.items():
            self.hook(address, count, pops, handler)
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: self.fired.append(uc.reg_read(UC_X86_REG_ESI)),
                         begin=MATCHED, end=MATCHED)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, count, pops, handler):
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            words = struct.unpack(f'<{count + 1}I', uc.mem_read(sp, 4 * (count + 1)))
            result = handler(words[1:], uc.reg_read(UC_X86_REG_ECX), words[0])
            if isinstance(result, int):
                uc.reg_write(UC_X86_REG_EAX, result)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + (4 * count if pops else 0))
            uc.reg_write(UC_X86_REG_EIP, words[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def find_player(self, index):
        if index in (0, 0xFFFFFFFF):
            return self.player
        if index == 1:
            return self.player2 if self.setup['player2'] else 0
        raise RuntimeError(f'FindPlayerPed({index})')

    def cheat_wanted_level(self, level):
        self.events.append(f'wanted {level}')
        self.write(self.wanted + 0x2C, '<I', level)

    def rebuild(self, args):
        if args != (self.player, 0):
            raise RuntimeError('unexpected RebuildPlayer arguments')
        self.events.append('rebuild')

    def set_clothes(self, args, ecx, text):
        if ecx != self.clothes:
            raise RuntimeError('SetTextureAndModel on another object')
        self.events.append(f'clothes {text(args[0])} {text(args[1])} {args[2]}')

    def give_weapon(self, args, ecx):
        if args[2] != 1 or ecx not in (self.player, self.player2):
            raise RuntimeError('unexpected GiveWeapon call')
        self.events.append(f'give {int(ecx == self.player2)} {args[0]} {args[1]}')

    def help_message(self, args, text):
        key = text(args[0])
        if key not in ('CHEAT1', 'CHEAT8') or args[1:] != (1, 0, 0):
            raise RuntimeError('unexpected help message')
        self.events.append(f'help {int(key == "CHEAT8")}')

    def is_player(self, return_address):
        if 0x439C70 <= return_address < 0x439D80:
            self.events.append('attack')
        return 0

    def trailer_orientation(self, args):
        if args != (0, 0, 0x405F66F3):  # 3.4907 rad about z
            raise RuntimeError('unexpected trailer orientation')
        return 0

    def new_trailer(self, args, ecx):
        if args != (584, 1) or ecx != self.trailer:
            raise RuntimeError('unexpected trailer')
        return ecx

    def vehicle_cheat(self, model):
        self.events.append(f'vehicle {model}')
        return self.vehicle if self.setup['vehicle_ok'] else 0

    def set_state(self, state):
        self.uc.mem_write(CHEATS_ACTIVE, bytes(state['flags']))
        self.uc.mem_write(CHEAT_STRING, bytes(state['string']))
        self.write(HAS_CHEATED, '<B', state['cheated'])
        self.write(TIME_SCALE, '<I', state['scale'])
        self.write(CLOCK_HOURS, '<B', state['hours'])
        self.write(CLOCK_MINUTES, '<B', state['minutes'])
        self.write(CLOCK_SECONDS, '<H', state['seconds'])
        self.write(RAIN, '<I', state['rain'])
        self.write(WIND, '<I', state['wind'])
        self.write(PLAYER_MONEY, '<i', state['money'])
        self.write(self.player + 0x540, '<I', state['health'])
        self.write(self.player + 0x548, '<I', state['armour'])
        self.write(self.vehicle + 0x4C0, '<I', state['vehicle_health'])
        self.write(ONLY_GANG_MEMBERS, '<B', state['gang'])
        self.write(HEAT_HAZE, '<B', state['haze'])
        self.write(self.player_data + 0x34, '<I', state['player_flags'])
        self.write(self.wanted + 0x2C, '<I', state['wanted'])

    def get_state(self):
        one = lambda address, fmt: self.read(address, fmt)[0]
        return {
            'flags': list(self.uc.mem_read(CHEATS_ACTIVE, COUNT)),
            'string': list(self.uc.mem_read(CHEAT_STRING, 30)),
            'cheated': one(HAS_CHEATED, '<B'),
            'scale': one(TIME_SCALE, '<I'),
            'hours': one(CLOCK_HOURS, '<B'), 'minutes': one(CLOCK_MINUTES, '<B'), 'seconds': one(CLOCK_SECONDS, '<H'),
            'rain': one(RAIN, '<I'), 'wind': one(WIND, '<I'),
            'money': one(PLAYER_MONEY, '<i'),
            'health': one(self.player + 0x540, '<I'), 'armour': one(self.player + 0x548, '<I'),
            'vehicle_health': one(self.vehicle + 0x4C0, '<I'),
            'gang': one(ONLY_GANG_MEMBERS, '<B'), 'haze': one(HEAT_HAZE, '<B'),
            'player_flags': one(self.player_data + 0x34, '<I'),
            'wanted': one(self.wanted + 0x2C, '<I'),
        }

    def set_setup(self, setup):
        self.setup = setup
        self.write(CUTSCENE_RUNNING, '<B', setup['cutscene'])
        self.write(MAX_HEALTH, '<B', setup['max_health'])
        self.write(MAX_ARMOUR, '<B', setup['max_armour'])
        self.write(self.player + 0x530, '<I', 50 if setup['driving'] else 1)
        self.write(self.player + 0x610, '<I', setup['slot4'])
        self.write(self.vehicle + 0x590, '<I', max(setup['vehicle_type'], 0))
        self.write(TRAILER_LOAD_STATE, '<B', setup['trailer_loaded'])

    def run(self, operation):
        kind = operation[0]
        if kind == 'keys':
            for key in operation[1]:
                self.call(ADD_TO_CHEAT_STRING, key)
        elif kind == 'apply':
            self.call(APPLY_CHEAT, operation[1])
        elif kind == 'reset':
            self.call(RESET_CHEATS)
        elif kind == 'frame':
            for address, keys in ((NEW_KEYS, operation[1]), (OLD_KEYS, operation[2])):
                self.uc.mem_write(address, struct.pack('<256h', *(255 if key in keys else 0 for key in range(256))))
            self.call(DO_CHEATS)


def format_state(state):
    return ' '.join([''.join(map(str, state['flags'])), bytes(state['string']).hex(), str(state['cheated']),
                     f"{state['scale']:08x}", str(state['hours']), str(state['minutes']), str(state['seconds']),
                     f"{state['rain']:08x}", f"{state['wind']:08x}", str(state['money']), f"{state['health']:08x}",
                     f"{state['armour']:08x}", f"{state['vehicle_health']:08x}", str(state['gang']),
                     str(state['haze']), f"{state['player_flags']:08x}", str(state['wanted'])])


def random_keys(rng, strings):
    """A typed sequence: cheat strings whole, cut, broken or in another case, between other keys."""
    keys = []
    for _ in range(rng.choice([1, 1, 1, 2, 3])):
        if rng.random() < 0.5:
            keys += [rng.randrange(65, 91) for _ in range(rng.randrange(0, 34))]
        text = rng.choice(strings)
        kind = rng.random()
        if kind < 0.72:
            pass
        elif kind < 0.79:
            text = text[:rng.randrange(1, len(text))]
        elif kind < 0.86:
            at = rng.randrange(len(text))
            text = text[:at] + chr(rng.randrange(65, 91)) + text[at:]
        elif kind < 0.9:
            text = text.lower()
        elif kind < 0.95:
            text = text[rng.randrange(1, len(text)):]
        else:
            text = ''.join(chr(rng.randrange(256)) for _ in range(rng.randrange(1, 40)))
        keys += [ord(ch) for ch in text]
    return keys


def prepare(args):
    oracle = CheatOracle(args.exe)
    rng = random.Random(0x43484554)
    table = oracle.read(HASH_KEYS, f'<{COUNT}I')
    counts = {'cases': 0, 'keys': 0, 'fired': 0, 'events': 0}
    rows = set()
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        out.write('keys ' + ' '.join(f'{key:08x}' for key in table) + '\n')
        def run_case(state, setup, operations):
            oracle.set_setup(setup)
            oracle.set_state(state)
            oracle.events.clear()
            oracle.fired.clear()
            for operation in operations:
                oracle.run(operation)
            out.write('case\n')
            out.write('init ' + format_state(state) + '\n')
            out.write('setup ' + ' '.join(str(setup[name]) for name in SETUP_FIELDS) + '\n')
            for operation in operations:
                if operation[0] == 'keys':
                    out.write('typed ' + (bytes(operation[1]).hex() or '-') + '\n')
                    counts['keys'] += len(operation[1])
                elif operation[0] == 'frame':
                    out.write('frame ' + (bytes(operation[1]).hex() or '-') + ' ' + (bytes(operation[2]).hex() or '-') + '\n')
                else:
                    out.write(' '.join(map(str, operation)) + '\n')
            for line in oracle.events:
                out.write('event ' + line + '\n')
            out.write('fired ' + ' '.join(map(str, oracle.fired)) + '\n')
            out.write('state ' + format_state(oracle.get_state()) + '\n')
            counts['cases'] += 1
            counts['fired'] += len(oracle.fired)
            counts['events'] += len(oracle.events)
            rows.update(oracle.fired)

        # Row 19 (the Rancher, StockCar2) has key 0, as have 34, 59, 90 and 91: the exe has no
        # guard for key 0 (0x438510 compares every row), so JQNTDMH, whose key is 0, runs the
        # first such row. Clean cases for it: whole, cut, after other keys, with the key-0 rows'
        # flags on, completed in a string already holding its first six keys, and with five keys
        # only (below six keys nothing is keyed, 0x4384D3).
        clean_state = {
            'flags': [0] * COUNT, 'string': [0] * 30, 'cheated': 0, 'scale': bits(1.0),
            'hours': 12, 'minutes': 0, 'seconds': 0, 'rain': bits(0.0), 'wind': bits(0.0), 'money': 0,
            'health': bits(100.0), 'armour': bits(0.0), 'vehicle_health': bits(1000.0), 'gang': 0, 'haze': 0,
            'player_flags': 0, 'wanted': 0,
        }
        clean_setup = {'cutscene': 0, 'max_health': 100, 'max_armour': 100, 'driving': 0, 'slot4': 0,
                       'player2': 0, 'vehicle_type': -1, 'vehicle_ok': 1, 'trailer_loaded': 1}
        key_zero_flags = dict(clean_state, flags=[int(row in (34, 59, 90, 91)) for row in range(COUNT)])
        holding = dict(clean_state, string=[ord(ch) for ch in 'MDTNQJ'] + [0] * 24)
        for state, keys in ((clean_state, 'JQNTDMH'), (clean_state, 'JQNTDM'), (clean_state, 'QNTDMH'),
                            (clean_state, 'XYZWJQNTDMH'), (key_zero_flags, 'JQNTDMH'), (holding, 'H'),
                            (clean_state, 'JQNTD')):
            run_case(dict(state), dict(clean_setup), [('keys', [ord(ch) for ch in keys])])
        for number in range(args.cases):
            clean = rng.random() < 0.45
            state = {
                'flags': [0 if clean else int(rng.random() < 0.2) for _ in range(COUNT)],
                'string': [0] * 30 if rng.random() < 0.8 else
                          [rng.randrange(65, 91) for _ in range(rng.randrange(1, 30))] + [0] * 30,
                'cheated': rng.randrange(2),
                'scale': bits(rng.choice([1.0, 1.0, 1.0, 0.25, 0.5, 2.0, 4.0, 8.0, 0.125, 3.0, 0.3, rng.uniform(0, 5)])),
                'hours': rng.randrange(24), 'minutes': rng.randrange(60), 'seconds': rng.randrange(60),
                'rain': bits(f32(rng.random())), 'wind': bits(f32(rng.random())),
                'money': rng.choice([0, 350, rng.randrange(-1000, 100000000), 0x7FFFFFFF - 100000]),
                'health': bits(f32(rng.uniform(1, 176))), 'armour': bits(f32(rng.uniform(0, 150))),
                'vehicle_health': bits(f32(rng.uniform(0, 1000))),
                'gang': rng.randrange(2), 'haze': rng.randrange(2),
                'player_flags': rng.choice([0, 2, 0xFFFFFFFF, rng.getrandbits(32)]),
                'wanted': rng.randrange(7),
            }
            state['string'] = state['string'][:29] + [0]
            setup = {
                'cutscene': int(rng.random() < 0.04),
                'max_health': rng.choice([100, 100, 176, rng.randrange(256)]),
                'max_armour': rng.choice([100, 100, 150, rng.randrange(256)]),
                'driving': int(rng.random() < 0.3),
                'slot4': rng.choice([0, 0, 28, 29, 32]),
                'player2': int(rng.random() < 0.15),
                'vehicle_type': rng.choice([-1, -1, 0, 0, 9, 5, 6]),
                'vehicle_ok': int(rng.random() < 0.8),
                'trailer_loaded': rng.choice([1, 1, 0, 2]),
            }
            operations = []
            if number < COUNT:
                operations.append(('apply', number))  # every row at least once from the scripts' entry
            elif number < COUNT + len(STRINGS):
                operations.append(('keys', [ord(ch) for ch in STRINGS[number - COUNT]]))
            for _ in range(rng.choice([1, 1, 2, 3, 5])):
                kind = rng.random()
                if kind < 0.7:
                    operations.append(('keys', random_keys(rng, STRINGS)))
                elif kind < 0.85:
                    operations.append(('apply', rng.randrange(COUNT)))
                elif kind < 0.9:
                    operations.append(('reset',))
                else:
                    text = rng.choice(STRINGS)
                    for index, ch in enumerate(text):
                        new = {ord(ch)} | ({rng.randrange(256)} if rng.random() < 0.1 else set())
                        old = {rng.randrange(256)} if rng.random() < 0.3 else set()
                        if index and rng.random() < 0.05:
                            old |= {ord(ch)}  # still held: not a new press
                        operations.append(('frame', sorted(new), sorted(old)))
            run_case(state, setup, operations)
    counts['rows_fired_by_keys'] = len(rows)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CCheat::AddToCheatString (0x438480), 0x438370, '
                          'ResetCheats (0x438450), DoCheats (0x439AF0) and the functions of m_aCheatFunctions; '
                          'calls leaving CCheat, VehicleCheat (0x43A0B0), SuicideCheat (0x438FF0) and JetpackCheat '
                          '(0x439600) recorded instead of run'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=4000)
    prepare(parser.parse_args())

"""Run the saved-game code of the 1.0 US executable in Unicorn for tests/save_game_comparison.cpp.

Usage: python tools/prepare_save_oracle.py <gta_sa.exe> <fixture> [--save <copy of a GTASAsf*.b>]
       python tools/prepare_save_oracle.py <gta_sa.exe> --check <file>

The executable's own code runs: CGenericGameStorage::GenericSave (0x5D13E0) with its work buffer,
padding and checksum, CheckDataNotCorrupt (0x5D1170), CSimpleVariablesSaveStructure::Construct /
Extract (0x5D1B80 / 0x5D1EA0), CTheScripts::Save / Load (0x5D4C40 / 0x5D4FD0), CPickups::Save /
Load (0x5D3540 / 0x5D35A0), CPlayerPed::Save (0x5D57E0, with CPed::Save 0x5D5730),
CPlayerInfoSaveStructure (0x5D24B0 / 0x5D2560) and CGameLogic::PassTime (0x4414C0).

Substituted: CFileMgr (the file is a byte string here), operator new / delete, the text lookup,
CPad::GetPad, GetLocalTime, TheCamera's SetPosn and CTheScripts::Init (the script lists are
rebuilt as Init leaves them and script space is refilled with the case's "main.scm"). In the
whole-file cases the 28 block writers are replaced by code that passes the case's bytes to the
real SaveDataToWorkBuffer, so the file layout does not depend on a running game.

--save adds cases made from a real saved game (pass a copy; the file is only read): the
executable's verdict on its checksum and its loaders run on the file's own blocks.
--check prints the executable's checksum verdict for one file.

Only generated oracle data is written; it stays in the build directory.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, STACK
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

GENERIC_SAVE, CHECK_DATA = 0x5D13E0, 0x5D1170
SAVE_DATA, SAVE_WORK_BUFFER = 0x5D1270, 0x5D0F80
WORK_BUFFER, WORK_POS, FILE_HANDLE, FILE_POS, FILE_SIZE, FAILED = (
    0xC16EE8, 0xC16EEC, 0xC16EF0, 0xC16EF4, 0xC16EF8, 0xC16EFC)
WORK_SIZE, PC_SAVE_ERROR = 0x8D2BE0, 0xC17034
BUFFER = 0xC800
# The block writers of GenericSave's switch, in order; None for the three empty blocks and for
# block 0, which is CSimpleVariablesSaveStructure::Construct into a local.
BLOCK_SAVERS = [None, 0x5D4C40, 0x5D0880, 0x5D3160, 0x5D33C0, 0x5D34C0, 0x5D3540, None, 0x5D3620, 0x5D5860,
                0x5D2E60, 0x5D3A60, 0x5D38C0, None, None, 0x5D3AC0, 0x5D3B40, 0x5D3C70, 0x5D29A0, 0x5D3CD0,
                0x5D3D60, 0x5D5420, 0x5D3DE0, 0x5D5530, 0x5D5570, 0x5D5970, 0x5D3EE0, 0x5D4300]
CONSTRUCT, EXTRACT = 0x5D1B80, 0x5D1EA0
SCRIPTS_SAVE, SCRIPTS_LOAD, SCRIPTS_INIT = 0x5D4C40, 0x5D4FD0, 0x468D50
PICKUPS_SAVE, PICKUPS_LOAD = 0x5D3540, 0x5D35A0
PLAYER_PED_SAVE = 0x5D57E0
PLAYER_INFO_CONSTRUCT, PLAYER_INFO_EXTRACT = 0x5D24B0, 0x5D2560
OBJECT_EXTRACT = 0x5D2220
PASS_TIME = 0x4414C0
LOAD_DATA = 0x5D1300
RESTART_SAVE, RESTART_LOAD = 0x5D3620, 0x5D3770
ZONES_SAVE, ZONES_LOAD = 0x5D2E60, 0x5D2F40
TAGS_SAVE, TAGS_LOAD = 0x5D3D60, 0x5D3DA0
ENEX_SAVE, ENEX_LOAD = 0x5D5970, 0x5D55C0
GAMELOGIC_SAVE, GAMELOGIC_LOAD = 0x5D33C0, 0x5D3440
GANGWARS_SAVE, GANGWARS_LOAD = 0x5D5530, 0x5D3EB0
GANGS_SAVE, GANGS_LOAD, GANGS_INITIALISE = 0x5D3A60, 0x5D3A90, 0x5DE680
GARAGES_SAVE, GARAGES_LOAD = 0x5D3160, 0x5D3270
GARAGE_ARRAY, GARAGE_SIZE, MAX_GARAGES = 0x96C048, 0xD8, 50
# The types CloseHideOutGaragesBeforeSave (0x44A170) closes; a random garage of these has its
# door closed so the function does nothing (it would store and remove cars).
HIDEOUT_TYPES = {0x10, 0x11, 0x12, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x27, 0x28, 0x29, 0x2A, 0x2D}
CARGENS_SAVE, CARGENS_LOAD, CARGENS_CREATE = 0x5D38C0, 0x5D39B0, 0x6F31A0
# CTheCarGenerators: NumOfCarGenerators, ProcessCounter, GenerateEvenIfPlayerIsCloseCounter, the
# special plates (15 * 16) and their count, CarGeneratorArray (500 * 0x20).
CARGENS = [(0xC279D4, 4), (0xC279D1, 1), (0xC279D0, 1), (0xC279D8, 240), (0xC27AC8, 4), (0xC27AD0, 500 * 0x20)]
TIME_MS = 0xB7CB84
RADIO_SAVE, RADIO_LOAD = 0x5D3EE0, 0x5D40E0
# CAERadioTrackManager's histories and banter statics in the order Save writes them, so the
# pack is the block itself.
RADIO = [part for station in range(14) for part in ((0xB62B40 + 20 * station, 20), (0xB62980 + 32 * station, 32),
                                                     (0xB620C0 + 160 * station, 160), (0xB61D78 + 60 * station, 60))]
RADIO += [(address, 1) for address in range(0xB62C71, 0xB62C57, -1)] + [(0xB62C73, 1), (0xB62C72, 1)]
MARKERS_SAVE, MARKERS_LOAD = 0x5D4300, 0x5D42E0
MARKERS = [(0xC80258, 5 * 0x1C)]  # C3dMarkers::ms_user3dMarkers, the block's own layout
JUMPS_SAVE, JUMPS_LOAD, JUMPS_POOL, JUMPS_COUNT = 0x5D5570, 0x5D5920, 0xA9A888, 0xA9A89C
IPLS_SAVE, IPLS_LOAD, IPL_POOL = 0x5D5420, 0x5D54A0, 0x8E3FB0
REQUEST_MODEL, REMOVE_MODEL = 0x4087E0, 0x4089A0
PATHS_SAVE, PATHS_LOAD, THE_PATHS = 0x5D34C0, 0x5D3500, 0x96F050
# ThePaths.m_nNumNodeSwitches (+0x3568) and m_aNodeSwitches[64] (+0x356C).
PATHS = [(THE_PATHS + 0x3568, 4), (THE_PATHS + 0x356C, 64 * 0x1C)]
GANGS = [(0xC091F0, 160)]  # CGangs::Gang, ten CGangInfo with their padding
PEDTYPES_SAVE, PEDTYPES_LOAD = 0x5D3CD0, 0x5D3D10
PEDTYPES = [(0xC0BBE8, 4)]  # CPedType::ms_apPedTypes: the pointer to the 32 CAcquaintance
# CGangWars: NumberOfZoneInfos and NumberOfNavigationZones (what Construct searches), then the
# globals of the save structure in its order: bGangWarsActive, State, TimeStarted,
# pZoneInfoToFightOver, pZoneToFightOver, CoorsOfPlayerAtStartOfWar, Gang1, Gang2, WarFerocity,
# LastTimeInArea, State2, TimeTillNextAttack, PointOfAttack, FightTimer, RadarBlip,
# bPlayerIsCloseby, TerritoryUnderControlPercentage, Difficulty.
GANGWARS = [(0xBA1DE8, 2), (0xBA3794, 2), (0x96AB90, 1), (0x96AB64, 4), (0x96AB60, 4), (0x96AB8C, 4), (0x96AB88, 4),
            (0x96ABBC, 12), (0x96AB84, 4), (0x96AB50, 4), (0x96AB58, 4), (0x96AB54, 4), (0x96AB4C, 4), (0x96AB48, 4),
            (0x96ABC8, 12), (0x96AB44, 4), (0x96AB98, 4), (0x96AB92, 1), (0x96AB9C, 4), (0x96AB80, 4)]
ZONE_INFO, NAVIGATION_ZONES = 0xBA1DF0, 0xBA3798
# CGameLogic: NumAfterDeathStartPoints, bPenaltyForDeathApplies, bPenaltyForArrestApplies,
# GameState, TimeOfLastEvent, AfterDeathStartPoints[16], AfterDeathStartPointOrientations[16].
GAMELOGIC = [(0x96A890, 4), (0x8A5E48, 1), (0x8A5E49, 1), (0x96A8B0, 1), (0x96A8AC, 4), (0x96A8E0, 16 * 12),
             (0x96A850, 16 * 4)]

# CRestart's globals in the canonical order of the test's RestartPack.
RESTART = [(0xA4326C, 2), (0xA43318, 120), (0xA432E8, 40), (0xA432C0, 40), (0xA43268, 2), (0xA43390, 120),
           (0xA43298, 40), (0xA43270, 40), (0xA43264, 1), (0xA43408, 12), (0xA43260, 4), (0xA4325D, 1),
           (0xA4325C, 1), (0xA43248, 1), (0xA4342C, 12), (0xA43414, 12), (0xA43258, 4), (0xA43254, 4),
           (0xA43420, 12), (0xA43250, 4), (0xA4324C, 4)]
# CTheZones: m_CurrLevel, the three counts, the navigation, info and map tables, ZonesVisited
# and ZonesRevealed.
ZONES = [(0xBA6718, 4), (0xBA3794, 2), (0xBA1DE8, 2), (0xBA1900, 2), (0xBA3798, 380 * 0x20),
         (0xBA1DF0, 380 * 0x11), (0xBA1908, 39 * 0x20), (0xBA3730, 100), (0xBA372C, 4)]
TAG_COUNT, TAG_DESC = 0xA9AD70, 0xA9A8C0  # ms_numTags, ms_tagDesc[150] of {CEntity*, u8 alpha}
ENEX_STACK, ENEX_POSN, ENEX_POOL = 0x96A720, 0x96A7C4, 0x96A7D8

SCRIPT_SPACE, SCRIPTS, SCRIPT_SIZE = 0xA49960, 0xA8B430, 0xE0
ACTIVE, IDLE = 0xA8B42C, 0xA8B428
BRAINS, ON_MISSION, LAST_PASSED = 0xA90CF0, 0xA476AC, 0xA476A8
SWAPS, INVISIBLE, BLOCKED, LODS, ANIM_GROUPS = 0xA44A30, 0xA449E0, 0xA448F0, 0xA44800, 0xA44850
MULTI_FILE, FLAG2, SIZES = 0xA447E8, 0xA444A6, (0xA444C4, 0xA444C0, 0xA444BC, 0xA444B8, 0xA444B4)
PICKUPS, COLLECTED_INDEX, HELP_MESSAGE, COLLECTED = 0x9788C0, 0x978624, 0x8A5F48, 0x978628
MAIN_SIZE = 6000  # the "main.scm" of the script cases
STATE_SPACE = 0x10000  # the part of script space a case compares

# The simple variables in the canonical order of SimpleVariables (tests read the same pack).
SIMPLE = [  # name, struct offset, format, global address (None: set another way)
    ('version', 0x00, 'I', None), ('mpack', 0x68, 'B', 0xB72910), ('level', 0x6C, 'i', 0xB7290C),
    ('cam', 0x70, '3I', 0xB6F9CC), ('msPerMinute', 0x7C, 'I', 0xB7015C), ('lastTick', 0x80, 'I', 0xB70158),
    ('month', 0x84, 'B', 0xB70155), ('monthDay', 0x85, 'B', 0xB70154), ('hours', 0x86, 'B', 0xB70153),
    ('minutes', 0x87, 'B', 0xB70152), ('weekday', 0x88, 'B', 0xB7014E), ('storedMonth', 0x89, 'B', 0xB7014D),
    ('storedMonthDay', 0x8A, 'B', 0xB7014C), ('storedHours', 0x8B, 'B', 0xB7014B),
    ('storedMinutes', 0x8C, 'B', 0xB7014A), ('stored', 0x8D, 'B', 0xB70144), ('padMode', 0x8E, 'h', None),
    ('cheated', 0x90, 'B', 0x96918C), ('time', 0x94, 'I', 0xB7CB84), ('scale', 0x98, 'I', 0xB7CB64),
    ('step', 0x9C, 'I', 0xB7CB5C), ('stepNonClipped', 0xA0, 'I', 0xB7CB58), ('frame', 0xA4, 'I', 0xB7CB4C),
    ('oldWeather', 0xA8, 'h', 0xC81320), ('newWeather', 0xAA, 'h', 0xC8131C), ('forcedWeather', 0xAC, 'h', 0xC81318),
    ('interpolation', 0xB0, 'I', 0xC8130C), ('inList', 0xB4, 'I', 0xC81310), ('rain', 0xB8, 'I', 0xC81324),
    ('carZoom', 0xBC, 'I', 0xB6F0DC), ('pedZoom', 0xC0, 'I', 0xB6F0F0), ('area', 0xC4, 'i', 0xB72914),
    ('invert', 0xC8, 'B', 0xB73402), ('extraColour', 0xCC, 'i', 0xB79E44), ('extraOn', 0xD0, 'B', 0xB7C484),
    ('extraInter', 0xD4, 'I', 0xB79E3C), ('extraWeather', 0xD8, 'i', 0xB79E40), ('water', 0xDC, 'I', 0xC228A0),
    ('riots', 0xE0, 'B', 0xB72958), ('riotsNoCars', 0xE1, 'B', 0xB72959), ('maxWanted', 0xE4, 'I', 0x8CDEE4),
    ('maxChaos', 0xE8, 'I', 0x8CDEE8), ('french', 0xEC, 'B', 0xB9B7EE), ('german', 0xED, 'B', 0xB9B7ED),
    ('nasty', 0xEE, 'B', 0xB9B7EC), ('ciney', 0x11C, 'B', 0x8CC381), ('systemTime', 0x11E, '8H', None),
    ('blip', 0x130, 'i', 0xBA6774), ('quitHelp', 0x134, 'B', 0xC0BC15), ('taxis', 0x135, 'B', 0x96918B),
    ('prostitutes', 0x136, 'B', 0x96918A),
]
# Flags Construct normalises with setne (the global may hold any non-zero value).
SIMPLE_NORMALISED = {'cheated', 'invert', 'extraOn', 'taxis', 'prostitutes'}

PLAYER_INFO = [  # name, save offset, format, CPlayerInfo offset, format there
    ('money', 0x00, 'i', 0xB8, 'i'), ('carDensity', 0x04, 'H', 0x130, 'H'), ('state', 0x06, 'B', 0xDC, 'B'),
    ('roadDensity', 0x08, 'I', 0x134, 'I'), ('displayMoney', 0x0C, 'i', 0xBC, 'i'),
    ('hoursDidntEat', 0x10, 'B', 0x144, 'B'), ('collected', 0x14, 'I', 0xC0, 'I'), ('collectables', 0x18, 'I', 0xC4, 'I'),
    ('notTired', 0x1C, 'B', 0x14C, 'B'), ('fastReload', 0x1D, 'B', 0x14D, 'B'), ('fireProof', 0x1E, 'B', 0x14E, 'B'),
    ('maxHealth', 0x1F, 'B', 0x14F, 'B'), ('maxArmour', 0x20, 'B', 0x150, 'B'), ('jailFree', 0x21, 'B', 0x151, 'B'),
    ('freeHealth', 0x22, 'B', 0x152, 'B'), ('driveBy', 0x23, 'B', 0x153, 'B'), ('bustedAudio', 0x24, 'B', 0x154, 'B'),
    ('lastBust', 0x26, 'H', 0x156, 'H'),
]


class SaveOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.file = b''          # what CFileMgr reads
        self.read_at = 0
        self.written = bytearray()
        self.text = b''
        self.text_key = ''
        self.camera = None
        self.stat_calls = 0
        self.pickup_time = None
        self.main = bytes(MAIN_SIZE)
        self.work = self.alloc(bytes(BUFFER + 16))
        self.text_buffer = self.alloc(bytes(256))
        self.pad = self.alloc(bytes(0x200))
        self.local_time = (0,) * 8
        get_local_time = self.alloc(b'\xc2\x04\x00' + bytes(13))
        self.write(0x85811C, '<I', get_local_time)
        # Empty building, dummy and object pools: every slot is free.
        for pool in (0xB74498, 0xB744A0, 0xB7449C):
            self.write(pool, '<I', self.alloc(struct.pack('<III', self.alloc(bytes(64)), self.alloc(b'\x80' * 0x10000), 0)))
        hooks = {
            0x538900: (2, False, lambda a, c: 1),                        # CFileMgr::OpenFile
            0x538970: (3, False, self.file_write),                       # CFileMgr::Write
            0x538950: (3, False, self.file_read),                        # CFileMgr::Read
            0x538A50: (1, False, lambda a, c: 0),                        # GetErrorReadWrite
            0x5389D0: (1, False, lambda a, c: 0),                        # CloseFile
            0x5389E0: (1, False, lambda a, c: len(self.file)),           # GetTotalSize
            0x821195: (1, False, lambda a, c: self.alloc(bytes(a[0]))),  # operator new
            0x8213AE: (1, False, lambda a, c: 0),                        # operator delete
            0x821F40: (3, False, lambda a, c: a[0]),                     # strncpy of the file name
            0x541E50: (0, False, lambda a, c: 0),                        # CPad::UpdatePads
            0x6A0050: (1, True, self.get_text),                          # CText::Get
            0x53FB70: (1, False, lambda a, c: self.pad),                 # CPad::GetPad
            get_local_time: (1, True, self.get_local_time),
            0x59AF40: (3, True, self.set_camera),                        # TheCamera position
            SCRIPTS_INIT: (0, False, lambda a, c: self.scripts_init()),
            0x55C180: (2, False, self.stat_increment),                   # CStats::IncrementStat
            0x455200: (1, False, self.pickups_pass_time),                # CPickups::PassTime
            0x4090A0: (0, False, lambda a, c: 0),                        # CStreaming::DeleteAllRwObjects
            0x6190A0: (2, True, lambda a, c: 0),                         # C_PcSave::GenerateGameFilename
            0x474800: (2, False, lambda a, c: 0),                        # the attached animation group's request
        }
        for address, (count, pops, handler) in hooks.items():
            self.hook(address, count, pops, handler)
        self.uc.hook_add(UC_HOOK_CODE, self.sprintf, begin=0x821BB5, end=0x821BB5)
        # The whole-file cases: while file_blocks is set, each block writer passes the case's
        # bytes to the real SaveDataToWorkBuffer (one buffer at a time, as CTheScripts::Save
        # does) instead of running. No code is patched: the hooks redirect the call.
        self.file_blocks = None
        self.pending = []
        self.resume = self.alloc(bytes([0xC3]) + bytes(15))
        self.uc.hook_add(UC_HOOK_CODE, self.block_resume, begin=self.resume, end=self.resume)
        for index, saver in enumerate(BLOCK_SAVERS):
            address = CONSTRUCT if index == 0 else saver
            if address is not None:
                self.uc.hook_add(UC_HOOK_CODE, self.block_writer, index, begin=address, end=address)
        # CRunningScript::Init on every script, once: what CTheScripts::Init leaves in the array.
        self.scripts_init_direct()
        self.idle_scripts = bytes(self.uc.mem_read(SCRIPTS, 96 * SCRIPT_SIZE))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, count, pops, handler):
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            words = struct.unpack(f'<{count + 1}I', uc.mem_read(sp, 4 * (count + 1)))
            result = handler(words[1:], uc.reg_read(UC_X86_REG_ECX))
            if isinstance(result, int):
                uc.reg_write(UC_X86_REG_EAX, result)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + (4 * count if pops else 0))
            uc.reg_write(UC_X86_REG_EIP, words[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def sprintf(self, uc, _address, _size, _data):
        """The CRT's sprintf for the formats the save code uses (%s, %i, %d)."""
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, dst, fmt = struct.unpack('<3I', uc.mem_read(sp, 12))
        text = lambda a: bytes(uc.mem_read(a, 128)).split(b'\0')[0]
        out, arg, pattern = b'', sp + 12, text(fmt)
        i = 0
        while i < len(pattern):
            if pattern[i:i + 1] == b'%':
                value = struct.unpack('<I', uc.mem_read(arg, 4))[0]
                arg += 4
                kind = pattern[i + 1:i + 2]
                if kind == b's':
                    out += text(value)
                elif kind in (b'i', b'd'):
                    out += str(value).encode()
                else:
                    raise RuntimeError(f'sprintf format {pattern}')
                i += 2
            else:
                out += pattern[i:i + 1]
                i += 1
        uc.mem_write(dst, out + b'\0')
        uc.reg_write(UC_X86_REG_EAX, len(out))
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def block_writer(self, uc, _address, _size, index):
        if self.file_blocks is None:
            return
        at, size = self.file_blocks[0][index], self.file_blocks[1][index]
        sp = uc.reg_read(UC_X86_REG_ESP)
        if index == 0:
            # Construct fills GenericSave's local (ecx), which GenericSave then writes itself.
            uc.mem_write(uc.reg_read(UC_X86_REG_ECX), bytes(uc.mem_read(at, 0x138)))
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
            return
        self.pending = [(at + start, min(BUFFER, size - start)) for start in range(0, size, BUFFER)]
        self.next_chunk(uc, sp)

    def next_chunk(self, uc, sp):
        """sp points at the block writer's return address."""
        if not self.pending:
            uc.reg_write(UC_X86_REG_EAX, 1)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
            return
        data, size = self.pending.pop(0)
        uc.mem_write(sp - 12, struct.pack('<III', self.resume, data, size))
        uc.reg_write(UC_X86_REG_ESP, sp - 12)
        uc.reg_write(UC_X86_REG_EIP, SAVE_DATA)

    def block_resume(self, uc, _address, _size, _data):
        # SaveDataToWorkBuffer returned here; its two arguments are still on the stack.
        self.next_chunk(uc, uc.reg_read(UC_X86_REG_ESP) + 8)

    # CFileMgr.
    def file_write(self, args, _ecx):
        self.written += self.uc.mem_read(args[1], args[2])
        return args[2]

    def file_read(self, args, _ecx):
        data = self.file[self.read_at:self.read_at + args[2]]
        self.uc.mem_write(args[1], data)
        self.read_at += len(data)
        return len(data)

    def get_text(self, args, _ecx):
        self.text_key = bytes(self.uc.mem_read(args[0], 8)).split(b'\0')[0].decode('ascii')
        self.uc.mem_write(self.text_buffer, self.text + b'\0')
        return self.text_buffer

    def get_local_time(self, args, _ecx):
        self.write(args[0], '<8H', *self.local_time)

    def set_camera(self, args, _ecx):
        self.camera = args

    def stat_increment(self, args, _ecx):
        if args != (0x86, 0x3F800000):
            raise RuntimeError('unexpected stat')
        self.stat_calls += 1

    def pickups_pass_time(self, args, _ecx):
        self.pickup_time = args[0]

    # The work buffer of a block writer or reader called on its own.
    def begin_save(self):
        self.written = bytearray()
        self.write(WORK_BUFFER, '<I', self.work)
        self.write(WORK_POS, '<I', 0)
        self.write(FILE_POS, '<I', 0)
        self.write(FILE_HANDLE, '<I', 1)
        self.write(FAILED, '<B', 0)

    def end_save(self):
        if not self.call(SAVE_WORK_BUFFER, 0) & 0xFF:
            raise RuntimeError('SaveWorkBuffer failed')
        return bytes(self.written)

    def begin_load(self, data):
        # LoadWorkBuffer refuses a last buffer whose size is not a multiple of four; a block
        # read on its own is followed by the zeros that would be the next block's place.
        self.file = bytes(data) + bytes(-len(data) % 4)
        self.read_at = 0
        self.write(WORK_BUFFER, '<I', self.work)
        self.write(WORK_POS, '<I', BUFFER)
        self.write(WORK_SIZE, '<I', BUFFER)
        self.write(FILE_POS, '<I', 0)
        self.write(FILE_SIZE, '<I', len(self.file))
        self.write(FILE_HANDLE, '<I', 1)
        self.write(FAILED, '<B', 0)

    def check(self, data):
        self.file = bytes(data)
        self.read_at = 0
        self.write(WORK_BUFFER, '<I', 0)
        self.write(PC_SAVE_ERROR, '<I', 0)
        return self.call(CHECK_DATA, 0, self.text_buffer) & 0xFF

    # CTheScripts::Init as far as Load depends on it: script space holds main.scm and every
    # script is idle, ScriptsArray[95] at the head (CRunningScript::Init on each).
    def scripts_init(self):
        self.uc.mem_write(SCRIPT_SPACE, self.main + bytes(STATE_SPACE - len(self.main)))
        self.uc.mem_write(SCRIPTS, self.idle_scripts)
        self.write(ACTIVE, '<I', 0)
        self.write(IDLE, '<I', SCRIPTS + SCRIPT_SIZE * 95)
        return 0

    def script_lists(self):
        index = lambda p: (p - SCRIPTS) // SCRIPT_SIZE
        out = []
        for head in (ACTIVE, IDLE):
            order, p = [], self.read(head, '<I')[0]
            while p:
                order.append(index(p))
                p = self.read(p, '<I')[0]
            out.append(order)
        return out

    def script_record(self, i):
        """One script in the order tests/save_game_comparison.cpp reads it."""
        s = bytes(self.uc.mem_read(SCRIPTS + SCRIPT_SIZE * i, SCRIPT_SIZE))
        address = lambda p: 0 if p == 0 else (p - SCRIPT_SPACE) & 0xFFFFFFFF
        out = s[8:16] + struct.pack('<II', address(struct.unpack_from('<I', s, 0x10)[0]),
                                    address(struct.unpack_from('<I', s, 0x14)[0]))
        for k in range(8):
            out += struct.pack('<I', address(struct.unpack_from('<I', s, 0x18 + 4 * k)[0]))
        return out + s[0x38:0x3A] + s[0x3C:0xC4] + s[0xC4:0xCA] + s[0xCC:0xD0] + s[0xD0:0xD5] + s[0xD8:0xDC] + s[0xDC:0xDD]

    def scripts_state(self):
        active, idle = self.script_lists()
        out = struct.pack('<i', self.read(ON_MISSION, '<i')[0]) + bytes(self.uc.mem_read(SCRIPT_SPACE, STATE_SPACE))
        out += struct.pack('<H', len(active)) + bytes(active) + struct.pack('<H', len(idle)) + bytes(idle)
        for i in active:
            out += self.script_record(i)
        return out


def hexline(*parts):
    return ' '.join(p if isinstance(p, str) else (bytes(p).hex() or '-') for p in parts) + '\n'


def pack_simple(values):
    out = b''
    for name, _offset, fmt, _address in SIMPLE:
        value = values[name]
        out += struct.pack('<' + fmt, *(value if isinstance(value, tuple) else (value,)))
    return out


def simple_cases(o, rng, out, counts):
    flag = lambda: rng.choice([0, 0, 1])
    for number in range(300):
        values = {}
        for name, _offset, fmt, address in SIMPLE:
            if fmt == 'B':
                value = flag() if rng.random() < 0.7 else rng.randrange(256)
                if name in SIMPLE_NORMALISED:
                    value = flag()
            elif fmt == '3I':  # the camera position, as the floats' bits
                value = struct.unpack('<3I', struct.pack('<3f', *(rng.uniform(-3000, 3000) for _ in range(3))))
            elif fmt == '8H':
                value = (rng.randrange(1990, 2100), rng.randrange(1, 13), rng.randrange(7), rng.randrange(1, 29),
                         rng.randrange(24), rng.randrange(60), rng.randrange(60), rng.randrange(1000))
            elif fmt == 'h':
                value = rng.randrange(-5, 2000)
            else:
                value = rng.getrandbits(32) if fmt == 'I' else rng.randrange(-2 ** 31, 2 ** 31)
            values[name] = value
            if address is not None:
                o.write(address, '<' + fmt, *(value if isinstance(value, tuple) else (value,)))
        o.write(0xB7C484, '<I', values['extraOn'])  # the global is a dword
        o.write(o.pad + 0x10A, '<h', values['padMode'])
        o.local_time = values['systemTime']
        # The name: the last mission's GXT key when there is one, else MPACKID or ITBEG.
        mission = rng.choice([b'', b'', b'SWEET1', b'INTRO_1'])
        o.uc.mem_write(0xB78A00, mission + bytes(8 - len(mission)))
        o.text = bytes(rng.choice(range(0x20, 0x7F)) for _ in range(rng.choice([0, 3, 16, 21, 22, 23, 24, 30, 60, 90])))
        struct_at = o.alloc(b'\xCD' * 0x138)
        o.call(CONSTRUCT, ecx=struct_at)
        produced = bytes(o.uc.mem_read(struct_at, 0x138))
        values['version'] = struct.unpack_from('<I', produced)[0]
        expected_key = mission.decode() if mission else ('MPACKID' if values['mpack'] else 'ITBEG')
        if o.text_key != expected_key:
            raise RuntimeError(f'save name key {o.text_key}, expected {expected_key}')
        out.write(hexline('construct', o.text, pack_simple(values), produced))
        counts['construct'] += 1

        # Extract: any bytes, then the globals. GenericLoad has reset the cheats before.
        data = bytearray(rng.getrandbits(8) for _ in range(0x138))
        if rng.random() < 0.5:
            struct.pack_into('<I', data, 0x94, rng.choice([0xF6C36300, 0xF6C36301, 0xFFFFFFFF, 12345]))
        for name in ('taxis', 'prostitutes'):
            offset = next(s[1] for s in SIMPLE if s[0] == name)
            data[offset] = flag()
        o.write(0x96918B, '<B', 0)
        o.write(0x96918A, '<B', 0)
        o.write(0x8A5CC4, '<I', 0)
        o.write(0x8A5CC0, '<I', 0)
        struct_at = o.alloc(data)
        version = o.alloc(bytes(4))
        o.call(EXTRACT, version, ecx=struct_at)
        after = {}
        for name, offset, fmt, address in SIMPLE:
            if address is None:
                continue
            got = o.read(address, '<' + fmt)
            after[name] = got if len(got) > 1 else got[0]
        after['version'] = o.read(version, '<I')[0]
        after['cam'] = tuple(o.camera)
        after['padMode'] = o.read(o.pad + 0x10A, '<h')[0]
        after['extraOn'] = o.read(0xB7C484, '<I')[0] & 0xFF
        after['systemTime'] = struct.unpack_from('<8H', data, 0x11E)
        out.write(hexline('extract', data, pack_simple(after)))
        counts['extract'] += 1


def random_script(o, rng, i):
    s = SCRIPTS + SCRIPT_SIZE * i
    image = bytearray(o.uc.mem_read(s, SCRIPT_SIZE))
    image[8:16] = bytes(rng.choice(b'abcdefgh_123\0') for _ in range(8))
    point = lambda: SCRIPT_SPACE + rng.randrange(1, 268000)
    struct.pack_into('<II', image, 0x10, rng.choice([0, 0, 0, SCRIPT_SPACE + 200000]), point())
    for k in range(8):
        struct.pack_into('<I', image, 0x18 + 4 * k, point() if rng.random() < 0.3 else 0)
    struct.pack_into('<H', image, 0x38, rng.randrange(9))
    image[0x3A:0x3C] = b'\0\0'
    image[0x3C:0xC4] = bytes(rng.getrandbits(8) for _ in range(0x88))
    image[0xC4:0xC9] = bytes(rng.randrange(2) for _ in range(5))
    image[0xC7] = int(rng.random() < 0.15)
    image[0xC9] = 0xFF if rng.random() < 0.85 else rng.randrange(0, 7)
    image[0xCA:0xCC] = b'\0\0'
    struct.pack_into('<IH', image, 0xCC, rng.getrandbits(32), rng.randrange(0, 30))
    image[0xD2:0xD5] = bytes(rng.randrange(2) for _ in range(3))
    image[0xD5:0xD8] = b'\0\0\0'
    struct.pack_into('<i', image, 0xD8, rng.choice([0, 0, rng.randrange(-60000, 200000)]))
    image[0xDC:0xE0] = bytes([rng.randrange(2), 0, 0, 0])
    o.uc.mem_write(s, bytes(image))


def scripts_cases(o, rng, out, counts):
    saves = []
    for number in range(120):
        o.main = bytes(rng.getrandbits(8) for _ in range(MAIN_SIZE))
        # The first bytes must not look like main.scm's chunk header.
        o.main = b'\0\0\0' + o.main[3:]
        o.scripts_init()
        size = rng.choice([0, 8, 40, rng.randrange(8, 3000)])
        space = bytearray(o.main + bytes(STATE_SPACE - MAIN_SIZE))
        space[:size] = bytes(rng.getrandbits(8) for _ in range(size))
        struct.pack_into('<I', space, 3, size)
        o.uc.mem_write(SCRIPT_SPACE, bytes(space))
        o.uc.mem_write(BRAINS, bytes(rng.getrandbits(8) for _ in range(1400)))
        o.write(ON_MISSION, '<I', rng.getrandbits(32))
        o.write(LAST_PASSED, '<I', rng.getrandbits(32))
        for k in range(25):  # no building; the two model ids
            o.write(SWAPS + 12 * k, '<Iii', 0, rng.randrange(-1, 20000), rng.randrange(-1, 20000))
        o.uc.mem_write(INVISIBLE, bytes(80))
        o.uc.mem_write(BLOCKED, bytes(rng.getrandbits(8) for _ in range(80)))
        o.uc.mem_write(LODS, bytes(rng.getrandbits(8) for _ in range(80)))
        for k in range(8):  # no animation group: Load would ask the streaming for it
            o.uc.mem_write(ANIM_GROUPS + 20 * k, struct.pack('<i', -1) + bytes(rng.getrandbits(8) for _ in range(16)))
        o.write(MULTI_FILE, '<B', rng.randrange(256))
        o.write(FLAG2, '<B', rng.randrange(256))
        o.write(SIZES[0], '<I', rng.getrandbits(32))
        o.write(SIZES[1], '<I', rng.getrandbits(32))
        o.write(SIZES[2], '<H', rng.getrandbits(16))
        o.write(SIZES[3], '<H', rng.getrandbits(16))
        o.write(SIZES[4], '<I', rng.getrandbits(32))
        # Scripts: started through the executable, some stopped again so that the active list
        # is not simply the top of the array.
        started = [o.call(0x464C20, 0) for _ in range(rng.choice([0, 1, 3, 10, 30, 96]))]
        for s in started:
            if rng.random() < 0.3:
                o.call(0x464BD0, ACTIVE, ecx=s)   # RemoveScriptFromList
                o.call(0x464C00, IDLE, ecx=s)     # AddScriptToList
                o.write(s + 0xC4, '<B', 0)
        active, _idle = o.script_lists()
        for i in active:
            random_script(o, rng, i)
        state = o.scripts_state()
        o.begin_save()
        o.call(SCRIPTS_SAVE)
        block = o.end_save()
        sizes = b''.join(bytes(o.uc.mem_read(a, n)) for a, n in zip(SIZES, (4, 4, 2, 2, 4)))
        out.write(hexline('scripts_save', state, sizes, block))
        counts['scripts_save'] += 1
        saves.append(block)
    for number, block in enumerate(saves):
        scripts_load_case(o, rng, out, counts, block)


def scripts_load_case(o, rng, out, counts, block):
    o.main = b'\0\0\0' + bytes(rng.getrandbits(8) for _ in range(MAIN_SIZE - 3))
    # Whatever ran before: Load starts with Init.
    o.write(ON_MISSION, '<I', rng.getrandbits(32))
    o.begin_load(block)
    o.call(SCRIPTS_LOAD)
    if o.read(FAILED, '<B')[0]:
        raise RuntimeError('CTheScripts::Load failed')
    out.write(hexline('scripts_load', o.main, block, o.scripts_state()))
    counts['scripts_load'] += 1


def pickups_cases(o, rng, out, counts):
    for number in range(40):
        pool = bytearray()
        for i in range(620):
            used = rng.random() < 0.4
            pool += struct.pack('<fIII3hHhHBBH', rng.uniform(0, 500), 0, rng.getrandbits(32), rng.getrandbits(32),
                                rng.randrange(-24000, 24000), rng.randrange(-24000, 24000), rng.randrange(-800, 8000),
                                rng.getrandbits(16), rng.randrange(-1, 20000), rng.randrange(1, 0xFFFF),
                                rng.randrange(1, 23) if used else 0, rng.getrandbits(8), rng.getrandbits(16))
        o.uc.mem_write(PICKUPS, bytes(pool))
        o.write(COLLECTED_INDEX, '<H', rng.randrange(20))
        o.write(HELP_MESSAGE, '<B', rng.randrange(11))
        o.uc.mem_write(COLLECTED, bytes(rng.getrandbits(8) for _ in range(80)))
        o.begin_save()
        o.call(PICKUPS_SAVE)
        block = o.end_save()
        out.write(hexline('pickups_save', block))
        counts['pickups_save'] += 1

        # Load: a file whose pickups still point at objects.
        data = bytearray(block)
        for i in range(620):
            if rng.random() < 0.3:
                struct.pack_into('<I', data, 0x20 * i + 4, rng.choice([0, 0x12345678, rng.getrandbits(32)]))
        o.uc.mem_write(PICKUPS, bytes(rng.getrandbits(8) for _ in range(620 * 0x20)))
        o.begin_load(data)
        o.call(PICKUPS_LOAD)
        memory = bytes(o.uc.mem_read(PICKUPS, 620 * 0x20))
        tail = bytes(o.uc.mem_read(COLLECTED_INDEX, 2)) + bytes(o.uc.mem_read(HELP_MESSAGE, 1)) + bytes(o.uc.mem_read(COLLECTED, 80))
        out.write(hexline('pickups_load', data, memory, tail))
        counts['pickups_load'] += 1


def player_cases(o, rng, out, counts):
    pool = o.alloc(struct.pack('<III', o.alloc(bytes(0x3C * 400)), o.alloc(bytes(400)), 400))
    o.write(0x96A7D8, '<I', pool)
    base = o.read(pool, '<I')[0]
    for number in range(300):
        ped = bytearray(rng.getrandbits(8) for _ in range(0x7C4))
        if rng.random() < 0.5:
            matrix = o.alloc(bytes(rng.getrandbits(8) for _ in range(0x48)))
        else:
            matrix = 0
        struct.pack_into('<I', ped, 0x14, matrix)
        wanted = o.alloc(bytes(rng.getrandbits(8) for _ in range(0x40)))
        clothes = o.alloc(bytes(rng.getrandbits(8) for _ in range(0x78)))
        data = o.alloc(struct.pack('<II', wanted, clothes) + bytes(rng.getrandbits(8) for _ in range(0x100)))
        struct.pack_into('<I', ped, 0x480, data)
        # The entry/exit the ped is in: none, one that is not enabled, or one of the pool.
        kind = rng.random()
        entry = 0
        if kind > 0.5:
            index = rng.randrange(400)
            entry = base + 0x3C * index
            linked = base + 0x3C * rng.randrange(400) if rng.random() < 0.4 else 0
            o.write(entry + 0x38, '<I', linked)
            o.write((linked or entry) + 0x32, '<B', int(kind > 0.65))
        struct.pack_into('<I', ped, 0x78C, entry)
        ped_at = o.alloc(ped)
        o.begin_save()
        o.call(PLAYER_PED_SAVE, ecx=ped_at)
        block = o.end_save()
        position = bytes(o.uc.mem_read(matrix + 0x30, 12)) if matrix else bytes(ped[4:16])
        enabled = entry and o.read((o.read(entry + 0x38, '<I')[0] or entry) + 0x32, '<B')[0]
        canon = position + bytes(ped[0x540:0x544]) + bytes(ped[0x548:0x54C])
        for slot in range(13):
            w = ped[0x5A0 + 0x1C * slot:0x5A0 + 0x1C * (slot + 1)]
            canon += bytes(w[0:0x16]) + bytes(w[0x18:0x1C])
        canon += bytes([ped[0x484], ped[0x718], ped[0x2F]])
        canon += struct.pack('<i', (entry - base) // 0x3C if enabled else -1) + bytes([ped[0x72D], ped[0x72E]])
        canon += bytes(o.uc.mem_read(wanted, 4)) + bytes(o.uc.mem_read(wanted + 0x2C, 1))
        canon += bytes(o.uc.mem_read(clothes, 0x78)) + bytes(o.uc.mem_read(data + 0x20, 1))
        out.write(hexline('player_ped', canon, block))
        counts['player_ped'] += 1

        info = bytearray(rng.getrandbits(8) for _ in range(0x190))
        info_at = o.alloc(info)
        saved = o.alloc(b'\xCD' * 0x28)
        o.call(PLAYER_INFO_CONSTRUCT, info_at, ecx=saved)
        canon = b''.join(bytes(info[there:there + struct.calcsize(fmt)]) for _n, _o, _f, there, fmt in PLAYER_INFO)
        out.write(hexline('player_info', canon, bytes(o.uc.mem_read(saved, 0x28))))
        saved_bytes = bytes(rng.getrandbits(8) for _ in range(0x28))
        o.uc.mem_write(saved, saved_bytes)
        o.uc.mem_write(info_at, bytes(0x190))
        o.call(PLAYER_INFO_EXTRACT, info_at, ecx=saved)
        after = bytes(o.uc.mem_read(info_at, 0x190))
        canon = b''.join(after[there:there + struct.calcsize(fmt)] for _n, _o, _f, there, fmt in PLAYER_INFO)
        # The hours without food are a 16-bit field the loader zero-extends into.
        out.write(hexline('player_info_extract', saved_bytes, canon, after[0x145:0x146]))
        counts['player_info'] += 1


def object_cases(o, rng, out, counts):
    """CObjectSaveStructure::Extract (0x5D2220) with the real DecompressIntoFullMatrix,
    CrossProduct and Reorthogonalise, on random structures and random objects."""
    for _ in range(400):
        saved = bytearray(rng.getrandbits(8) for _ in range(0x30))
        struct.pack_into('<3f', saved, 0, *(rng.uniform(-4000, 4000) for _ in range(3)))
        obj = bytearray(rng.getrandbits(8) for _ in range(0x19C))
        matrix = o.alloc(bytes(rng.getrandbits(8) for _ in range(0x48)))
        struct.pack_into('<I', obj, 0x14, matrix)
        flags = bytes(obj[0x40:0x44])
        obj_at = o.alloc(bytes(obj))
        saved_at = o.alloc(bytes(saved))
        o.call(OBJECT_EXTRACT, obj_at, ecx=saved_at)
        after = bytes(o.uc.mem_read(obj_at, 0x19C))
        m = bytes(o.uc.mem_read(matrix, 0x40))
        canon = m[0:12] + m[0x10:0x1C] + m[0x20:0x2C] + m[0x30:0x3C]
        canon += after[0x1C:0x20] + after[0x40:0x44] + after[0x13C:0x146] + after[0x150:0x154]
        out.write(hexline('object_extract', bytes(saved), flags, canon))
        counts['object_extract'] += 1


def pass_time_cases(o, rng, out, counts):
    for number in range(2000):
        clock = (rng.randrange(1, 13), rng.randrange(1, 29), rng.randrange(24), rng.randrange(60), rng.randrange(1, 8))
        for address, value in zip((0xB70155, 0xB70154, 0xB70153, 0xB70152, 0xB7014E), clock):
            o.write(address, '<B', value)
        o.write(0xB70150, '<H', rng.randrange(60))
        now = rng.getrandbits(32)
        o.write(0xB7CB84, '<I', now)
        minutes = rng.choice([360, 360, rng.randrange(0, 60), rng.randrange(0, 3000), rng.randrange(0, 20000)])
        o.stat_calls = 0
        o.pickup_time = None
        o.call(PASS_TIME, minutes)
        after = [o.read(a, '<B')[0] for a in (0xB70155, 0xB70154, 0xB70153, 0xB70152, 0xB7014E)]
        out.write(' '.join(map(str, ['pass_time', *clock, now, minutes, *after, o.read(0xB70150, '<H')[0],
                                     o.read(0xB70158, '<I')[0], o.stat_calls, o.pickup_time])) + '\n')
        counts['pass_time'] += 1


def generic_save(o, blocks):
    """GenericSave with the case's bytes in place of the game's 28 block writers."""
    o.file_blocks = [o.alloc(block or b'\0') for block in blocks], [len(block) for block in blocks]
    o.written = bytearray()
    o.write(WORK_BUFFER, '<I', 0)
    o.write(WORK_POS, '<I', 0)
    ok = o.call(GENERIC_SAVE) & 0xFF
    o.file_blocks = None
    if not ok:
        raise RuntimeError('GenericSave failed')
    return bytes(o.written)


def pack_globals(o, table):
    return b''.join(bytes(o.uc.mem_read(address, size)) for address, size in table)


def unpack_globals(o, table, data):
    at = 0
    for address, size in table:
        o.uc.mem_write(address, bytes(data[at:at + size]))
        at += size


def random_restart(o, rng):
    f = lambda: struct.pack('<f', rng.uniform(-3000, 3000))
    state = bytearray()
    for address, size in RESTART:
        if size == 2:
            state += struct.pack('<H', rng.randrange(11))
        elif size == 1:
            state += bytes([rng.randrange(2)])
        elif address in (0xA432C0, 0xA43270):
            state += b''.join(struct.pack('<i', rng.randrange(-1, 4)) for _ in range(10))
        else:
            state += b''.join(f() for _ in range(size // 4))
    return bytes(state)


def restart_cases(o, rng, out, counts):
    for number in range(200):
        state = random_restart(o, rng)
        unpack_globals(o, RESTART, state)
        o.begin_save()
        o.call(RESTART_SAVE)
        block = o.end_save()
        out.write(hexline('restart_save', state, block))
        counts['restart_save'] += 1
        before = random_restart(o, rng)
        unpack_globals(o, RESTART, before)
        o.begin_load(block)
        o.call(RESTART_LOAD)
        out.write(hexline('restart_load', before, block, pack_globals(o, RESTART)))
        counts['restart_load'] += 1


def globals_cases(o, rng, out, counts, name, table, randomise, save, load, number):
    """Save from a random state of the globals, then load that block over another random state."""
    for _ in range(number):
        state = randomise(rng)
        unpack_globals(o, table, state)
        o.begin_save()
        o.call(save)
        block = o.end_save()
        out.write(hexline(name + '_save', state, block))
        counts[name + '_save'] += 1
        before = randomise(rng)
        unpack_globals(o, table, before)
        o.begin_load(block)
        o.call(load)
        out.write(hexline(name + '_load', before, block, pack_globals(o, table)))
        counts[name + '_load'] += 1


def random_floats(rng, count, low=-3000.0, high=3000.0):
    return b''.join(struct.pack('<f', rng.uniform(low, high)) for _ in range(count))


def random_gamelogic(rng):
    return (struct.pack('<i', rng.choice([0, 1, rng.randrange(17), 16])) + bytes([rng.randrange(2), rng.randrange(2),
            rng.randrange(5)]) + struct.pack('<I', rng.getrandbits(32)) + random_floats(rng, 48 + 16))


def random_gangwars(rng):
    def pointer(base, size):
        return 0 if rng.random() < 0.2 else base + size * rng.randrange(381)
    i = lambda: struct.pack('<i', rng.randrange(-5, 1 << 20))
    return (struct.pack('<HH', rng.randrange(381), rng.randrange(381)) + bytes([rng.randrange(2)]) + i() + i() +
            struct.pack('<II', pointer(ZONE_INFO, 0x11), pointer(NAVIGATION_ZONES, 0x20)) + random_floats(rng, 3) +
            i() + i() + i() + i() + i() + random_floats(rng, 1, 0, 60000) + random_floats(rng, 3) + i() + i() +
            bytes([rng.randrange(2)]) + random_floats(rng, 2, 0, 100))


def gangwars_cases(o, rng, out, counts):
    # The structure is a local of Save: its six padding bytes are stack. The fixture holds them
    # as zeros, which is what the port writes.
    def save():
        o.call(GANGWARS_SAVE)
    for _ in range(100):
        state = random_gangwars(rng)
        unpack_globals(o, GANGWARS, state)
        o.begin_save()
        save()
        block = bytearray(o.end_save())
        if len(block) != 4 + 0x58:
            raise RuntimeError('unexpected gang wars block size')
        for at in (5, 6, 7, 0x51, 0x52, 0x53):
            block[at] = 0
        block = bytes(block)
        out.write(hexline('gangwars_save', state, block))
        counts['gangwars_save'] += 1
        before = random_gangwars(rng)
        unpack_globals(o, GANGWARS, before)
        o.begin_load(block)
        o.call(GANGWARS_LOAD)
        out.write(hexline('gangwars_load', before, block, pack_globals(o, GANGWARS)))
        counts['gangwars_load'] += 1


def random_garages_block(rng):
    count = rng.choice([0, 1, rng.randrange(51), 50])
    block = struct.pack('<i', count) + bytes(rng.randrange(2) for _ in range(3)) + bytes(rng.getrandbits(8) for _ in range(32))
    block += bytes(rng.getrandbits(8) for _ in range(80 * 0x40))
    for _ in range(count):
        record = bytearray(rng.getrandbits(8) for _ in range(0x50))
        if record[0] in HIDEOUT_TYPES:
            record[1] = 0
        name = rng.randrange(8)  # the name's NUL; the bytes after it are left random
        record[0x44 + name] = 0
        block += bytes(record)
    return block


def garages_cases(o, rng, out, counts):
    # CGarages::Load then Save: what the exe writes back from a block it loaded. The bytes the
    # CSaveGarage local leaves as stack (3, the name after its NUL, 0x4D..0x4F) are zeroed in the
    # written block. Load's first CloseHideOutGaragesBeforeSave runs over an empty array.
    head = 39 + 80 * 0x40
    for _ in range(40):
        block = random_garages_block(rng)
        o.uc.mem_write(GARAGE_ARRAY, bytes(MAX_GARAGES * GARAGE_SIZE))
        o.begin_load(block)
        o.call(GARAGES_LOAD)
        o.begin_save()
        o.call(GARAGES_SAVE)
        written = bytearray(o.end_save())
        if len(written) != len(block):
            raise RuntimeError('unexpected garages block size')
        for at in range(head, len(written), 0x50):
            name_end = written.index(0, at + 0x44)
            for i in [3, 0x4D, 0x4E, 0x4F] + list(range(name_end + 1 - at, 0x4C)):
                written[at + i] = 0
        out.write(hexline('garages_round_trip', block, bytes(written)))
        counts['garages_round_trip'] += 1


def random_cargens(rng):
    used = rng.random()
    records = bytearray()
    for _ in range(500):
        record = bytearray(rng.getrandbits(8) for _ in range(0x20))
        record[0x1C] = 0 if rng.random() < 0.6 else rng.randrange(1, 256)
        record[0x1D] = rng.randrange(1, 256) if rng.random() < used else 0
        records += record
    plates = b''.join(struct.pack('<i', rng.choice([-1, rng.randrange(500)])) + bytes(rng.getrandbits(8) for _ in range(12))
                      for _ in range(15))
    return (struct.pack('<i', rng.randrange(-10, 600)) + bytes([rng.getrandbits(8), rng.getrandbits(8)]) + plates +
            struct.pack('<I', rng.randrange(16)) + bytes(records))


def cargens_create_cases(o, rng, out, counts):
    used_at = 4 + 2 + 240 + 4 + 0x1D
    for _ in range(300):
        before = random_cargens(rng)
        if rng.random() < 0.05:  # sometimes a full pool
            b = bytearray(before)
            for i in range(500):
                b[used_at + i * 0x20] = 1
            before = bytes(b)
        unpack_globals(o, CARGENS, before)
        now = rng.getrandbits(32)
        o.write(TIME_MS, '<I', now)

        def f(low, high):
            return rng.choice([rng.uniform(low, high), float(rng.randrange(int(low), int(high))),
                               rng.randrange(int(low) * 8, int(high) * 8) / 8.0])
        x, y, z = f(-3000, 3000), f(-3000, 3000), f(-100, 1000)
        angle = rng.choice([f(-360, 720), 0.0, 90.0, 180.0, 359.9])
        model = rng.choice([-1, 400, 630, rng.randrange(400, 631), 399, 631, rng.randrange(0, 20000)])
        args = [struct.unpack('<I', struct.pack('<f', v))[0] for v in (x, y, z, angle)]
        args += [model & 0xFFFFFFFF, rng.choice([-1, rng.randrange(0, 128), rng.randrange(-200, 300)]) & 0xFFFF,
                 rng.choice([-1, rng.randrange(0, 128)]) & 0xFFFF, rng.getrandbits(8), rng.getrandbits(8),
                 rng.getrandbits(8), rng.getrandbits(16), rng.getrandbits(16), rng.getrandbits(8), rng.getrandbits(8)]
        result = o.call(CARGENS_CREATE, *args)
        out.write(hexline('cargens_create', before, struct.pack('<I', now) + struct.pack('<14I', *args),
                          struct.pack('<I', result), pack_globals(o, CARGENS)))
        counts['cargens_create'] += 1


def stunt_jump_cases(o, rng, out, counts):
    # A CPool<CStuntJump> of 256 on the oracle heap: m_pObjects, m_byteMap, m_nSize,
    # m_nFirstFree, m_bOwnsAllocations. A byte-map entry with bit 7 set is a free slot.
    objects, byte_map = o.alloc(bytes(256 * 0x44)), o.alloc(bytes(256))
    pool = o.alloc(struct.pack('<IIiiBB2x', objects, byte_map, 256, -1, 1, 0))
    o.write(JUMPS_POOL, '<I', pool)

    def state():
        return (bytes(o.uc.mem_read(JUMPS_COUNT, 4)) + bytes(b & 0x80 for b in o.uc.mem_read(byte_map, 256)) +
                bytes(o.uc.mem_read(objects, 256 * 0x44)))
    for _ in range(40):
        share = rng.random()
        flags = bytes(rng.randrange(0x80) if rng.random() < share else 0x80 | rng.randrange(0x80) for _ in range(256))
        o.uc.mem_write(byte_map, flags)
        in_use = sum(1 for b in flags if b < 0x80)
        o.write(JUMPS_COUNT, '<i', in_use if rng.random() < 0.8 else rng.randrange(0, 257))
        o.uc.mem_write(objects, bytes(rng.getrandbits(8) for _ in range(256 * 0x44)))
        before = state()
        o.begin_save()
        o.call(JUMPS_SAVE)
        block = o.end_save()
        out.write(hexline('jumps_save', before, block))
        counts['jumps_save'] += 1
        # Load into an emptied pool (as after ShutdownForRestart), records keep stale bytes.
        count = struct.unpack_from('<i', block)[0]
        used = (len(block) - 4) // 0x44
        if count != used:  # the exe reads as many records as the count says
            continue
        o.uc.mem_write(byte_map, bytes(0x80 for _ in range(256)))
        o.uc.mem_write(JUMPS_POOL + 0, struct.pack('<I', pool))
        o.uc.mem_write(pool + 12, struct.pack('<i', -1))
        o.write(JUMPS_COUNT, '<i', rng.randrange(0, 257))
        before = state()
        o.begin_load(block)
        o.call(JUMPS_LOAD)
        out.write(hexline('jumps_load', before, block, state()))
        counts['jumps_load'] += 1


def ipl_cases(o, rng, out, counts):
    # A CPool<IplDef> of 256 on the oracle heap; CStreaming::RequestModel / RemoveModel are
    # recorded. The state of a case: per slot used, +0x2D, +0x2F, +0x30 (each 0 or 1).
    objects, byte_map = o.alloc(bytes(256 * 0x34)), o.alloc(bytes(256))
    pool = o.alloc(struct.pack('<IIiiBB2x', objects, byte_map, 256, -1, 1, 0))
    o.write(IPL_POOL, '<I', pool)
    calls = []
    o.hook(REQUEST_MODEL, 2, 0, lambda args, _ecx: calls.append((0, args[0], args[1])) or 0)
    o.hook(REMOVE_MODEL, 1, 0, lambda args, _ecx: calls.append((1, args[0], 0)) or 0)

    def set_state(state):
        o.uc.mem_write(byte_map, bytes(rng.randrange(0x80) if state[4 * i] else 0x80 for i in range(256)))
        o.uc.mem_write(objects, bytes(rng.getrandbits(8) for _ in range(256 * 0x34)))
        for i in range(256):
            o.uc.mem_write(objects + i * 0x34 + 0x2D, bytes([state[4 * i + 1]]))
            o.uc.mem_write(objects + i * 0x34 + 0x2F, bytes(state[4 * i + 2:4 * i + 4]))

    def get_state(used):
        flags = bytearray()
        for i in range(256):
            d = o.uc.mem_read(objects + i * 0x34 + 0x2D, 4)
            flags += bytes([used[4 * i], d[0], d[2], d[3]])
        return bytes(flags)

    def random_state():
        share = rng.random()
        return bytes(v for _ in range(256) for v in (int(rng.random() < share), rng.randrange(2), rng.randrange(2),
                                                     rng.randrange(2)))
    for _ in range(60):
        state = random_state()
        set_state(state)
        o.begin_save()
        o.call(IPLS_SAVE)
        block = o.end_save()
        out.write(hexline('ipls_save', state, block))
        counts['ipls_save'] += 1
        if rng.random() < 0.5:  # load a block of random bytes as well
            block = block[:4] + bytes(rng.randrange(2) * rng.randrange(1, 256) for _ in range(255))
        before = random_state()
        set_state(before)
        calls.clear()
        o.begin_load(block)
        o.call(IPLS_LOAD)
        out.write(hexline('ipls_load', before, block, get_state(before),
                          b''.join(struct.pack('<BIB', kind, model, flags) for kind, model, flags in calls)))
        counts['ipls_load'] += 1


def random_paths(rng):
    def record():
        return random_floats(rng, 6) + bytes([rng.randrange(2), rng.randrange(2)]) + bytes(rng.getrandbits(8) for _ in range(2))
    return struct.pack('<I', rng.choice([0, 1, rng.randrange(65), 64])) + b''.join(record() for _ in range(64))


def paths_cases(o, rng, out, counts):
    for _ in range(60):
        state = random_paths(rng)
        unpack_globals(o, PATHS, state)
        o.begin_save()
        o.call(PATHS_SAVE, ecx=THE_PATHS)
        block = o.end_save()
        out.write(hexline('paths_save', state, block))
        counts['paths_save'] += 1
        before = random_paths(rng)
        unpack_globals(o, PATHS, before)
        o.begin_load(block)
        o.call(PATHS_LOAD, ecx=THE_PATHS)
        out.write(hexline('paths_load', before, block, pack_globals(o, PATHS)))
        counts['paths_load'] += 1


def gangs_initialise_case(o, rng, out, counts):
    for _ in range(10):
        before = bytes(rng.getrandbits(8) for _ in range(160))
        unpack_globals(o, GANGS, before)
        o.call(GANGS_INITIALISE)
        out.write(hexline('gangs_initialise', before, pack_globals(o, GANGS)))
        counts['gangs_initialise'] += 1


def pedtypes_cases(o, rng, out, counts):
    # CPedType::ms_apPedTypes points at a heap array of 32 * 5 masks (LoadPedData allocates it).
    table = o.alloc(bytes(640))
    o.write(PEDTYPES[0][0], '<I', table)
    area = [(table, 640)]
    globals_cases(o, rng, out, counts, 'pedtypes', area, lambda r: bytes(r.getrandbits(8) for _ in range(640)),
                  PEDTYPES_SAVE, PEDTYPES_LOAD, 30)


def random_zones(o, rng):
    numbers = (rng.randrange(381), rng.randrange(381), rng.randrange(40))
    data = struct.pack('<IHHH', rng.randrange(4), *numbers)
    data += bytes(rng.getrandbits(8) for _ in range(380 * 0x20 + 380 * 0x11 + 39 * 0x20 + 100))
    return data + struct.pack('<i', rng.randrange(-5, 100))


def zones_cases(o, rng, out, counts):
    for number in range(40):
        state = random_zones(o, rng)
        unpack_globals(o, ZONES, state)
        o.begin_save()
        o.call(ZONES_SAVE)
        block = o.end_save()
        out.write(hexline('zones_save', state, block))
        counts['zones_save'] += 1
        unpack_globals(o, ZONES, random_zones(o, rng))
        o.begin_load(block)
        o.call(ZONES_LOAD)
        out.write(hexline('zones_load', block, pack_globals(o, ZONES)))
        counts['zones_load'] += 1


def tags_cases(o, rng, out, counts):
    for number in range(60):
        count = rng.choice([0, 1, rng.randrange(151), 150])
        o.write(TAG_COUNT, '<I', count)
        alphas = bytes(rng.getrandbits(8) for _ in range(150))
        for i in range(150):
            o.write(TAG_DESC + 8 * i, '<IB', 0x1000 + i, alphas[i])
        o.begin_save()
        o.call(TAGS_SAVE)
        block = o.end_save()
        out.write(hexline('tags_save', struct.pack('<I', count), alphas, block))
        counts['tags_save'] += 1
        # The load reads as many alphas as the map has tags now: here maybe another count, after
        # a one-byte block before it (the work buffer is part-way through, as in a file).
        count = rng.choice([count, rng.randrange(151)])
        o.write(TAG_COUNT, '<I', count)
        data = bytes(rng.getrandbits(8) for _ in range(4 + count))
        o.begin_load(b'\xAA' + data)
        o.call(LOAD_DATA, o.text_buffer, 1)
        o.call(TAGS_LOAD)
        after = bytes(o.uc.mem_read(TAG_DESC + 8 * i + 4, 1)[0] for i in range(150))
        out.write(hexline('tags_load', struct.pack('<I', count), alphas, data, after))
        counts['tags_load'] += 1


class EnexPool:
    def __init__(self, o):
        self.o = o
        self.entries = o.alloc(bytes(400 * 0x3C))
        self.flags = o.alloc(bytes(400))
        o.write(ENEX_POOL, '<I', o.alloc(struct.pack('<IIi', self.entries, self.flags, 400)))

    def randomise(self, rng, used_share):
        o = self.o
        used = [rng.random() < used_share for _ in range(400)]
        o.uc.mem_write(self.flags, bytes(rng.randrange(0, 128) if u else rng.randrange(128, 256) for u in used))
        for i in range(400):
            target = 0 if rng.random() < 0.4 else self.entries + 0x3C * rng.randrange(400)
            o.write(self.entries + 0x3C * i + 0x30, '<H', rng.getrandbits(16))
            o.write(self.entries + 0x3C * i + 0x38, '<I', target)
        live = [i for i in range(400) if used[i]] or [0]
        for i in range(4):
            o.write(ENEX_STACK + 4 * i, '<I', self.entries + 0x3C * rng.choice(live))
        o.write(ENEX_POSN, '<i', rng.randrange(5))

    def pack(self):
        # The test's EnexPack: the position, four stack slots, and every slot's flag byte, flags
        # and link; the pointers as pool indices (-1 for null).
        o = self.o
        index = lambda p: -1 if p == 0 else (p - self.entries) // 0x3C
        data = struct.pack('<i', o.read(ENEX_POSN, '<i')[0])
        data += b''.join(struct.pack('<h', index(o.read(ENEX_STACK + 4 * i, '<I')[0])) for i in range(4))
        flags = bytes(o.uc.mem_read(self.flags, 400))
        for i in range(400):
            data += bytes([flags[i]]) + struct.pack('<Hh', o.read(self.entries + 0x3C * i + 0x30, '<H')[0],
                                                      index(o.read(self.entries + 0x3C * i + 0x38, '<I')[0]))
        return data


def enex_cases(o, rng, out, counts):
    pool = EnexPool(o)
    for number in range(60):
        pool.randomise(rng, rng.choice([0.0, 0.1, 0.6, 1.0]))
        state = pool.pack()
        o.begin_save()
        o.call(ENEX_SAVE)
        block = o.end_save()
        out.write(hexline('enex_save', state, block))
        counts['enex_save'] += 1
        pool.randomise(rng, rng.choice([0.6, 0.9, 1.0]))
        before = pool.pack()
        o.begin_load(block)
        o.call(ENEX_LOAD)
        out.write(hexline('enex_load', before, block, pool.pack()))
        counts['enex_load'] += 1


def file_cases(o, rng, out, counts):
    for number in range(8):
        blocks = []
        # The last cases overfill the file: GenericSave does not check its size.
        budget = [150000, 199000, 1000, 202000, 202748, 60000, 230000, 204797][number]
        for index in range(28):
            if index == 0:
                size = 0x138
            elif BLOCK_SAVERS[index] is None:
                size = 0
            else:
                size = rng.choice([0, 4, rng.randrange(1, 400), rng.randrange(1, 9000)])
            blocks.append(bytes(rng.getrandbits(8) for _ in range(size)))
        left = budget - sum(len(b) + 5 for b in blocks)
        if left > 0:
            blocks[1] = bytes(rng.getrandbits(8) for _ in range(len(blocks[1]) + left))
        data = generic_save(o, blocks)
        out.write(hexline('file', *blocks, data))
        counts['file'] += 1
        verdicts = [(None, 0), (data, o.check(data))]
        # A file whose last buffer has no room for the checksum fails the executable's own
        # check (SaveWorkBuffer sums that buffer twice); the game never writes one.
        if not verdicts[1][1] and number != 7:
            raise RuntimeError('the executable rejects its own file')
        for _ in range(3):
            broken = bytearray(data)
            at = rng.randrange(len(broken))
            broken[at] ^= 1 << rng.randrange(8)
            verdicts.append((bytes(broken), o.check(broken)))
        for cut in (4, 8, len(data) - BUFFER, len(data) - 3 * BUFFER + 12):
            verdicts.append((data[:cut], o.check(data[:cut])))
        for candidate, verdict in verdicts[1:]:
            out.write(hexline('check', str(verdict), candidate))
            counts['check'] += 1


def real_save_cases(o, rng, out, counts, path):
    data = path.read_bytes()
    out.write(hexline('real_file', str(o.check(data)), data))
    # The blocks this oracle has loaders for: found by their tags, which is enough for one file
    # (the port's own parser walks the structure; the test compares it with these cuts).
    tags, at = [], 0
    while len(tags) < 28:
        at = data.find(b'BLOCK', at)
        if at < 0:
            raise RuntimeError('fewer than 28 block tags')
        tags.append(at + 5)
        at += 5
    cut = lambda index: data[tags[index]:tags[index + 1] - 5]
    out.write(hexline('real_blocks', *[cut(i) for i in range(27)], data[tags[27]:tags[27] + 140]))
    simple = cut(0)
    o.write(0x96918B, '<B', 0)
    o.write(0x96918A, '<B', 0)
    o.write(0x8A5CC4, '<I', 0)
    o.write(0x8A5CC0, '<I', 0)
    struct_at = o.alloc(simple)
    version = o.alloc(bytes(4))
    o.call(EXTRACT, version, ecx=struct_at)
    after = {}
    for name, offset, fmt, address in SIMPLE:
        if address is not None:
            got = o.read(address, '<' + fmt)
            after[name] = got if len(got) > 1 else got[0]
    after['version'] = o.read(version, '<I')[0]
    after['cam'] = tuple(o.camera)
    after['padMode'] = o.read(o.pad + 0x10A, '<h')[0]
    after['extraOn'] = o.read(0xB7C484, '<I')[0] & 0xFF
    after['systemTime'] = struct.unpack_from('<8H', simple, 0x11E)
    out.write(hexline('extract', simple, pack_simple(after)))
    counts['extract'] += 1
    scripts_load_case(o, rng, out, counts, cut(1))
    pickups = cut(6)
    o.begin_load(pickups)
    o.call(PICKUPS_LOAD)
    memory = bytes(o.uc.mem_read(PICKUPS, 620 * 0x20))
    tail = bytes(o.uc.mem_read(COLLECTED_INDEX, 2)) + bytes(o.uc.mem_read(HELP_MESSAGE, 1)) + bytes(o.uc.mem_read(COLLECTED, 80))
    out.write(hexline('pickups_load', pickups, memory, tail))
    counts['pickups_load'] += 1
    counts['real_save'] = 1


def scripts_init_direct(self):
    """scripts_init outside a hook."""
    nxt = 0
    for i in range(96):
        s = SCRIPTS + SCRIPT_SIZE * i
        self.call(0x4648E0, ecx=s)
        self.write(s + 4, '<I', 0)
        self.write(s, '<I', nxt)
        if nxt:
            self.write(nxt + 4, '<I', s)
        nxt = s
    self.write(ACTIVE, '<I', 0)
    self.write(IDLE, '<I', nxt)


SaveOracle.scripts_init_direct = scripts_init_direct


def prepare(args):
    o = SaveOracle(args.exe)
    if args.check:
        verdict = o.check(args.check.read_bytes())
        print(f'CheckDataNotCorrupt: {"valid" if verdict else "CORRUPT"} ({args.check})')
        raise SystemExit(0 if verdict else 1)
    rng = random.Random(0x53415645)
    counts = {name: 0 for name in ('construct', 'extract', 'scripts_save', 'scripts_load', 'pickups_save', 'pickups_load',
                                   'player_ped', 'player_info', 'object_extract', 'pass_time', 'restart_save', 'restart_load',
                                   'zones_save', 'zones_load', 'tags_save', 'tags_load', 'enex_save', 'enex_load',
                                   'gamelogic_save', 'gamelogic_load', 'gangwars_save', 'gangwars_load', 'garages_round_trip',
                                   'cargens_save', 'cargens_load', 'cargens_create', 'radio_save', 'radio_load',
                                   'markers_save', 'markers_load', 'jumps_save', 'jumps_load', 'ipls_save', 'ipls_load', 'paths_save', 'paths_load',
                                   'gangs_save', 'gangs_load', 'gangs_initialise',
                                   'pedtypes_save', 'pedtypes_load',
                                   'file', 'check', 'real_save')}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        simple_cases(o, rng, out, counts)
        scripts_cases(o, rng, out, counts)
        pickups_cases(o, rng, out, counts)
        player_cases(o, rng, out, counts)
        object_cases(o, rng, out, counts)
        pass_time_cases(o, rng, out, counts)
        restart_cases(o, rng, out, counts)
        zones_cases(o, rng, out, counts)
        tags_cases(o, rng, out, counts)
        enex_cases(o, rng, out, counts)
        gangwars_cases(o, rng, out, counts)
        globals_cases(o, rng, out, counts, 'markers', MARKERS, lambda r: bytes(r.getrandbits(8) for _ in range(5 * 0x1C)),
                      MARKERS_SAVE, MARKERS_LOAD, 20)
        stunt_jump_cases(o, rng, out, counts)
        ipl_cases(o, rng, out, counts)
        paths_cases(o, rng, out, counts)
        radio_size = sum(size for _, size in RADIO)
        globals_cases(o, rng, out, counts, 'radio', RADIO, lambda r: bytes(r.getrandbits(8) for _ in range(radio_size)),
                      RADIO_SAVE, RADIO_LOAD, 30)
        globals_cases(o, rng, out, counts, 'cargens', CARGENS, random_cargens, CARGENS_SAVE, CARGENS_LOAD, 40)
        cargens_create_cases(o, rng, out, counts)
        garages_cases(o, rng, out, counts)
        globals_cases(o, rng, out, counts, 'gangs', GANGS, lambda r: bytes(r.getrandbits(8) for _ in range(160)),
                      GANGS_SAVE, GANGS_LOAD, 60)
        gangs_initialise_case(o, rng, out, counts)
        pedtypes_cases(o, rng, out, counts)
        globals_cases(o, rng, out, counts, 'gamelogic', GAMELOGIC, random_gamelogic, GAMELOGIC_SAVE, GAMELOGIC_LOAD, 100)
        file_cases(o, rng, out, counts)
        if args.save:
            real_save_cases(o, rng, out, counts, args.save)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original GenericSave (0x5D13E0), CheckDataNotCorrupt (0x5D1170), '
                          'CSimpleVariablesSaveStructure (0x5D1B80, 0x5D1EA0), CTheScripts::Save / Load (0x5D4C40, '
                          '0x5D4FD0), CPickups::Save / Load (0x5D3540, 0x5D35A0), CPlayerPed::Save (0x5D57E0), '
                          'CPlayerInfoSaveStructure (0x5D24B0, 0x5D2560), CObjectSaveStructure::Extract (0x5D2220), CGameLogic::PassTime (0x4414C0), '
                          'CRestart, CTheZones, CTagManager and CEntryExitManager Save / Load (0x5D3620, 0x5D3770, '
                          '0x5D2E60, 0x5D2F40, 0x5D3D60, 0x5D3DA0, 0x5D5970, 0x5D55C0), CGameLogic, CGangWars and CGangs Save / Load '
                          '(0x5D33C0, 0x5D3440, 0x5D5530, 0x5D3EB0, 0x5D3A60, 0x5D3A90), CGangs::Initialise (0x5DE680), '
                          'CPedType Save / Load (0x5D3CD0, 0x5D3D10), CGarages Load then Save (0x5D3270, 0x5D3160), '
                          'CTheCarGenerators Save / Load / CreateCarGenerator (0x5D38C0, 0x5D39B0, 0x6F31A0), '
                          'CAERadioTrackManager Save / Load (0x5D3EE0, 0x5D40E0), C3dMarkers user markers (0x5D4300, 0x5D42E0), '
                          'CStuntJumpManager Save / Load (0x5D5570, 0x5D5920), CIplStore Save / Load (0x5D5420, 0x5D54A0), '
                          'CPathFind Save / Load (0x5D34C0, 0x5D3500); '
                          'CFileMgr, '
                          'the heap, text, pad, GetLocalTime, the camera and CTheScripts::Init substituted'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path, nargs='?')
    parser.add_argument('--save', type=Path, help='a copy of a real saved game to add cases from')
    parser.add_argument('--check', type=Path, help="print the executable's checksum verdict for this file")
    arguments = parser.parse_args()
    if not arguments.check and not arguments.output:
        parser.error('a fixture path is needed')
    prepare(arguments)

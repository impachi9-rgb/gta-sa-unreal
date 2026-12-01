"""Run the cutscene track code of the 1.0 US executable in Unicorn for
tests/cutscene_audio_comparison.cpp.

CCutsceneMgr::FindCutsceneAudioTrackId (0x5AFA50) runs as it is over every name of its table
(0x8D0AA8, read from the image) in several spellings and over names that are not in it:

  table <name> <track>          the table as the image holds it
  find <name as hex> <track>    the function's result for a name (hex, so spaces and "" survive)

CAECutsceneTrackManager (Initialise 0x5B9630, PreloadCutsceneTrack 0x4DC0E0 with and without its
wait, PlayPreloadedCutsceneTrack 0x4DBE70, StopCutsceneTrack 0x4DBE80, PauseTrack 0x4DBF00,
Service 0x4DBFB0 with CheckForPause and StartTrackPlayback, GetCutsceneTrackStatus 0x4DBEC0,
IsCutsceneTrackActive 0x4DBEB0) runs as it is on its own instance over random and hand-made
sequences of calls. The CAEAudioHardware calls it makes are recorded instead of run:

  T          GetTrackPlayTime (returns the next value the operation lists, then -2)
  H          Service
  P:id,next,offset,flags,a,b   PlayTrack
  R          StartTrackPlayback
  X          StopTrack
  K:ch,slot  StopSound
  B          DisableBassEq
  F:ch,slot,flags              SetChannelFlags
  V:ch,slot,volume             SetChannelVolume (float bits; its fourth argument is always 0)
  Q:ch,slot,factor             SetChannelFrequencyScalingFactor (float bits)

GetTrackLengthMs and GetPlayingTrackID, whose results Service only stores, return 0 and are not
recorded. Each operation is one line:

  case <n>
  op <operation> | <calls> =<m_nStatus>,<GetCutsceneTrackStatus>,<IsCutsceneTrackActive>

with operations I:channel, L:track,wait[,t/t/...], P, S, U:pause, V:playTime,userPause,codePause
(CTimer::m_UserPause 0xB7CB49 and m_CodePause 0xB7CB48 are set for the call). Only generated
oracle data is written.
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

FIND_TRACK = 0x5AFA50
TRACK_TABLE = 0x8D0AA8
INITIALISE = 0x5B9630
PRELOAD = 0x4DC0E0
PLAY_PRELOADED = 0x4DBE70
STOP = 0x4DBE80
IS_ACTIVE = 0x4DBEB0
GET_STATUS = 0x4DBEC0
PAUSE = 0x4DBF00
SERVICE = 0x4DBFB0
USER_PAUSE = 0xB7CB49
CODE_PAUSE = 0xB7CB48
HARDWARE = 0xB5F8B8
# _stricmp reads the thread's locale through TLS, which Unicorn lacks. The executable never calls
# setlocale, so the CRT stays in the "C" locale, where _stricmp is ___ascii_stricmp (same cdecl
# arguments): the call goes there directly.
STRICMP = 0x8229B6
ASCII_STRICMP = 0x82ABC0

# CAEAudioHardware methods: (tag, bytes of arguments the callee removes).
HOOKS = {
    0x4D8F60: ('T', 0),   # GetTrackPlayTime
    0x4D8F70: (None, 0),  # GetTrackLengthMs
    0x4D8F90: (None, 0),  # GetPlayingTrackID
    0x4D9870: ('H', 0),   # Service
    0x4D8F10: ('P', 24),  # PlayTrack
    0x4D8F30: ('R', 0),   # StartTrackPlayback
    0x4D8F50: ('X', 0),   # StopTrack
    0x4D88E0: ('K', 8),   # StopSound
    0x4D94D0: ('B', 0),   # DisableBassEq
    0x4D9500: ('F', 12),  # SetChannelFlags
    0x4D8870: ('V', 16),  # SetChannelVolume
    0x4D8960: ('Q', 12),  # SetChannelFrequencyScalingFactor
}

PLAY_TIMES = (-8, -7, -6, -5, -4, -3, -2, -1, 0, 1, 500, 30000)
TRACKS = (-1, 0, 175, 626, 703, 1000, 32767, -32768)
CHANNELS = (0, 1, 5, 30, -1)


def i16(value):
    return struct.unpack('<h', struct.pack('<H', value & 0xFFFF))[0]


def i32(value):
    return struct.unpack('<i', struct.pack('<I', value & 0xFFFFFFFF))[0]


class CutsceneAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.manager = self.alloc(bytes(0x40))
        self.name = self.alloc(bytes(0x100))
        self.calls = []
        self.play_times = []
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: uc.reg_write(UC_X86_REG_EIP, ASCII_STRICMP),
                         begin=STRICMP, end=STRICMP)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if uc.reg_read(UC_X86_REG_ECX) != HARDWARE:
            raise RuntimeError(f'{address:x} called on another object')
        tag, removed = HOOKS[address]
        args = self.read(sp + 4, '<6I')
        result = 0
        if tag == 'T':
            result = self.play_times.pop(0) if self.play_times else -2
            self.calls.append('T')
        elif tag in ('H', 'R', 'X', 'B'):
            self.calls.append(tag)
        elif tag == 'P':
            self.calls.append(f'P:{args[0]},{i32(args[1])},{args[2]},{args[3] & 0xFF},{args[4] & 0xFF},{args[5] & 0xFF}')
        elif tag == 'K':
            self.calls.append(f'K:{i16(args[0])},{args[1] & 0xFFFF}')
        elif tag == 'F':
            self.calls.append(f'F:{i16(args[0])},{args[1] & 0xFFFF},{i16(args[2])}')
        elif tag == 'V':
            if args[3] != 0:
                raise RuntimeError('SetChannelVolume with a non-zero fourth argument')
            self.calls.append(f'V:{i16(args[0])},{args[1] & 0xFFFF},{args[2]:08x}')
        elif tag == 'Q':
            self.calls.append(f'Q:{i16(args[0])},{args[1] & 0xFFFF},{args[2]:08x}')
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + removed)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def table(self):
        entries = []
        address = TRACK_TABLE
        while True:
            pointer, track = self.read(address, '<Ih')
            if pointer == 0:
                return entries
            name = bytes(self.uc.mem_read(pointer, 64)).split(b'\0')[0].decode('ascii')
            entries.append((name, track))
            address += 8

    def find(self, name):
        self.uc.mem_write(self.name, name + b'\0')
        return i16(self.call(FIND_TRACK, self.name))

    def operation(self, op):
        self.calls = []
        self.play_times = []
        kind, _, rest = op.partition(':')
        values = rest.split(',') if rest else []
        m = self.manager
        if kind == 'I':
            self.call(INITIALISE, int(values[0]) & 0xFFFFFFFF, ecx=m)
        elif kind == 'L':
            if len(values) > 2:
                self.play_times = [int(t) for t in values[2].split('/')]
            self.call(PRELOAD, int(values[0]) & 0xFFFFFFFF, int(values[1]), ecx=m)
            if self.play_times:
                raise RuntimeError('the preload left play times unread')
        elif kind == 'P':
            self.call(PLAY_PRELOADED, ecx=m)
        elif kind == 'S':
            self.call(STOP, ecx=m)
        elif kind == 'U':
            self.call(PAUSE, int(values[0]), ecx=m)
        elif kind == 'V':
            self.uc.mem_write(USER_PAUSE, bytes([int(values[1])]))
            self.uc.mem_write(CODE_PAUSE, bytes([int(values[2])]))
            self.call(SERVICE, int(values[0]) & 0xFFFFFFFF, ecx=m)
        else:
            raise ValueError(op)
        calls = list(self.calls)
        status, = self.read(m + 8, '<i')
        self.calls = []
        group = self.call(GET_STATUS, ecx=m) & 0xFF
        active = self.call(IS_ACTIVE, ecx=m) & 0xFF
        if self.calls:
            raise RuntimeError('a status query called the hardware')
        return f'op {op} | {" ".join(calls) or "-"} ={status},{group},{active}'


def random_operation(rng):
    roll = rng.random()
    if roll < 0.04:
        return f'I:{rng.choice(CHANNELS)}'
    if roll < 0.16:
        wait = int(rng.random() < 0.4)
        op = f'L:{rng.choice(TRACKS)},{wait}'
        if wait and rng.random() < 0.7:
            # Values the wait loop reads before the stream reports ready (-2 ends it).
            times = [rng.choice([t for t in PLAY_TIMES if t != -2]) for _ in range(rng.randrange(1, 5))]
            op += ',' + '/'.join(map(str, times))
        return op
    if roll < 0.26:
        return 'P'
    if roll < 0.34:
        return 'S'
    if roll < 0.40:
        return f'U:{int(rng.random() < 0.5)}'
    weights = [1, 3, 4, 1, 2, 1, 5, 1, 1, 1, 2, 2]
    pause = rng.random()
    user, code = (1, 0) if pause < 0.1 else (0, 1) if pause < 0.2 else (1, 1) if pause < 0.25 else (0, 0)
    return f'V:{rng.choices(PLAY_TIMES, weights)[0]},{user},{code}'


HAND_MADE = [
    # A cutscene: waiting preload, the starting frame, playing to the end of the track.
    ['I:5', 'L:703,1,-1/-1/-1', 'V:-1,0,0', 'P', 'V:0,0,0', 'V:500,0,0', 'V:500,1,0', 'U:1', 'V:600,0,0', 'U:0',
     'V:700,0,0', 'V:-6,0,0', 'V:-6,0,0'],
    # A cutscene cleared while playing: StopCutsceneTrack, then serviced until the stream stops.
    ['I:5', 'L:626,1', 'P', 'V:0,0,0', 'V:100,0,0', 'S', 'V:100,0,0', 'V:-2,0,0', 'V:-7,0,0', 'V:-3,0,0', 'V:-6,0,0',
     'V:-6,0,0'],
    # A preload without wait, a stop before it is ready, a stop when off.
    ['I:0', 'L:175,0', 'V:-8,0,0', 'S', 'V:-2,0,0', 'V:-6,0,0', 'S', 'V:-6,0,0', 'P', 'L:176,0', 'V:-2,0,0', 'V:-2,0,0',
     'V:-2,0,0'],
    # Play requested before the preload: the request waits for Ready.
    ['I:1', 'P', 'L:-1,0', 'V:0,0,0', 'V:-2,0,0', 'V:-2,0,0', 'V:-1,0,0', 'S', 'S', 'V:-5,0,0', 'V:-6,0,0'],
]


def prepare(args):
    oracle = CutsceneAudioOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    lines = []
    table = oracle.table()
    for name, track in table:
        lines.append(f'table {name} {track}')
    names = set()
    for name, _ in table:
        for variant in (name, name.lower(), name.upper(), name.swapcase(), name[:-1], name + 'X', ' ' + name, name + ' '):
            names.add(variant.encode('ascii'))
    names.update([b'', b'finale', b'FINALE', b'intro', b'nosuch', b'INTRO1', b'INTRO1AB', b'cas_1', b'\x7f', b'\xc9NTRO1A',
                  b'INTRO1A\xff'])
    for name in sorted(names):
        lines.append(f'find {name.hex() or "-"} {oracle.find(name)}')
    finds = len(names)
    rng = random.Random(56)
    sequences = HAND_MADE + [['I:' + str(rng.choice(CHANNELS))] + [random_operation(rng) for _ in range(rng.randrange(8, 30))]
                             for _ in range(3000)]
    operations = 0
    for number, sequence in enumerate(sequences):
        lines.append(f'case {number}')
        for op in sequence:
            lines.append(oracle.operation(op))
            operations += 1
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'table': len(table), 'find': finds,
                'cases': len(sequences), 'operations': operations,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original CCutsceneMgr::FindCutsceneAudioTrackId (0x5AFA50) and '
                          'CAECutsceneTrackManager (0x5B9630, 0x4DBE70..0x4DC0E0) with CAEAudioHardware calls recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'{len(table)} table, {finds} find, {len(sequences)} cases, {operations} operations')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

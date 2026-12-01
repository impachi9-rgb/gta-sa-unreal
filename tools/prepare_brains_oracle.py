"""Run CScriptsForBrains of the 1.0 US executable in Unicorn for tests/script_brains_comparison.cpp.

Random sequences of AddNewScriptBrain (0x46A930), AddNewStreamedScriptBrainForCodeUse (0x46A9C0),
SwitchAllObjectBrainsWithThisID (0x46A900), GetIndexOfScriptBrainWithThisName (0x46AA30),
CheckIfNewEntityNeedsScript (0x46FF20) on objects and peds, IsObjectWithinBrainActivationRange
(0x46B3D0), CTheScripts::ProcessWaitingForScriptBrainArray (0x46CF00) and the brain part of
CRunningScript::ShutdownThisScript (0x465AA0) run as they are, with StartOrRequestNewStreamedScriptBrain,
StartNewStreamedScriptBrain and the waiting array (relocated code) inside them. The objects and peds
are zeroed blocks in fake CObjectPool/CPedPool (0xB7449C, 0xB74490) with chosen slot ids; the
streamed scripts' load states are bytes of CStreaming::ms_aInfoForModel (0x964E08 + 0x14 * index).
Hooks: rand (0x821B1E, values from the case's list), CStreamedScripts::StartNewStreamedScript
(0x470890, a fresh zeroed CRunningScript, recorded), CStreaming::RequestModel (0x4087E0, recorded),
FindPlayerCentreOfWorld (0x56E250), _stricmp (0x8229B6, ASCII, the CRT reads the thread's locale).

After every step the fixture has the whole brain table, the waiting array, each entity's brain
fields and what was started or requested. Only generated oracle data is written.
"""
import argparse
import random
import struct
from pathlib import Path

from prepare_collision_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

BRAINS = 0xA90CF0
WAITING = 0xA476B0
ADD = 0x46A930
ADD_CODE = 0x46A9C0
SWITCH = 0x46A900
FIND = 0x46AA30
CHECK_NEW = 0x46FF20
WITHIN = 0x46B3D0
PROCESS_WAITING = 0x46CF00
SHUTDOWN = 0x465AA0
LOAD_STATE = 0x964E08
PED_POOL, OBJECT_POOL = 0xB74490, 0xB7449C
PLAYERS, PLAYER_IN_FOCUS = 0xB7CD98, 0xB7CD74
PED_SIZE, OBJECT_SIZE = 0x7C4, 0x19C
SLOTS = 12
NAMES = ['PCHAIR', 'pchair', 'OTBWTCH', 'HOUSE', 'DANCER', 'X', 'BROWSE', 'Pchair']
MODELS = [1234, 1235, 28]
CHANCES = [0, 1, 25, 50, 60, 99, 100, 101, 65535]


class BrainsOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.events = []
        self.rands = []
        self.point = self.alloc(bytes(16))
        self.scratch = self.alloc(bytes(64))
        self.player = self.alloc(bytes(0x800))
        hooks = {
            0x821B1E: (0, False, lambda a, c: self.rand()),
            0x470890: (1, True, lambda a, c: self.start(a[0])),
            0x4087E0: (2, False, lambda a, c: self.events.append(f'request {a[0] - 0x6676} {a[1]}')),
            0x56E250: (1, False, lambda a, c: self.point),
            0x8229B6: (2, False, lambda a, c: self.stricmp(a[0], a[1])),
        }
        for address, (count, pops, handler) in hooks.items():
            self.hook(address, count, pops, handler)
        self.pools = {}
        for kind, pool, size in (('o', OBJECT_POOL, OBJECT_SIZE), ('p', PED_POOL, PED_SIZE)):
            objects = self.alloc(bytes(size * SLOTS))
            ids = self.alloc(bytes([0x80] * SLOTS))
            header = self.alloc(struct.pack('<IIii', objects, ids, SLOTS, -1) + bytes(16))
            self.write(pool, '<I', header)
            self.pools[kind] = (objects, ids, size)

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

    def rand(self):
        value = self.rands.pop(0) if self.rands else 0
        return value

    def start(self, index):
        script = self.alloc(bytes(0xE0))
        self.started.append((index, script))
        return script

    def stricmp(self, a, b):
        x = bytes(self.uc.mem_read(a, 32)).split(b'\0')[0].lower()
        y = bytes(self.uc.mem_read(b, 32)).split(b'\0')[0].lower()
        return (x > y) - (x < y)

    def entity(self, kind, slot):
        objects, _ids, size = self.pools[kind]
        return objects + slot * size

    def handle(self, kind, slot):
        _objects, ids, _size = self.pools[kind]
        return (slot << 8) | self.uc.mem_read(ids + slot, 1)[0]

    def place(self, kind, slot, ident, model, x, y, z):
        objects, ids, size = self.pools[kind]
        base = objects + slot * size
        self.uc.mem_write(base, bytes(size))
        self.uc.mem_write(ids + slot, bytes([ident]))
        self.write(base + 0x22, '<H', model)
        self.write(base + 4, '<3f', x, y, z)
        if kind == 'o':
            self.write(base + 0x168, '<h', -1)
        else:
            self.write(base + 0x794, '<h', -1)

    def name_of(self, address):
        for kind in ('o', 'p'):
            objects, _ids, size = self.pools[kind]
            if objects <= address < objects + size * SLOTS:
                return f'{kind}{self.handle(kind, (address - objects) // size)}'
        return f'?{address:x}'

    def state(self, live):
        lines = []
        for i in range(70):
            raw = bytes(self.uc.mem_read(BRAINS + 20 * i, 20))
            script, attach, group, active, radius = struct.unpack_from('<hbbB3xI', raw)
            lines.append(f'brain {i} {script} {attach} {group} {active} {radius:08x} {raw[12:20].hex()}')
        for i in range(150):
            entity, brain = struct.unpack('<Ih2x', self.uc.mem_read(WAITING + 8 * i, 8))
            if entity:
                lines.append(f'wait {i} {self.name_of(entity)} {brain}')
        for kind, slot in live:
            base = self.entity(kind, slot)
            if kind == 'o':
                flags, = self.read(base + 0x140, '<I')
                brain, = self.read(base + 0x168, '<h')
                lines.append(f'object {self.handle(kind, slot)} {(flags >> 20) & 3} {brain}')
            else:
                flags, = self.read(base + 0x474, '<I')
                brain, = self.read(base + 0x794, '<h')
                lines.append(f'ped {self.handle(kind, slot)} {(flags >> 23) & 1} {(flags >> 24) & 1} {brain}')
        for index, script in self.started:
            ext, = self.read(script + 0xC9, '<b')
            local0, local1 = self.read(script + 0x3C, '<ii')
            lines.append(f'start {index} {ext} {local0} {local1}')
        lines.extend(self.events)
        return lines


def run_case(oracle, rng, out, case):
    oracle.uc.mem_write(BRAINS, bytes(70 * 20))
    for i in range(70):
        # CScriptsForBrains::Init: script -1, types -1, active, radius 5.
        oracle.uc.mem_write(BRAINS + 20 * i, struct.pack('<hbbB3xf', -1, -1, -1, 1, 5.0) + bytes(8))
    oracle.uc.mem_write(WAITING, b''.join(struct.pack('<Ih2x', 0, -1) for _ in range(150)))
    oracle.uc.mem_write(LOAD_STATE - 0x10, bytes(0x14 * 90 + 0x10))
    oracle.write(PLAYERS, '<I', oracle.player)
    oracle.write(PLAYER_IN_FOCUS, '<B', 0)
    live = []
    used = {'o': set(), 'p': set()}
    out.write(f'case {case}\n')
    steps = rng.randint(6, 40)
    for _ in range(steps):
        oracle.events = []
        oracle.started = []
        op = rng.choice(['add', 'add', 'add', 'code', 'switch', 'find', 'new', 'new', 'new', 'load', 'load', 'process',
                         'process', 'process', 'within', 'shutdown'])
        if op == 'add':
            script = rng.randint(0, 9)
            model = rng.choice(MODELS)
            chance = rng.choice(CHANCES)
            attach = rng.choice([0, 1, 1, 3, 4])
            group = rng.choice([-1, 0, 1, 2])
            radius = rng.choice([-1.0, 0.0, 4.0, 6.0, 50.0, -0.0])
            out.write(f'op add {script} {model} {chance} {attach} {group} {bits(radius):08x}\n')
            oracle.call(ADD, script & 0xFFFF, model, chance, attach & 0xFF, group & 0xFF, bits(radius), ecx=BRAINS)
        elif op == 'code':
            script = rng.randint(0, 9)
            name = rng.choice(NAMES)
            attach = rng.choice([3, 5])
            oracle.uc.mem_write(oracle.scratch, name.encode() + b'\0')
            out.write(f'op code {script} {name} {attach}\n')
            oracle.call(ADD_CODE, script & 0xFFFF, oracle.scratch, attach, ecx=BRAINS)
        elif op == 'switch':
            group = rng.choice([-1, 0, 1, 2])
            status = rng.randint(0, 1)
            out.write(f'op switch {group} {status}\n')
            oracle.call(SWITCH, group & 0xFF, status, ecx=BRAINS)
        elif op == 'find':
            name = rng.choice(NAMES)
            attach = rng.choice([3, 5, 1])
            oracle.uc.mem_write(oracle.scratch, name.encode() + b'\0')
            result = oracle.call(FIND, oracle.scratch, attach, ecx=BRAINS)
            out.write(f'op find {name} {attach}\n')
            oracle.events.append(f'found {struct.unpack("<h", struct.pack("<H", result & 0xFFFF))[0]}')
        elif op == 'new':
            kind = rng.choice(['o', 'o', 'p'])
            free = [s for s in range(SLOTS) if s not in used[kind]]
            if not free:
                continue
            slot = rng.choice(free)
            ident = rng.randint(1, 0x7F)
            model = rng.choice(MODELS)
            x, y = rng.uniform(-8, 8), rng.uniform(-8, 8)
            oracle.place(kind, slot, ident, model, x, y, 10.0)
            used[kind].add(slot)
            live.append((kind, slot))
            # Uniform draws and draws at the edges of the chances ((r & 0xFFFF) / 32768 * 100).
            rands = [rng.randint(0, 0x7FFF) if rng.random() < 0.5 else
                     max(0, min(0x7FFF, (rng.choice(CHANCES[1:7]) * 32768) // 100 + rng.randint(-3, 3)))
                     for _ in range(8)]
            oracle.rands = list(rands)
            # The callers pass 1 for objects (CDummyObject::CreateObject) and 0 for peds.
            attach = 1 if kind == 'o' else 0
            out.write(f'op new {kind} {oracle.handle(kind, slot)} {model} {bits(x):08x} {bits(y):08x} {bits(10.0):08x} '
                      f'{attach} {" ".join(map(str, rands))}\n')
            oracle.call(CHECK_NEW, oracle.entity(kind, slot), attach, 0, ecx=BRAINS)
            oracle.events.append(f'rands {len(rands) - len(oracle.rands)}')
        elif op == 'load':
            script = rng.randint(0, 9)
            state = rng.choice([0, 1, 1, 2])
            oracle.write(LOAD_STATE + 0x14 * script, '<B', state)
            out.write(f'op load {script} {state}\n')
        elif op == 'process':
            x, y = rng.uniform(-12, 12), rng.uniform(-12, 12)
            oracle.write(oracle.point, '<3f', x, y, 10.0)
            out.write(f'op process {bits(x):08x} {bits(y):08x} {bits(10.0):08x}\n')
            oracle.call(PROCESS_WAITING)
        elif op == 'within':
            objects = [s for k, s in live if k == 'o']
            if not objects:
                continue
            slot = rng.choice(objects)
            x, y = rng.uniform(-12, 12), rng.uniform(-12, 12)
            oracle.write(oracle.point, '<3f', x, y, 10.0)
            result = oracle.call(WITHIN, oracle.entity('o', slot), oracle.point, ecx=BRAINS) & 0xFF
            out.write(f'op within {oracle.handle("o", slot)} {bits(x):08x} {bits(y):08x} {bits(10.0):08x}\n')
            oracle.events.append(f'within {int(result != 0)}')
        elif op == 'shutdown':
            if not live:
                continue
            kind, slot = rng.choice(live)
            ext = rng.choice([0, 1, 2, 3, 4, -1]) if kind == 'p' else rng.choice([1, 4, -1, 2])
            if kind == 'o' and ext in (0, 2, 3):
                ext = 1
            script = oracle.alloc(bytes(0xE0))
            oracle.write(script + 0xC9, '<b', ext)
            oracle.write(script + 0x3C, '<i', oracle.handle(kind, slot))
            out.write(f'op shutdown {ext} {oracle.handle(kind, slot)}\n')
            oracle.call(SHUTDOWN, ecx=script)
        for line in oracle.state(live):
            out.write(line + '\n')
        out.write('end\n')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=300)
    args = parser.parse_args()
    oracle = BrainsOracle(args.exe)
    rng = random.Random(0x4252414E)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='latin-1', newline='\n') as out:
        for case in range(args.cases):
            run_case(oracle, rng, out, case)
    print(f'{args.cases} brain cases')


if __name__ == '__main__':
    main()

"""Run original event/history functions; substitute event-pool allocation only.

History objects use real native event constructors, vtables and deleting destructors.
Fixtures project native event ownership into the core's existing value-owned summaries;
free order is additionally asserted here, not claimed as a portable heap ABI. Only
event allocation is substituted; the native destructors and pool bitmap free execute.
"""
import itertools
import random
from unicorn import UC_HOOK_MEM_WRITE
from exe_oracle import ExeOracle, Fixture, oracle_arguments, s32

BASE = ExeOracle.DATA
HISTORY, PED, INTELLIGENCE = BASE, BASE + 0x1000, BASE + 0x2000
EVENTS = [BASE + 0x3000 + 0x100 * i for i in range(3)]
CLONE, VECTOR, TASKS = BASE + 0x4000, BASE + 0x5000, BASE + 0x6000


def main():
    args = oracle_arguments(__doc__, seed=1835)
    o = ExeOracle(args.exe)
    allocation = [CLONE]
    freed = []
    o.service(0x4B5620, lambda _, arg: allocation[0] if arg(0) == 20 else (_ for _ in ()).throw(AssertionError('size')))
    pool, flags, objects = BASE + 0xA000, BASE + 0xA100, BASE + 0x8000
    o.write(0xB744AC, '<I', pool)
    o.write(pool, '<4I', objects, flags, 3, 3)
    o.uc.hook_add(UC_HOOK_MEM_WRITE, lambda uc, access, address, size, value, user: freed.append(objects + (address - flags) * 68), begin=flags, end=flags + 2)

    def construct():
        o.zero(HISTORY, 0x40)
        for p in EVENTS:
            o.uc.mem_write(p, bytes([0xA5]) * 0x40)
        o.call(0x4B0CB0, this=EVENTS[0])
        o.zero(VECTOR, 24)
        o.call(0x4B1290, VECTOR, VECTOR + 12, this=EVENTS[1])
        allocation[0] = EVENTS[2]
        assert o.call(0x5FF550, this=EVENTS[0]) == EVENTS[2]

    def virtual(p, slot):
        vptr, = o.read(p, '<I')
        fn, = o.read(vptr + slot, '<I')
        return s32(o.call(fn, this=p))

    construct()
    metadata = [(virtual(p, 4), virtual(p, 8)) for p in EVENTS]
    with Fixture(args.fixture) as f:
        f.comment('Native concrete types/priorities: ' + str(metadata))
        # Distinct owned instances, including every absent/present combination and event ordering.
        for slots in itertools.product(range(-1, 3), repeat=3):
            for query in [-2147483648, -2, -1, 0, 33, 52, 62, 64, 2147483647]:
                construct()
                # Clones of the same kind occupy distinct storage: never alias owning slots.
                ptrs = []
                for i, kind in enumerate(slots):
                    p = BASE + 0x8000 + i * 68
                    if kind >= 0:
                        o.uc.mem_write(p, bytes(o.uc.mem_read(EVENTS[kind], 0x40)))
                    ptrs.append(p if kind >= 0 else 0)
                o.write(HISTORY + 4, '<3I', ptrs[1], ptrs[0], ptrs[2])
                responding = o.call(0x4B8B90, query, this=HISTORY) & 255
                priority = s32(o.call(0x4B8C80, this=HISTORY))
                current = o.call(0x4B8CA0, this=HISTORY)
                selected = ptrs.index(current) if current else -1
                for operation, address in enumerate([0x4B8C40, 0x4B8C60, 0x4BC550]):
                    o.write(HISTORY + 4, '<3I', ptrs[1], ptrs[0], ptrs[2])
                    for i, kind in enumerate(slots):
                        if kind >= 0:
                            o.uc.mem_write(ptrs[i], bytes(o.uc.mem_read(EVENTS[kind], 0x40)))
                    o.zero(flags, 3)
                    freed.clear()
                    o.call(address, this=HISTORY)
                    expected_frees = ([ptrs[0]] if operation == 0 else [ptrs[1]] if operation == 1 else ptrs[:2])
                    assert freed == [p for p in expected_frees if p], (operation, freed)
                    non_temp, temp, stored = o.read(HISTORY + 4, '<3I')
                    f.emit('H', *slots, query, operation, responding, priority, selected,
                           int(bool(temp)), int(bool(non_temp)), int(bool(stored)),
                           *[v for pair in metadata for v in pair])
        # Real CPed::IsAlive and CTaskManager::GetActiveTask run, including all five task slots.
        o.zero(PED, 0x800)
        o.zero(INTELLIGENCE, 0x100)
        o.write(PED + 0x47C, '<I', INTELLIGENCE)
        o.call(0x62F310, 0, 0, 0, 0, this=TASKS)
        o.call(0x6786C0, 0, 0, 0, this=TASKS + 0x100)
        task_types = [virtual(TASKS, 0x10), virtual(TASKS + 0x100, 0x10)]
        for state in [-2147483648, -1, 0, 1, 53, 54, 55, 56, 2147483647]:
            o.write(PED + 0x530, '<i', state)
            alive = int(state not in [54, 55])
            for slot in range(-1, 5):
                for kind in range(2):
                    o.zero(INTELLIGENCE + 4, 20)
                    if slot >= 0:
                        o.write(INTELLIGENCE + 4 + slot * 4, '<I', TASKS + kind * 0x100)
                    water = o.call(0x4B1330, PED, this=EVENTS[1]) & 255
                    health = o.call(0x4B0E80, PED, this=EVENTS[2]) & 255
                    f.emit('A', state, alive, slot, task_types[kind], water, health)
        rng = random.Random(args.seed)
        edges = [0, 0x80000000, 0x3F800000, 0xBF800000, 1, 0x7F800000, 0xFF800000, 0x7FC12345, 0x7F812345, 0xFFFFFFFF]
        for index in range(1024):
            vector = [edges[(index + j) % len(edges)] if index < len(edges) else rng.getrandbits(32) for j in range(6)]
            o.write(VECTOR, '<6I', *vector)
            o.uc.mem_write(EVENTS[0], bytes([0xA5]) * 0x40)
            o.uc.mem_write(EVENTS[1], bytes([0x5A]) * 0x40)
            o.call(0x4B0CB0, this=EVENTS[0])
            o.call(0x4B1290, VECTOR, VECTOR + 12, this=EVENTS[1])
            f.emit('C', *vector, *o.read(EVENTS[0] + 4, '<iB'), *o.read(EVENTS[1] + 4, '<iB'), *o.read(EVENTS[1] + 12, '<6I'))
        for success in [0, 1]:
            for time in [-2147483648, -1, 0, 1, 2147483647]:
                for valid, witnessed, task, facial in itertools.product([0, 1], [0, 1], [-32768, 0, 200, 32767], [-32768, -1, 32767]):
                    o.write(EVENTS[2] + 4, '<iB', time, valid)
                    o.write(EVENTS[2] + 12, '<Bxhh', witnessed, task, facial)
                    allocation[0] = CLONE if success else 0
                    result = o.call(0x5FF550, this=EVENTS[2])
                    fields = [*o.read(CLONE + 4, '<iB'), *o.read(CLONE + 12, '<Bxhh')] if result else [0] * 5
                    f.emit('L', time, valid, witnessed, task, facial, success, int(bool(result)), *fields,
                           o.call(0x5FF530, this=EVENTS[2]), o.call(0x5FF8E0, this=EVENTS[2]), o.call(0x5FF540, this=EVENTS[2]))

if __name__ == '__main__':
    main()

"""CEventGunAimedAt: original reference registration/cleanup, queries and cloning.

Only event allocation is substituted; CEntity reference routines and classification execute.
"""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP

EVENT = ExeOracle.DATA
CLONE, ENTITY, VICTIM, REFS = (EVENT + n for n in (0x1000, 0x2000, 0x3000, 0x4000))
CTOR, DTOR, CLONE_FN = 0x4B0700, 0x4B07B0, 0x4B7630


def main():
    args = oracle_arguments(__doc__, seed=191)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    trace, handle, allocation_fails = [], [0], [False]

    def entity_id(pointer):
        assert pointer in (0, ENTITY)
        return handle[0] if pointer else 0

    def observe(uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        reference = o.read(sp + 4, '<I')[0]
        assert reference in (EVENT + 0x14, CLONE + 0x14)
        trace.extend([1 if address == 0x571B70 else 2,
                      int(reference == CLONE + 0x14), entity_id(o.read(reference, '<I')[0])])

    for address in (0x571B70, 0x571A00):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    def allocate(oracle, arg):
        trace.append(3)
        return 0 if allocation_fails[0] else CLONE

    o.service(0x4B5570, allocate)

    def snapshot(event):
        if not event:
            return [-999] * 6
        return [o.read(event + 4, '<i')[0], o.read(event + 8, '<B')[0],
                o.read(event + 12, '<B')[0], *o.read(event + 14, '<hh'),
                entity_id(o.read(event + 20, '<I')[0])]

    def count(head):
        seen = set()
        while head:
            assert REFS <= head < REFS + 64 and head not in seen
            seen.add(head)
            head = o.read(head, '<I')[0]
        return len(seen)

    def active():
        return count(o.read(ENTITY + 0x24, '<I')[0])

    def queries(event):
        if not event:
            return [-999] * 4
        result = [o.call(0x4B0770, this=event), o.call(0x4B0780, this=event),
                  entity_id(o.call(0x4B0790, this=event)), o.call(0x4B09C0, this=event) & 255]
        before = o.read(event, '<24B')
        o.call(0x4B09E0, VICTIM, this=event)
        assert o.read(event, '<24B') == before
        return result

    with Fixture(args.fixture) as f:
        for case in range(1024):
            handle[0] = rng.randrange(1, 0x100000000)
            present, fail, phase, order = case % 2, (case // 2) % 2, (case // 4) % 3, (case // 12) % 2
            source_type = [-2147483648, -1, 0, 1, 2, 4, 6, 7, 17, 20, 256, 2147483647][(case // 24) % 12]
            victim_type = rng.choice([-2147483648, -1, 0, 1, 6, 7, 16, 17, 18, 20, 21, 2147483647])
            mutation = [rng.randrange(-2147483648, 2147483648), rng.randrange(256), rng.randrange(256),
                        rng.randrange(-32768, 32768), rng.randrange(-32768, 32768)]
            inputs = [handle[0], present, source_type, victim_type, fail, phase, order, *mutation]
            for event in (EVENT, CLONE):
                o.write(event, '<24B', *[rng.randrange(256) for _ in range(24)])
            o.zero(ENTITY, 0x600)
            o.zero(VICTIM, 0x600)
            o.write(ENTITY + 0x36, '<B', 3)  # a ped, never an unreferenceable static building
            o.write(ENTITY + 0x598, '<i', source_type)
            o.write(VICTIM + 0x598, '<i', victim_type)
            for i in range(8):
                o.write(REFS + i * 8, '<II', REFS + (i + 1) * 8 if i < 7 else 0, 0)
            o.write(0xBA1768, '<I', REFS)
            trace.clear()
            allocation_fails[0] = bool(fail)
            o.call(CTOR, ENTITY if present else 0, this=EVENT)
            expected = [*snapshot(EVENT), active()]
            o.write(EVENT + 4, '<i', mutation[0])
            o.write(EVENT + 8, '<B', mutation[1])
            o.write(EVENT + 12, '<B', mutation[2])
            o.write(EVENT + 14, '<hh', *mutation[3:])
            if phase == 1:
                o.call(0x571A40, this=ENTITY)
            expected.extend([*snapshot(EVENT), active()])
            clone = o.call(CLONE_FN, this=EVENT)
            assert clone in (0, CLONE)
            expected.extend([int(clone != 0), *snapshot(EVENT), *snapshot(clone), active(),
                             *queries(EVENT), *queries(clone)])
            if phase == 2:
                o.call(0x571A40, this=ENTITY)
            expected.extend([*snapshot(EVENT), *snapshot(clone), active()])
            for event in ((EVENT, clone) if order else (clone, EVENT)):
                if event:
                    o.call(DTOR, this=event)
                expected.append(active())
            free_count = count(o.read(0xBA1768, '<I')[0])
            assert free_count == 8
            f.emit('E', *inputs, *expected, free_count, len(trace), *trace)
    print('gun aimed event oracle: 1024 lifecycle cases, 8 functions; only event allocation substituted')


if __name__ == '__main__':
    main()

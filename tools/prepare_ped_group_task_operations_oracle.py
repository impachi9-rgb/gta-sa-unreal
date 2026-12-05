"""Thirteen CPedGroupIntelligence operations, original 1.0 US instructions, x87 PC=24.

Only synthetic virtual task allocation/destruction and allocator callbacks are services.
FindPlayerPed/Wanted, GetPedsGroup, task-pair algorithms, allocator lookup and the group event
dispatcher execute unchanged. Dispatcher cases cover unhandled event types, not task factories.
"""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments, s32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

S = ExeOracle.DATA
GROUP, WRAPPER, EVENT, WANTED = S + 0x1000, S + 0x2000, S + 0x3000, S + 0x5000
VT, TASKS, PEDS, CODE = S + 0x6000, S + 0x10000, S + 0x20000, S + 0x8000
OFFSETS = (0xC, 0xAC, 0x14C, 0x1EC)
FUNCTIONS = (0x5F8560, 0x5F85A0, 0x5F8620, 0x5F8650, 0x5F8690, 0x5F86C0,
             0x5F86F0, 0x5F8780, 0x5F87A0, 0x5F88D0, 0x5FB280, 0x5FBB70, 0x5FC440)


def ptr(base, identity):
    return base + identity * 0x100 if identity else 0


def ident(base, pointer):
    if not pointer:
        return 0
    index, remainder = divmod(pointer - base, 0x100)
    assert remainder == 0 and 1 <= index <= 100, hex(pointer)
    return index


def main():
    args = oracle_arguments(__doc__, seed=248)
    o = ExeOracle(args.exe)
    allocators = [o.call(0x5F7200, index) for index in range(6)]
    assert all(allocators) and len(set(allocators)) == 6
    rng = random.Random(args.seed)
    events = []
    clone_result = 0

    def snapshot():
        event, = o.read(S + 4, '<I')
        default, = o.read(S + 0x28C, '<I')
        response, = o.read(S + 0x294, '<I')
        words = [int(event != 0), allocators.index(default) + 1, int(response != 0)]
        for offset in OFFSETS:
            for i in range(8):
                ped, task, slot, context1, context2 = o.read(S + offset + i * 20, '<IIiII')
                words.extend((ident(PEDS, ped), ident(TASKS, task), slot, context1, context2))
        return words

    def destroy(machine, arg):
        pointer = machine.uc.reg_read(UC_X86_REG_ECX)
        assert arg(0) == 1
        code, identity = (2, 1) if pointer == WRAPPER else ((3, 1) if pointer == S + 0x7000 else (1, ident(TASKS, pointer)))
        events.extend((code, identity, *snapshot()))

    def clone(machine, arg):
        identity = ident(TASKS, machine.uc.reg_read(UC_X86_REG_ECX))
        events.extend((4, identity, *snapshot()))
        return ptr(TASKS, clone_result)

    def allocate(machine, arg):
        allocator = allocators.index(machine.uc.reg_read(UC_X86_REG_ECX)) + 1
        assert arg(0) == GROUP
        events.extend((5, allocator, ident(PEDS, arg(1)), *snapshot()))

    o.service(CODE, destroy, pop=4)
    o.service(CODE + 0x20, clone)
    o.service(CODE + 0x80, allocate, pop=8)
    # Dynamic task/event query methods: load the synthetic object's type/source and return.
    o.uc.mem_write(CODE + 0x40, b'\x8b\x41\x08\xc3')
    o.uc.mem_write(CODE + 0x60, b'\x8b\x41\x0c\xc3')
    o.write(VT, '<II', CODE, CODE + 0x20)
    o.write(VT + 0x10, '<I', CODE + 0x40)
    o.write(VT + 0x100, '<II', CODE, CODE + 0x40)
    o.write(VT + 0x128, '<I', CODE + 0x60)
    o.write(VT + 0x200, '<I', CODE + 0x80)
    for allocator in allocators:
        o.write(allocator, '<I', VT + 0x200)

    def observe_dispatch(uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        assert o.read(sp + 4, '<II') == (WRAPPER, GROUP)
        events.extend((6, 1, 1, *snapshot()))

    o.uc.hook_add(UC_HOOK_CODE, observe_dispatch, begin=0x5FC200, end=0x5FC200)
    with Fixture(args.fixture) as fixture:
        for operation, address in enumerate(FUNCTIONS):
            for case in range(128):
                ped = case % 10  # null, present, duplicate, missing
                clone_result = 100 if case % 5 else 0
                input_type = case % 4
                event_present = 1 if operation == 12 else (case >> 1) & 1
                response = (case >> 2) & 1
                default = case % 6 + 1
                new_allocator = (case // 6) % 6 + 1
                back_off = case & 1
                leader = 1 if case & 2 else 2
                event_type = (77, 54, 1000, 1001)[(case >> 2) % 4]
                # The response wrapper runs the real dispatcher's default branch.
                if operation == 12:
                    event_type = 1000 + case
                source = 10 if case & 8 else 0
                packed_type = (3, 0xFB, 2, 0xFA)[(case >> 4) % 4]
                has_group = (case >> 3) & 1
                source_leader = 1 if case & 16 else 2
                if operation == 8:
                    # Independent gates: current event, own leader, source presence/group/leader,
                    # and packed entity type must not accidentally correlate with one another.
                    event_present = (case >> 1) & 1
                    leader = 1 if case & 4 else 2
                    source = 10 if case & 8 else 0
                    has_group = (case >> 4) & 1
                    source_leader = 1 if case & 32 else 2
                    packed_type = 3 if case & 64 else 0xFB
                    if case % 7 == 0:
                        packed_type = 2
                    event_type = 77 if case % 13 == 0 else (54 if case % 17 == 0 else 1000)
                records = []
                for table in range(4):
                    for i in range(8):
                        owner = rng.randrange(9)
                        task = 1 + table * 8 + i if rng.randrange(4) else 0
                        slot = (0, -1, -2147483648, 2147483647, 3)[(case + i) % 5]
                        records.extend((owner, task, slot, rng.getrandbits(32), rng.getrandbits(32)))
                # Systematically exercise priority, first-match nulls and secondary+default matches.
                if case < 64:
                    for table in range(4):
                        index = table * 40 + (case % 8) * 5
                        records[index:index + 2] = [ped, 1 + table * 8 + case % 8 if case & (1 << table) else 0]
                inputs = [operation, ped, clone_result, input_type, event_present, response, default, new_allocator,
                          back_off, leader, event_type, source, packed_type, has_group, source_leader, *records]
                o.zero(S, 0x3000)
                o.write(S, '<II', GROUP, WRAPPER if event_present else 0)
                o.write(S + 0x28C, '<I', allocators[default - 1])
                o.write(S + 0x294, '<I', S + 0x7000 if response else 0)
                for table, offset in enumerate(OFFSETS):
                    for i in range(8):
                        owner, task, slot, c1, c2 = records[table * 40 + i * 5:table * 40 + i * 5 + 5]
                        o.write(S + offset + 20 * i, '<IIiII', ptr(PEDS, owner), ptr(TASKS, task), slot, c1, c2)
                for identity in range(1, 101):
                    o.write(ptr(TASKS, identity), '<III', VT, 0, input_type if identity in (40, 100) else identity % 4)
                o.write(S + 0x7000, '<I', VT)
                o.write(WRAPPER, '<I', VT)
                o.write(WRAPPER + 0xC, '<II', ptr(PEDS, 2), EVENT)
                o.write(EVENT, '<4I', VT + 0x100, 0, event_type, ptr(PEDS, source))
                o.write(GROUP + 0x28, '<I', ptr(PEDS, leader))
                o.write(0xB7CD74, '<B', 0)
                o.write(0xB7CD98, '<II', ptr(PEDS, 1), WANTED)
                o.write(WANTED + 0x1E, '<B', back_off * 4)
                o.write(ptr(PEDS, 10) + 0x36, '<B', packed_type)
                o.zero(0xC098E0, 8)
                o.zero(0xC09920, 8 * 0x2D4)
                o.write(0xC098E0, '<B', has_group)
                o.write(0xC09920 + 0xC, '<I', ptr(PEDS, 10))
                o.write(0xC09920 + 0x28, '<I', ptr(PEDS, source_leader))
                # These six static objects lie immediately before the group array and survive zeroing.
                events.clear()
                call_args = (ptr(PEDS, ped), ptr(TASKS, 40)) if operation in (0, 6) else (
                    (ptr(PEDS, ped),) if operation in (1, 2, 3, 4, 5, 9) else (
                        (allocators[new_allocator - 1],) if operation == 10 else (
                            (new_allocator - 1,) if operation == 11 else ())))
                result = o.call(address, *call_args, this=S)
                assert o.read(S, '<I')[0] == GROUP
                value = ident(TASKS, result) if operation in (1, 2, 4, 5) else (
                    s32(result) if operation == 3 else (result & 255 if operation == 6 else (result if operation == 12 else 0)))
                fixture.emit('C', *inputs, value, *snapshot(), len(events), *events)
    print('ped group task operations: 1664 cases, 13 operations; dispatcher default path executes unchanged')


if __name__ == '__main__':
    main()

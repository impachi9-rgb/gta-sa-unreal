"""Ten BeInGroup operations, hash-pinned GTA SA 1.0 US; no game content needed.

Only allocation and synthetic task virtual methods are services. Group task lookup/report,
CTask::IsTaskPtr, RegisterReference, TaskManager secondary lookup/replacement, and base destruction
execute unchanged. Synthetic clones are simple tasks. Hooks observe helper entry and callback order.
"""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments, s32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

S = ExeOracle.DATA
NEW, INTEL, VT, CODE, POOL, FLAGS, NODES, EVENT = [S + i * 0x1000 for i in (1, 3, 4, 5, 6, 7, 8, 9)]
TASKS, PEDS = S + 0x10000, S + 0x20000
PED = PEDS + 0x100
OFFSETS = (0xC, 0xAC, 0x14C, 0x1EC)
FUNCTIONS = (0x632E50, 0x632EA0, 0x636BE0, 0x632E90, 0x632EB0,
             0x632F40, 0x632FB0, 0x633010, 0x6330B0, 0x638AA0)


def task(identity):
    return TASKS + (identity - 1) * 128 if identity else 0


def task_id(pointer):
    if pointer == 0:
        return 0
    index, remainder = divmod(pointer - TASKS, 128)
    assert remainder == 0 and 0 <= index < 64, hex(pointer)
    return index + 1


def ped(identity):
    return PEDS + identity * 0x100 if identity else 0


def ped_id(pointer):
    if pointer == 0:
        return 0
    index, remainder = divmod(pointer - PEDS, 0x100)
    assert remainder == 0 and 1 <= index <= 8, hex(pointer)
    return index


def membership(o, address):
    parent, child, group = o.read(address + 4, '<IIi')
    leader = o.read(address + 16, '<B')[0]
    p, main, typ, secondary, slot = o.read(address + 20, '<IIiIi')
    return [task_id(parent), task_id(child), group, leader, ped_id(p), task_id(main), typ,
            task_id(secondary), slot]


def main():
    args = oracle_arguments(__doc__, seed=294)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []
    group, success, clone_result = 0, 0, 0
    masks = []

    def group_address():
        return 0xC09950 + group * 0x2D4

    def performed():
        return [task_id(o.read(INTEL + 4 + 0x14 + i * 4, '<I')[0]) for i in range(-1, 6)]

    def reference():
        p = o.read(PED + 0x24, '<I')[0]
        return int(bool(p) and o.read(p + 4, '<I')[0] == S + 20)

    def view():
        result = membership(o, S)
        for offset in OFFSETS:
            result += [task_id(o.read(group_address() + offset + i * 20 + 4, '<I')[0]) for i in range(8)]
        return [*result, *performed(), reference()]

    def emit(kind, *values):
        events.extend((kind, *values, *view()))

    def destroy(machine, arg):
        identity = task_id(machine.uc.reg_read(UC_X86_REG_ECX))
        assert arg(0) == 1
        emit(8, identity)
        o.write(FLAGS + identity - 1, '<B', 0x80)

    def clone(machine, arg):
        identity = task_id(machine.uc.reg_read(UC_X86_REG_ECX))
        emit(6, identity)
        if clone_result:
            o.write(FLAGS + clone_result - 1, '<B', 0)
        return task(clone_result)

    def abort(machine, arg):
        identity = task_id(machine.uc.reg_read(UC_X86_REG_ECX))
        assert arg(0) == PED and arg(2) in (0, EVENT)
        emit(7, identity, 1, arg(1), int(arg(2) != 0))
        return (masks[identity - 1] >> (arg(1) & 3)) & 1

    def allocate(machine, arg):
        assert arg(0) == 40
        emit(12, success)
        o.zero(NEW, 40)
        return NEW if success else 0

    o.service(CODE, destroy, pop=4)
    o.service(CODE + 0x20, clone)
    o.service(CODE + 0x40, abort, pop=12)
    o.service(0x61A5A0, allocate)
    o.uc.mem_write(CODE + 0x60, b'\x8b\x41\x10\xc3')  # synthetic task GetTaskType
    o.uc.mem_write(CODE + 0x80, b'\x31\xc0\xc3')  # synthetic simple task GetSubTask: null
    o.uc.mem_write(CODE + 0xA0, b'\xb8\x01\0\0\0\xc3')  # synthetic IsSimple: true
    o.write(VT, '<7I', CODE, CODE + 0x20, CODE + 0x80, CODE + 0xA0,
            CODE + 0x60, 0, CODE + 0x40)

    hooks = {0x5F86F0: 1, 0x5F85A0: 2, 0x5F8620: 3, 0x5F8650: 4,
             0x681810: 5, 0x681B60: 9, 0x571B70: 10, 0x61A4B0: 11}

    def observe(uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        a = lambda i: o.read(sp + 4 + 4 * i, '<I')[0]
        kind = hooks[address]
        if kind in (1, 2, 3, 4):
            assert uc.reg_read(UC_X86_REG_ECX) == group_address() and a(0) == PED
            emit(kind, group, 1, *([task_id(a(1))] if kind == 1 else []))
        elif kind == 5:
            assert uc.reg_read(UC_X86_REG_ECX) == INTEL + 4
            emit(kind, 1, s32(a(0)))
        elif kind == 9:
            assert uc.reg_read(UC_X86_REG_ECX) == INTEL + 4
            emit(kind, 1, task_id(a(0)), s32(a(1)))
        elif kind == 10:
            assert uc.reg_read(UC_X86_REG_ECX) == PED and a(0) == S + 20
            emit(kind, 1)
        else:
            emit(kind, task_id(a(0)))

    for address in hooks:
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    with Fixture(args.fixture) as fixture:
        for operation, address in enumerate(FUNCTIONS):
            for case in range(512):
                group = case % 8
                leader = (0, 1, 2, 255)[(case // 8) % 4]
                parent = 14 if case % 2 else 0
                child = 13 if operation in (4, 5, 7, 9) else (13 if case & 2 else 0)
                saved_ped = 1 if case & 4 else 0
                saved_main = (0, 1, 2, 3)[case % 4]
                saved_sec = (0, 4, 5, 6)[(case // 4) % 4]
                old_slot = (-1, 0, 1, 3, 5)[(case // 16) % 5]
                main_type = (200, 243, -1, -2147483648, 2147483647)[case % 5]
                priority = (0, 1, 2, -1, 2147483647)[case % 5]
                event = case % 2
                success = (case // 3) % 2
                clone_result = 60 if (case // 5) % 2 else 0
                ref = 0 if operation == 0 else (case // 7) % 2
                types = [rng.choice((200, 243, -1, 0, 900, 2147483647, -2147483648)) for _ in range(64)]
                valid = [rng.randrange(2) for _ in range(64)]
                masks = [rng.randrange(16) for _ in range(64)]
                slots = [rng.choice((0, 7, 8, 9)) for _ in range(7)]
                records = []
                for table in range(4):
                    for i in range(8):
                        owner = rng.randrange(2, 9)
                        value = rng.choice((0, 1, 2, 3)) if table != 1 else rng.choice((0, 4, 5, 6))
                        slot = rng.choice((-1, 0, 1, 3, 5))
                        records.extend((owner, value, slot, rng.getrandbits(32), rng.getrandbits(32)))
                # Priority/fallback, duplicate matches, first-match nulls, no match, and stale type.
                for table in range(4):
                    if case & (1 << table):
                        index = table * 40 + ((case // 16) % 8) * 5
                        records[index] = 1
                        if case % 3 == 0:
                            records[index + 1] = saved_sec if table == 1 else saved_main
                        if case % 7 == 0:
                            duplicate = table * 40 + (((case // 16) + 1) % 8) * 5
                            records[duplicate:duplicate + 2] = [1, 0]
                if case % 4 == 0:
                    types[0] = main_type
                for base in (S, NEW, INTEL, NODES):
                    o.zero(base, 0x100)
                o.zero(group_address(), 0x2A4)
                o.write(S, '<IIIiB', 0x86E22C, task(parent), task(child), group, leader)
                o.write(S + 20, '<IIiIi', ped(saved_ped), task(saved_main), main_type, task(saved_sec), old_slot)
                for table, offset in enumerate(OFFSETS):
                    for i in range(8):
                        owner, value, slot, c1, c2 = records[table * 40 + i * 5:table * 40 + i * 5 + 5]
                        o.write(group_address() + offset + i * 20, '<IIiII', ped(owner), task(value), slot, c1, c2)
                o.zero(PED, 0x500)
                o.write(PED + 0x36, '<B', 3)
                o.write(PED + 0x47C, '<I', INTEL)
                o.write(INTEL + 4 + 0x2C, '<I', PED)
                for i, identity in enumerate(slots):
                    o.write(INTEL + 4 + 0x10 + i * 4, '<I', task(identity))
                for i in range(64):
                    o.zero(task(i + 1), 128)
                    o.write(task(i + 1), '<I', VT)
                    o.write(task(i + 1) + 16, '<i', types[i])
                o.write(POOL, '<III', TASKS, FLAGS, 64)
                o.uc.mem_write(FLAGS, bytes(0 if v else 0x80 for v in valid))
                o.write(0xB744A8, '<I', POOL)
                for i in range(8):
                    o.write(NODES + i * 8, '<II', NODES + (i + 1) * 8 if i < 7 else 0, 0)
                if ref:
                    o.write(PED + 0x24, '<I', NODES)
                    o.write(NODES, '<II', 0, S + 20)
                o.write(0xBA1768, '<I', NODES + 8 if ref else NODES)
                inputs = [operation, parent, child, group, leader, saved_ped, saved_main, main_type,
                          saved_sec, old_slot, priority & 0xFFFFFFFF, event, success, clone_result, ref,
                          *types, *valid, *masks, *slots, *records]
                events.clear()
                call_args = (group, leader) if operation == 0 else (
                    (PED, priority & 0xFFFFFFFF, EVENT if event else 0) if operation == 4 else (
                        (PED,) if operation >= 5 else ()))
                try:
                    raw = o.call(address, *call_args, this=S)
                except Exception as error:
                    raise RuntimeError(f'operation {operation}, case {case}') from error
                result = (int(raw == NEW) if operation == 2 else raw if operation in (3, 4) else
                          task_id(raw) if operation in (5, 6, 7, 9) else 0)
                output = [result, *membership(o, S)]
                if operation == 2 and success:
                    output += membership(o, NEW)
                for offset in OFFSETS:
                    for i in range(8):
                        owner, value, slot, c1, c2 = o.read(group_address() + offset + i * 20, '<IIiII')
                        output.extend((ped_id(owner), task_id(value), slot, c1, c2))
                output += performed()
                output += [int(o.read(FLAGS + i, '<B')[0] < 128) for i in range(64)]
                output += [reference(), len(events), *events]
                fixture.emit('C', *inputs, *output)
    print('group_task_membership: 5120 cases, ten operations; original group/pool/reference/manager helpers')


if __name__ == '__main__':
    main()

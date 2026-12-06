"""Eight boat-driver-entry operations of the hash-pinned GTA SA 1.0 US executable.

Original reference registration/cleanup, base lifecycle and all three child constructors run
unchanged. Only task allocation and a synthetic subtask's virtual delete are services. No
protection instructions are skipped. The fixture stays in the ignored build tree.
"""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

S = ExeOracle.DATA
NEW, A, B, SUB, PED, VT, CODE, NODES = [S + i * 0x1000 for i in range(1, 9)]
FUNCTIONS = (0x63B5E0, 0x63B640, 0x63B650, 0x63B6B0, 0x63B6C0, 0x63D920, 0x640E60, 0x640ED0)
TYPES = (812, 830, 831, 1302, 0, -1, -2147483648, 2147483647, 829, 832)


def identity(pointer):
    return {0: 0, A: 1, B: 2, PED: 3, SUB: 4, NEW: 5}[pointer]


def snapshot(o, address):
    return [identity(word) for word in o.read(address + 4, '<3I')]


def main():
    args = oracle_arguments(__doc__, seed=298)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []
    operation = 0
    success = 0
    allocated_type = -1
    counts = {}

    def allocate(machine, arg):
        nonlocal allocated_type
        size = arg(0)
        allocated_type = 0 if operation == 5 else {0x1C: 812, 0x24: 830, 0x10: 831}[size]
        if operation == 5:
            assert size == 0x10
        events.extend((3, allocated_type, success, *snapshot(o, S)))
        o.zero(NEW, 0x100)
        counts[allocated_type, success] = counts.get((allocated_type, success), 0) + 1
        return NEW if success else 0

    def destroy(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == SUB and arg(0) == 1
        events.extend((5, 4, *snapshot(o, S)))

    o.service(0x61A5A0, allocate)
    o.service(CODE, destroy, pop=4)
    o.write(VT, '<I', CODE)
    o.uc.mem_write(CODE + 0x20, b'\x8b\x41\x0c\xc3')  # synthetic GetTaskType
    o.write(VT + 0x10, '<I', CODE + 0x20)

    def observe(uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        field = o.read(sp + 4, '<I')[0]
        if field != S + 0xC and not (operation == 5 and field == NEW + 0xC):
            return  # child ctor's real reference registration is not part of the parent trace
        owner = int(field == NEW + 0xC)
        vehicle = o.read(field, '<I')[0]
        assert vehicle in (A, B) and uc.reg_read(UC_X86_REG_ECX) == vehicle
        events.extend((1 if address == 0x571B70 else 2, owner, identity(vehicle), *snapshot(o, S)))
        if owner:
            events.extend(snapshot(o, NEW))

    for address in (0x571B70, 0x571A00):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    with Fixture(args.fixture) as fixture:
        for operation, address in enumerate(FUNCTIONS):
            for case in range(256):
                subtype = TYPES[case % len(TYPES)]
                achieved = (0, 1, 2, 255)[(case // 10) % 4]
                target = (case // 10) % 3
                success = (case // 30) % 2
                contact, standing = case % 4, (case // 4) % 4
                if operation == 6:
                    target, success = (case // 40) % 3, (case // 120) % 2
                if operation == 7:
                    target, success = (case // 16) % 3, (case // 48) % 2
                parent, sub = rng.randrange(2) * 3, rng.randrange(2) * 4
                if operation == 6:
                    sub = 4  # original Next requires a live subtask
                inputs = [operation, target, parent, sub, subtype, achieved, success, contact, standing]
                o.zero(S, 0x6000)
                for vehicle in (A, B):
                    o.write(vehicle + 0x36, '<B', 2)
                for index in range(20):
                    o.write(NODES + 8 * index, '<II', NODES + 8 * (index + 1) if index < 19 else 0, 0)
                o.write(0xBA1768, '<I', NODES)
                vehicle = (0, A, B)[target]
                o.write(SUB, '<I', VT)
                o.write(SUB + 0xC, '<i', subtype)
                o.write(SUB + 0x1C, '<B', achieved)
                o.write(PED + 0x584, '<I', (0, A, B, PED)[contact])
                o.write(PED + 0x568, '<I', (0, A, B, PED)[standing])
                events.clear()
                allocated_type = -1
                raw = o.call(0x63B5E0, vehicle, this=S)
                assert raw == S
                if operation != 0:
                    o.write(S + 4, '<II', PED if parent else 0, SUB if sub else 0)
                    events.clear()
                if operation == 0:
                    result = 0
                else:
                    call_args = (subtype,) if operation == 4 else ((PED,) if operation in (3, 6, 7) else ())
                    raw = o.call(address, *call_args, this=S)
                    result = raw if operation == 1 else (0 if operation == 2 else identity(raw))
                cloned = snapshot(o, NEW) if operation == 5 and success else [0] * 3
                created = [0] * 4
                if allocated_type > 0 and success:
                    vtable = o.read(NEW, '<I')[0]
                    original_type = o.call(o.read(vtable + 0x10, '<I')[0], this=NEW)
                    assert original_type == allocated_type
                    offset = {812: 0x10, 830: 0x18, 831: 0xC}[original_type]
                    child_vehicle = identity(o.read(NEW + offset, '<I')[0])
                    utility = o.read(NEW + 0x14, '<I')[0] if original_type == 812 else 0
                    flag = o.read(NEW + (0x18 if original_type == 812 else 0x1C), '<B')[0] if original_type != 831 else 0
                    created = [original_type, child_vehicle, utility, flag]
                fixture.emit('C', *inputs, result, *snapshot(o, S), *cloned, *created, len(events), *events)
    assert all(counts.get((kind, outcome), 0) > 0 for kind in (0, 812, 830, 831) for outcome in (0, 1))
    print(f'boat driver entry: 2048 cases, 8 operations; allocation paths {sorted(counts.items())}')


if __name__ == '__main__':
    main()

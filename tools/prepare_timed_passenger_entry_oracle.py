"""Nine timed-passenger task operations of the hash-pinned 1.0 US image.

Original reference operations, temporary-event classification, passenger-index lookup and both
child constructors execute unchanged. Only task allocation and synthetic virtual abort/delete
are services. No protection instructions are skipped; fixtures remain ignored build output.
"""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments, s32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

S = ExeOracle.DATA
NEW, VEH, SUB, PED, EVENT, VT, CODE, NODES, HANDLING = [S + i * 0x1000 for i in range(1, 10)]
FUNCTIONS = (0x63B030, 0x63B0B0, 0x63B0C0, 0x63B120, 0x63B190,
             0x63B1A0, 0x63B2E0, 0x63D7E0, 0x640660)


def snapshot(o, address):
    parent, sub, vehicle, duration, door = o.read(address + 4, '<IIIii')
    carry = o.read(address + 0x18, '<B')[0]
    move, start, interval, started, stopped = o.read(address + 0x1C, '<iIIBB')
    assert parent in (0, PED) and sub in (0, SUB) and vehicle in (0, VEH)
    return [int(parent != 0), 3 if sub else 0, int(vehicle != 0), duration, door, carry,
            move, start, interval, started, stopped]


def main():
    args = oracle_arguments(__doc__, seed=300)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []
    operation = 0
    abort_result = 0
    created_kind = 0
    enter_carry = 0

    def allocate(machine, arg):
        nonlocal created_kind
        size = arg(0)
        created_kind = {0x2C: 1, 0x50: 2, 0x20: 3}[size]
        events.extend((3, created_kind, *snapshot(o, S)))
        o.zero(NEW, 0x100)
        return NEW

    def abort(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == SUB and arg(0) == PED
        events.extend((4, 3, 1, s32(arg(1)), int(arg(2) != 0), *snapshot(o, S)))
        return abort_result

    def destroy(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == SUB and arg(0) == 1
        events.extend((5, 3, *snapshot(o, S)))

    o.service(0x61A5A0, allocate)
    o.service(CODE, abort, pop=12)
    o.service(CODE + 0x20, destroy, pop=4)
    o.write(VT, '<I', CODE + 0x20)
    o.write(VT + 0x18, '<I', CODE)
    o.uc.mem_write(CODE + 0x40, b'\x8b\x41\x08\xc3')  # synthetic event's GetEventType
    o.write(VT + 0x104, '<I', CODE + 0x40)

    def observe(uc, address, size, user):
        nonlocal enter_carry
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == 0x63A220:
            assert uc.reg_read(UC_X86_REG_ECX) == NEW
            enter_carry = o.read(sp + 20, '<I')[0] & 255
            return
        field = o.read(sp + 4, '<I')[0]
        if field != S + 0xC and not (operation == 7 and field == NEW + 0xC):
            return  # real child-task reference registration, outside the parent trace
        owner = int(field == NEW + 0xC)
        assert uc.reg_read(UC_X86_REG_ECX) == VEH and o.read(field, '<I')[0] == VEH
        events.extend((1 if address == 0x571B70 else 2, owner, 1, *snapshot(o, S)))
        if owner:
            events.extend(snapshot(o, NEW))

    for address in (0x571B70, 0x571A00, 0x63A220):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    edges = [0, 1, 2, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFE, 0xFFFFFFFF, 1000]
    counts = [0, 0, 0, 0]
    with Fixture(args.fixture) as fixture:
        for operation, address in enumerate(FUNCTIONS):
            for case in range(512):
                present, parent, sub = int(rng.random() < .75), rng.randrange(2), rng.randrange(2)
                if operation in (3, 5):
                    sub = 1  # virtual abort requires a live subtask
                door = [0, 8, 9, 11, 10, -1, -2147483648, 2147483647][case % 8]
                duration = [-1, -2147483648, 0, 1, 2147483647, 1000][case % 6]
                carry = (0, 1, 2, 255)[case % 4]
                move = s32(rng.getrandbits(32))
                start, interval = edges[case % 8], edges[(case // 8) % 8]
                started, stopped = rng.randrange(2), rng.randrange(2)
                deadline = (start + interval) & 0xFFFFFFFF
                now = ((deadline - 1) & 0xFFFFFFFF, deadline, (deadline + 1) & 0xFFFFFFFF, rng.getrandbits(32))[case % 4]
                priority = (-2147483648, -1, 0, 1, 2, 3, 2147483647)[case % 7]
                event_present, event_type = rng.randrange(2), case % 256
                abort_result = (0, 1, 2, 255)[rng.randrange(4)]
                in_vehicle, count, capacity = rng.randrange(2), rng.randrange(256), rng.randrange(256)
                vehicle_type, flags = (0, 9)[rng.randrange(2)], rng.getrandbits(32)
                driver, occupants, repeat = rng.randrange(2), rng.getrandbits(8), case & 1
                if operation == 5 and case < 256:
                    door = 0  # independently enumerate capacity and driver-fallback gates
                    present, started, stopped = case & 1, (case >> 1) & 1, (case >> 2) & 1
                    abort_result, in_vehicle = (255 if case & 8 else 0), (case >> 4) & 1
                    count, capacity = (1 if case & 32 else 3), 3
                    driver = 0 if case & 64 else 1
                    occupants = 0 if case & 64 else 255
                    interval, start, now = (0 if case & 128 else 10), 100, 110
                inputs = [present, door, duration, carry, move, parent, sub, start, interval, started,
                          stopped, now, priority, event_present, event_type, abort_result, in_vehicle,
                          count, capacity, vehicle_type, flags, driver, occupants, repeat]
                o.zero(S, 0x6000)
                o.write(SUB, '<I', VT)
                o.write(EVENT, '<III', VT + 0x100, 0, event_type)
                o.write(VEH + 0x36, '<B', 2)
                o.write(VEH + 0x384, '<I', HANDLING)
                o.write(HANDLING + 0xCC, '<I', flags)
                o.write(VEH + 0x590, '<I', vehicle_type)
                o.write(VEH + 0x484, '<B', count)
                o.write(VEH + 0x488, '<B', capacity)
                o.write(VEH + 0x460, '<9I', *(PED if occupied else 0 for occupied in [driver, *[(occupants >> i) & 1 for i in range(8)]]))
                o.write(PED + 0x46C, '<I', in_vehicle << 8)
                for index in range(20):
                    o.write(NODES + index * 8, '<II', NODES + (index + 1) * 8 if index < 19 else 0, 0)
                o.write(0xBA1768, '<I', NODES)
                o.write(0xB7CB84, '<I', now)
                events.clear()
                created_kind = 0
                o.call(0x63B030, VEH if present else 0, door, duration, carry, this=S)
                if operation != 0:
                    o.write(S + 4, '<II', PED if parent else 0, SUB if sub else 0)
                    o.write(S + 0x1C, '<iIIBB', move, start, interval, started, stopped)
                    events.clear()
                if operation == 0:
                    value = 0
                elif operation in (1, 2, 4, 7):
                    raw = o.call(address, this=S)
                    value = raw if operation == 1 else (2 if operation == 7 else 0)
                    if operation == 4:
                        assert raw == 0
                    if operation == 7:
                        assert raw == NEW
                elif operation == 3:
                    value = o.call(address, PED, priority, EVENT if event_present else 0, this=S) & 255
                elif operation == 6:
                    o.call(address, EVENT, this=S)
                    if repeat:
                        o.write(0xB7CB84, '<I', (now + 17) & 0xFFFFFFFF)
                        o.call(address, EVENT, this=S)
                    value = 0
                else:
                    raw = o.call(address, PED, this=S)
                    assert raw in (0, SUB, NEW)
                    value = 3 if raw == SUB else (2 if raw == NEW else 0)
                cloned = snapshot(o, NEW) if operation == 7 else [0] * 11
                created = [0] * 6
                if created_kind == 2:
                    assert (o.read(NEW + 0x10, '<B')[0] >> 3) & 1 == enter_carry & 1
                    created = [2, int(o.read(NEW + 0xC, '<I')[0] == VEH), o.read(NEW + 0x1C, '<i')[0],
                               enter_carry, o.read(NEW + 0x24, '<i')[0], 0]
                elif created_kind == 3:
                    assert o.read(NEW + 0x18, '<I')[0] == 0  # null lineup utility
                    created = [3, int(o.read(NEW + 0x10, '<I')[0] == VEH), o.read(NEW + 0x14, '<i')[0],
                               0, 0, o.read(NEW + 0x1C, '<B')[0]]
                counts[created_kind] += 1
                fixture.emit('C', operation, *inputs, value, *snapshot(o, S), *cloned, *created, len(events), *events)
    print(f'timed passenger entry: 4608 cases, 9 operations; allocations by kind {counts}')


if __name__ == '__main__':
    main()

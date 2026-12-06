"""Eight boat-steering approach operations of hash-pinned GTA SA 1.0 US, x87 PC=24.

Only allocation and a synthetic subtask's virtual Delete are services. Matrix multiplication,
model dummy selection, quit helper (fire/disabled-controls domain), child constructors and
SetTarget execute unchanged. Uninitialized constructor target bytes are explicitly excluded.
"""
import random
from exe_oracle import ExeOracle, Fixture, bits, f32, oracle_arguments
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

S = ExeOracle.DATA
NEW, VEH, SUB, INNER, PED, MODEL, DUMMIES, MATRIX, VT, CODE, NODES = [S + i * 0x1000 for i in range(1, 12)]
FUNCTIONS = (0x649090, 0x649100, 0x649160, 0x64A350, 0x64CDA0, 0x64E350, 0x64E390, 0x64E3B0)
TYPES = (203, 903, 1302, 0, -1, -2147483648, 2147483647)


def ident(pointer):
    return {0: 0, VEH: 1, PED: 3, SUB: 4, NEW: 5}[pointer]


def snapshot(o, address, defined):
    parent, sub = o.read(address + 4, '<II')
    vehicle = o.read(address + 0x18, '<I')[0]
    target = list(o.read(address + 0xC, '<3I')) if defined else [0] * 3
    return [ident(parent), ident(sub), ident(vehicle), int(defined), *target,
            o.read(address + 0x1C, '<B')[0], o.read(address + 0x20, '<I')[0]]


def go_state(o):
    return [*o.read(SUB + 0x10, '<5I'), o.read(SUB + 0x24, '<B')[0]]


def main():
    args = oracle_arguments(__doc__, seed=310)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []
    operation, success, defined = 0, 0, False
    allocated_type = -1
    counts = {}

    def allocate(machine, arg):
        nonlocal allocated_type
        size = arg(0)
        allocated_type = 0 if operation == 3 else {0x20: 203, 0x28: 903}[size]
        if operation == 3:
            assert size == 0x24
        events.extend((3, allocated_type, success, *snapshot(o, S, defined)))
        counts[allocated_type, success] = counts.get((allocated_type, success), 0) + 1
        o.zero(NEW, 0x100)
        return NEW if success else 0

    def destroy(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == SUB and arg(0) == 1
        events.extend((5, 4, *snapshot(o, S, defined)))

    o.service(0x61A5A0, allocate)
    o.service(CODE, destroy, pop=4)
    o.write(VT, '<I', CODE)
    o.uc.mem_write(CODE + 0x20, b'\x8b\x41\x0c\xc3')  # synthetic root GetTaskType
    o.uc.mem_write(CODE + 0x40, b'\x8b\x41\x08\xc3')  # synthetic GetSubTask
    o.uc.mem_write(CODE + 0x60, b'\x8b\x41\x04\xc3')  # synthetic inner GetTaskType
    o.write(VT + 8, '<I', CODE + 0x40)
    o.write(VT + 0x10, '<I', CODE + 0x20)
    o.write(VT + 0x110, '<I', CODE + 0x60)

    def observe(uc, address, size, user):
        nonlocal defined
        if address == 0x649207:
            defined = True
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        field = o.read(sp + 4, '<I')[0]
        if field != S + 0x18 and not (operation == 3 and field == NEW + 0x18):
            return
        cloned = int(field == NEW + 0x18)
        assert uc.reg_read(UC_X86_REG_ECX) == VEH and o.read(field, '<I')[0] == VEH
        events.extend((1 if address == 0x571B70 else 2, cloned, 1, *snapshot(o, S, defined)))
        if cloned:
            events.extend(snapshot(o, NEW, False))

    for address in (0x571B70, 0x571A00, 0x649207):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    with Fixture(args.fixture) as fixture:
        for operation, address in enumerate(FUNCTIONS):
            for case in range(512):
                present, parent = rng.randrange(2), rng.randrange(2) * 3
                sub = 4 if operation in (5, 7) else rng.randrange(2) * 4
                achieved, start = (0, 1, 2, 255)[case % 4], rng.getrandbits(32)
                initial = [bits(rng.uniform(-10, 10)) for _ in range(3)]
                success, subtype = (case // 7) % 2, TYPES[case % 7]
                now = (0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF)[case % 5]
                player, fire, has_inner = rng.randrange(2), rng.randrange(2), rng.randrange(2)
                inner_type = (203, 900, -1)[case % 3]
                old_point = [bits(rng.uniform(-10, 10)) for _ in range(3)]
                radius = (bits(.5), bits(1), 0x7FC12345)[case % 3]
                slow = (bits(2), bits(1), 0x7FC54321)[(case // 3) % 3]
                flags = rng.randrange(256)
                model_type = (5, 0, 9, -1)[case % 4]
                matrix = [bits(rng.uniform(-4, 4)) for _ in range(9)] + [bits(rng.uniform(-100, 100)) for _ in range(3)]
                seat, boat_dummy = ([bits(rng.uniform(-5, 5)) for _ in range(3)] for _ in range(2))
                model_index = (0, 1, -1, -32768, 32767)[case % 5]
                if operation in (2, 6) or (operation == 4 and subtype == 903):
                    present = 1
                if operation == 7 and has_inner and inner_type != 203:
                    present = 1
                if operation == 7 and case < 256:
                    present, player, has_inner, inner_type, subtype = 1, 0, 1, 900, 903
                    matrix = list(map(bits, [1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]))
                    seat = boat_dummy = [0, 0, 0]
                    old_point = [(0, 0x3E4CCCCC, 0x3E4CCCCD, 0x3E4CCCCE, 0xBE4CCCCD, 0x7FC12345, bits(1), bits(.1))[case % 8], 0, 0]
                inputs = [operation, present, parent, sub, achieved, start, *initial, success, subtype, now,
                          player, fire, has_inner, inner_type, *old_point, radius, slow, flags, model_type,
                          *matrix, *seat, *boat_dummy, model_index]
                assert len(inputs) == 42
                o.zero(S, 0x9000)
                o.write(VEH + 0x36, '<B', 2)
                o.write(VEH + 0x14, '<I', MATRIX)
                o.write(VEH + 0x22, '<h', model_index)
                o.write(VEH + 0x490, '<I', NODES if fire else 0)
                o.write(0xA9B0C8 + model_index * 4, '<I', MODEL)
                o.write(MODEL + 0x3C, '<i', model_type)
                o.write(MODEL + 0x5C, '<I', DUMMIES)
                o.write(DUMMIES, '<3I', *boat_dummy)
                o.write(DUMMIES + 0x30, '<3I', *seat)
                for i in range(4):
                    o.write(MATRIX + i * 16, '<4I', *matrix[i * 3:i * 3 + 3], 0)
                o.write(PED + 0x14, '<I', MATRIX)
                o.write(PED + 0x558, '<f', 0.0)
                o.write(PED + 0x598, '<I', 0 if player else 7)
                o.write(0xB73458 + 0x10E, '<h', 1)  # disabled controls; fire still takes priority
                o.write(SUB, '<I', VT)
                o.write(SUB + 8, '<Ii', INNER if has_inner else 0, subtype)
                o.write(SUB + 0x10, '<5I', *old_point, radius, slow)
                o.write(SUB + 0x24, '<B', flags)
                o.write(INNER, '<Ii', VT + 0x100, inner_type)
                for i in range(20):
                    o.write(NODES + i * 8, '<II', NODES + (i + 1) * 8 if i < 19 else 0, 0)
                o.write(0xBA1768, '<I', NODES)
                o.write(0xB7CB84, '<I', now)
                defined, allocated_type = False, -1
                events.clear()
                raw = o.call(0x649090, VEH if present else 0, this=S)
                assert raw == S
                if operation != 0:
                    o.write(S + 4, '<II', PED if parent else 0, SUB if sub else 0)
                    o.write(S + 0xC, '<3I', *initial)
                    o.write(S + 0x1C, '<B', achieved)
                    o.write(S + 0x20, '<I', start)
                    defined = True
                    events.clear()
                if operation == 0:
                    result = 0
                else:
                    args_call = (subtype,) if operation == 4 else ((PED,) if operation in (5, 6, 7) else ())
                    raw = o.call(address, *args_call, this=S)
                    result = 0 if operation in (1, 2) else ident(raw)
                cloned = snapshot(o, NEW, False) if operation == 3 and success else [0] * 9
                created = [0] * 10
                if allocated_type > 0 and success:
                    vtable = o.read(NEW, '<I')[0]
                    assert o.call(o.read(vtable + 0x10, '<I')[0], this=NEW) == allocated_type
                    if allocated_type == 903:
                        created = [903, *o.read(NEW + 0x10, '<3I'), o.read(NEW + 0xC, '<i')[0],
                                   *o.read(NEW + 0x1C, '<2I'), 0, 0, o.read(NEW + 0x24, '<B')[0]]
                    else:
                        assert o.read(NEW + 0x18, '<2B') == (0, 0)
                        created = [203, 0, 0, 0, 0, 0, 0, o.read(NEW + 8, '<i')[0], o.read(NEW + 0x1C, '<I')[0], 0]
                fixture.emit('C', *inputs, result, *snapshot(o, S, defined), *cloned, *go_state(o), *created, len(events), *events)
    assert all(counts.get((kind, result), 0) for kind in (0, 203, 903) for result in (0, 1))
    print(f'boat steering approach: 4096 cases, 8 operations; allocation paths {sorted(counts.items())}')


if __name__ == '__main__':
    main()

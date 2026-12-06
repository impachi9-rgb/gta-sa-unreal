"""Ten FollowPatrolRoute operations from hash-pinned GTA SA 1.0 US, x87 PC=24.

Only task/route allocation, route release and synthetic child virtual methods are services.
Route copy/reversal, vector Normalise, child constructors (including animation lookup over an
empty synthetic registry), and complex base destruction execute unchanged. UC hooks observe
constructor arguments without replacing them. Fixtures stay in the build tree.
"""
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

S = ExeOracle.DATA
ROUTE, SOURCE, NEW, NEW_ROUTE, PED, MATRIX, SUB, VT, CODE, NODE_ROUTE = [S + i * 0x1000 for i in range(1, 11)]
FUNCTIONS = (0x674930, 0x6709F0, 0x674BB0, 0x670A60, 0x66BA90,
             0x670A70, 0x670B00, 0x670D80, 0x670E20, 0x66BB00)
TYPES = (200, 401, 900, 903, 906, 1302, 999)


def ident(p):
    return {0: 0, NEW: 1, SUB: 2, S: 3, PED: 4}[p]


def string(o, p, length):
    data = bytes(o.uc.mem_read(p, length)).split(b'\0', 1)[0]
    return list(data) + [0] * (length - len(data))


def route_state(o, p, defined):
    result = [o.read(p, '<i')[0]]
    for i in range(8):
        result += ([*o.read(p + 0x144 + i * 12, '<3I'),
                    *string(o, p + 4 + i * 40, 24), *string(o, p + 28 + i * 40, 16)]
                   if i < defined else [0] * 43)
    return result


def snapshot(o, p, defined, abort_defined, destroyed=False):
    parent, sub = o.read(p + 4, '<II')
    result = [ident(parent), ident(sub), *o.read(p + 12, '<4h'), *o.read(p + 20, '<2I'),
              o.read(p + 32, '<I')[0], int(abort_defined)]
    result += list(o.read(p + 36, '<3I')) if abort_defined else [0] * 3
    route = o.read(p + 28, '<I')[0]
    result += [int(bool(route) and not destroyed)]
    result += route_state(o, route, defined) if route and not destroyed else [0] * 345
    return result


def main():
    args = oracle_arguments(__doc__, seed=307)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []
    operation, success, subtype = 0, 0, 0
    abort_result = 0
    allocations = {}

    def allocation(machine, arg):
        size = arg(0)
        if operation == 2:
            assert size == 48
            events.extend((2, success))
        else:
            assert size in (8, 0x30, 0x64, 0x28, 0x60)
            events.extend((6, size, success))
            allocations[size, success] = allocations.get((size, success), 0) + 1
            if success and size == 8:
                events.extend((7, 200, *([0] * 10), -1, 0, *([0] * 40)))
        o.zero(NEW, 0x100)
        return NEW if success else 0

    def allocate_route(machine, arg):
        assert arg(0) == 0x1A4
        events.append(1)
        o.zero(NEW_ROUTE, 0x1A4)
        return NEW_ROUTE

    def release_route(machine, arg):
        assert arg(0) == ROUTE
        events.append(3)

    def destroy_child(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == SUB and arg(0) == 1
        events.extend((4, 2))

    def abort_child(machine, arg):
        assert machine.uc.reg_read(UC_X86_REG_ECX) == SUB and arg(0) == PED
        events.extend((5, arg(1), ident(arg(2)), o.read(ROUTE, '<i')[0],
                       o.read(S + 18, '<h')[0], o.read(S + 32, '<I')[0],
                       *o.read(S + 36, '<3I')))
        return abort_result

    o.service(0x61A5A0, allocation)
    o.service(0x41B810, allocate_route)
    o.service(0x41B820, release_route)
    o.service(0x41B7C0, lambda m, a: NODE_ROUTE)
    o.service(0x41B860, lambda m, a: NODE_ROUTE + 0x100)
    o.service(CODE, destroy_child, pop=4)
    o.service(CODE + 0x20, abort_child, pop=12)
    o.uc.mem_write(CODE + 0x40, b'\x8b\x41\x0c\xc3')  # synthetic child GetTaskType
    o.write(VT, '<I', CODE)
    o.write(VT + 0x10, '<I', CODE + 0x40)
    o.write(VT + 0x18, '<I', CODE + 0x20)

    def constructor(uc, address, size, user):
        assert uc.reg_read(UC_X86_REG_ECX) == NEW
        sp = uc.reg_read(UC_X86_REG_ESP)
        a = lambda i: o.read(sp + 4 + i * 4, '<I')[0]
        typ = {0x667CD0: 900, 0x668120: 903, 0x66EA30: 906, 0x61A990: 401}[address]
        values = [typ, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, *([0] * 40)]
        if typ == 401:
            values[8:11] = [a(2), a(3), a(4)]
            values[13:] = string(o, a(0), 24) + string(o, a(1), 16)
            assert [a(i) for i in range(5, 9)] == [0] * 4
        else:
            values[1:6] = [a(0), *o.read(a(1), '<3I'), a(2)]
            if typ == 900:
                assert a(3) == a(4) == 0
            elif typ == 903:
                values[6] = a(3)
                assert a(4) == a(5) == 0
            else:
                values[6:8] = [a(3), a(4)]
                values[11:13] = [a(6), a(7)]
                assert a(5) == 0
        events.extend((7, *values))

    for address in (0x667CD0, 0x668120, 0x66EA30, 0x61A990):
        o.uc.hook_add(UC_HOOK_CODE, constructor, begin=address, end=address)

    with Fixture(args.fixture) as fixture:
        for operation, address in enumerate(FUNCTIONS):
            for case in range(384):
                count = case % 9
                mode = (0, 1, 2, 3, -1, 4, 32767, -32768)[(case // 9) % 8]
                traversal = (0, 1, -1, 32767, -32768)[case % 5]
                move = (0, 1, 4, 6, 32767, -32768)[case % 6]
                progress = rng.randrange(max(count, 1))
                if operation == 5:
                    progress = (-32768, -1, 0, count - 1, count, count + 1, 32767)[(case // 5) % 7]
                subtype = TYPES[(case // 9) % len(TYPES)]
                if operation == 6 and subtype == 906 and case % 3 == 0:
                    progress = count
                flags = (rng.getrandbits(32) & ~3) | (case % 4)
                radius = bits((0.0, .5, 1.25, -0.0)[case % 4])
                slow = bits((0.0, 5.0, 9.5, -0.0)[case % 4])
                success, abort_result = (case // 3) % 2, (case // 2) % 2
                priority = (0, 1, 2, -1, 0x7FFFFFFF)[case % 5]
                parent, sub = (0, 4)[case % 2], (0, 2)[(case // 2) % 2]
                if operation in (4, 7): sub = 2
                route_present = 0 if operation == 1 and case % 3 == 0 else 1
                position = [bits(rng.uniform(-12, 12)) for _ in range(3)]
                aborted = [bits(rng.uniform(-20, 20)) for _ in range(3)]
                points = []
                o.zero(S, 0x100)
                o.zero(ROUTE, 0x1A4)
                for i in range(8):
                    xyz = [bits(rng.uniform(-10, 10)) for _ in range(3)]
                    if case % 5 == 0: xyz = [bits(i * 2.0), 0, 0]
                    if case % 11 == 0: xyz = [0, 0, 0]
                    name = (f'a{i}_{case % 10}'.encode() if (case + i) % 3 else b'')
                    file = f'f{i}'.encode()
                    name = name + bytes(24 - len(name))
                    file = file + bytes(16 - len(file))
                    points += [*xyz, *name, *file]
                    o.write(ROUTE + 0x144 + 12 * i, '<3I', *xyz)
                    o.uc.mem_write(ROUTE + 4 + 40 * i, name + file)
                if case % 7 == 0:
                    position = points[:3]
                o.write(ROUTE, '<i', count)
                o.uc.mem_write(SOURCE, bytes(o.uc.mem_read(ROUTE, 0x1A4)))
                o.write(S, '<III4h2III3I', 0x870114,
                        {0: 0, 4: PED}[parent], {0: 0, 2: SUB}[sub], mode, traversal, move, progress,
                        radius, slow, ROUTE if route_present else 0, flags, *aborted)
                o.zero(PED, 0x100)
                o.write(PED + 4, '<3I', *position)
                if case % 2:
                    o.write(PED + 0x14, '<I', MATRIX)
                    o.write(MATRIX + 0x30, '<3I', *position)
                o.zero(SUB, 0x100)
                o.write(SUB, '<I', VT)
                o.write(SUB + 12, '<I', subtype)
                # Original animation-name lookup sees an empty synthetic registry.
                o.write(0xB4EA30, '<I', 0)
                events.clear()
                inputs = [operation, count, mode, traversal, move, progress, flags, radius, slow,
                          success, abort_result, priority & 0xFFFFFFFF, parent, sub, route_present,
                          subtype, case % 2, *position, *aborted, *points]
                argv = {0: (move & 0xFFFFFFFF, SOURCE, mode & 0xFFFFFFFF, radius, slow),
                        4: (PED, priority & 0xFFFFFFFF, PED if case % 2 else 0),
                        6: (subtype,), 7: (PED,), 8: (PED,), 9: (PED,)}.get(operation, ())
                try:
                    result = o.call(address, *argv, this=S)
                except Exception as error:
                    raise RuntimeError(f'operation {operation}, case {case}') from error
                result = result if operation in (3, 4, 5) else ident(result) if operation != 1 else 0
                output = [result, *snapshot(o, S, count, operation != 0, operation == 1)]
                if operation == 2 and success:
                    # Alter the source after cloning, before reading the independent copy.
                    o.write(ROUTE + 0x144, '<I', bits(12345.0))
                    o.uc.mem_write(ROUTE + 4, b'Z')
                    output += snapshot(o, NEW, count, False)
                output += [len(events), *events]
                fixture.emit('C', *inputs, *output)
    assert all(allocations.get((size, ok), 0) for size in (8, 0x30, 0x64, 0x28, 0x60) for ok in (0, 1))
    print('patrol_route_following: 3840 cases, all five child allocations covered with success/failure')


if __name__ == '__main__':
    main()

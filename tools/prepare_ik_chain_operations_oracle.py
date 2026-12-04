"""Remaining IKChain operations. Only allocation/deallocation services are replaced.

RenderWare builds its own sqrt tables; BoneNode accessors and pool operations run unchanged.
"""
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments, s32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP

C = ExeOracle.DATA
ARRAY, NODES, OUT = C + 0x1000, C + 0x10000, C + 0x20000
ENGINE, MALLOC, TABLES = C + 0x40000, C + 0x50000, C + 0x60000
BONES, HEADER = 0xC10820, 0xC10820 + 128 * 152


def main():
    args = oracle_arguments(__doc__, seed=203)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    top = [TABLES]

    def allocate(oracle, arg):
        address = top[0]
        top[0] += arg(0)
        assert top[0] < C + ExeOracle.DATA_SIZE
        return address

    o.service(MALLOC, allocate)
    o.write(0xC97B24, '<I', ENGINE)
    o.write(ENGINE + 0x134, '<I', MALLOC)
    o.call(0x7EDE90, ENGINE, 0x200, 0, count=2_000_000)
    returning, trace = [False], []

    def bone_id(pointer):
        return -1 if not pointer else (pointer - BONES) // 152

    def pool():
        first, last, available = o.read(HEADER, '<IIi')
        state = [bone_id(first), bone_id(last), available]
        for i in range(128):
            state.extend(bone_id(p) for p in o.read(BONES + i * 152, '<II'))
        return state

    def observe_return(uc, address, size, data):
        if returning[0]:
            pointer = o.read(uc.reg_read(UC_X86_REG_ESP) + 4, '<I')[0]
            trace.extend([bone_id(pointer), o.read(C + 12, '<i')[0], o.read(HEADER + 8, '<i')[0]])

    def release(oracle, arg):
        assert arg(0) == oracle.read(C + 16, '<I')[0]
        assert oracle.read(HEADER + 8, '<i')[0] == 128

    o.uc.hook_add(UC_HOOK_CODE, observe_return, begin=0x617470, end=0x617470)
    o.service(0x8213AE, release)

    def node_state(i):
        return [o.read(NODES + i * 256 + 8, '<i')[0],
                *o.read(NODES + i * 256 + 0x7C, '<6I'), o.read(NODES + i * 256 + 0x94, '<I')[0]]

    def controls():
        return [o.read(C + 24, '<I')[0], o.read(C + 52, '<i')[0],
                *o.read(C + 56, '<3I'), o.read(C + 0x56, '<B')[0]]

    with Fixture(args.fixture) as f:
        for case in range(2048):
            n = 1 + case % 8
            tags = [rng.choice([-1, 0, 1, 8, 100, 65536, -2147483648, 2147483647]) for _ in range(n)]
            query = tags[case % n] if case % 3 else 1234567
            tag = rng.choice(tags)
            axis = rng.choice([-2147483648, -1, 0, 1, 2, 3, 2147483647])
            alias, priority = case % 2, case % 256
            params = [rng.getrandbits(32), rng.randrange(-2147483648, 2147483648),
                      *[rng.getrandbits(32) for _ in range(8)]]
            o.zero(C, 0x58)
            o.write(C + 12, '<iI', n, ARRAY)
            o.write(C + 0x56, '<B', priority)
            for i in range(n):
                o.write(ARRAY + 4 * i, '<I', NODES + i * 256)
                o.write(NODES + i * 256 + 8, '<i', tags[i])
                o.write(NODES + i * 256 + 0x7C, '<6I', *[bits(rng.uniform(-100, 100)) for _ in range(6)])
                o.write(NODES + i * 256 + 0x94, '<I', bits(rng.uniform(-4, 4)))
            before = sum((node_state(i) for i in range(n)), [])
            o.call(0x617C10, params[0], this=C)
            o.call(0x617C20, params[1], this=C)
            o.call(0x617C30, *params[2:5], this=C)
            got_priority = s32(o.call(0x617C50, this=C))
            found = o.call(0x617C60, query, this=C)
            found = -1 if not found else (found - NODES) // 256
            o.write(OUT, '<2I', *params[8:10])
            o.call(0x618590, tag, axis, OUT, OUT if alias else OUT + 4, this=C)
            limits = o.read(OUT, '<2I')
            speed = o.call_float(0x618630, tag, this=C)
            o.call(0x6185E0, tag, axis, params[5], params[6], this=C)
            o.call(0x618680, tag, params[7], this=C)
            f.emit('S', n, query, tag, axis, alias, priority, *params, *before,
                   got_priority, found, *limits, speed, *controls(),
                   *sum((node_state(i) for i in range(n)), []))

        for case in range(2048):
            if case < 64:
                position = [0, 0, 0]
                target = [bits(v) for v in ([3, 4, 0], [2e-23] * 3, [1e20] * 3, [0, 0, 0])[case % 4]]
            else:
                position = [bits(rng.uniform(-1e5, 1e5)) for _ in range(3)]
                target = [bits(rng.uniform(-1e5, 1e5)) for _ in range(3)]
            blend = [0x3F7AE148, 0x3F7AE147, 0x3F7AE149, bits(1), 0x7FC12345, rng.getrandbits(32)][case % 6]
            effector = [bits(rng.uniform(-20, 20)) for _ in range(3)]
            o.write(C + 12, '<iI', 1, ARRAY)
            o.write(ARRAY, '<I', NODES)
            o.write(NODES + 0x6C, '<3I', *position)
            o.write(C + 0x48, '<3I', *target)
            o.write(C + 0x20, '<3I', *effector)
            o.write(C + 24, '<I', blend)
            o.call(0x617F30, bits(1), OUT, this=C)
            length = o.read(OUT, '<I')[0]
            distance_range = (length + (case % 3) - 1) & 0xFFFFFFFF if case % 2 else rng.getrandbits(32)
            present, initial = (case // 2) % 2, rng.getrandbits(32)
            o.write(OUT, '<I', initial)
            result = o.call(0x617F30, distance_range, OUT if present else 0, this=C) & 255
            f.emit('T', *position, *target, blend, distance_range, present, initial, *effector,
                   result, o.read(OUT, '<I')[0])

        for case in range(40):
            n = (0, 1, 2, 7, 16, 32, 64, 128)[case % 8]
            o.zero(BONES, 128 * 152 + 12)
            o.call(0x6173F0, this=BONES)
            pointers = [o.call(0x617460, this=BONES) for _ in range(n)]
            rng.shuffle(pointers)
            o.write(C + 12, '<iI', n, ARRAY if n or case % 2 else 0)
            for i, p in enumerate(pointers):
                o.write(ARRAY + i * 4, '<I', p)
            before = pool()
            trace.clear()
            returning[0] = True
            o.call(0x617870, this=C)
            returning[0] = False
            f.emit('X', n, *[bone_id(p) for p in pointers], *before,
                   int(o.read(C + 16, '<I')[0] == 0), *pool(), len(trace), *trace)
    print('IK chain operations oracle: 4136 cases (2048 setters/queries, 2048 target, 40 exit), 11 functions')


if __name__ == '__main__':
    main()

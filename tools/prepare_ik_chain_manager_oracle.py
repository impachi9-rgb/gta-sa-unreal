"""IKChainManager_c completion, from tools/new_oracle.py's shared scaffold.

Only array deallocation and rendering visibility are services. All list, bone,
ped-alive, vector and task-slot helpers execute their original instructions.
"""
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESI

MANAGER = ExeOracle.DATA
ARRAYS = MANAGER + 0x4000
PED, RW, MATRIX, CAMERA_MATRIX = (MANAGER + x for x in (0x10000, 0x11000, 0x12000, 0x13000))
INTEL, IK_TASK, LOOK_TASK, OUT = (MANAGER + x for x in (0x14000, 0x15000, 0x16000, 0x17000))
BONES, BONE_HEADER = 0xC10820, 0xC10820 + 128 * 152
INIT, EXIT, RESET, OFFSET, ACCEPT = 0x6180A0, 0x6180D0, 0x618140, 0x618210, 0x618800


def chain(index):
    return 0 if index == -1 else MANAGER + index * 0x58


def chain_id(pointer):
    if pointer == 0:
        return -1
    index, remainder = divmod(pointer - MANAGER, 0x58)
    if remainder or not 0 <= index < 32:
        raise AssertionError('chain pointer outside manager')
    return index


def bone(index):
    return 0 if index == -1 else BONES + index * 152


def bone_id(pointer):
    if pointer == 0:
        return -1
    index, remainder = divmod(pointer - BONES, 152)
    if remainder or not 0 <= index < 128:
        raise AssertionError('bone pointer outside manager')
    return index


def list_header(o, address, index):
    first, last, count = o.read(address, '<IIi')
    return [index(first), index(last), count]


def pool_snapshot(o):
    state = list_header(o, MANAGER + 0xB00, chain_id) + list_header(o, MANAGER + 0xB0C, chain_id)
    for i in range(32):
        state.extend(chain_id(p) for p in o.read(chain(i), '<II'))
    for i in range(32):
        count, pointer = o.read(chain(i) + 0xC, '<iI')
        if pointer not in (0, ARRAYS + i * 0x100):
            raise AssertionError('unknown node array')
        nodes = [bone_id(o.read(pointer + j * 4, '<I')[0])
                 if pointer and j < count else -1 for j in range(4)]
        state.extend([count, i + 1 if pointer else 0, int(pointer != 0), *nodes])
    assert len(state) == 294
    return state


def bone_snapshot(o):
    state = list_header(o, BONE_HEADER, bone_id)
    for i in range(128):
        state.extend(bone_id(p) for p in o.read(bone(i), '<II'))
    return state


def main():
    args = oracle_arguments(__doc__, seed=155)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    released, current, on_screen = [], [-1], [True]

    def observe_chain(uc, address, size, data):
        current[0] = chain_id(uc.reg_read(UC_X86_REG_ESI))

    def release(oracle, arg):
        i = current[0]
        pointer = oracle.read(chain(i) + 0x10, '<I')[0]
        if arg(0) != pointer:
            raise AssertionError('free did not receive the current array')
        count = oracle.read(chain(i) + 0xC, '<i')[0]
        released.extend([i, i + 1 if pointer else 0,
                         *list_header(oracle, MANAGER + 0xB00, chain_id),
                         *list_header(oracle, MANAGER + 0xB0C, chain_id),
                         *list_header(oracle, BONE_HEADER, bone_id), count, int(pointer != 0)])

    o.uc.hook_add(UC_HOOK_CODE, observe_chain, begin=0x6180E3, end=0x6180E3)
    o.service(0x8213AE, release)  # operator delete[], cdecl; observe before pointer clear
    o.service(0x534540, lambda oracle, arg: int(on_screen[0]))  # rendering visibility

    with Fixture(args.fixture) as f:
        for case in range(96):
            op = case % 3
            o.zero(MANAGER, 0xB18)
            o.zero(BONES, 128 * 152 + 12)
            o.call(0x6173F0, this=BONES)
            for i in range(32):
                o.write(chain(i), '<II', chain(rng.randrange(-1, 32)), chain(rng.randrange(-1, 32)))
                o.write(chain(i) + 0xC, '<iI', rng.choice((-1, 0, 1, 4)), 0)
            if op != 0:
                o.call(INIT, this=MANAGER)
                count = (0, 1, 2, 7, 16, 32)[(case // 3) % 6]
                borrowed = [chain_id(o.call(0x4A8E70, this=MANAGER + 0xB0C)) for _ in range(count)]
                rng.shuffle(borrowed)
                for i in borrowed:
                    o.call(0x4A8DF0, chain(i), this=MANAGER + 0xB00)
                    size = 4 if count == 32 and case % 2 else rng.choice((-1, 0, 1, 2, 4))
                    pointer = ARRAYS + i * 0x100 if size > 0 or rng.randrange(2) else 0
                    o.write(chain(i) + 0xC, '<iI', size, pointer)
                    for j in range(max(0, size)):
                        node = o.call(0x617460, this=BONES)
                        if not node:
                            raise AssertionError('generated scene exhausted the bone pool')
                        o.write(pointer + j * 4, '<I', node)
            before = pool_snapshot(o) + bone_snapshot(o)
            released.clear()
            result = o.call((INIT, EXIT, RESET)[op], this=MANAGER)
            result = result & 0xFF if op == 0 else -1
            f.emit('P', op, *before, result, *pool_snapshot(o), *bone_snapshot(o), len(released), *released)

        edges = [0, 0x80000000, bits(1), bits(-1), bits(20), bits(-20), bits(999),
                 bits(998.9999389648438), bits(999.0000610351562), 0x7F800000, 0xFF800000,
                 0x7FC12345, bits(1e20), bits(-1e30), 0x7F7FFFFF, 1]

        def accept_case(rw, alive, screen, mode, ped_matrix, camera_matrix, distance, position, camera):
            o.zero(PED, 0x600)
            o.zero(RW, 0x40)
            o.write(PED + 0x18, '<I', RW if rw else 0)
            o.write(RW + 4, '<I', RW + 0x100)
            o.write(PED + 0x530, '<I', 0 if alive else rng.choice((54, 55)))
            o.write(PED + 0x14, '<I', MATRIX if ped_matrix else 0)
            o.write(MATRIX + 0x30 if ped_matrix else PED + 4, '<3I', *position)
            o.write(0xB6F03C, '<I', CAMERA_MATRIX if camera_matrix else 0)
            o.write(CAMERA_MATRIX + 0x30 if camera_matrix else 0xB6F02C, '<3I', *camera)
            o.write(0xB6F858, '<H', mode & 0xFFFF)
            on_screen[0] = screen
            result = o.call(ACCEPT, PED, distance, this=MANAGER) & 0xFF
            f.emit('A', rw, alive, screen, mode, ped_matrix, camera_matrix, distance, *position, *camera, result)

        for flags in range(8):
            for mode in (0, 7, 8):
                for distance in edges:
                    for matrix_flags in range(4):
                        accept_case(flags & 1, (flags >> 1) & 1, (flags >> 2) & 1, mode,
                                    matrix_flags & 1, (matrix_flags >> 1) & 1, distance,
                                    [rng.choice(edges) for _ in range(3)], [rng.choice(edges) for _ in range(3)])
        for x, distance in ((bits(20), bits(20)), (bits(20) - 1, bits(20)), (bits(20) + 1, bits(20)),
                            (bits(1e20), bits(-1e30)), (0x7FC12345, bits(20)), (bits(4000), bits(999))):
            accept_case(1, 1, 1, 0, 1, 1, distance, [x, 0, 0], [0, 0, 0])
        for _ in range(2000):
            accept_case(*[rng.randrange(2) for _ in range(3)], rng.choice((0, 7, 8, 65535)),
                        rng.randrange(2), rng.randrange(2), rng.getrandbits(32),
                        [rng.getrandbits(32) for _ in range(3)], [rng.getrandbits(32) for _ in range(3)])

        for case in range(256):
            secondary, look = case % 2, (case // 2) % 2
            position = [edges[(case + j) % len(edges)] if case < 64 else rng.getrandbits(32) for j in range(3)]
            initial = [rng.getrandbits(32) for _ in range(3)]
            o.zero(PED, 0x600)
            o.zero(INTEL, 0x100)
            o.zero(IK_TASK, 0x100)
            o.write(PED + 0x47C, '<I', INTEL)
            o.write(INTEL + 0x2C, '<I', IK_TASK if secondary else 0)
            o.write(IK_TASK + 8, '<I', LOOK_TASK if look else 0)
            o.write(LOOK_TASK + 0x30, '<3I', *position)
            o.write(OUT, '<3I', *initial)
            o.call(OFFSET, PED, OUT, this=MANAGER)
            f.emit('O', secondary, look, *position, *initial, *o.read(OUT, '<3I'))
        print(f'IK chain manager oracle: {f.counts}; 5 functions, only allocation/rendering substituted')


if __name__ == '__main__':
    main()

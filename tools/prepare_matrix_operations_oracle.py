"""Six remaining CMatrix operations, original instructions with x87 PC=24.

Only RwMatrixDestroy is a service. Original UpdateRwMatrix and RwMatrixUpdate run.
"""
import math
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments

DEST = ExeOracle.DATA
SOURCE, OLD = DEST + 0x1000, DEST + 0x2000
ADDRESSES = (0x59B1E0, 0x59B460, 0x59B7E0, 0x59BB60, 0x59BBB0, 0x59BD10)


def identity(pointer):
    return {0: 0, DEST: 31, SOURCE: 23, OLD: 17}[pointer]


def main():
    args = oracle_arguments(__doc__, seed=138)
    oracle = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events = []

    def destroy(o, arg):
        pointer = arg(0)
        attached, owner = o.read(DEST + 64, '<II')
        events.extend([identity(pointer), identity(attached), owner, *o.read(DEST, '<16I')])

    oracle.service(0x7F2A20, destroy)
    special = [0, 0x80000000, 1, 0x80000001, bits(1), bits(-1),
               0x00800000, 0x80800000, 0x7F7FFFFF, 0xFF7FFFFF]
    angles = [0., -0., 1., -1., math.pi, -math.pi, math.pi / 2, -math.pi / 2]

    def finite(case):
        if case < 100:
            return rng.choice(special)
        return rng.getrandbits(1) << 31 | rng.randrange(255) << 23 | rng.getrandbits(23)

    with Fixture(args.fixture) as fixture:
        for op, address in enumerate(ADDRESSES):
            for case in range(1024):
                alias = case % 2
                present = 1 if op == 3 else (case // 2) % 2
                owner = (0, 1, 2, 0xFFFFFFFF)[(case // 4) % 4]
                new_owner = (0, 1, 2, 255, 256, 257, 0xFFFFFFFF)[case % 7]
                initial = [rng.getrandbits(32) for _ in range(16)]
                source = [rng.getrandbits(32) for _ in range(16)]
                parameters = [finite(case) for _ in range(3)]
                if op < 3:
                    for i in range(16):
                        if i % 4 != 3:
                            initial[i] = finite(case)
                if op < 2:
                    parameters = [bits(angles[(case + i) % len(angles)]) if case < 32
                                  else bits(rng.uniform(-math.pi, math.pi)) for i in range(3)]
                oracle.write(DEST, '<16I', *initial)
                oracle.write(SOURCE, '<16I', *source)
                other = DEST if alias else SOURCE
                attached = (other if op in (3, 4) else OLD) if present else 0
                oracle.write(DEST + 64, '<II', attached, owner)
                events.clear()
                call_args = parameters[:1] if op == 0 else parameters if op in (1, 2) else (
                    [other, new_owner] if op == 5 else [])
                oracle.call(address, *call_args, this=DEST)
                attached, final_owner = oracle.read(DEST + 64, '<II')
                fixture.emit('M', op, alias, present, owner, new_owner, *parameters,
                             *initial, *source, *oracle.read(DEST, '<16I'),
                             *oracle.read(SOURCE, '<16I'), identity(attached), final_owner,
                             len(events), *events)
        print('matrix operations oracle: 6144 cases, 6 functions; only RwMatrixDestroy substituted')


if __name__ == '__main__':
    main()

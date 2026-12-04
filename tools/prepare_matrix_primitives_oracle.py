"""Run ten CMatrix primitives of the hash-pinned 1.0 US image, x87 PC=24.

Only RwMatrixDestroy is substituted: observe the resource and pre-clear state.
RwMatrixUpdate and the SetUnity trampoline execute their original instructions.
"""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

ADDRESSES = (0x59ACF0, 0x59AD20, 0x59AD70, 0x59ADD0, 0x59AE70,
             0x59AEA0, 0x59AED0, 0x59AF00, 0x59AF80, 0x59AFE0)
DEST, SOURCE = 0x5000000, 0x5001000


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    oracle.uc.mem_map(DEST, 0x2000)
    events = []

    def destroy(uc, _address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, resource = oracle.read(stack, '<II')
        assert resource == SOURCE
        attachment, owner = oracle.read(DEST + 64, '<II')
        events.extend((17, int(attachment != 0), owner))
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    oracle.uc.hook_add(UC_HOOK_CODE, destroy, begin=0x7F2A20, end=0x7F2A20)
    rng = random.Random(137)
    edges = [0, 0x80000000, 0x3F800000, 0xBF800000, 1, 0x7F7FFFFF,
             0x7F800000, 0xFF800000, 0x7FC12345, 0x7F812345]
    cases = 0
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii') as output:
        for operation, address in enumerate(ADDRESSES):
            for case in range(512):
                # Exercise self-copy, null/non-null resources, and non-boolean owners.
                alias, present = case % 2, (case // 2) % 2
                owner = (0, 1, 2, 0xFFFFFFFF)[(case // 4) % 4]
                initial = [rng.getrandbits(32) for _ in range(16)]
                source = [rng.getrandbits(32) for _ in range(16)]
                parameters = [edges[(case + i) % len(edges)] if case < 40
                              else rng.getrandbits(32) for i in range(3)]
                if operation == 9:
                    angle = [0.0, -0.0, 1.0, -1.0, 3.141592653589793,
                             -3.141592653589793][case] if case < 6 else rng.uniform(-3.141592653589793, 3.141592653589793)
                    parameters[0] = bits(angle)
                oracle.write(DEST, '<16I', *initial)
                oracle.write(DEST + 64, '<II', SOURCE if present else 0, owner)
                oracle.write(SOURCE, '<16I', *source)
                events.clear()
                other = DEST if alias else SOURCE
                call_args = (other,) if operation in (1, 2, 3) else (
                    tuple(parameters[:1]) if operation in (6, 9) else
                    tuple(parameters) if operation in (7, 8) else ())
                oracle.call(address, *call_args, this=DEST)
                attachment, final_owner = oracle.read(DEST + 64, '<II')
                row = [operation, alias, present, owner, *parameters, *initial, *source,
                       *oracle.read(DEST, '<16I'), *oracle.read(SOURCE, '<16I'),
                       int(attachment != 0), final_owner, len(events), *events]
                output.write(' '.join(map(str, row)) + '\n')
                cases += 1
    print(f'matrix primitives oracle: {cases} cases, 10 functions, x87 control word 0x7F; '
          'only resource destruction substituted')


if __name__ == '__main__':
    main()

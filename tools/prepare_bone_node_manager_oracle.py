"""Execute all eight bone node manager functions without substituting callees."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX

ADDRESSES = (0x617330, 0x617390, 0x6173F0, 0x617420,
             0x617430, 0x617460, 0x617470, 0x617480)
CAPACITY = 128


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)  # Normal-path CRT/element SEH uses FS:[0].
    manager = 0x5000000
    o.uc.mem_map(manager, 0x10000)
    rng = random.Random(290)
    events = []
    calls = 0

    def pointer(index):
        return 0 if index == -1 else manager + index * 152

    def handle(address):
        if address == 0:
            return -1
        assert manager <= address < manager + CAPACITY * 152 and (address - manager) % 152 == 0
        return (address - manager) // 152

    def snapshot():
        first, last, count = o.read(manager + CAPACITY * 152, "<IIi")
        result = [handle(first), handle(last), count]
        for node in range(CAPACITY):
            result.extend(handle(p) for p in o.read(pointer(node), "<II"))
        return result

    def payload():
        return b"".join(bytes(o.uc.mem_read(pointer(node) + 8, 144)) for node in range(CAPACITY))

    def observe(uc, address, _size, _user):
        node = handle(uc.reg_read(UC_X86_REG_ECX))
        events.extend((0 if address == 0x616B30 else 1, node, *snapshot()))

    for address in (0x616B30, 0x616B80):
        o.uc.hook_add(UC_HOOK_CODE, observe, begin=address, end=address)

    with args.output.open("w", encoding="ascii") as output:
        for case in range(32):
            # Arbitrary valid handle values reveal exactly what ctor/Exit leave untouched.
            initial = [rng.randrange(-1, CAPACITY), rng.randrange(-1, CAPACITY), rng.randrange(129)]
            initial += [rng.randrange(-1, CAPACITY) for _ in range(CAPACITY * 2)]
            o.write(manager + CAPACITY * 152, "<IIi", pointer(initial[0]), pointer(initial[1]), initial[2])
            for node in range(CAPACITY):
                o.uc.mem_write(pointer(node), rng.randbytes(152))
                o.write(pointer(node), "<II", *map(pointer, initial[3 + node * 2:5 + node * 2]))
            row = [*initial]
            steps = []
            borrowed = []
            operations = 0

            def run(operation, argument=0):
                nonlocal calls, operations
                events.clear()
                before_payload = payload()
                if operation == 6:
                    result = o.call(ADDRESSES[operation], pointer(argument), this=manager)
                else:
                    result = o.call(ADDRESSES[operation], this=manager)
                if operation == 0:
                    assert result == manager
                else:
                    assert payload() == before_payload, "manager operation changed element payload"
                if operation == 2:
                    result &= 0xFF
                elif operation == 5:
                    result = handle(result)
                    if result != -1:
                        borrowed.append(result)
                elif operation != 7:
                    result = -1
                count = o.call(ADDRESSES[7], this=manager)
                steps.extend((operation, argument, result, count, *snapshot(), len(events), *events))
                calls += 1
                operations += 1

            run(0)
            run(7)
            run(5)  # Empty even before Init.
            run(3)
            run(2)
            for _ in range(CAPACITY + 2):
                run(5)  # Both the singleton and exhausted cases.
            rng.shuffle(borrowed)
            for _ in range(case * 4 % 129):
                run(6, borrowed.pop())
            run(4)
            borrowed.clear()
            for step in range(192):
                if step == 96:
                    run(3)
                    run(7)
                    run(5)
                    run(2)
                    borrowed.clear()
                if borrowed and rng.randrange(3) == 0:
                    run(6, borrowed.pop(rng.randrange(len(borrowed))))
                else:
                    run(5)
                if step % 17 == 0:
                    run(7)
            run(3)
            run(3)
            run(2)
            borrowed.clear()
            for _ in range(case * 4):
                run(5)
            run(1)  # Destructor leaves header and links as they were.
            output.write(" ".join(map(str, [*row, operations, *steps])) + "\n")
    print(f"bone node manager oracle: 8 functions, 32 histories, {calls} operations; "
          "all callees unchanged, observation hooks only")


if __name__ == "__main__":
    main()

"""Execute matrix list operations, including their original CRT array iterators."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

ADDRESSES = (0x54F0D0, 0x54E9D0, 0x54EA10, 0x54EA60, 0x54EA90,
             0x54EAD0, 0x54EB10, 0x54EB30, 0x54EB50, 0x54E990)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)  # FS:[0], used by the original normal-path CRT SEH prologues.
    pool, block = 0x5000000, 0x5010000
    o.uc.mem_map(pool, 0x20000)
    rng = random.Random(283)
    capacity = 0
    null_allocation = False
    events = []
    calls = 0

    def pointer(handle):
        return pool + handle * 84 if handle < 6 else block + 4 + (handle - 6) * 84

    def handle(address):
        if pool <= address < pool + 504 and (address - pool) % 84 == 0:
            return (address - pool) // 84
        assert block + 4 <= address < block + 4 + capacity * 84 and (address - block - 4) % 84 == 0
        return 6 + (address - block - 4) // 84

    def snapshot():
        resource, = o.read(pool + 504, "<I")
        assert resource in (0, block + 4)
        result = [int(resource != 0)]
        for node in range(capacity + 6):
            result.extend(handle(p) for p in o.read(pointer(node) + 76, "<II"))
        return result

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, argument = o.read(stack, "<II")
        if address == 0x82119A:
            assert argument == capacity * 84 + 4
            events.extend((0, capacity, *snapshot()))
            uc.reg_write(UC_X86_REG_EAX, 0 if null_allocation else block)
        else:
            assert argument == block
            events.extend((3, 1, *snapshot()))
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def lifecycle(uc, address, _size, _user):
        from unicorn.x86_const import UC_X86_REG_ECX
        node = handle(uc.reg_read(UC_X86_REG_ECX))
        events.extend((1 if address == 0x54F0C0 else 2, node, *snapshot()))

    for address in (0x82119A, 0x8214BD):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    for address in (0x54F0C0, 0x59ACD0):
        o.uc.hook_add(UC_HOOK_CODE, lifecycle, begin=address, end=address)

    with args.output.open("w", encoding="ascii") as output:
        for case in range(128):
            capacity = case % 33
            null_allocation = capacity == 0 and case % 2 == 0
            o.write(pool + 504, "<I", 0)
            initial = [rng.randrange(capacity + 6) for _ in range((capacity + 6) * 2)]
            for node in range(capacity + 6):
                o.write(pointer(node) + 76, "<II", *map(pointer, initial[node * 2:node * 2 + 2]))
                # Matrix payload is opaque to the list. Its real ctor/dtor still run.
                o.write(pointer(node) + 64, "<II", 0, 0)
            operations = [(0, 0)]
            operations += [(1 + index % 2, 0) for index in range(capacity + 2)]
            if capacity:
                operations += [(3 + index % 3, 6 + rng.randrange(capacity)) for index in range(96)]
                operations += [(5, 6 + index) for index in range(capacity)]
                operations += [(2, 0) for _ in range(capacity + 1)]
            operations += [(6, 0), (7, 0), (8, 0), (9, 0), (9, 0), (0, 0), (9, 0)]
            row = [capacity, int(null_allocation), *initial, len(operations)]
            for operation, argument in operations:
                events.clear()
                if operation == 0:
                    result = o.call(ADDRESSES[operation], capacity, this=pool)
                elif operation in (3, 4, 5):
                    result = o.call(ADDRESSES[operation], pointer(argument), this=pool)
                else:
                    result = o.call(ADDRESSES[operation], this=pool)
                if operation in (1, 2):
                    result = -1 if result == 0 else handle(result)
                elif operation not in (6, 7, 8):
                    result = -1  # void functions' EAX is not a return contract.
                counts = [-1] * 3 if operation == 9 else [
                    o.call(address, this=pool) for address in (0x54EB30, 0x54EB50, 0x54EB10)]
                row.extend((operation, argument, result, *counts, *snapshot(), len(events), *events))
                calls += 1
            output.write(" ".join(map(str, row)) + "\n")
    print(f"matrix link lists oracle: 10 functions, 128 histories, {calls} operations; "
          "original CRT constructors/destructors, allocation/free hooks only")


if __name__ == "__main__":
    main()

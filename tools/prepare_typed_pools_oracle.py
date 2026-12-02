"""Run typed pool allocators, lookups and the protected IPL-pool constructor."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

ALLOCATORS = ((0x403FA0, 56), (0x40FB80, 48), (0x532630, 56), (0x536D10, 20),
              (0x4B5570, 68), (0x41B710, 36), (0x5A1C20, 412), (0x41B660, 420),
              (0x5EA9F0, 196), (0x605EC0, 660), (0x5E45E0, 1988), (0x41B5B0, 100))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    pool, slots, objects = 0x5000000, 0x5001000, 0x5010000
    new_objects, new_flags = 0x5030000, 0x5002000
    o.uc.mem_map(pool, 0x40000)
    rng = random.Random(255)
    events = []
    allocation = capacity = 0
    objects_null = flags_null = False
    allocation_calls = 0

    def resource(pointer):
        return {0: 0, objects: 11, slots: 12, new_objects: 21, new_flags: 22}[pointer]

    def header():
        obj, flags, size, cursor = o.read(pool, "<IIii")
        return [resource(obj), resource(flags), size, cursor, o.read(pool + 16, "<B")[0]]

    def allocate(uc, _address, _size, _user):
        nonlocal allocation
        allocation += 1
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, amount = o.read(stack, "<II")
        assert amount == capacity * (52 if allocation == 1 else 1)
        # Compare logical record counts; native record byte sizes belong to the host ABI.
        events.extend((allocation, capacity, *header()))
        result = (0 if objects_null else new_objects) if allocation == 1 else (0 if flags_null else new_flags)
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    o.uc.hook_add(UC_HOOK_CODE, allocate, begin=0x821195, end=0x821195)

    def slot(pointer, stride):
        if not pointer:
            return -1
        assert pointer >= objects and (pointer - objects) % stride == 0
        return (pointer - objects) // stride

    with args.output.open("w", encoding="ascii") as output:
        def emit(row):
            output.write(" ".join(map(str, row)) + "\n")

        for variant, (address, stride) in enumerate(ALLOCATORS):
            for case in range(256):
                size = 1 + case % 24
                cursor = case % (size + 1) - 1
                flags = [rng.randrange(256) for _ in range(size)]
                if case % 4 == 0:
                    flags = [value & 0x7F for value in flags]
                elif case % 4 == 1:
                    flags = [value | 0x80 for value in flags]
                elif case % 4 == 2:
                    flags = [0xFF] * size
                o.write(pool, "<IIii", objects, slots, size, cursor)
                o.uc.mem_write(slots, bytes(flags))
                row = [0, variant, size, cursor, *flags, size + 3]
                for step in range(size + 3):
                    release = step % size if step % 3 == 2 else -1
                    if release >= 0:
                        old, = o.read(slots + release, "<B")
                        o.write(slots + release, "<B", old | 0x80)
                    result = slot(o.call(address, this=pool), stride)
                    allocation_calls += 1
                    row.extend((release, result, o.read(pool + 12, "<i")[0], *o.uc.mem_read(slots, size)))
                emit(row)
        for value in range(256):
            for index in (0, 1, 7, 31):
                flags = [rng.randrange(256) for _ in range(32)]
                flags[index] = value
                o.write(pool, "<IIii", objects, slots, 32, 13)
                o.uc.mem_write(slots, bytes(flags))
                result = slot(o.call(0x404870, index, this=pool), 412)
                assert list(o.uc.mem_read(slots, 32)) == flags
                assert o.read(pool, "<IIii") == (objects, slots, 32, 13)
                emit([1, 32, index, *flags, result])
        for value in range(256):
            for generation in range(256):
                index = value % 32
                flags = [rng.randrange(256) for _ in range(32)]
                flags[index] = value
                reference = index * 256 + generation
                o.write(pool, "<IIii", objects, slots, 32, 13)
                o.uc.mem_write(slots, bytes(flags))
                result = slot(o.call(0x404910, reference, this=pool), 1988)
                assert list(o.uc.mem_read(slots, 32)) == flags
                assert o.read(pool, "<IIii") == (objects, slots, 32, 13)
                emit([2, 32, reference, *flags, result])
        for case in range(128):
            capacity = case % 33
            objects_null = case % 4 == 0
            flags_null = capacity == 0 and (case // 33) % 2 == 0
            old_size, old_cursor, old_owned = case - 3, case % 7 - 1, case % 2
            old_bytes = rng.randbytes(8)
            new_bytes = rng.randbytes(capacity + 4)
            o.write(pool, "<IIiiB", objects, slots, old_size, old_cursor, old_owned)
            o.uc.mem_write(slots, old_bytes)
            o.uc.mem_write(new_flags, new_bytes)
            allocation = 0
            events.clear()
            returned = o.call(0x405900, capacity, 0, this=pool)
            assert returned == pool and allocation == 2
            assert bytes(o.uc.mem_read(slots, 8)) == old_bytes
            emit([3, capacity, int(objects_null), int(flags_null), old_size, old_cursor, old_owned,
                  *old_bytes, *new_bytes, *header(), *o.uc.mem_read(new_flags, capacity + 4),
                  len(events), *events])
    print(f"typed pools oracle: {allocation_calls} allocation calls, 1024 object lookups, "
          "65536 reference lookups, 128 constructors; 15 functions")


if __name__ == "__main__":
    main()

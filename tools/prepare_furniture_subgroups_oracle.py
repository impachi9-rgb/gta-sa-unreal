"""Exercise furniture allocation and selection with synthetic bounds and rand samples."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP


def signed(value):
    return value if value < 0x80000000 else value - 0x100000000


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    group, model_info, collision = 0x5000000, 0x5001000, 0x5002000
    o.uc.mem_map(group, 0x3000)
    records = 0xBAE1F8
    sample = calls = 0

    def rand(uc, _address, _size, _user):
        nonlocal calls
        calls += 1
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        uc.reg_write(UC_X86_REG_EAX, sample)
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    o.uc.hook_add(UC_HOOK_CODE, rand, begin=0x821B1E, end=0x821B1E)
    rng = random.Random(254)
    rows = []
    dimensions = (-2, -0.5, -0.02, 0, 0.019999, 0.02, 0.020001,
                  0.5, 0.99999, 1, 1.01999, 1.02, 1.02001,
                  255.99, 256, 256.02, 300.5)
    for case in range(768):
        count = case % 9
        used = (count, 255, 256, 65535)[case % 4]
        attributes = [rng.randrange(256), rng.randrange(256), (0, 1, 255)[case % 3]]
        bounds = [f32(rng.uniform(-4, 4)), f32(rng.uniform(-4, 4)),
                  f32(dimensions[case % len(dimensions)]),
                  f32(dimensions[(case // len(dimensions)) % len(dimensions)])]
        if case % 5 == 0:
            bounds[0] = bounds[1] = 0.0
        model = case % 16
        new_id = (0, 7, -1, -32768, 32767)[case % 5]
        minimum, maximum = ((0, 255), (127, 127), (255, 0), (254, 255))[case % 4]
        flags = rng.randrange(256)
        initial = []
        for index in range(count):
            low, high = ((0, 255), (0, 0), (127, 127), (255, 255), (200, 1))[index % 5]
            initial.append([index, (7, -1, 32767, -32768)[index % 4],
                            rng.randrange(256), rng.randrange(256), low, high,
                            rng.randrange(256), rng.randrange(256), rng.randrange(256), rng.randrange(256)])
        o.uc.mem_write(records, bytes([0xA5]) * (256 * 20))
        for index, record in enumerate(initial):
            previous = records + (index + 1) * 20 if index + 1 < count else 0
            following = records + (index - 1) * 20 if index else 0
            o.write(records + index * 20, "<IIHh8B", previous, following, *record)
        head = records + (count - 1) * 20 if count else 0
        o.write(group + 12, "<III", head, records if count else 0, count)
        o.write(group + 24, "<3B", *attributes)
        o.write(0xBAB378, "<H", used)
        o.write(0xA9B0C8 + model * 4, "<I", model_info)
        o.write(model_info + 20, "<I", collision)
        o.write(collision, "<6f", bounds[0], bounds[1], -10, bounds[2], bounds[3], 10)
        added = o.call(0x5C00C0, model, new_id & 0xFFFF, minimum, maximum, flags, this=group) & 255
        output_used, = o.read(0xBAB378, "<H")
        handles = list(reversed(range(count)))
        if added:
            handles.insert(0, used)
        result_records = [list(o.read(records + handle * 20 + 8, "<Hh8B")) for handle in handles]
        actual_head, actual_tail, actual_count = o.read(group + 12, "<III")
        def slot(pointer):
            return (pointer - records) // 20 if pointer else -1
        links = []
        for handle in handles:
            prev, nxt = o.read(records + handle * 20, "<II")
            links.extend((slot(prev), slot(nxt)))
        queries = []
        for query in range(24):
            level = (0, 127, 254, 255, minimum, maximum)[query % 6]
            identifier = (-1, -2, -32768, 7, 0, 32767)[query % 6]
            sample = (0, 1, 16384, 32766, 32767, 32768, 65535, 0xABCD1234)[(case + query) % 8]
            calls = 0
            chosen = slot(o.call(0x590EE0, identifier & 0xFFFF, level, this=group))
            get_calls = calls
            calls = 0
            chosen_id = signed(o.call(0x590FD0, level, this=group))
            queries.extend((identifier, level, sample, chosen, get_calls, chosen_id, calls))
        row = [used, *attributes, *(bits(value) for value in bounds), model, new_id,
               minimum, maximum, flags, count, *(v for record in initial for v in record),
               added, output_used, actual_count, slot(actual_head), slot(actual_tail),
               *(v for record in result_records for v in record), *links, *queries]
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(f"furniture subgroups oracle: {len(rows)} scenarios, 36864 selection calls")


if __name__ == "__main__":
    main()

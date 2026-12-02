"""Run vehicle animation group data operations on generated records/sequences."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

TABLE = 0xC1CDC0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    base = 0x5000000
    o.uc.mem_map(base, 0x10000)
    source, parameters, out, association, hierarchy, sequence, frames = (base + n * 0x1000 for n in range(7))
    rng = random.Random(193)
    calls = []

    def signed(value):
        return value if value < 0x80000000 else value - 0x100000000

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret = o.read(stack, "<I")[0]
        if address == 0x4D3A60:
            group, anim = o.read(stack + 4, "<II")
            calls.extend((signed(group), anim))
            uc.reg_write(UC_X86_REG_EAX, association)
        else:
            assert o.read(stack + 4, "<I")[0] == hierarchy
            calls.append(-2)  # Decompression event, after lookup.
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x4D3A60, 0x4D41C0):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)

    def record():
        return [rng.randrange(256) for _ in range(4)] + [rng.getrandbits(32) for _ in range(36)]

    def write_record(at, values):
        o.write(at, "<4B36I", *values)

    def read_record(at):
        return list(o.read(at, "<4B36I"))

    counts = [0] * 8
    with args.output.open("w", encoding="ascii") as output:
        for mode in range(8):
            for case in range(512 if mode < 3 else 1024):
                index = case % 8
                group = TABLE + index * 148
                initial, other = record(), record()
                write_record(group, initial)
                write_record(source, other)
                row = [mode, index, *initial]
                calls.clear()
                result = []
                if mode == 0:
                    assert o.call(0x5BD420, this=group) == group
                elif mode == 1:
                    same = case % 8 == 0
                    row.extend((int(same), *other))
                    o.call(0x5B9E40, group if same else source, this=group)
                elif mode == 2:
                    first, second, flags, special = (rng.getrandbits(32) for _ in range(4))
                    timing = [rng.getrandbits(32) for _ in range(13)]
                    row.extend((first, second, flags, special, *timing))
                    o.write(parameters, "<13I", *timing)
                    o.call(0x5B9EB0, first, second, flags, special, parameters, parameters + 20,
                           parameters + 36, this=group)
                elif mode == 3:
                    anim = case % 512
                    row.append(anim)
                    result.append(signed(o.call(0x639FC0, index, anim)))
                elif mode in (4, 5):
                    result.append(o.call(0x639FE0 if mode == 4 else 0x6D09E0, index) & 0xFF)
                elif mode == 6:
                    timing = case % 4
                    row.append(timing)
                    o.call(0x645630, index, timing, out, out + 4)
                    result.extend(o.read(out, "<II"))
                else:
                    kind = case % 7
                    frame_count = case % 5 - 1
                    stride = 32 if case % 2 else 20
                    # Most cases exercise a miss; the rest exercise finite/NaN cache hits.
                    if case % 4 != 0:
                        initial[19 + kind * 3:22 + kind * 3] = [0, 0x80000000, 0]
                    else:
                        cached = (0x7FC12345, bits(1.0), 1, 0x03800000)[case // 4 % 4]
                        initial[19 + kind * 3:22 + kind * 3] = [cached, 0, 0]
                    write_record(group, initial)
                    row = [mode, index, *initial, kind, frame_count, stride]
                    translations = [rng.getrandbits(32) for _ in range(3)]
                    row.extend(translations)
                    o.write(association + 16, "<I", hierarchy)
                    o.write(hierarchy + 4, "<I", sequence)
                    o.write(sequence + 4, "<BBhI", 2 if stride == 32 else 0, 0, frame_count, frames)
                    for frame in range(max(frame_count, 1)):
                        o.write(frames + frame * stride + 20, "<III", *translations)
                    assert o.call(0x645600, out, index, kind) == out
                    result.extend(o.read(out, "<III"))
                    assert o.call(0x645600, out, index, kind) == out
                    result.extend(o.read(out, "<III"))
                row.extend((*result, len(calls), *calls, *read_record(group)))
                assert read_record(source) == other
                output.write(" ".join(map(str, row)) + "\n")
                counts[mode] += 1
    print(f"vehicle animation group data oracle: 8 functions + original door-cache helper, {sum(counts)} cases; "
          "generated animation sequences, lookup/decompression services only")


if __name__ == "__main__":
    main()

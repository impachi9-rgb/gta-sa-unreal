"""Run pad history, touch, train feedback and axis-release helpers from the executable."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    pad, matrix, vehicle1, vehicle2 = 0x5000000, 0x5001000, 0x5002000, 0x5003000
    o.uc.mem_map(pad, 0x4000)
    rng = random.Random(17)
    first_type = second_type = query = 0
    mutate = False
    changed_camera = []
    changed_duration = 0
    events = []

    def camera():
        pointer, = o.read(0xB6F03C, "<I")
        return pointer + 0x30 if pointer else 0xB6F02C

    def state():
        return [o.read(pad + 0x120, "<I")[0], o.read(pad + 0x10C, "<h")[0],
                o.read(pad + 0x110, "<B")[0], o.read(0xB73700, "<h")[0],
                o.read(0xB73704, "<h")[0], *o.read(camera(), "<2I")]

    def player_vehicle(uc, _address, _size, _user):
        nonlocal query
        query += 1
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        player, remote = o.read(stack + 4, "<iI")
        events.extend((query, player, remote, *state()))
        kind = first_type if query == 1 else second_type
        pointer = 0 if kind == -1 else (vehicle1 if query == 1 else vehicle2)
        if pointer:
            o.write(pointer + 0x590, "<i", kind)
        if mutate:
            o.write(camera(), "<2I", *changed_camera)
            o.write(pad + 0x10C, "<h", changed_duration)
        uc.reg_write(UC_X86_REG_EAX, pointer)
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    o.uc.hook_add(UC_HOOK_CODE, player_vehicle, begin=0x56E0D0, end=0x56E0D0)
    rows = []
    keyboard_addresses = (0xB73190, 0xB72F20, 0xB72CB0)
    for _ in range(32):
        initial = [rng.randrange(65536) for _ in range(3 * 312)]
        for index, address in enumerate(keyboard_addresses):
            o.write(address, "<312H", *initial[index * 312:(index + 1) * 312])
        o.call(0x53F1E0)
        after = [value for address in keyboard_addresses for value in o.read(address, "<312H")]
        rows.append(" ".join(map(str, [0, *initial, *after])))
    distances = (0.0, 1.0, 30.0, 69.999, 70.0, 70.001, -69.999, -70.0)
    durations = (-32768, -1, 0, 99, 100, 101, 32767)
    for case in range(2048):
        touched, frequency = rng.getrandbits(32), rng.randrange(256)
        duration = durations[case % len(durations)]
        negative, positive = rng.randrange(-32768, 32768), rng.randrange(-32768, 32768)
        enabled, cutscene, has_matrix = case % 5 != 0, case % 7 == 0, case % 2 == 0
        cam = [bits(rng.uniform(-100, 100)) for _ in range(2)]
        position = [bits(rng.uniform(-200, 200)) for _ in range(2)]
        if case < 512:
            cam = [0, 0]
            position = [bits(distances[case % len(distances)]), 0]
        elif case % 29 == 0:
            position = [0x7FC00000, 0x7F800000]
        first_type, second_type = (-1, 0, 6, 7)[case % 4], (0, 6, 7)[case % 3]
        mutate = case % 11 == 0
        changed_camera = [bits(rng.uniform(-50, 50)) for _ in range(2)]
        changed_duration = durations[(case + 3) % len(durations)]
        now1, now2 = rng.getrandbits(32), rng.getrandbits(32)
        current = (0, 1, -1, 32767, -32768)[case % 5]
        next_axis = 0 if case % 3 else -current if current != -32768 else 32767
        stop_argument = rng.getrandbits(32)
        row = [1, touched, duration, frequency, negative, positive, int(enabled), int(cutscene),
               *cam, *position, first_type, second_type, int(mutate), *changed_camera,
               changed_duration, now1, now2, current, next_axis, stop_argument]
        o.write(0xB6F03C, "<I", matrix if has_matrix else 0)
        o.write(camera(), "<2I", *cam)
        o.write(pad + 0x120, "<I", touched)
        o.write(pad + 0x10C, "<h", duration)
        o.write(pad + 0x110, "<B", frequency)
        o.write(0xB73700, "<h", negative)
        o.write(0xB73704, "<h", positive)
        o.write(0xBA6768, "<B", int(enabled))
        o.write(0xB5F851, "<B", int(cutscene))
        events.clear()

        def shake():
            nonlocal query
            query = 0
            o.call(0x53FA70, *position, this=pad)
            row.extend(state())

        shake()
        o.call(0x53FB40, this=pad)
        row.extend(state())
        o.call(0x53FB50, stop_argument, this=pad)
        row.extend(state())
        for axis in (current, next_axis):
            upper_word = rng.randrange(65536)
            o.write(0xB73458, "<HH", axis & 0xFFFF, upper_word)
            for address in (0x540A10, 0x540A40):
                result = o.call(address) & 255
                row.extend((result, *state()))
            assert o.read(0xB7345A, "<H")[0] == upper_word
        o.write(0xB7CB84, "<I", now1)
        row.extend((o.call(0x53F210, this=pad), *state()))
        o.call(0x53F200, this=pad)
        row.extend(state())
        o.write(0xB7CB84, "<I", now2)
        row.extend((o.call(0x53F210, this=pad), *state()))
        shake()
        row.extend((len(events), *events))
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("pad support oracle: 32 keyboard histories, 2048 pad scenarios, 4096 train-shake calls")


if __name__ == "__main__":
    main()

"""Run upside-down timers and transmission functions on generated state."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    base = 0x5000000
    o.uc.mem_map(base, 0x40000)
    timers, transmission, out, flags, pool, vehicles = base, base + 0x1000, base + 0x2000, base + 0x3000, base + 0x4000, base + 0x10000
    rng = random.Random(200)
    events = []
    upside = [False] * 32

    def observe(uc, _address, _size, _user):
        events.extend((0, o.read(uc.reg_read(UC_X86_REG_ESI) - 4, "<i")[0]))

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret = o.read(stack, "<I")[0]
        if address == 0x463830:
            vehicle = o.read(stack + 4, "<I")[0]
            index = (vehicle - vehicles) // 0xA18
            assert 0 <= index < 32 and vehicle == vehicles + index * 0xA18
            events.extend((1, index))
            uc.reg_write(UC_X86_REG_EAX, int(upside[index]))
            pop = 4
        else:
            assert o.read(stack + 4, "<I")[0] == 0x871D54
            events.extend(o.read(stack + 8, "<7I"))  # index and three promoted double bit pairs
            uc.reg_write(UC_X86_REG_EAX, 0)
            pop = 0
        uc.reg_write(UC_X86_REG_ESP, stack + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    o.uc.hook_add(UC_HOOK_CODE, observe, begin=0x465610, end=0x465610)
    for address in (0x463830, 0x821982):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)

    def transmission_state():
        return [bits(rng.uniform(-3, 3)) for _ in range(18)] + [70, 80, rng.randrange(1, 6), 91] + [
            rng.getrandbits(32), bits(.1), bits(.5), bits(rng.uniform(.01, 4)), bits(2.), bits(-.2), bits(.123)]

    counts = [512, 512, 512, 512, 1024, 2048, 512]
    with args.output.open("w", encoding="ascii") as output:
        for mode, count in enumerate(counts):
            for case in range(count):
                events.clear()
                row = [mode]
                if mode < 4:
                    handles = [rng.choice((-3, -1, 0, 1, 256, 512, 1024)) for _ in range(6)]
                    if case % 4 == 0:
                        handles = [256] * 6
                    elif case % 4 == 1:
                        handles = [-1] * 6
                    times = [rng.choice((0, 1999, 2000, 2001, 0xFFFFFFFF, rng.getrandbits(32))) for _ in range(6)]
                    pool_flags = [rng.randrange(256) for _ in range(32)]
                    upside = [bool(rng.randrange(2)) for _ in range(32)]
                    if mode == 3:
                        handles = [-1 if slot == 5 else rng.randrange(32) * 256 + rng.randrange(256) for slot in range(6)]
                        for slot in (0, 2, 4):
                            pool_flags[handles[slot] >> 8] = handles[slot] & 255
                        if case % 7 == 0:
                            handles[0], pool_flags[0] = 0, 0
                    for slot in range(6):
                        o.write(timers + slot * 8, "<iI", handles[slot], times[slot])
                    row.extend(value for pair in zip(handles, times) for value in pair)
                    if mode < 3:
                        argument = handles[case % 6] if case % 2 else rng.choice((-1, 0, 256, 512, 2048))
                        row.append(argument)
                        result = o.call((0x4638D0, 0x463910, 0x463940)[mode], argument & 0xFFFFFFFF, this=timers)
                        if mode == 2:
                            row.append(result & 255)
                        row.extend(o.read(timers, "<" + "iI" * 6))
                    else:
                        step = case * .05 if case % 9 else (0., .1, 1., -1., 50.)[case % 5]
                        row.extend((bits(step), *pool_flags, *map(int, upside)))
                        o.write(0xB7CB5C, "<I", bits(step))
                        o.write(0xB74494, "<I", pool)
                        o.write(pool, "<II", vehicles, flags)
                        o.uc.mem_write(flags - 1, bytes([0, *pool_flags]))
                        for _ in range(3):
                            events.clear()
                            o.call(0x4655E0, this=timers)
                            row.extend((*o.read(timers, "<" + "iI" * 6), len(events), *events))
                else:
                    state = transmission_state()
                    if mode == 5:
                        current = case % 6
                        speed = state[current * 3 + (1 if case % 3 == 0 else 2)] if case % 3 != 2 else bits(rng.uniform(-4, 4))
                        if case % 17 == 0:
                            speed = 0x7FC12345
                        if case % 19 == 0:
                            state[current * 3 + 1] = 0x7FC23456
                    o.write(transmission, "<18I4B7I", *state)
                    row.extend(state)
                    if mode == 4:
                        o.call(0x6D0460, this=transmission)
                    elif mode == 5:
                        row.extend((speed, current))
                        o.write(out, "<B", current)
                        o.call(0x6D0530, speed, out, this=transmission)
                        row.append(o.read(out, "<B")[0])
                    else:
                        conversion = bits((.005555556, .01, .1, 1., 3.)[case % 5])
                        row.append(conversion)
                        o.write(0xC1CB54, "<I", conversion)
                        o.call(0x6D0590, this=transmission)
                        row.extend((len(events), *events))
                    row.extend(o.read(transmission, "<18I4B7I"))
                output.write(" ".join(map(str, row)) + "\n")
    print("vehicle check/transmission oracle: 7 functions, 5632 cases, 1536 timer updates; "
          "protected bodies unchanged, vehicle predicate/printf services only")


if __name__ == "__main__":
    main()

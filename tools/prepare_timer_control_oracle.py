"""Run ten timer control/query methods with separate synthetic clock sources."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EDX, UC_X86_REG_EIP, UC_X86_REG_ESP

FIELDS = [(0xB7CB84, "I"), (0xB7CB80, "I"), (0xB7CB7C, "I"),
          (0xB7CB78, "I"), (0xB7CB74, "I"), (0xB7CB70, "I"), (0xB7CB6C, "I"),
          (0xB7CB68, "I"), (0xB7CB4C, "I"), (0xB7CB2C, "I"), (0xB7CB38, "Q"),
          (0xB7CB5C, "I"), (0xB7CB58, "I"), (0xB7CB54, "I"), (0xB7CB64, "I"),
          (0xB7CB50, "I"), (0xB7CB49, "B"), (0xB7CB48, "B"), (0xB7CB40, "B"),
          (0xB7CB44, "I"), (0xB7CB30, "Q")]
OPERATIONS = (3, 4, 5, 7, 1, 1, 2, 2, 2, 0, 1, 2, 8, 1, 9, 2, 6, 1, 2, 5)
ADDRESSES = (0x5618C0, 0x5619D0, 0x561A00, 0x561A40, 0x561A50,
             0x561A80, 0x561AA0, 0x561AD0, 0x561AF0, 0x561B00)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    timer_stub, qpc_stub = 0x5000000, 0x5000100
    o.uc.mem_map(timer_stub, 0x1000)
    o.write(0xB7CB28, "<I", timer_stub)
    o.write(0x8580C8, "<I", qpc_stub)
    events = []
    timer_sample = qpc_sample = timer_reads = qpc_reads = 0

    def state():
        return [o.read(address, "<" + fmt)[0] for address, fmt in FIELDS]

    def service(uc, address, _size, _user):
        nonlocal timer_reads, qpc_reads
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        if address == timer_stub:
            events.extend((1, *state()))
            sample = (timer_sample + timer_reads * 0x10000000F) & 0xFFFFFFFFFFFFFFFF
            timer_reads += 1
            uc.reg_write(UC_X86_REG_EAX, sample & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_EDX, sample >> 32)
            cleanup = 4
        else:
            events.extend((2, *state()))
            buffer, = o.read(stack + 4, "<I")
            sample = (qpc_sample + qpc_reads * 0x200000013) & 0xFFFFFFFFFFFFFFFF
            qpc_reads += 1
            o.write(buffer, "<Q", sample)
            uc.reg_write(UC_X86_REG_EAX, 1)
            cleanup = 8
        uc.reg_write(UC_X86_REG_ESP, stack + cleanup)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (timer_stub, qpc_stub):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(209)
    dividers = (0, 1, 1000, 0x7FFFFFFF, 0x80000000, 0x80000081, 0xFFFFFF7F, 0xFFFFFFFF)
    depths = (0, 1, 2, 0xFFFFFFFE, 0xFFFFFFFF)
    scales = (0, 0x80000000, 0x3F000000, 0x3F7FFFFF, 0x3F800000, 0x3F800001,
              0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0x7F800001)
    rows = []
    for case in range(2048):
        initial = [rng.getrandbits(64 if fmt == "Q" else 32) if fmt != "B" else rng.randrange(2)
                   for _, fmt in FIELDS]
        if case < 512:
            initial[9] = 0x80000000 + case
        elif case < 1024:
            initial[9] = 0x1000000 + case - 512
        elif case < 1280:
            initial[9] = 0x7FFFFF00 + case - 1024
        elif case < 1536:
            initial[9] = 0xFFFFFF00 + case - 1280
        else:
            initial[9] = dividers[case % len(dividers)] if case % 2 else rng.getrandbits(32)
        initial[14] = scales[case % len(scales)]
        initial[18] = case % 2
        initial[19] = depths[case % len(depths)]
        timer_sample, qpc_sample = rng.getrandbits(64), rng.getrandbits(64)
        if case % 5 == 0:
            initial[10], initial[20], timer_sample = 0xFFFFFFFFFFFFFFF0, 0xFFFFFFFF, 0x100000001
        for (address, fmt), value in zip(FIELDS, initial):
            o.write(address, "<" + fmt, value)
        timer_reads = qpc_reads = 0
        events.clear()
        row = [*initial, timer_sample, qpc_sample]
        for step, operation in enumerate(OPERATIONS):
            if step == 12:
                # Inject another incoming active-timer state after Shutdown.
                o.write(0xB7CB40, "<B", 1)
            value = o.call(ADDRESSES[operation])
            value = value & 255 if operation == 7 else (value if operation in (3, 4, 5) else 0)
            row.extend((value, *state()))
        row.extend((len(events), *events))
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("timer control oracle: 2048 scenarios, 40960 method calls")


if __name__ == "__main__":
    main()

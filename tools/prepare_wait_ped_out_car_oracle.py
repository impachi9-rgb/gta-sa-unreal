"""Run the wait-for-ped-exit task with synthetic references and standstill service."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)  # fs:[0], the original SEH chain
    task, clone, target, actor, vector = 0x5000000, 0x5000100, 0x5001000, 0x5002000, 0x5003000
    o.uc.mem_map(task, 0x5000)
    events = []
    clear_register = clear_cleanup = mutate = allocate = False
    processing = task
    current_target = target
    changed_direction = [0, 0, 0]

    def handle(pointer):
        if pointer == 0:
            return 0
        return {target: 1, actor: 2}[pointer]

    def state(address):
        parent, ped = o.read(address + 4, "<II")
        return [parent, handle(ped), o.read(address + 12, "<B")[0],
                *o.read(address + 16, "<3I")]

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        this = uc.reg_read(UC_X86_REG_ECX)
        cleanup = 4
        if address in (0x571B70, 0x571A00):
            reference, = o.read(stack + 4, "<I")
            owner = reference - 8
            which = 0 if owner == task else 1
            assert owner in (task, clone)
            kind = 1 if address == 0x571B70 else 2
            assert o.read(reference, "<I")[0] == this
            events.extend((kind, which, *state(owner)))
            if clear_register if kind == 1 else clear_cleanup:
                o.write(reference, "<I", 0)
            cleanup = 8
        elif address == 0x61A5A0:
            size, = o.read(stack + 4, "<I")
            events.extend((3, size))
            uc.reg_write(UC_X86_REG_EAX, clone if allocate else 0)
        else:
            assert address == 0x62F370
            controlled, = o.read(stack + 4, "<I")
            assert controlled == actor
            duration, = o.read(this + 8, "<i")
            flag_a, flag_b = o.read(this + 24, "<2B")
            blend, = o.read(this + 28, "<I")
            events.extend((4, 0 if processing == task else 1,
                           *state(processing), o.read(actor + 0x55C, "<I")[0],
                           duration, flag_a, flag_b, blend))
            if mutate:
                o.write(processing + 16, "<3I", *changed_direction)
                flags, = o.read(current_target + 0x46C, "<I")
                o.write(current_target + 0x46C, "<I", flags ^ 0x100)
                o.write(actor + 0x55C, "<I", 0x3F123456)
            uc.reg_write(UC_X86_REG_EAX, 0)  # its boolean result is ignored
            cleanup = 8
        uc.reg_write(UC_X86_REG_ESP, stack + cleanup)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x571B70, 0x571A00, 0x61A5A0, 0x62F370):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(267)
    rows = []
    axes = ((0.0, 0.0), (1.0, 0.0), (-1.0, 0.0), (0.0, 1.0), (0.0, -1.0),
            (-0.0, -0.0), (1.0, 1.0), (-1.0, -1.0))
    for case in range(1024):
        target_handle = 0 if case % 5 == 0 else (2 if case % 11 == 0 else 1)
        current_target = actor if target_handle == 2 else target
        pointer = 0 if target_handle == 0 else current_target
        clear_register, clear_cleanup = case % 13 == 0, case % 3 == 0
        mutate, allocate = case % 7 == 0, case % 4 != 0
        invalidate = case % 17 == 0
        direction = ([bits(value) for value in axes[case % len(axes)]] if case < 128 else
                     [bits(rng.uniform(-1000, 1000)) for _ in range(2)]) + [rng.getrandbits(32)]
        changed_direction = [bits(rng.uniform(-100, 100)) for _ in range(2)] + [rng.getrandbits(32)]
        flags, next_flags = rng.getrandbits(32), rng.getrandbits(32)
        rotation = rng.getrandbits(32)
        setup, parent = (0, 1, 128, 255)[case % 4], (0 if case % 3 == 0 else case + 1)
        priority = rng.getrandbits(32)
        inputs = [target_handle, *direction, setup, parent, flags, next_flags, rotation,
                  int(clear_register), int(clear_cleanup), int(mutate), int(allocate), int(invalidate),
                  *changed_direction, priority]
        o.write(vector, "<3I", *direction)
        o.write(actor + 0x55C, "<I", rotation)
        o.write(current_target + 0x46C, "<I", flags)
        o.write(clone + 4, "<II", 99, 0)
        o.write(clone + 12, "<B", 128)
        o.write(clone + 16, "<3I", bits(1.0), bits(2.0), bits(3.0))
        events.clear()
        o.call(0x649450, pointer, vector, this=task)
        result = state(task)
        result.extend((o.call(0x6494D0, this=task), o.call(0x6494E0, actor, priority, vector, this=task) & 255))
        o.write(task + 12, "<B", setup)
        o.write(task + 4, "<I", parent)

        def process(address):
            nonlocal processing
            processing = address
            complete = o.call(0x649550, actor, this=address) & 255
            return [complete, *state(address), o.read(actor + 0x55C, "<I")[0],
                    o.read(current_target + 0x46C, "<I")[0]]

        result.extend(process(task))
        o.write(current_target + 0x46C, "<I", next_flags)
        if invalidate:
            o.write(task + 8, "<I", 0)
        result.extend(process(task))
        copied = o.call(0x64A4B0, this=task)
        assert copied in (0, clone)
        result.extend((int(bool(copied)), *state(task), *state(clone)))
        if copied:
            result.extend(process(clone))
            o.call(0x6494F0, this=clone)
        result.extend(state(clone))
        o.call(0x6494F0, this=task)
        result.extend(state(task))
        rows.append(" ".join(map(str, [*inputs, *result, len(events), *events])))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("wait ped out car oracle: 1024 lifecycle scenarios")


if __name__ == "__main__":
    main()

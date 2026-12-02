"""Execute five building helpers with synthetic renderer and streaming services."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    entity, pool, flags, objects, infos, vtable, delete = (
        0x5000000, 0x5001000, 0x5001100, 0x5002000, 0x5005000, 0x5006000, 0x5007000)
    o.uc.mem_map(entity, 0x8000)
    o.uc.mem_write(delete, b"\xc3")  # synthetic virtual method
    o.write(vtable + 0x20, "<I", delete)
    o.write(0xB74498, "<I", pool)
    events = []
    after_delete, clear_during_render = 0, False
    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        model, = o.read(entity + 0x22, "<h")
        if address == delete:
            events.append((4, model))
            o.write(entity + 0x18, "<I", 0)
            o.write(entity + 0x22, "<H", after_delete)
        elif address == 0x4089A0:
            events.append((5, o.read(stack + 4, "<i")[0]))
        else:
            kind = {0x535FA0: 1, 0x532B00: 2, 0x532B20: 3}[address]
            events.append((kind, model))
            if kind == 1 and clear_during_render:
                o.write(entity + 0x18, "<I", 0)
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)
    for address in (delete, 0x4089A0, 0x535FA0, 0x532B00, 0x532B20):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(250)
    rows = []
    for case in range(1024):
        has_render, clear_during_render = case % 2, case % 5 == 0
        initial_flags, model = rng.getrandbits(32), case % 32
        after_delete, refs = (case * 7 + 1) % 32, 0 if case % 3 == 0 else rng.randrange(1, 65536)
        new_model = rng.randrange(-2147483648, 2147483648)
        capacity = case % 17
        slot = case % (capacity + 4) - 2
        is_null = case % 11 == 0
        slot_flags = [rng.randrange(256) for _ in range(capacity)]
        o.write(entity, "<I", vtable)
        o.write(entity + 0x18, "<II", int(bool(has_render)), initial_flags)
        o.write(entity + 0x22, "<H", model)
        o.write(pool, "<III", objects, flags, capacity)
        o.uc.mem_write(flags, bytes(slot_flags))
        for index in range(32):
            info = infos + index * 0x10
            o.write(0xA9B0C8 + index * 4, "<I", info)
            o.write(info + 8, "<H", refs if index == after_delete else 7)
        pointer = 0 if is_null else objects + slot * 56
        valid = o.call(0x4040E0, pointer) & 0xFF
        events.clear()
        o.call(0x537A30, this=entity)
        o.call(0x403F00, this=entity)
        o.call(0x403EC0, new_model & 0xFFFFFFFF, this=entity)
        o.call(0x537A40, this=entity)
        output_flags, = o.read(entity + 0x1C, "<I")
        output_model, = o.read(entity + 0x22, "<H")
        output_render = int(bool(o.read(entity + 0x18, "<I")[0]))
        row = [has_render, int(clear_during_render), initial_flags, model, after_delete, refs,
               new_model, capacity, slot, int(is_null), *slot_flags,
               valid, output_flags, output_model, output_render, len(events),
               *(value for event in events for value in event)]
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")

if __name__ == "__main__":
    main()

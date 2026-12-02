"""Run dummy constructors, object transfer and pool checks with explicit host services."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_ECX


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)
    dummy, source = 0x5000000, 0x5000100
    o.uc.mem_map(dummy, 0x10000)
    renders = {0: 0, 1: 0x5001000, 2: 0x5001100}
    frames = {1: 0x5002000, 2: 0x5002100}
    for handle in (1, 2):
        o.write(renders[handle] + 4, "<I", frames[handle])
    objects, pool, ipl_pool, ipl_objects = 0x5004000, 0x5003F00, 0x5003D00, 0x5008000
    o.write(0xB744A0, "<I", pool)
    o.write(0x8E3FB0, "<I", ipl_pool)
    o.write(ipl_pool, "<III", ipl_objects, 0x5003C00, 256)
    o.uc.mem_write(0x5003C00, bytes(256))
    events = []
    base = []
    attach_success = flip_matrix = False
    detach_xor = after_ipl = after_area = after_ref = after_model_render = 0

    def render_handle(pointer):
        return {value: key for key, value in renders.items()}[pointer]

    def read_entity(address):
        return [o.read(address + 0x1C, "<I")[0], o.read(address + 0x36, "<B")[0],
                o.read(address + 0x22, "<h")[0], int(bool(o.read(address + 0x14, "<I")[0])),
                render_handle(o.read(address + 0x18, "<I")[0]),
                *o.read(address + 0x2E, "<2B"), o.read(address + 0x30, "<I")[0]]

    def write_entity(address, values):
        flags, type_status, model, matrix, render, ipl, area, refs = values
        o.write(address + 0x1C, "<I", flags)
        o.write(address + 0x36, "<B", type_status)
        o.write(address + 0x22, "<h", model)
        o.write(address + 0x14, "<II", 0x5003000 if matrix else 0, renders[render])
        o.write(address + 0x2E, "<2B", ipl, area)
        o.write(address + 0x30, "<I", refs)

    def service(uc, address, _size, _user):
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(stack, "<I")
        this = uc.reg_read(UC_X86_REG_ECX)
        d, s = read_entity(dummy), read_entity(source)
        cleanup = 4
        if address == 0x532A90:
            assert this == dummy
            events.extend((1, *d, *s))
            write_entity(dummy, base)
        elif address == 0x533700:
            model, = o.read(stack + 4, "<i")
            events.extend((2, model, *d, *s))
            o.write(dummy + 0x22, "<h", model)
            o.write(dummy + 0x1C, "<I", d[0] ^ 0x10000)
            o.write(source + 0x18, "<I", renders[after_model_render])
            cleanup = 8
        elif address == 0x533ED0:
            pointer, attach = o.read(stack + 4, "<II")
            handle = render_handle(pointer)
            events.extend((3, handle, attach, *d, *s))
            d[0] ^= 0x4000
            d[3] ^= int(flip_matrix)
            d[4] = handle if attach_success else 0
            write_entity(dummy, d)
            cleanup = 12
        elif address == 0x533FB0:
            assert this == source
            events.extend((4, *d, *s))
            s[0] ^= detach_xor
            s[4:8] = [0, after_ipl, after_area, after_ref]
            write_entity(source, s)
        elif address in (0x59AD70, 0x54EF40):
            matrix, = o.read(stack + 4, "<I")
            assert matrix == frames[d[4]] + 0x10
            assert this == (0x5003000 if address == 0x59AD70 else dummy + 4)
            events.extend((5 if address == 0x59AD70 else 6, d[4], *d, *s))
            o.write(dummy + 0x1C, "<I", d[0] ^ 0x80000)
            cleanup = 8
        else:
            assert address == 0x404C90
            index, entity = o.read(stack + 4, "<II")
            assert entity == dummy
            events.extend((7, index, *d, *s))
            o.write(dummy + 0x1C, "<I", d[0] ^ 0x100000)
            # Cdecl: the caller removes both arguments.
        uc.reg_write(UC_X86_REG_ESP, stack + cleanup)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in (0x532A90, 0x533700, 0x533ED0, 0x533FB0, 0x59AD70, 0x54EF40, 0x404C90):
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(199)
    rows = []

    def entity():
        return [rng.getrandbits(32), rng.randrange(256), rng.randrange(-32768, 32768),
                rng.randrange(2), rng.randrange(3), rng.randrange(256), rng.randrange(256),
                0 if rng.randrange(3) == 0 else rng.getrandbits(32)]

    for case in range(1024):
        base, initial_dummy, initial_source = entity(), entity(), entity()
        attach_success, flip_matrix = case % 3 != 0, case % 2 == 0
        detach_xor = rng.getrandbits(32)
        after_ipl = 0 if case % 5 == 0 else rng.randrange(1, 256)
        after_area, after_ref, after_model_render = rng.randrange(256), rng.getrandbits(32), case % 3
        copy_flags = case % 2
        for index in range(256):
            o.write(ipl_objects + index * 52 + 0x2F, "<B", copy_flags)
        size = case % 18 - 1
        slot = case % (max(size, 0) + 5) - 2
        is_null = case % 11 == 0
        o.write(pool, "<IIi", objects, 0x5003E00, size)
        o.uc.mem_write(0x5003E00, rng.randbytes(64))  # deliberately ignored by the function
        valid = o.call(0x532730, 0 if is_null else objects + slot * 56) & 255
        row = [*base, *initial_dummy, *initial_source, int(attach_success), int(flip_matrix),
               detach_xor, after_ipl, after_area, after_ref, after_model_render, copy_flags,
               size, slot, int(is_null), valid]
        for address in (0x532540, 0x59EA00, 0x59EA20, 0x59EB70):
            write_entity(dummy, initial_dummy)
            write_entity(source, initial_source)
            events.clear()
            if address in (0x59EA20, 0x59EB70):
                o.call(address, source, this=dummy)
            else:
                o.call(address, this=dummy)
            row.extend((*read_entity(dummy), *read_entity(source), len(events), *events))
        rows.append(" ".join(map(str, row)))
    args.output.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("dummy lifecycle oracle: 1024 scenarios, 4096 lifecycle calls, 1024 pool checks")


if __name__ == "__main__":
    main()

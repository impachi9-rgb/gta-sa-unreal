"""Run CEntryExitManager::Init (0x43F880) and compare the manager state used by the port.

The entry point jumps to the implementation at 0x156A6F0. The allocator calls use scratch
memory, while the original Init and both constructors execute in Unicorn.
"""
import argparse
from pathlib import Path

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

INIT = 0x43F880
ALLOCATORS = (0x552C80, 0x82119A, 0x821195)
STATE, STACK_DEPTH, BURGLARY = 0x96A7CC, 0x96A7C4, 0x96A730
POOL = 0x96A7D8
HEAP = 0x5000000
HEAP_SIZE = 0x20000


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    oracle.uc.mem_map(0, 0x1000)  # fs:[0], used by the executable's exception frame
    oracle.uc.mem_map(HEAP, HEAP_SIZE)
    heap_next = HEAP

    def allocate(uc, _address, _instruction_size, _user):
        nonlocal heap_next
        stack = uc.reg_read(UC_X86_REG_ESP)
        ret, size = oracle.read(stack, "<II")
        pointer = heap_next
        heap_next += (size + 15) & ~15
        if heap_next > HEAP + HEAP_SIZE:
            raise RuntimeError("entry-exit oracle exhausted its scratch heap")
        uc.reg_write(UC_X86_REG_EAX, pointer)
        uc.reg_write(UC_X86_REG_ESP, stack + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in ALLOCATORS:
        oracle.uc.hook_add(UC_HOOK_CODE, allocate, begin=address, end=address)
    oracle.write(STATE, "<i", 2)
    oracle.write(STACK_DEPTH, "<i", 1)
    oracle.write(BURGLARY, "<B", 1)
    oracle.call(INIT)

    pool, = oracle.read(POOL, "<I")
    flags, = oracle.read(pool + 4, "<I")
    capacity, = oracle.read(pool + 8, "<i")
    occupied = sum(not bool(flag & 0x80) for flag in oracle.uc.mem_read(flags, capacity))
    values = (*oracle.read(STATE, "<i"), *oracle.read(STACK_DEPTH, "<i"),
              *oracle.read(BURGLARY, "<B"), occupied, capacity)
    args.output.write_text(" ".join(map(str, values)) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()

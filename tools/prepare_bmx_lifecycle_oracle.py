"""Run CBmx's three inert overrides and its destructor in the reviewed 1.0 US image.

Only CAEVehicleAudioEntity::Terminate and CBike::~CBike are host boundaries.
The original CBmx SEH prologue/epilogue executes; FS:[0] is restored and no
vehicle/collision bytes may change outside the vtable and boundary-owned marker.
"""
import argparse
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

VEHICLE = 0x5000000
MARKER = VEHICLE + 0x100
ADDRESSES = (0x6BF9B0, 0x6BF9C0, 0x6C0560, 0x6BF9D0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    oracle = Oracle(args.exe)
    oracle.uc.mem_map(0, 0x1000)
    oracle.uc.mem_map(VEHICLE, 0x1000)
    events = []

    def boundary(uc, address, _size, _user):
        audio = address == 0x4FB8C0
        assert uc.reg_read(UC_X86_REG_ECX) == VEHICLE + (0x138 if audio else 0)
        assert oracle.read(VEHICLE, '<I')[0] == 0x871528
        marker, = oracle.read(MARKER, '<I')
        events.extend((0 if audio else 1, marker))
        oracle.write(MARKER, '<I', marker ^ 0xA5A5A5A5 if audio else (marker + 3) & 0xFFFFFFFF)
        stack = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EIP, oracle.read(stack, '<I')[0])
        uc.reg_write(UC_X86_REG_ESP, stack + 4)

    for address in (0x4FB8C0, 0x6B57A0):
        oracle.uc.hook_add(UC_HOOK_CODE, boundary, begin=address, end=address)
    rng = random.Random(52)
    cases = 0
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii') as output:
        for operation, address in enumerate(ADDRESSES):
            for case in range(512):
                payload = rng.randbytes(0xC00)
                oracle.uc.mem_write(VEHICLE, payload)
                marker, = oracle.read(MARKER, '<I')
                piece, physical = case & 255, (case >> 8) & 1
                culprit = (0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF)[case % 5] if case < 20 else rng.getrandbits(32)
                cutscene = case & 1
                oracle.write(0, '<I', 0x11223344)
                events.clear()
                parameters = ((VEHICLE + 0x800 if case & 1 else 0,), (piece, physical), (culprit, cutscene), ())[operation]
                result = oracle.call(address, *parameters, this=VEHICLE)
                result = result & 255 if operation < 2 else 0  # void functions have no EAX contract.
                expected_payload = bytearray(payload)
                if operation == 3:
                    struct.pack_into('<I', expected_payload, 0, 0x871528)
                    struct.pack_into('<I', expected_payload, 0x100, ((marker ^ 0xA5A5A5A5) + 3) & 0xFFFFFFFF)
                assert bytes(oracle.uc.mem_read(VEHICLE, 0xC00)) == expected_payload
                assert oracle.read(0, '<I')[0] == 0x11223344
                row = [operation, piece, physical, culprit, cutscene, marker, result,
                       oracle.read(MARKER, '<I')[0], len(events), *events]
                output.write(' '.join(map(str, row)) + '\n')
                cases += 1
    print(f'BMX lifecycle oracle: {cases} cases, 4 functions; full vehicle/collision bytes '
          'and SEH restoration checked; audio/base destructor boundaries only')


if __name__ == '__main__':
    main()

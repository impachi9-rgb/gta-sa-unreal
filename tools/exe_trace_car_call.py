"""Trace what a CCarCtrl routine of the 1.0 US gta_sa.exe executes, through its obfuscated parts.

Some routines (CCarCtrl::JoinCarWithRoadSystemGotoCoors 0x42F870 among them) jump into the
protected section and continue through the control-flow stub at 0xCB73E0, so neither Ghidra nor a
linear disassembly can read them. This runs the routine in Unicorn on a real CAutomobile joined to
the player's car nodes (the set-up of prepare_traffic_follow_oracle.py) and prints, in execution
order and once each, the instructions it executed outside .text (the protected section), so the
body can be read as code (its calls into .text show as call instructions). Nothing from the executable is stored.

Usage: python tools/exe_trace_car_call.py <gta_sa.exe> <content> <address> [--args a,b,...]
Arguments name extra 32-bit values after the car; 'xyz' passes a pointer to a point 60 m ahead of
the car, 'f:<value>' a float. Example (JoinCarWithRoadSystemGotoCoors(car, &point, 0, 0)):
    python tools/exe_trace_car_call.py gta_sa.exe content 42f870 --args xyz,0,0
"""
import argparse
import math
from pathlib import Path
import random
import struct

import capstone
from unicorn import UC_HOOK_CODE

import prepare_ped_vehicles_oracle as pv
import prepare_traffic_follow_oracle as follow
import prepare_vehicle_oracle as vehicle_oracle
from prepare_ped_physics_oracle import bits, f32

TEXT_END = 0x858000
STUB = range(0xCB7000, 0xCB8000)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('address', type=lambda text: int(text, 16))
    parser.add_argument('--args', default='')
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--ahead', type=float, default=60.0)
    args = parser.parse_args()
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    oracle = follow.FollowOracle(args.exe)
    oracle.run_static_initialisers(args.exe)
    oracle.load_surfaces(args.content / 'data')
    oracle.load_handling(args.content / 'data')
    oracle.install_physics_hooks()
    oracle.install_path_hooks()
    oracle.load_paths(args.content)
    rng = random.Random(args.seed)
    points = vehicle_oracle.vehicle_nodes(args.content, follow.AREAS)
    vehicle = pv.vehicle_glb.load_vehicle(args.content / 'vehicles' / 'admiral.glb')
    x, y, z, heading = rng.choice(points)
    oracle.clear_scene()
    car = oracle.create_car(vehicle, oracle.handling_index(vehicle['handling']), (f32(x), f32(y), f32(z + 1.0)),
                            f32(heading))
    oracle.uc.mem_write(car + 0x36, bytes([2 | 3 << 3]))
    oracle.call(follow.JOIN_CAR_WITH_ROAD_SYSTEM, car)
    point = oracle.alloc(struct.pack('<3f', f32(x - math.sin(heading) * args.ahead),
                                     f32(y + math.cos(heading) * args.ahead), f32(z)))
    values = [car]
    for item in filter(None, args.args.split(',')):
        if item == 'xyz':
            values.append(point)
        elif item.startswith('f:'):
            values.append(bits(f32(float(item[2:]))))
        else:
            values.append(int(item, 0))
    seen = set()
    lines = []

    def code(uc, address, size, _):
        if address in STUB:
            return
        raw = bytes(uc.mem_read(address, size))
        insn = next(md.disasm(raw, address), None)
        text = f'{insn.mnemonic} {insn.op_str}' if insn else raw.hex()
        if address >= TEXT_END:
            if address not in seen:
                seen.add(address)
                lines.append(f'{address:08x}  {text}')
    oracle.uc.hook_add(UC_HOOK_CODE, code)
    result = oracle.call(args.address, *values)
    for line in lines:
        print(line)
    print(f'returned {result!r}; car at {x:.2f} {y:.2f} {z:.2f}')
    print('autopilot:', oracle.pilot(car))


if __name__ == '__main__':
    main()

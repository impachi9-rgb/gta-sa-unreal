"""Run the 1.0 US code that decides how the player gets out of a moving car in Unicorn and write a
fixture for tests/leave_car_comparison.cpp (docs/notes/leave-car.ru.md).

Executes as original code:
- CVehicle::CanPedJumpOutCar (0x6D2030) on a vehicle with CAutomobile's vtable, so its
  CanPedStepOutCar (0x6D1F30) is the real one; the speeds it changes are read back;
- CTaskSimpleCarWaitToSlowDown::ProcessPed (0x646AD0) of each slow-down type with the real
  CanPedStepOutCar and CanPedJumpOutCar through the vtable (no driver, so the AI autopilot part
  does not run).
CTimer::m_snTimeInMilliseconds (0xB7CB84) and ms_fTimeStep (0xB7CB5C) are written per case. Only
generated data is written; no executable bytes are stored. Needs unicorn and capstone.

Usage: python tools/prepare_leave_car_oracle.py <gta_sa.exe> <fixture.txt> [--seed N] [--cases N]
"""
import argparse
from pathlib import Path
import random

import prepare_bodies_oracle as bodies
import prepare_vehicle_damage_oracle as base
from prepare_vehicle_damage_oracle import f32, fmt_f
from unicorn import __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX

JUMP_OUT = 0x6D2030
WAIT_PROCESS = 0x646AD0
TIME_MS = 0xB7CB84
TIME_STEP = 0xB7CB5C
VEHICLE = bodies.VEHICLE
TASK = bodies.TASK
PED = bodies.PEDS
OTHER_PED = bodies.PEDS + 0x800


def fmt_v(v):
    return ' '.join(fmt_f(x) for x in v)


def speed(rng, scale):
    """A speed component: often near the thresholds (0.1 and 0.5 squared ground speed)."""
    pick = rng.random()
    if pick < 0.3:
        value = rng.choice([0.0, 0.007, 0.01, 0.0071, 0.2236, 0.2237, 0.3162, 0.3163, 0.5, 0.7071, 0.7072, 0.2645])
    elif pick < 0.5:
        value = rng.uniform(0.0, 0.02)
    else:
        value = rng.uniform(0.0, scale)
    return f32(value * rng.choice([1, -1]))


def random_vehicle(rng):
    vehicle_type = rng.choice([0, 0, 0, 9, 9, 5, 3])
    sub_type = rng.choice([0, 0, 0, 2, 3, 4, 9, 1])
    up_z = f32(rng.choice([1.0, 0.3, 0.29999998, 0.1, -0.1, 0.0, -1.0, rng.uniform(-1, 1)]))
    move = (speed(rng, 0.8), speed(rng, 0.8), speed(rng, 0.1))
    turn = (speed(rng, 0.03), speed(rng, 0.03), speed(rng, 0.03))
    time = rng.choice([rng.randrange(1 << 32), rng.randrange(0, 2000), 0xFFFFFF00 + rng.randrange(256)])
    collision = rng.choice([time, (time - 999) & 0xFFFFFFFF, (time - 1000) & 0xFFFFFFFF,
                            (time - 1001) & 0xFFFFFFFF, rng.randrange(1 << 32), 0])
    step = f32(rng.choice([1.0, 0.5, 1.6666666, 0.25, rng.uniform(0.05, 3.0)]))
    passenger = rng.choice([0, 0, PED, OTHER_PED])
    return vehicle_type, sub_type, up_z, move, turn, time, collision, step, passenger


def write_vehicle(oracle, case):
    vehicle_type, sub_type, up_z, move, turn, time, collision, step, passenger = case
    oracle.uc.mem_write(VEHICLE, bytes(0xA00))
    oracle.write(VEHICLE, '<I', bodies.AUTOMOBILE_VTABLE)
    bodies.write_step_out(oracle, VEHICLE, up_z, move, turn, vehicle_type)
    oracle.write(VEHICLE + 0x594, '<I', sub_type)
    oracle.write(VEHICLE + 0x3C, '<I', collision)
    oracle.write(VEHICLE + 0x464, '<I', passenger)
    oracle.write(TIME_MS, '<I', time)
    oracle.write(TIME_STEP, '<f', step)


def fmt_case(case):
    vehicle_type, sub_type, up_z, move, turn, time, collision, step, passenger = case
    who = {0: 0, PED: 1, OTHER_PED: 2}[passenger]
    return (f'{vehicle_type} {sub_type} {fmt_f(up_z)} {fmt_v(move)} {fmt_v(turn)} {time} {collision} '
            f'{fmt_f(step)} {who}')


def read_speeds(oracle):
    move = oracle.read(VEHICLE + 0x44, '<3f')
    turn = oracle.read(VEHICLE + 0x50, '<3f')
    return f'{fmt_v(move)} {fmt_v(turn)}'


def run_jump(oracle, rng, index):
    oracle.start({}, index)
    case = random_vehicle(rng)
    write_vehicle(oracle, case)
    oracle.call(JUMP_OUT, [PED], ecx=VEHICLE)
    result = oracle.uc.reg_read(UC_X86_REG_EAX) & 0xFF
    return f'jump {fmt_case(case)} = {result} {read_speeds(oracle)}'


def run_wait(oracle, rng, index):
    oracle.start({}, index)
    case = random_vehicle(rng)
    write_vehicle(oracle, case)
    kind = rng.choice([0, 0, 1, 2])
    oracle.uc.mem_write(TASK, bytes(0x40))
    oracle.write(TASK + 0x8, '<I', VEHICLE)
    oracle.write(TASK + 0x10, '<I', kind)
    oracle.call(WAIT_PROCESS, [PED], ecx=TASK)
    result = oracle.uc.reg_read(UC_X86_REG_EAX) & 0xFF
    return f'wait {kind} {fmt_case(case)} = {result} {read_speeds(oracle)}'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--seed', type=int, default=20261117)
    parser.add_argument('--cases', type=int, default=4000)
    args = parser.parse_args()
    oracle = bodies.Oracle(args.exe)
    rng = random.Random(args.seed)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    runs = (run_jump, run_wait)
    with args.fixture.open('w', newline='\n') as out:
        out.write(f'# leave car oracle: exe sha256 {base.EXE_HASH}, unicorn {UNICORN_VERSION}, seed {args.seed}\n')
        index = 0
        for run in runs:
            for _ in range(args.cases):
                out.write(run(oracle, rng, index) + '\n')
                index += 1
    print(f'leave car oracle: {len(runs) * args.cases} cases -> {args.fixture}')


if __name__ == '__main__':
    main()

"""Run the 1.0 US gun task at a given frame rate in Unicorn: the oracle of the weapon tick rate.

Usage: python tools/prepare_weapon_tick_oracle.py <gta_sa.exe> <fixture>

The port's weapon tick rate (docs/notes/weapon-tick-rate.ru.md) runs the player's on-foot step as
sub-steps of exactly 1/Hz s inside its fixed step. This script is the executable at that frame
rate: CTimer::UpdateVariables (0x5618D0) gives the time step of a frame of 1000/Hz ms, then each
scene plays a strafe and fire program through CTaskSimpleUseGun (ControlGun 0x61E040,
ControlGunMove 0x61E0C0, ProcessPed 0x62A380 with SetMoveAnim 0x61E3F0, SetPedPosition 0x624ED0)
and RpAnimBlendClumpUpdateAnimations, one call of each per frame, with the frames of each fixed
step of 1/SimHz s planned as the port plans them (every frame ends at a whole millisecond, at or
before the step's end). The input of a fixed step holds for all its frames.

`samp` scenes do what SA-MP 0.3.7 R1 does to the executable: ControlGunMove's FLD at 0x61E0C0
reads the float at its operand 0x61E0C2, which samp.dll points at its own (0x10101758), written
with three times the frame's time step (samp.dll 0x1009B6A0). Unicorn keeps the translated code,
so instead of rewriting the operand the script hooks that FLD: CTimer::ms_fTimeStep holds three
times the step while the FLD runs and the step again at 0x61E0C6, which loads the same float.

Everything else (the animation blocks without keys, the made-up weapon infos and ped, the stubs)
is tools/prepare_use_gun_oracle.py's: the fixture has its format and tests/use_gun_behavior.cpp
replays it, with three more lines: `rate <simHz> <weaponHz> <samp> <time step bits>` before a
scene (weaponHz 0: off, one frame per fixed step), `outer <step end ms> <frames>` before a fixed
step's frames and `sub <previous ms> <ms> <time step bits> <move>` before each frame's calls.
The fixture is derived data and stays in the build directory.
"""
import argparse
from pathlib import Path
import random

from anim_oracle import f32, fbits, hexf
from prepare_use_gun_oracle import CTOR, PED, TASK, TIME_STEP, GunOracle, make_scene, make_info, WEAPON_GROUPS
from prepare_use_gun_oracle import PROCESS, SET_POSITION, CONTROL, CONTROL_MOVE, VEC
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE

UPDATE_VARIABLES = 0x5618D0
TIMER_RATIO, USER_PAUSE, CODE_PAUSE, SNAPSHOT = 0xB7CB2C, 0xB7CB49, 0xB7CB48, 0xC7C714
GUN_MOVE_FLD, GUN_MOVE_NEXT = 0x61E0C0, 0x61E0C6  # FLD [CTimer::ms_fTimeStep] (0xB7CB5C) and the next instruction
# (SimHz, weaponHz, samp): weaponHz 0 is the deviation switched off (one frame per fixed step).
RATES = [(30, 0, 0), (60, 0, 0), (60, 100, 0), (60, 100, 1), (60, 500, 0), (60, 500, 1), (60, 1000, 0), (60, 1000, 1),
         (30, 500, 1), (120, 100, 1)]
STEPS_SECONDS = 0.6


def exe_time_step(o, milliseconds):
    """CTimer::UpdateVariables for a frame of `milliseconds`: millisecondRatio 1, not paused."""
    o.write(TIMER_RATIO, '<I', 1)
    o.write(USER_PAUSE, '<B', 0)
    o.write(CODE_PAUSE, '<B', 0)
    o.write(SNAPSHOT, '<B', 0)
    o.call(UPDATE_VARIABLES, fbits(f32(milliseconds)))
    return o.read(TIME_STEP, '<I')[0]


def plan(cursor, step_end, length):
    """The port's WeaponSubStepClock::Plan: the frames of `length` ms that end at or before step_end."""
    frames = []
    while cursor + length <= step_end:
        frames.append((cursor, cursor + length))
        cursor += length
    return cursor, frames


def program(step, steps):
    """The fixed step's input: (gun command, move x, move y)."""
    t = step / steps
    if t < 0.05:
        return 1, None
    if t < 0.35:
        return 1, (1.0, 0.0)
    if t < 0.55:
        return 2 if t > 0.45 else 1, (-1.0, 0.0)
    if t < 0.65:
        return 2, (0.0, 0.0)
    if t < 0.8:
        return 1, (0.0, -1.0)
    return 1, (0.3, 0.0)


def rate_scene(o, rng, number, sim_hz, weapon_hz, samp, emit):
    s = make_scene(rng)
    # A rifle on foot: aims and fires walking (CANAIM, MOVEAIM, MOVEFIRE, RELOAD), no AIMWITHARM.
    weapons = []
    for type_, _ in s['weapons']:
        info = make_info(rng, rng.choice(WEAPON_GROUPS))
        info['flags'] = 0x1 | 0x10 | 0x20 | 0x1000
        info['fire'] = 1
        info['moveSpeed'] = f32(rng.choice([1.0, 1.2, 1.5]))
        weapons.append((type_, info))
    s.update(weapons=weapons, pedType=0, playerData=True, targetKind=0, taskPosition=[0.0, 0.0, 0.0], counter=0.0,
             command=1, immediate=False)
    ts_bits = exe_time_step(o, 1000.0 / (weapon_hz or sim_hz))
    emit('rate', sim_hz, weapon_hz, samp, '%08x' % ts_bits)
    time_step = f32(bytes_to_float(ts_bits))
    o.new_clump()
    o.setup_ped(s)
    infos = {}
    for slot, (type_, info) in enumerate(s['weapons']):
        infos[o.write_info(type_, s['skill'], info)] = slot
        emit('winfo', slot, type_, s['skill'], info['fire'], info['flags'], info['group'],
             *[hexf(v) for v in info['offset']], hexf(info['moveSpeed']), *[hexf(v) for v in info['loops']])
    emit('scene', number, s['pedType'], int(s['playerData']), s['animGroup'], hexf(s['lookDirection']),
         hexf(s['lookPitch']), hexf(s['moveBlend']), hexf(s['counter']),
         *[hexf(v) for row in s['matrix'] for v in row])
    emit('target', s['targetKind'], hexf(s['targetHealth']), *[hexf(v) for v in s['targetPosition']],
         s['targetBoneId'], *[hexf(v) for v in s['targetBoneOffset']], *[hexf(v) for v in s['targetBone']],
         *[hexf(v) for v in s['hand']])
    emit('camera', hexf(s['fov']), hexf(s['aspect']), *[hexf(v) for v in s['front'] + s['up'] + s['source']],
         hexf(s['whipTime'][0]), hexf(s['whipTime'][1]))
    env = {'ducking': 0, 'flags2': 0x400, 'slot': 0, 'weaponState': 0, 'rotation': f32(rng.uniform(-3.1, 3.1)),
           'chosen': 0, 'freeAim': 1, 'camMode': 0x35, 'timeStep': time_step, 'looking': 1, 'arm': [1, 0],
           'facing': 1, 'duckTask': 1, 'duckInUse': 0, 'duckStop': 0, 'pad': 1, 'walkUpDown': 0, 'walkLeftRight': 0,
           'skill': s['skill'], 'fireState': 1, 'hand': s['hand'], 'targetBone': s['targetBone']}
    o.env = env
    o.apply_env(env)
    emit('task', '00000000', '00000000', '00000000', 1, 1, 0)
    o.call(CTOR, 0, 0, 0, 0, 1, 1, 0, this=TASK)

    def step(name, *args):
        o.apply_env(env)
        o.samp = f32(env['timeStep'] * 3.0) if samp else None
        emit('env', env['ducking'], env['flags2'], env['slot'], env['weaponState'], hexf(env['rotation']),
             env['chosen'], env['freeAim'], env['camMode'], hexf(env['timeStep']), env['looking'], env['arm'][0],
             env['arm'][1], env['facing'], env['duckTask'], env['duckInUse'], env['duckStop'], env['pad'],
             env['walkUpDown'], env['walkLeftRight'], env['fireState'])
        o.calls = []
        result = 0
        if name == 'update':
            o.update(f32(env['timeStep'] * f32(0.02)), True)
        elif name == 'process':
            result = o.call(PROCESS, PED, this=TASK) & 0xFF
        elif name == 'setpos':
            o.call(SET_POSITION, PED, this=TASK)
        elif name == 'control':
            o.call(CONTROL, PED, 0, args[0], this=TASK)
        elif name == 'move':
            o.write(VEC, '<2f', *args)
            o.call(CONTROL_MOVE, VEC, this=TASK)
        emit('op', name, *[hexf(a) if isinstance(a, float) else a for a in args])
        listed, lines = o.associations_out()
        st, pd = o.state(infos, listed)
        emit(st, result)
        emit(pd)
        for line in lines:
            emit(line)
        emit('calls', '|'.join(o.calls) or '-')
        emit('end')
        return result

    steps = int(STEPS_SECONDS * sim_hz)
    length = 1000 // weapon_hz if weapon_hz else 0
    cursor = 0
    ended = False
    for k in range(steps):
        step_end = (k + 1) * 1000 // sim_hz
        if weapon_hz:
            cursor, frames = plan(cursor, step_end, length)
        else:
            frames = [(k * 1000 // sim_hz, step_end)]
        emit('outer', step_end, len(frames))
        command, move = program(k, steps)
        env['walkLeftRight'] = 0 if move is None else int(move[0] * 128)
        env['walkUpDown'] = 0 if move is None else int(move[1] * 128)
        for previous, end in frames:
            emit('sub', previous, end, '%08x' % ts_bits, 1)
            step('update')
            step('control', command, 0)
            if move is not None:
                step('move', f32(move[0]), f32(move[1]))
            if step('process'):
                ended = True
                break
            step('setpos')
        if ended:
            break
    o.samp = None
    emit('endscene')


def bytes_to_float(bits):
    import struct
    return struct.unpack('<f', struct.pack('<I', bits))[0]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    parser.add_argument('--repeat', type=int, default=2, help='scenes per rate')
    args = parser.parse_args()
    o = GunOracle(args.exe)
    o.samp = None

    def samp_fld(uc, address, size, user):
        if o.samp is not None:
            o.write(TIME_STEP, '<f', o.samp if address == GUN_MOVE_FLD else o.env['timeStep'])

    o.uc.hook_add(UC_HOOK_CODE, samp_fld, begin=GUN_MOVE_FLD, end=GUN_MOVE_FLD)
    o.uc.hook_add(UC_HOOK_CODE, samp_fld, begin=GUN_MOVE_NEXT, end=GUN_MOVE_NEXT)
    rng = random.Random(0x5618D0)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    number = 0
    with args.fixture.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *values: output.write(' '.join(map(str, values)) + '\n')
        o.setup_blocks(rng, emit)
        for sim_hz, weapon_hz, samp in RATES:
            for _ in range(args.repeat):
                rate_scene(o, rng, number, sim_hz, weapon_hz, samp, emit)
                number += 1
    identity(args.exe, [], args.fixture, {}, None)
    print('weapon tick oracle: %d scenes at %s -> %s' % (number, ', '.join('%d/%d%s' % (a, b, ' samp' if c else '')
                                                                         for a, b, c in RATES), args.fixture))


if __name__ == '__main__':
    main()

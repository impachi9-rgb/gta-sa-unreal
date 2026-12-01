"""BMX crank and pedal frames over generated rides, run on the executable's own instructions.

Each sequence keeps one CBmx in emulated memory across its steps. A step advances the rider's
animations (a harness standing in for CAnimManager::UpdateAnimations; its result is written to
the fixture as the step's input), calls CBmx::ProcessDrivingAnims (0x6BFB50) and then executes
the end of CBmx::PreRender (0x6C12F2..0x6C143F) on three RwFrames: chainset, pedal_r, pedal_l.
The crank angle carries from step to step, as in the game.
"""
import argparse
import math
from pathlib import Path
import random

from prepare_bike_rider_oracle import RiderOracle, BIKE, PED, MATRIX, HANDLING, BH, SOURCES, matrix
from surfaces_handling_oracle import bits, identity, f32
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_ESI, UC_X86_REG_EBX, UC_X86_REG_FPCW, UC_X86_REG_EIP

FRAMES = 0x4050000            # three RwFrames, 0x100 apart; the modelling matrix is at +0x10
STACK = 0x20e0000             # CBmx::PreRender's frame: the CMatrix at +0x24, saved position at +0x10
NODES = (0x5bc, 0x5c0, 0x5c4)  # m_aBikeNodes[7], [8], [9]
PHASES = ('still', 'pedal', 'sprint', 'coast', 'back', 'lean', 'hop', 'shoot')


def advance(o, ts):
    """Harness: blend and play the associations for one step (not gameplay under test)."""
    step = f32(ts / 50.)
    for aid in sorted(o.assocs):
        a = o.anim(aid)
        blend, delta, time, speed = o.read(a+0x18, '<4f')
        flags = o.read(a+0x2e, '<H')[0]
        total = o.read(0x4030000+aid*0x20+0x10, '<f')[0]
        blend = min(1., max(0., f32(blend + f32(delta*step))))
        if blend <= 0. and delta < 0.:
            o.assocs.discard(aid)
            continue
        if flags & 1:
            time = f32(time + f32(speed*step))
            while time >= total:
                time = f32(time - total)
            while time < 0.:
                time = f32(time + total)
        o.write(a+0x18, '<f', blend)
        o.write(a+0x20, '<f', time)


def pre_render(o):
    """CBmx::PreRender 0x6C12F2..0x6C143F with ESI = the bike and EBX = 0."""
    o.uc.mem_write(STACK, bytes(0x200))
    o.uc.reg_write(UC_X86_REG_ESP, STACK)
    o.uc.reg_write(UC_X86_REG_ESI, BIKE)
    o.uc.reg_write(UC_X86_REG_EBX, 0)
    o.uc.reg_write(UC_X86_REG_FPCW, 0x7f)
    o.uc.emu_start(0x6c12f2, 0x6c143f, count=20000)
    if o.uc.reg_read(UC_X86_REG_EIP) != 0x6c143f:
        raise RuntimeError('PreRender tail did not finish')


def frame_values(o, k):
    m = o.read(FRAMES+0x100*k+0x10, '<16I')
    return [*m[0:3], *m[4:7], *m[8:11], *m[12:15]]


def rest_frame(rng):
    if rng.randrange(4) == 0:
        rot = [1., 0., 0., 0., 1., 0., 0., 0., 1.]
    else:
        rot = [f32(rng.uniform(-1, 1)) for _ in range(9)]
    pos = [rng.choice([0., -0., f32(rng.uniform(-.3, .3))]) for _ in range(3)]
    return rot + pos


def sequences(o, emit, rng):
    for case in range(48):
        model = rng.choice([481, 509, 510])
        seed = rng.getrandbits(32)
        o.seed, o.assocs, o.rotations, o.events = seed, set(), [], 0
        o.player = 1
        o.skill = 1.
        o.uc.mem_write(BIKE, bytes(0x1000)); o.uc.mem_write(PED, bytes(0x800))
        o.write(PED+0x18, '<I', 0x4018000)
        o.write(PED+0x490, '<I', 0x4017000)
        o.write(BIKE+0x14, '<I', MATRIX)
        o.write(BIKE+0x384, '<I', HANDLING)
        o.write(BIKE+0x63c, '<I', BH)
        o.write(BIKE+0x22, '<H', model)
        o.write(BIKE+0x36, '<B', 2)
        o.write(BIKE+0x590, '<2I', 9, 10)
        o.write(BIKE+0x7b4, '<2B', 1, 1)
        o.write(BIKE+0x640, '<i', 15)
        o.write(BIKE+0x4b4, '<B', 2)
        crank = f32(rng.uniform(-6, 0)) if case % 3 else 0.
        o.write(BIKE+0x820, '<f', crank)
        mv, mflat = f32(rng.choice([.3, .55, .8])), f32(rng.choice([-.2, -.3]))
        o.write(BH+0x18, '<f', .75)
        o.write(BH+0x2c, '<2f', .707, -.57)
        o.write(HANDLING+0x88, '<2f', mv, mflat)
        o.write(0xb7cb84, '<I', 1000)
        rests = [rest_frame(rng) for _ in range(3)]
        for k, (node, rest) in enumerate(zip(NODES, rests)):
            frame = FRAMES+0x100*k
            o.uc.mem_write(frame, bytes(0x100))
            o.write(BIKE+node, '<I', frame)
            o.write(frame+0x10, '<3f', *rest[0:3]); o.write(frame+0x20, '<3f', *rest[3:6])
            o.write(frame+0x30, '<3f', *rest[6:9]); o.write(frame+0x40, '<3f', *rest[9:12])
        # A ride already pedalling: BMX_pedal (207) of some length, part way through.
        if rng.randrange(2):
            total = f32(rng.choice([.6667, 1., 2.]))
            o.set_anim(207, [1., 0., f32(rng.uniform(0, total)), 1., 0., total], 3)
        steps = 120
        emit('Q', model, seed, steps, bits(crank), bits(mv), bits(mflat), *(bits(v) for r in rests for v in r))
        phase, left = 'still', 0
        for step in range(steps):
            if left == 0:
                phase, left = rng.choice(PHASES), rng.randrange(8, 30)
            left -= 1
            ts = f32(rng.choice([1., 50./30., 2.]))
            tn = ts
            speed, lean, fwd, gas, brake, pedals = 0., 0., 0., 0., 0., 0.
            if phase == 'pedal':
                speed, gas, pedals = rng.uniform(.05, .4), 1., rng.choice([0., 2., 4.9])
            elif phase == 'sprint':
                speed, gas, pedals = rng.uniform(.02, .6), 1., rng.choice([5.5, 7., 9.])
            elif phase == 'coast':
                speed = rng.uniform(.05, .4)
            elif phase == 'back':
                speed, gas = rng.uniform(-.2, .005), -1.
            elif phase == 'lean':
                speed, gas, lean = rng.uniform(.05, .4), 1., rng.choice([-.8, -.5, .5, .8])
            elif phase in ('hop', 'shoot'):
                speed, gas = rng.uniform(0., .3), rng.choice([0., 1.])
            fwd = rng.choice([0., 0., .2, .5])
            pitch = f32(rng.choice([0., 0., .1, -.1]))
            contacts = rng.randrange(3)
            wheels = [rng.choice([0., 1.]) for _ in range(4)]
            ratios = [rng.choice([.8, 1.]) for _ in range(4)]
            speed, lean, fwd, gas, brake, pedals = map(f32, (speed, lean, fwd, gas, brake, pedals))
            if phase == 'hop' and 206 not in o.assocs:
                o.set_anim(206, [0., 4., 0., 1., 0., 1.], 2)
            if phase == 'shoot' and 202 not in o.assocs:
                o.set_anim(202, [1., 0., 0., 1., 0., 1.], 3)
            if phase not in ('hop', 'shoot'):
                for aid in (206, 202):
                    if aid in o.assocs:
                        o.write(o.anim(aid)+0x1c, '<f', -4.)
            if rng.randrange(10) == 0:
                aid = rng.choice([196, 197, 199])
                o.set_anim(aid, [rng.choice([.2, .6, 1.]), 0., 0., 1., 0., 1.], 2)
            for aid in (196, 197, 199):
                if aid in o.assocs and rng.randrange(6) == 0:
                    o.write(o.anim(aid)+0x1c, '<f', -8.)
            advance(o, ts)
            o.rotations, o.events = [], 0
            o.write(BIKE+0x44, '<3f', 0., speed, 0.)
            o.write(BIKE+0x648, '<f', lean)
            o.write(BIKE+0x650, '<f', fwd)
            o.write(BIKE+0x49c, '<2f', gas, brake)
            o.write(BIKE+0x730, '<4f', *wheels)
            o.write(BIKE+0x720, '<4f', *ratios)
            o.write(BIKE+0x804, '<B', contacts)
            o.write(BIKE+0x818, '<f', pedals)
            o.write(0xb7cb58, '<2f', ts, tn)
            matrix(o, MATRIX, [1, 0, 0, 0, 0, 1, pitch, 0, 0, -pitch, 1, 0, 0, 0, 0, 0])
            emit('I', contacts, *(bits(v) for v in [ts, tn, speed, lean, fwd, gas, brake, pedals, pitch]
                                  + wheels + ratios), *o.animations())
            o.call(0x6bfb50, PED, 0, this=BIKE)
            pre_render(o)
            emit('O', *o.read(BIKE+0x654, '<2I'), *o.read(BIKE+0x820, '<3I'),
                 o.read(BIKE+0x614, '<B')[0], o.read(BIKE+0x834, '<B')[0],
                 o.events, len(o.rotations), *(bits(v) for v in o.rotations), o.rand(), *o.animations())
            emit('F', *(v for k in range(3) for v in frame_values(o, k)))


def main():
    p = argparse.ArgumentParser(); p.add_argument('exe', type=Path); p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path); a = p.parse_args()
    o = RiderOracle(a.exe); a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        emit = lambda *v: f.write(' '.join(map(str, v))+'\n')
        sequences(o, emit, random.Random(0xB3C0))
    identity(a.exe, [], a.output, SOURCES, a.upstream)


if __name__ == '__main__':
    main()

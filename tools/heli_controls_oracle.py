"""Native keyboard control selection and PreRender angle fragments."""
import random
from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_ESI


def control_and_angle_scenes(exe, output):
    o = PopulationOracle(exe)
    obj = 0x4000000
    values = {}
    def service(uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == 0x6c4b4f:
            uc.reg_write(UC_X86_REG_EIP, 0x3000000)
            return
        result = 0x4004000 if address == 0x53fb70 else values[address]
        ret = o.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp+4)
        uc.reg_write(UC_X86_REG_EIP, ret)
    addresses = [0x53fb70, 0x5403f0, 0x540080, 0x53fb80, 0x53fbd0, 0x53fdd0, 0x53fe10, 0x6c4b4f]
    for address in addresses:
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(0x6c4830)
    for case in range(500):
        lr,ud = rng.choice([-200,-128,-1,0,1,128,200]),rng.choice([-200,-128,0,128,200])
        accel,brake,left,right = rng.randrange(256),rng.randrange(256),rng.randrange(2),rng.randrange(2)
        values.update({0x5403f0:accel,0x540080:brake,0x53fb80:lr,0x53fbd0:ud,0x53fdd0:left,0x53fe10:right})
        o.write(0xb6ec2e,'<B',0)
        o.call(0x6c4830,0,this=obj)
        result=o.read(obj+0x98c,'<4I')
        output.write('K '+' '.join(map(str,[lr,ud,accel,brake,left,right,*result]))+'\n')
    for case in range(500):
        model=rng.choice([487,469,447,488,497,417,465,563])
        speed,dt,main,tail=map(f32,[rng.uniform(-.1,.4),rng.choice([0.,1.,50./30.,3.]),rng.uniform(-10,10),rng.uniform(-10,10)])
        o.write(obj+0x22,'<H',model);o.write(obj+0x84c,'<f',speed)
        o.write(obj+0x9a0,'<2f',main,tail);o.write(0xb7cb5c,'<f',dt)
        o.uc.reg_write(UC_X86_REG_ESI,obj)
        o.uc.reg_write(UC_X86_REG_ESP,0x20f0000)
        o.uc.emu_start(0x6c5605,0x6c56e9,count=10000)
        output.write('A '+' '.join(map(str,[model,bits(speed),bits(dt),bits(main),bits(tail),*o.read(obj+0x9a0,'<2I')]))+'\n')


def player_control_scenes(exe, output):
    """All of CHeli::ProcessControlInputs (0x6C4830..0x6C4E50): mouse flying with
    m_nLastControlInput, the horn's hover, the DisablePlayerControls speed cap and the damaged
    helicopter's spin. Pad getters, GetHorn and KeepAreaAroundPlayerClear are host inputs."""
    import math
    o = PopulationOracle(exe)
    from prepare_ped_physics_oracle import SSE2_AVAILABLE
    o.write(SSE2_AVAILABLE, '<I', 1)
    from unicorn.x86_const import UC_X86_REG_MXCSR
    o.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
    obj, matrix, handling, pad = 0x4000000, 0x4003000, 0x4002800, 0x4004000
    values = {}
    kept = []
    def service(uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        if address == 0x53fb70:
            result = pad
        elif address == 0x60c1e0:
            kept.append(1)
            result = 0
        else:
            result = values[address]
        ret = o.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp+4)
        uc.reg_write(UC_X86_REG_EIP, ret)
    for address in [0x53fb70, 0x5403f0, 0x540080, 0x53fb80, 0x53fbd0, 0x53fdd0, 0x53fe10, 0x53fee0, 0x60c1e0]:
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(0x6c4b4f)
    for case in range(1500):
        lr, ud = rng.choice([-128, 0, 0, 0, 64, 128]), rng.choice([-128, 0, 0, 0, 128])
        accel, brake, left, right = rng.choice([0, 255, rng.randrange(256)]), rng.choice([0, 0, 255]), rng.randrange(2), rng.randrange(2)
        horn = rng.randrange(3) == 0
        disable = rng.randrange(5) == 0
        mouse_look = rng.randrange(6) == 0
        use_mouse, mouse_flying = rng.randrange(4) != 0, rng.randrange(4) != 0
        last = rng.choice([0, 2, 2, 1])
        mx = f32(rng.choice([0., 0., rng.uniform(-60, 60), 3.]))
        my = f32(rng.choice([0., 0., rng.uniform(-60, 60), -2.]))
        yaw, pitch, roll = rng.uniform(-3, 3), rng.uniform(-1.5, 1.5), rng.uniform(-3.2, 3.2)
        c, s, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
        m = list(map(f32, [c*cr+s*sp*sr, s*cr-c*sp*sr, cp*sr, -s*cp, c*cp, sp,
                           -c*sr+s*sp*cr, -s*sr-c*sp*cr, cp*cr]))
        if case % 50 == 0:
            m = [0., 0., 1., 0., 1., 0., 0., 0., 0.]  # right straight up: a zero level cross product
        move = [f32(rng.choice([rng.uniform(-.6, .6), 0.])) for _ in range(3)]
        controls = [f32(rng.choice([0., rng.uniform(-1.2, 1.2), .3, -.49])) for _ in range(4)]
        stab = [f32(rng.choice([1.5, rng.uniform(0, 10)])) for _ in range(2)]
        health = f32(rng.choice([1000., 250., 249.9, 100., -5.]))
        dt = f32(rng.choice([1., 50./30., 0., 2.5]))
        o.uc.mem_write(obj, bytes(0x1000))
        o.uc.mem_write(pad, bytes(0x200))
        o.write(obj+0x14, '<I', matrix)
        o.write(matrix, '<3f', *m[0:3]); o.write(matrix+0x10, '<3f', *m[3:6]); o.write(matrix+0x20, '<3f', *m[6:9])
        o.write(obj+0x388, '<I', handling)
        o.write(handling+0x1c, '<f', stab[1]); o.write(handling+0x24, '<f', stab[0])
        o.write(obj+0x44, '<3f', *move)
        o.write(obj+0x4c0, '<f', health)
        o.write(obj+0x98c, '<4f', *controls)
        o.write(pad+0x2c, '<H', 1 if mouse_look else 0)
        o.write(pad+0x10e, '<H', 1 if disable else 0)
        o.write(0xb6ec2e, '<B', use_mouse); o.write(0xc1cc03, '<B', mouse_flying)
        o.write(0xc1cc04, '<i', last)
        o.write(0xb73424, '<2f', mx, my)
        o.write(0xb7cb5c, '<f', dt)
        values.update({0x5403f0: accel, 0x540080: brake, 0x53fb80: lr, 0x53fbd0: ud,
                       0x53fdd0: left, 0x53fe10: right, 0x53fee0: int(horn)})
        kept.clear()
        o.call(0x6c4830, 0, this=obj)
        result = [*o.read(obj+0x98c, '<4I'), *o.read(obj+0x44, '<3I'), o.read(0xc1cc04, '<i')[0], len(kept)]
        inputs = [lr, ud, accel, brake, left, right, int(horn), int(disable), int(mouse_look), int(use_mouse),
                  int(mouse_flying), last, bits(mx), bits(my), *map(bits, m), *map(bits, move),
                  *map(bits, controls), *map(bits, stab), bits(health), bits(dt)]
        output.write('P '+' '.join(map(str, inputs + result))+'\n')

"""Run complete CVehicle::FlyingControl with explicit FLIGHTMODEL_HELI controls."""
import math
import random
from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, f32


def flight_scenes(exe, output):
    o = PopulationOracle(exe)
    from prepare_ped_physics_oracle import SSE2_AVAILABLE
    o.write(SSE2_AVAILABLE, "<I", 1)
    from unicorn.x86_const import UC_X86_REG_MXCSR
    o.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
    rng = random.Random(0x6d85f0)
    obj, matrix, handling = 0x4000000, 0x4003000, 0x4004000
    for case in range(1000):
        yaw,pitch,roll = (rng.uniform(-3,3),rng.uniform(-1,1),rng.uniform(-3,3)) if case > 100 else (0.,0.,0.)
        c,s,cp,sp,cr,sr = math.cos(yaw),math.sin(yaw),math.cos(pitch),math.sin(pitch),math.cos(roll),math.sin(roll)
        m = list(map(f32,[c*cr+s*sp*sr,s*cr-c*sp*sr,cp*sr,-s*cp,c*cp,sp,
                          -c*sr+s*sp*cr,-s*sr-c*sp*cr,cp*cr,0.,0.,rng.choice([0.,100.,799.,800.,801.,900.])]))
        mass,turn = f32(rng.uniform(500,5000)),f32(rng.uniform(1000,10000))
        move = [f32(rng.uniform(-.5,.5)) for _ in range(3)]
        angular = [f32(rng.uniform(-.05,.05)) for _ in range(3)]
        com = [f32(rng.uniform(-.2,.2)) for _ in range(3)]
        wind = [f32(rng.uniform(-.1,.1)),f32(rng.uniform(-.1,.1)),0.]
        controls = [f32(rng.uniform(-1,1)) for _ in range(4)]
        dt = f32(rng.choice([0.,1.,50./30.,2.]))
        mission = rng.randrange(2)
        h = list(map(f32,[.5,.01,.002,.003,.002,.003,.001,.003,.001,.1,.002,0.,0.,.1,.995,
                         .98,.98,.98,*(rng.choice([[0.,0.,0.],[.5,.5,10.]]) if case > 100 else [0.,0.,0.])]))
        if case >= 700:
            mass,turn = f32(5000.),f32(29270.8)
            h=list(map(f32,[.6,.85,-.0005,.005,.03,.001,1.5,.001,1.5,.6,.002,.2,1.,.2,.9985,
                            .992,.992,.996,.5,.5,10.]))
        minimum_tilt = case >= 700 and case % 17 == 0
        o.uc.mem_write(obj,bytes(0x1000))
        o.write(obj+0x14,'<I',matrix);o.write(obj+0x388,'<I',handling)
        o.write(obj+0x36,'<B',2);o.write(obj+0x22,'<H',487)
        o.write(obj+0x590,'<2I',4,4)
        o.write(obj+0x4a4,'<B',2 if mission else 1)
        o.write(obj+0x40,'<I',2)
        o.write(obj+0x428,'<I',0x10000000 if minimum_tilt else 0)
        o.write(obj+0x8c,'<2f',mass,turn)
        o.write(obj+0x44,'<6f',*move,*angular)
        o.write(obj+0xa4,'<3f',*com)
        raw=[]
        for i in range(4):raw += m[i*3:i*3+3]+[0.]
        o.write(matrix,'<16f',*raw)
        o.write(handling,'<I21f',0,*h)
        o.write(0xb7cb5c,'<f',dt);o.write(0xc813e0,'<3f',*wind)
        o.call(0x6d85f0,6,*(bits(x) for x in controls),this=obj)
        values = m+[mass,turn]+move+angular+com+wind+controls+[dt]+h
        result=o.read(obj+0x44,'<6I')
        output.write('F '+' '.join(map(str,[mission | (int(minimum_tilt)<<1),*(bits(x) for x in values),*result]))+'\n')


"""Run complete CVehicle::FlyingControl with explicit FLIGHTMODEL_PLANE controls."""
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
    rng = random.Random(0x6d85f3)
    obj, matrix, handling = 0x4000000, 0x4003000, 0x4004000
    for case in range(1600):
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
        gear=f32(rng.choice([0.,.02,.5,.999,1.,-.02,-1.]))
        contact=case%3==0
        tail=f32(rng.uniform(-8,-2))
        h = list(map(f32,[.5,.01,.002,.003,.002,.003,.001,.003,.001,.1,.002,0.,0.,.1,.995,
                         .98,.98,.98,*(rng.choice([[0.,0.,0.],[.5,.5,10.]]) if case > 100 else [0.,0.,0.])]))
        # Real Rustler and Dodo coefficients; synthetic cases exercise resistance branches.
        if case >= 700:
            mass,turn=f32(5000.),f32(27083.3)
            if case%2:
                h=list(map(f32,[.5,.3,-.0001,.004,.1,.002,-.002,.0002,.002,.008,.1,.2,1.2,.2,1.,
                                .998,.998,.99,10.,20.,0.]))
            else:
                h=list(map(f32,[.5,.4,-.00015,.002,.1,.003,-.002,.0003,.002,.02,.15,1.,1.,.2,1.,
                                .998,.998,.995,20.,50.,20.]))
        if case < 60:
            move=list(map(f32,[0.,[0.,.01,.2,.5,1.5,-.2][case%6],[-.3,0.,.3][case%3]]))
            angular=[0.,0.,0.];controls=[0.,0.,0.,f32([-1.,0.,1.][case%3])]
        if case in (61,62,63,64):
            h[1]=f32([-.3,1.,1.2,0.][case-61]);dt=1.;move=[0.,.5,0.]
        if case==65:
            angular=[.3,-.4,.6];dt=1.;move=[0.,2.,0.]
        o.uc.mem_write(obj,bytes(0x1000))
        o.write(obj+0x14,'<I',matrix);o.write(obj+0x388,'<I',handling)
        o.write(obj+0x36,'<B',2);o.write(obj+0x48b,'<B',255);o.write(obj+0x22,'<H',476)
        o.write(obj+0x590,'<2I',0,4)
        o.write(obj+0x7d4,'<4f',*([.5,1.,1.,1.] if contact else [1.]*4))
        o.write(obj+0x9cc,'<f',gear)
        o.write(0xa9b0c8+476*4,'<I',0x4005000)
        o.write(0x4005000+0x14,'<I',0x4006000)
        o.write(0x4006000+4,'<f',tail)
        o.write(obj+0x4a4,'<B',2 if mission else 1)
        o.write(obj+0x40,'<I',2)
        o.write(obj+0x428,'<I',0)
        o.write(obj+0x8c,'<2f',mass,turn)
        o.write(obj+0x44,'<6f',*move,*angular)
        o.write(obj+0xa4,'<3f',*com)
        raw=[]
        for i in range(4):raw += m[i*3:i*3+3]+[0.]
        o.write(matrix,'<16f',*raw)
        o.write(handling,'<I21f',0,*h)
        o.write(0xb7cb5c,'<f',dt);o.write(0xc813e0,'<3f',*wind)
        o.call(0x6d85f0,3,*(bits(x) for x in controls),this=obj)
        values = [gear,tail]+m+[mass,turn]+move+angular+com+wind+controls+[dt]+h
        result=(*o.read(obj+0x44,'<6I'),o.read(obj+0x9a0,'<I')[0])
        output.write('F '+' '.join(map(str,[mission | (int(contact)<<2),*(bits(x) for x in values),*result]))+'\n')

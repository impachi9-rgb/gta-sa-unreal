"""Native CPlane input/gear, propeller and phase stages, with host CPad getters."""
import random
from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits,f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX,UC_X86_REG_EIP,UC_X86_REG_ESP,UC_X86_REG_ESI,UC_X86_REG_FPCW,UC_X86_REG_EBP

OBJ,MATRIX,HANDLING,FLYING,PAD=0x4000000,0x4003000,0x4004000,0x4005000,0x4006000

def stages(exe,out):
    o=PopulationOracle(exe);rng=random.Random(0x6cadd0);values={};called=[];gear_angles=[]
    def service(uc,address,size,data):
        sp=uc.reg_read(UC_X86_REG_ESP);pop=0
        if address==0x6dba30:
            gear_angles.append(o.read(sp+12,'<I')[0]);result=0;pop=16
        elif address==0x6d85f0:
            called.append(o.read(sp+4,'<5I'));result=0;pop=20
        else: result=PAD if address==0x53fb70 else values[address]
        ret=o.read(sp,'<I')[0];uc.reg_write(UC_X86_REG_EAX,result&0xffffffff)
        uc.reg_write(UC_X86_REG_ESP,sp+4+pop);uc.reg_write(UC_X86_REG_EIP,ret)
    for address in [0x53fb70,0x5403f0,0x540080,0x53fb80,0x53fbd0,0x53fdd0,0x53fe10,0x6d85f0,0x6dba30]:
        o.uc.hook_add(UC_HOOK_CODE,service,begin=address,end=address)
    def setup(model):
        o.uc.mem_write(OBJ,bytes(0x1100));o.uc.mem_write(PAD,bytes(0x200))
        o.write(OBJ+0x14,'<I',MATRIX);o.write(OBJ+0x384,'<2I',HANDLING,FLYING)
        o.write(OBJ+0x22,'<H',model);o.write(OBJ+0x36,'<B',2)
        o.write(OBJ+0x4c0,'<f',1000.)
        o.write(MATRIX,'<16f',1.,0.,0.,0.,0.,1.,0.,0.,0.,0.,1.,0.,0.,0.,0.,0.)
        o.write(0xb6ec2e,'<B',0)
    for case in range(800):
        model=rng.choice([476,593]);setup(model)
        lr,ud=rng.choice([-200,-128,0,128,200]),rng.choice([-200,-128,0,128,200])
        accel,brake,left,right=rng.randrange(256),rng.randrange(256),rng.randrange(2),rng.randrange(2)
        values.update({0x5403f0:accel,0x540080:brake,0x53fb80:lr,0x53fbd0:ud,0x53fdd0:left,0x53fe10:right})
        dt=f32(rng.choice([0.,1.,50./30.,3.]));o.write(0xb7cb5c,'<f',dt)
        initial=[f32(rng.uniform(-1.1,1.1)) for _ in range(3)]
        gear=f32(rng.choice([0.,.02,.99,1.,-.01,-.99]));drag=f32(rng.choice([10.,12.]))
        resistance=f32(rng.choice([.2,.5,1.]));lock=f32(45.)
        move=[f32(rng.uniform(-.4,.4)) for _ in range(3)]
        contact=rng.randrange(2);toggle=rng.randrange(2)
        o.write(PAD+0x26,'<h',255 if toggle else 0)
        o.write(OBJ+0x988,'<3f',*initial);o.write(OBJ+0x9cc,'<f',gear)
        o.write(OBJ+0x98,'<f',.005);o.write(OBJ+0x44,'<3f',*move)
        o.write(HANDLING+0x10,'<f',drag);o.write(HANDLING+0xa0,'<f',lock)
        o.write(FLYING+0x30,'<f',resistance)
        o.write(OBJ+0x7d4,'<4f',*([.5,1.,1.,1.] if contact else [1.]*4))
        o.call(0x6cadd0,0,this=OBJ)
        result=[*o.read(OBJ+0x988,'<4I'),o.read(OBJ+0x494,'<I')[0],*o.read(OBJ+0x49c,'<2I'),
                o.read(OBJ+0x9cc,'<I')[0],o.read(OBJ+0x98,'<I')[0],*o.read(OBJ+0x5a5,'<4B')]
        floats=[dt,*initial,gear,drag,resistance,lock,*move]
        out.write('K '+' '.join(map(str,[model,lr,ud,accel,brake,left,right,contact,toggle,*(bits(x) for x in floats),*result]))+'\n')
    for case in range(1200):
        model=rng.choice([476,593]);setup(model);called.clear()
        status=rng.randrange(10);flags=rng.choice([0x10,0,0x40000010]);records=rng.randrange(7)
        dt,speed,throttle,z=map(f32,[rng.choice([0.,1.,50./30.,3.]),rng.choice([0.,.001,.05,.18,.34,rng.uniform(0.,.5)]),rng.uniform(-1,1),rng.choice([0.,800.,801.,825.,900.])])
        move=[f32(rng.uniform(-.12,.12)) for _ in range(3)]
        o.write(OBJ+0x36,'<B',(status<<3)|2);o.write(OBJ+0x428,'<I',flags);o.write(OBJ+0xb8,'<B',records)
        o.write(OBJ+0x9c4,'<f',speed);o.write(OBJ+0x994,'<f',throttle);o.write(OBJ+0x44,'<3f',*move)
        o.write(MATRIX+0x38,'<f',z);o.write(0xb7cb5c,'<f',dt)
        o.call(0x6cb7c0,this=OBJ)
        result=[o.read(OBJ+0x9c4,'<I')[0],o.read(OBJ+0x994,'<I')[0],o.read(OBJ+0x428,'<I')[0],o.read(OBJ+0xb8,'<B')[0],int(bool(called))]
        out.write('P '+' '.join(map(str,[model,status,flags,records,*(bits(x) for x in [dt,speed,throttle,z,*move]),*result]))+'\n')
    for case in range(300):
        setup(476);speed,dt,phase=map(f32,[rng.uniform(-.1,.5),rng.choice([0.,1.,3.]),rng.uniform(-10,10)])
        o.write(OBJ+0x9c4,'<2f',speed,phase);o.write(0xb7cb5c,'<f',dt)
        o.uc.reg_write(UC_X86_REG_ESI,OBJ);o.uc.reg_write(UC_X86_REG_ESP,0x20f0000)
        o.uc.emu_start(0x6c96a5,0x6c96e9,count=10000)
        out.write('A '+' '.join(map(str,[bits(speed),bits(dt),bits(phase),o.read(OBJ+0x9c8,'<I')[0]]))+'\n')

    for case in range(200):
        setup(476);stall=rng.choice([0,1,20,33,65535,65536,0xffffffff,rng.getrandbits(32)])
        o.write(OBJ+0x9a0,'<I',stall);o.uc.reg_write(UC_X86_REG_ESI,OBJ)
        o.uc.reg_write(UC_X86_REG_ESP,0x20f0000)
        o.uc.emu_start(0x6c9318,0x6c9346,count=1000)
        out.write('T '+' '.join(map(str,[stall,o.read(OBJ+0x9a0,'<I')[0],o.read(OBJ+0x1b4,'<H')[0]]))+'\n')

    for case in range(400):
        setup(476)
        lateral,pitch,roll,gear,phase=map(f32,[rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(0,6.28)])
        o.write(OBJ+0x988,'<3f',lateral,pitch,roll);o.write(OBJ+0x9cc,'<f',gear);o.write(OBJ+0x9c8,'<f',phase)
        flap=f32(f32(1.-abs(gear))*f32(.3))
        results=[]
        for start,end,offset,flap_offset in [(0x6c97ab,0x6c97cc,-4,0),(0x6c9c46,0x6c9c60,0x14,0),
                 (0x6c9be3,0x6c9bff,0x14,0),(0x6c9a69,0x6c9a82,0,0x18),(0x6c9956,0x6c9974,-4,0x14)]:
            sp=0x20f0000;o.uc.reg_write(UC_X86_REG_ESP,sp);o.uc.reg_write(UC_X86_REG_ESI,OBJ)
            o.uc.reg_write(UC_X86_REG_FPCW,0x7f)
            if flap_offset:o.write(sp+flap_offset,'<f',flap)
            o.uc.emu_start(start,end,count=1000);results.append(o.read(sp+offset,'<I')[0])
        gear_angles.clear();sp=0x20f0000
        o.uc.reg_write(UC_X86_REG_ESP,sp);o.uc.reg_write(UC_X86_REG_ESI,OBJ);o.uc.reg_write(UC_X86_REG_EBP,0xffffffff)
        o.uc.emu_start(0x6c9db1,0x6c9ee3,count=1000)
        if len(gear_angles)!=2:raise RuntimeError('gear angle fragment did not execute twice')
        results+=gear_angles
        o.uc.reg_write(UC_X86_REG_ESP,sp);o.write(sp+0x14,'<f',1.)
        o.uc.emu_start(0x6c9cbb,0x6c9ccf,count=1000);results.append(o.read(sp-8,'<I')[0])
        out.write('S '+' '.join(map(str,[*(bits(x) for x in [lateral,pitch,roll,gear,phase]),*results]))+'\n')

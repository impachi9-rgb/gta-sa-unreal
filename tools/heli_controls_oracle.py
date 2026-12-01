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

"""Heli presentation: native bodies, RenderWare/FX/audio/allocation services; no base automobile teardown."""
import random
from exe_oracle import ExeOracle,Fixture,bits,oracle_arguments
from unicorn.x86_const import UC_X86_REG_ECX,UC_X86_REG_ESP

HELI=ExeOracle.DATA
MODEL,ARRAY,SRC,DST= [HELI+i for i in (0x2000,0x3000,0x4000,0x4100)]
LIGHTS=0xC1C990


def main():
    args=oracle_arguments(__doc__,seed=139)
    o=ExeOracle(args.exe);rng=random.Random(args.seed);events=[];atomics=[]
    def colours(oracle,arg):
        assert o.uc.reg_read(UC_X86_REG_ECX)==MODEL
        events.extend([1,*[arg(i) for i in range(4)]])
    def objects(oracle,arg):
        assert arg(1)==0x6A0750
        events.extend([2,arg(0)])
        o.write(arg(2),'<I',atomics[arg(0)-1])
    def alpha(oracle,arg):events.extend([3,arg(0),arg(1)])
    def render(oracle,arg):
        assert o.uc.reg_read(UC_X86_REG_ECX)==HELI
        events.append(4)
    def kill(oracle,arg):events.extend([5,o.uc.reg_read(UC_X86_REG_ECX)])
    def destroy(oracle,arg):events.extend([6,arg(0)])
    def free(oracle,arg):events.extend([7,int(arg(0)==ARRAY)])
    def audio(oracle,arg):
        assert o.uc.reg_read(UC_X86_REG_ECX)==HELI+0x138
        events.append(8)
    for address,callback,pop in [(0x4C84B0,colours,16),(0x7F1200,objects,0),(0x6D2960,alpha,0),
        (0x534310,render,0),(0x4AA3F0,kill,0),(0x4A9810,destroy,4),(0x8213AE,free,0),(0x4FB8C0,audio,0)]:
        o.service(address,callback,pop=pop)
    def light():return [*[bits(rng.uniform(-1000,1000)) for _ in range(8)],rng.getrandbits(32),rng.randrange(256),rng.randrange(256)]
    def put_state(values):
        o.write(0xC1C964,'<3I',*values[:3]);o.write(0x8D338C,'<B',values[3])
        for i in range(2):
            v=values[4+11*i:15+11*i];o.write(LIGHTS+0x4C*i,'<9I2B',*v)
    def state():
        values=[*o.read(0xC1C964,'<3I'),o.read(0x8D338C,'<B')[0]]
        for i in range(2):values.extend(o.read(LIGHTS+0x4C*i,'<9I2B'))
        return values
    with Fixture(args.fixture) as f:
        for case in range(256):
            o.zero(HELI,0xB00);time=rng.getrandbits(32) if case else 0xFFFFFFFF
            cs=[rng.randrange(256) for _ in range(4)]
            frames=[i+1 if case&(1<<i) else 0 for i in range(4)]
            atomics[:]=[rng.choice([0,17,29]) for _ in range(4)]
            o.write(HELI+0x22,'<h',497);o.write(0xA9B0C8+497*4,'<I',MODEL)
            o.write(HELI+0x434,'<4B',*cs);o.write(0xB7CB84,'<I',time)
            for offset,frame in zip([0x678,0x680,0x67C,0x684],frames):o.write(HELI+offset,'<I',frame)
            events.clear();o.call(0x6C4400,this=HELI)
            f.emit('R',time,*cs,*frames,*atomics,o.read(HELI+0x4D0,'<I')[0],*events)
        for case in range(96):
            o.zero(HELI,0xB00);model=[425,447,476,487,497,520,548,400][case%8]
            o.write(HELI+0x22,'<h',model)
            count=o.call(0x6D3F30,this=HELI);assert count<=6
            flashes=[rng.choice([0,17,29]) for _ in range(6)]
            exists=case%3!=0
            o.write(ARRAY,'<6I',*flashes);o.write(HELI+0xA0C,'<I',ARRAY if exists else 0)
            events.clear();o.write(0,'<I',0xFFFFFFFF)
            o.uc.reg_write(UC_X86_REG_ECX,HELI);o.uc.reg_write(UC_X86_REG_ESP,o.STACK+o.STACK_SIZE-0x1000)
            o.run(0x6C4340,0x6C43D8) # before the base CAutomobile destructor, not a stub
            f.emit('D',int(exists),count,*flashes,int(o.read(HELI+0xA0C,'<I')[0]!=0),*events)
        for case in range(128):
            initial=[rng.getrandbits(32),rng.getrandbits(32),case%2,case%2,*light(),*light()]
            put_state(initial);o.call(0x6C4560);f.emit('I',*initial,*state())
            put_state(initial);added=light();o.write(SRC,'<3I',*added[:3]);o.write(DST,'<3I',*added[3:6])
            o.call(0x6C45B0,SRC,DST,*added[6:])
            f.emit('A',*initial,*added,*state())
        for flags in range(256):
            o.write(HELI+0x42A,'<B',flags);o.call(0x6C4550,this=HELI)
            f.emit('F',flags,o.read(HELI+0x42A,'<B')[0])
        wheel=o.call(0x6C4320,0,this=HELI)&255
        tyre=o.call(0x6C4330,0,0,this=HELI)&255
        o.call(0x6C4640)
        f.emit('N',wheel,tyre)


if __name__=='__main__':main()

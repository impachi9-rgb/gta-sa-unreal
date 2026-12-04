"""Plane-owned initialization/cleanup and gear setters; base automobile lifetime excluded."""
import random
from exe_oracle import ExeOracle,Fixture,bits,oracle_arguments
from unicorn.x86_const import UC_X86_REG_ECX,UC_X86_REG_ESP,UC_X86_REG_ESI,UC_X86_REG_EDI
P=ExeOracle.DATA;MODEL=P+0x2000;ARRAY=P+0x3000;HANDLING=P+0x4000;FLY=P+0x5000
FLOATS=[0x988,0x98C,0x990,0x994,0x998,0x9C4,0x9C8,0x9CC,0x9A4,0x9B4,0x9B8,0x9A8,0x9AC,0x9B0,0x9BC,0x99C]
FIELDS=[*( (x,'I') for x in FLOATS),*((x,'I') for x in [0x9A0,0x9C0,0x9D0,0x9DC,0x9E0,0x9D4,0x9F8,0x9E8,0x9EC,0x9F0,0x9F4]),
 (0x9D8,'B'),(0x429,'B'),(0x42C,'B'),(0xA00,'B'),(0x40,'I'),(0x594,'I'),(0x4A6,'H'),(0x86C,'H'),
 *((x,'I') for x in [0x838,0x83C,0x840,0x844]),(0x5E8,'I'),(0x5EC,'I'),(0x5F0,'H'),(0x5F2,'B'),(0x5F3,'B'),
 (0x5F4,'I'),(0x5F8,'I'),(0x5FC,'I'),(0x5AB,'B'),(0x6AC,'h'),(0x6AE,'h'),*((x,'I') for x in [0x6B0,0x6B4,0x6B8,0x6BC,0x6C0,0x6C4,0x6C8])]


def main():
    args=oracle_arguments(__doc__,seed=166);o=ExeOracle(args.exe);rng=random.Random(args.seed);events=[];wheel=[]
    def wheel_pos(oracle,arg):
        events.extend([1,arg(0),arg(2)])
        o.write(arg(1),'<3I',0,0,wheel[arg(0)*2+arg(2)])
    def first(oracle,arg):
        node=arg(0);events.extend([2,node]);return P+0x6000+node*16
    def kill(oracle,arg):events.extend([3,o.uc.reg_read(UC_X86_REG_ECX)])
    def destroy(oracle,arg):events.extend([4,arg(0)])
    def free(oracle,arg):events.extend([5,int(arg(0)==ARRAY)])
    def audio(oracle,arg):events.append(6)
    for a,h,pop in [(0x4C7D20,wheel_pos,12),(0x7348C0,first,0),(0x4AA3F0,kill,0),(0x4A9810,destroy,4),(0x8213AE,free,0),(0x4FB8C0,audio,0)]:o.service(a,h,pop=pop)
    def snapshot():return [o.read(P+a,'<'+fmt)[0] for a,fmt in FIELDS]
    def seed():
        o.zero(P,0xB00)
        for a,fmt in FIELDS:
            value=bits(rng.uniform(-50,50)) if fmt=='I' else rng.randrange(128)
            if fmt=='h':value=rng.choice([-1,9])
            if a==0xA00:value=rng.randrange(2)
            o.write(P+a,'<'+fmt,value)
    with Fixture(args.fixture) as f:
        for case in range(96):
            seed();model=[520,476,512,519,553,539,513,592][case%8];limit=rng.randrange(65536)
            initial=snapshot();wheel[:]=[bits(rng.uniform(-5,5)) for _ in range(8)]
            o.write(P+0x22,'<h',model);o.write(0xA9B0C8+model*4,'<I',MODEL);o.write(0x8D33C4,'<H',limit)
            for node in [4,5,7]:o.write(P+0x648+node*4,'<I',node);o.write(P+0x6000+node*16+2,'<B',255)
            events.clear();o.uc.reg_write(UC_X86_REG_ESI,P);o.uc.reg_write(UC_X86_REG_EDI,model);o.uc.reg_write(UC_X86_REG_ESP,o.STACK+o.STACK_SIZE-0x1000)
            o.run(0x6C8E52,0x6C912A)
            f.emit('C',model,limit,*initial,*wheel,*snapshot(),*[o.read(P+0x6000+n*16+2,'<B')[0] for n in [4,5,7]],*events)
        for case in range(96):
            seed();model=[425,476,520,592][case%4];o.write(P+0x22,'<h',model);count=o.call(0x6D3F30,this=P)
            flashes=[rng.choice([0,17,29]) for _ in range(6)];effects=[rng.choice([0,17,29]) for _ in range(5)];exists=case%3!=0
            o.write(ARRAY,'<6I',*flashes);o.write(P+0x9D4,'<I',ARRAY if exists else 0);o.write(P+0x9E8,'<5I',*effects)
            events.clear();o.write(0,'<I',0xFFFFFFFF);o.uc.reg_write(UC_X86_REG_ECX,P);o.uc.reg_write(UC_X86_REG_ESP,o.STACK+o.STACK_SIZE-0x1000)
            o.run(0x6C9160,0x6C9234)
            f.emit('D',int(exists),count,*flashes,*effects,int(o.read(P+0x9D4,'<I')[0]!=0),*o.read(P+0x9E8,'<5I'),*events)
        for case in range(384):
            o.write(P+0x384,'<I',HANDLING);o.write(P+0x388,'<I',FLY)
            drag,mult=[bits(rng.uniform(-50,50)) for _ in range(2)]
            if case < 8:
                drag=[1, bits(1e-40), bits(1e-38), bits(1e-38), bits(1e38), bits(1e38), bits(-1e-40), bits(-1e-40)][case]
                mult=bits(1e30 if case < 4 or case >= 6 else 1e-30)
            o.write(HANDLING+0x10,'<I',drag);o.write(FLY+0x30,'<I',mult)
            up=case%2;o.call(0x6CAC20 if up else 0x6CAC70,this=P)
            f.emit('G',up,drag,mult,o.read(P+0x9CC,'<I')[0],o.read(P+0x98,'<I')[0],*o.read(P+0x5A5,'<4B'))
            time=[0,19999,20000,0xFFFFFFFF][case%4] if case<4 else rng.getrandbits(32)
            o.write(0xB7CB84,'<I',time);o.call(0x6CAB90,this=P);f.emit('T',time,o.read(P+0x9C0,'<I')[0])
        for flags in range(256):
            o.write(P+0x42A,'<B',flags);o.call(0x6CAC10,this=P);f.emit('F',flags,o.read(P+0x42A,'<B')[0])
        f.emit('N',o.call(0x6C9140,0,this=P)&255,o.call(0x6C9150,0,0,this=P)&255)


if __name__=='__main__':main()

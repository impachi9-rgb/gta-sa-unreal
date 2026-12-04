"""Core utility completion: native algorithms, no replaced gameplay callees."""
import random
from exe_oracle import ExeOracle,Fixture,bits,oracle_arguments
from prepare_colour_octree_oracle import BASE,ROOT,BUFFER,PALETTE,POOL,LEVEL,FAILED,REDUCIBLE,NUMBER,node,node_id
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EDX,UC_X86_REG_ECX
D=ExeOracle.DATA;LINKS=D+0x1000;ENTRIES=D+0x4000;ENTRYPOOL=D+0x6000;ENTRYFLAGS=D+0x6100;HEAD=D+0x6200


def main():
    args=oracle_arguments(__doc__,seed=86);o=ExeOracle(args.exe,regions=((BASE,0x40000),));rng=random.Random(args.seed)
    released=[];initialized=set()
    def release(uc,a,s,d):released.append(uc.reg_read(UC_X86_REG_EDX))
    def construct(uc,a,s,d):
        p=uc.reg_read(UC_X86_REG_ECX)
        if p!=ROOT:initialized.add(node_id(p))
    o.uc.hook_add(UC_HOOK_CODE,release,begin=0x536E64,end=0x536E64)
    o.uc.hook_add(UC_HOOK_CODE,construct,begin=0x5A6DB0,end=0x5A6DB0)
    def ptr(i):return 0 if i==-1 else ENTRIES+i*20
    def index(p):return -1 if p==0 else (p-ENTRIES)//20
    with Fixture(args.fixture) as f:
        for case in range(384):
            data=bytes(rng.randrange(256) for _ in range(63))+b'\0';o.uc.mem_write(D,data)
            length=[-2147483648,-1,0,1,63][case%5];key=rng.getrandbits(32)
            f.emit('K',length,key,*data,o.call(0x53CED0,D,length),o.call(0x53CF70,key,D))
        for case in range(256):
            q=[bits(rng.uniform(-2,2)) for _ in range(4)];initial=[bits(rng.uniform(-100,100)) for _ in range(12)]
            o.write(D,'<4I',*q)
            for i in range(4):o.write(D+0x100+i*16,'<3I',*initial[i*3:i*3+3])
            o.call(0x59C080,D+0x100,this=D)
            f.emit('Q',*q,*initial,*[v for i in range(4) for v in o.read(D+0x100+i*16,'<3I')])
        for case in range(128):
            # Six sentinel-sized records plus one detached element (handle 6).
            order=list(range(6));rng.shuffle(order);after=rng.randrange(6)
            links=[(i,i) for i in range(7)]
            for j,i in enumerate(order):links[i]=(order[(j-1)%6],order[(j+1)%6])
            def mp(i):return 0 if i==-1 else LINKS+i*84
            def mi(p):return -1 if not p else (p-LINKS)//84
            for i,(before,following) in enumerate(links):o.write(mp(i)+0x4C,'<2I',mp(before),mp(following))
            o.call(0x54E8F0,mp(6),this=mp(after))
            inserted=[mi(p) for i in range(7) for p in o.read(mp(i)+0x4C,'<2I')]
            o.call(0x54E910,this=mp(6))
            f.emit('M',after,*[v for pair in links for v in pair],*inserted,*[mi(p) for i in range(7) for p in o.read(mp(i)+0x4C,'<2I')])
        for case in range(64):
            order=list(range(case%9));rng.shuffle(order);n=len(order)
            links=[(-1,-1) for _ in range(8)]
            for j,i in enumerate(order):links[i]=(order[j-1] if j else -1,order[j+1] if j+1<n else -1)
            o.write(HEAD,'<I',ptr(order[0]) if n else 0)
            o.write(0xB7448C,'<I',ENTRYPOOL);o.write(ENTRYPOOL,'<4I',ENTRIES,ENTRYFLAGS,8,7)
            flags=[rng.randrange(128) for _ in range(8)];o.uc.mem_write(ENTRYFLAGS,bytes(flags))
            for i,(before,after) in enumerate(links):o.write(ptr(i)+0xC,'<2I',ptr(before),ptr(after))
            released.clear();o.call(0x536E10,this=HEAD)
            f.emit('E',order[0] if n else -1,*[v for pair in links for v in pair],*flags,index(o.read(HEAD,'<I')[0]),
                *[index(p) for i in range(8) for p in o.read(ptr(i)+0xC,'<2I')],*o.uc.mem_read(ENTRYFLAGS,8),o.read(ENTRYPOOL+0xC,'<i')[0],len(released),*released)
        for pattern in range(12):
            capacity=128;initialized.clear();o.write(LEVEL,'<i',0);o.write(FAILED,'<B',0);o.write(REDUCIBLE,'<I',0);o.write(NUMBER,'<i',0)
            o.call(0x5A7460,BUFFER,capacity*41);o.call(0x5A7570,this=ROOT)
            f.emit('B',capacity)
            def action(op,*params):
                if op==0:o.call(0x5A7260,*params,this=ROOT);result=-1
                elif op==1:result=o.call(0x5A7710,*params,this=ROOT)&255
                elif op==2:result=o.call(0x5A7750,*params,this=ROOT)&255
                elif op==3:o.write(ROOT+0x2C,'<I',1);o.call(0x5A7840,*params,this=ROOT);result=-1
                elif op==4:
                    o.uc.mem_write(PALETTE,b'\xCC'*128);o.call(0x5A7280,PALETTE,this=ROOT);result=-1
                values=[op,len(params),*params,result,*o.read(ROOT+0x28,'<2i'),o.read(LEVEL,'<i')[0],o.read(FAILED,'<B')[0],node_id(o.read(REDUCIBLE,'<I')[0]),o.read(NUMBER,'<i')[0],o.read(POOL+0xC,'<i')[0],*node(o,-1)]
                fp=o.read(POOL+4,'<I')[0]
                for i in range(capacity):
                    values.extend([o.read(fp+i,'<B')[0],int(i in initialized)])
                    if i in initialized:values.extend(node(o,i))
                if op==4:values.extend(o.uc.mem_read(PALETTE,128))
                f.emit('O',*values)
            action(0,8)
            for i in range(20):
                rgb=(19,37,59) if pattern%3==0 else tuple(rng.randrange(256) for _ in range(3))
                action(1 if i<2 else 2,*rgb)
            if pattern%4==0:
                action(0,8);action(2,77,88,99) # reset a nonempty context and reuse freed nodes
            # Only reduce when a branch is present; invalid null-reducer cases are native UB.
            if pattern%3!=0:action(3,3)
            elif pattern%2:o.write(ROOT+0x2C,'<I',1);f.emit('A',1)
            action(4)


if __name__=='__main__':main()

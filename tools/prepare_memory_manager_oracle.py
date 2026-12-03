"""Original CMemoryMgr wrappers/tracking with controlled CRT and scratch-heap services.

Primary: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/RwStuff/MemoryMgr.cpp. No tracking/alignment/ID-stack code is substituted.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX,UC_X86_REG_ECX,UC_X86_REG_EIP,UC_X86_REG_ESP

BASE,DESC = 0x4000000,0x5000000
OLD_USED,OLD_BLOCKS = BASE+14*4096,BASE+15*4096
FUNCTIONS = [0x72f3b0,0x72f420,0x72f430,0x72f440,0x72f460,0x72f480,
             0x72f4c0,0x72f4f0,0x72f770,0x72f7c0,0x72f8f0]


def pointer(token):
    return BASE+token-1 if token else 0


def token(address):
    return address-BASE+1 if address else 0


def prepare(args):
    o = Oracle(args.exe)
    o.uc.mem_map(BASE,65536)
    o.uc.mem_map(DESC,4096)
    trace,env = [],[]
    allocations = 0
    length = 32

    def snapshot():
        used, = o.read(0xc87b34,'<i'); blocks, = o.read(0xc87b30,'<i')
        current, = o.read(0xc87b1c,'<i'); top, = o.read(0xc87c58,'<i')
        main, = o.read(0xc87b84,'<i'); small, = o.read(0xc87bcc,'<i')
        up, = o.read(0xc87b18,'<I'); bp, = o.read(0xc87b14,'<I')
        return [used,blocks,current,top,main,small,*o.read(0xc87c18,'<16i'),token(up),token(bp),length,length]

    def emit(code,a,b):
        h = snapshot()
        trace.extend([code,a,b,*h[:6],h[22],h[23]])

    def service(uc,address,size,user):
        nonlocal allocations
        esp = uc.reg_read(UC_X86_REG_ESP)
        ret,a,b = o.read(esp,'<III')
        result,pop = 0,0
        if address == 0x824257:
            emit(1,a,0)
        elif address == 0x82413f:
            emit(2,token(a),0)
        elif address == 0x824269:
            emit(3,token(a),b)
        elif address == 0x824416:
            emit(4,a,b)
        else:
            owns, = o.read(esp+12,'<I')
            if (uc.reg_read(UC_X86_REG_ECX),a,b,owns) != (0xc87bd0,0xc8e0c8,16384,0):
                raise ValueError('Unexpected scratch-heap initialization')
            emit(5,b,owns)
            pop = 12
        if address in [0x824257,0x824269,0x824416]:
            result = BASE+allocations*4096+env[1] if env[0] else 0
            allocations += 1
        uc.reg_write(UC_X86_REG_EAX,result)
        uc.reg_write(UC_X86_REG_ESP,esp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    for address in [0x824257,0x82413f,0x824269,0x824416,0x72f180]:
        o.uc.hook_add(UC_HOOK_CODE,service,begin=address,end=address)
    rng = random.Random(0x28972f8f0)
    count = 0
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        for op in range(11):
            for trial in range(192):
                a = rng.choice([0,1,16,1024,0x7fffffff,0xfffffff0,0xffffffff,rng.getrandbits(32)])
                b = rng.choice([0,1,4,16,256,0xffffffff])
                hint = rng.getrandbits(32)
                p = rng.choice([0,2*4096+1,3*4096+65,8*4096+129])
                block_id = rng.choice([-1,0,1,15,31])
                nonnull = trial%4 != 0
                env = [trial%5 != 0,rng.choice([0,4,8,12,16,24,64,256])]
                if op in [6,7]:
                    a,b,env[0] = rng.randrange(1025),1<<(2+trial%11),1
                    b = min(b,4096)
                    p = 2*4096+env[1]+1
                elif op == 10:
                    a = [0,1,2,16,31,32][trial%6]
                    if a:
                        env[0] = 1
                values = [rng.choice([-2147483648,-1,0,0x7fffffff,rng.randrange(-100000,100000)]) for _ in range(3)]
                top = rng.choice([0,1,7,14])
                h = [*values,top,rng.randrange(-5,32),rng.randrange(-5,32),*[rng.randrange(-100,100) for _ in range(16)]]
                old_used = [rng.choice([-2147483648,-1,0,0x7fffffff,rng.randrange(-100000,100000)]) for _ in range(32)]
                old_blocks = [rng.randrange(-1000,1000) for _ in range(32)]
                o.uc.mem_write(BASE,b'\xcd'*65536)
                o.write(OLD_USED,'<32i',*old_used); o.write(OLD_BLOCKS,'<32i',*old_blocks)
                for address,value in zip([0xc87b34,0xc87b30,0xc87b1c,0xc87c58,0xc87b84,0xc87bcc],h[:6]):
                    o.write(address,'<i',value)
                o.write(0xc87c18,'<16i',*h[6:])
                o.write(0xc87b18,'<I',OLD_USED); o.write(0xc87b14,'<I',OLD_BLOCKS)
                o.write(DESC,'<I',a); o.write(DESC+6,'<h',block_id)
                if op == 7:
                    o.write(pointer(p)+12,'<I',pointer(p)) # aligned view is backing+16
                trace.clear(); allocations = 0; length = 32
                result,backing = -2,-2
                if op in [0,5]:
                    o.call(FUNCTIONS[op])
                elif op == 1:
                    result = token(o.call(FUNCTIONS[op],a,hint))
                elif op == 2:
                    o.call(FUNCTIONS[op],pointer(p))
                elif op == 3:
                    result = token(o.call(FUNCTIONS[op],pointer(p),a,hint))
                elif op == 4:
                    result = token(o.call(FUNCTIONS[op],a,b,hint))
                elif op == 6:
                    raw = o.call(FUNCTIONS[op],a,b,hint)
                    result = token(raw)
                    backing = token(o.read(raw-4,'<I')[0])
                elif op == 7:
                    o.call(FUNCTIONS[op],pointer(p)+16)
                elif op in [8,9]:
                    o.call(FUNCTIONS[op],DESC+16 if op == 8 or nonnull else 0)
                else:
                    o.call(FUNCTIONS[op],a)
                    length = a
                final = snapshot()
                windows = []
                for t in final[22:24]:
                    windows.extend(o.read(pointer(t),'<'+str(length+4)+'I') if t else [])
                row = [op,a,b,hint,p,block_id,int(nonnull),*map(int,env),*h,*old_used,*old_blocks,
                       result,backing,*final,*o.read(OLD_USED,'<32i'),*o.read(OLD_BLOCKS,'<32i'),len(windows),*windows,
                       len(trace),*trace]
                output.write(' '.join(map(str,row))+'\n')
                count += 1
    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/RwStuff/MemoryMgr.cpp',
        'cases':count,'method':'Original wrappers/alignment/tracking/stack instructions; controlled CRT and scratch heap services',
    },indent=2)+'\n')
    print(f'{count} memory-manager cases, counters/ID stack, array guards, alignment and ordered backend calls')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

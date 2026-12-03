"""Original CAESmoothFadeThread with controlled DirectSound, kernel and clock services.

Primary: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Audio/AESmoothFadeThread.cpp. Native queue/worker/CRT instructions are intact.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
from surfaces_handling_oracle import Oracle,bits,f32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX,UC_X86_REG_EDX,UC_X86_REG_EIP,UC_X86_REG_ESP,UC_X86_REG_MXCSR

OBJ,BUFFERS,VTABLE,STUB = 0x4000000,0x4010000,0x4020000,0x4030000
USED = 0xb5f898
FUNCTIONS = [0x4ee9f0,0x4eea10,0x4eea30,0x4eea40,0x4eea50,0x4eeaa0,0x4eec80,0x4eed10,0x4eee90,0x4eeec0]
FMT = '<5IBxHiI'


def pointer(identity):
    return BUFFERS+identity*0x100 if identity else 0


def buffer_id(address):
    if not address:
        return 0
    index,rem = divmod(address-BUFFERS,0x100)
    if rem or not 1 <= index <= 4:
        raise ValueError(f'Unexpected sound buffer {address:x}')
    return index


def requests(o):
    result = []
    for r in struct.iter_unpack(FMT,o.uc.mem_read(OBJ+8,2048)):
        result.append([buffer_id(r[0]),*r[1:]])
    return result


def header(o):
    thread,tid = o.read(OBJ,'<II')
    initialized,active,num,last,old,time,disabled = o.read(OBJ+0x808,'<BBHHHIB')
    limit, = o.read(OBJ+0x818,'<i')
    used, = o.read(USED,'<i')
    return [thread,tid,initialized,active,num,last,old,time,disabled,limit,used]


def request_hash(rows):
    value = 2166136261
    for row in rows:
        for field in row:
            value = ((value^(field&0xffffffff))*16777619)&0xffffffff
    return value


def prepare(args):
    o = Oracle(args.exe)
    o.uc.mem_map(0,0x1000)
    o.uc.mem_map(OBJ,0x40000)
    o.uc.reg_write(UC_X86_REG_MXCSR,0x1f80)
    o.write(0xc9c400,'<II',1,1) # CRT startup's SSE2 pow path, not an arithmetic stub
    for identity in range(1,5):
        o.write(pointer(identity),'<I',VTABLE)
    for offset,code in [(0x24,1),(0x18,2),(0x3c,3),(0x48,4),(4,5),(8,6)]:
        o.write(VTABLE+offset,'<I',STUB+code*0x100)
    for iat,code in [(0x8580b4,7),(0x8580a8,8),(0x8580a4,9),(0x858088,10),(0x8580c4,11)]:
        o.write(iat,'<I',STUB+code*0x100)
    env,buffer_states,trace = [],[],[]
    sleeps = 0

    def emit(code,identity=0,arg=0):
        h = header(o)
        trace.extend([code,identity,arg,h[10],h[3],h[2],h[8],h[0],h[1],h[7],request_hash(requests(o))])

    def service(uc,address,size,user):
        nonlocal sleeps
        esp = uc.reg_read(UC_X86_REG_ESP)
        ret, = o.read(esp,'<I')
        result,pop = 0,0
        code = 12 if address == 0x4d9e80 else (address-STUB)//0x100
        if code <= 6:
            obj, = o.read(esp+4,'<I')
            identity = buffer_id(obj)
            state = buffer_states[identity-1]
            arg, = o.read(esp+8,'<I')
            emit(code,identity,arg if code == 3 else 0)
            pop = 8 if code in [1,2,3] else 4
            if code == 1:
                o.write(arg,'<I',state[0])
            elif code == 2:
                if state[2]:
                    o.write(arg,'<i',state[1])
            elif code == 3:
                state[1] = arg if arg < 0x80000000 else arg-0x100000000
            elif code == 4:
                state[0] &= ~1
            elif code == 5:
                state[3] += 1
                result = state[3]
            else:
                state[3] -= 1
                result = state[3]
        elif code == 7:
            security,stack,entry,param,flags,tid = o.read(esp+4,'<6I')
            if (security,stack,entry,param,flags,tid) != (0,0,0x4eee90,OBJ,4,OBJ+4):
                raise ValueError('Unexpected CreateThread contract')
            emit(7)
            result,pop = env[1],24
            if result != 0xffffffff:
                o.write(tid,'<I',env[2])
        elif code in [8,9,10]:
            handle,arg = o.read(esp+4,'<II')
            emit(code,handle,arg if code != 9 else 0)
            pop = 4 if code == 9 else 8
        elif code == 11:
            delay, = o.read(esp+4,'<I')
            emit(11,0,delay)
            sleeps += 1
            if sleeps >= env[3]:
                o.write(OBJ+0x809,'<B',0)
            pop = 4
        else:
            emit(12)
            result = (env[0]+sleeps*env[4])&0xffffffff
            uc.reg_write(UC_X86_REG_EDX,0)
        uc.reg_write(UC_X86_REG_EAX,result&0xffffffff)
        uc.reg_write(UC_X86_REG_ESP,esp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    for code in range(1,12):
        o.uc.hook_add(UC_HOOK_CODE,service,begin=STUB+code*0x100,end=STUB+code*0x100)
    o.uc.hook_add(UC_HOOK_CODE,service,begin=0x4d9e80,end=0x4d9e80)
    rng = random.Random(0x2804eeaa0)
    count = 0
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        for op in range(10):
            for trial in range(160):
                now = rng.choice([0,1,20,1000,0x7fffffff,0xfffffffe,rng.getrandbits(32)])
                env = [now,rng.choice([0xffffffff,0,7,91]),rng.getrandbits(32),1+trial%3,rng.randrange(1,40)]
                buffer_states = [[rng.choice([0,1,8,9]),rng.randrange(-10000,1),1 if op == 5 else rng.randrange(2),100] for _ in range(4)]
                identity = 1+trial%4
                finish = f32(rng.uniform(-100,0))
                if op in [5,6] and trial%4 == 0:
                    finish = f32(f32(buffer_states[identity-1][1]*f32(0.01))+rng.choice([0,0.005,0.01,-0.01]))
                duration = rng.choice([-32768,-3,-2,-1,0,1,2,20,30,32767])
                stop = trial%2
                h = [rng.getrandbits(32),rng.getrandbits(32),trial%3!=0,trial%3!=0,
                     rng.randrange(65536),rng.randrange(65536),rng.randrange(65536),now,trial%5==0,
                     rng.choice([-1,0,1,7,32,64]),rng.choice([-2147483648,-1,0,16,2147483647])]
                rows = []
                for i in range(64):
                    start,end = f32(rng.uniform(-100,0)),f32(rng.uniform(-100,0))
                    rows.append([rng.randrange(5),bits(start),bits(end),bits(f32(end-start)),
                                 bits(f32(rng.uniform(-100,0))),rng.randrange(2),rng.choice([0,1,20,100,65535]),
                                 rng.choice([0,0,0,1,2,3]),(now+rng.choice([-200,-1,0,1,200]))&0xffffffff])
                # Guarantee both fresh and existing-target allocation, precedence and duration defaults.
                if op == 5 and trial%3 == 1:
                    h[2],h[8],h[9] = 1,0,64
                    buffer_states[identity-1][0] = 9 if trial%2 else 1
                    rows[0][7] = 0
                    rows[1][0],rows[1][7],rows[1][8] = identity,1,(now+rng.choice([-2,0,2]))&0xffffffff
                if op == 5 and trial < 13:
                    h[2],h[8],h[9] = 1,0,64
                    for row in rows:
                        row[7] = 2
                    rows[0][7] = 0
                    buffer_states[identity-1][:3] = [1,0,1]
                    finish,duration,stop = -20.0,20,0
                    if trial == 0:
                        finish = f32(-0.01) # strict epsilon boundary
                    elif trial in [1,2,3,4]:
                        duration = -1 if trial < 3 else -2
                        buffer_states[identity-1][0] = 9 if trial%2 == 0 else 1
                    elif trial in [5,6,7]:
                        rows[1][0],rows[1][7],rows[1][8],rows[1][5] = identity,1,now,int(trial==5)
                        duration = [20,1,-32768][trial-5]
                    elif trial == 8:
                        h[9] = 0
                    elif trial == 9:
                        buffer_states[identity-1][0] = 0
                    elif trial == 10:
                        finish,stop = 0.0,1
                    elif trial == 11:
                        finish = f32(-0.005)
                    elif trial == 12:
                        rows[0][7] = 2 # all slots occupied/cancelled, never reusable until Service
                if op == 7 and trial == 0:
                    for row in rows:
                        row[7] = 0
                    rows[0] = [1,bits(-10),bits(-20),bits(-10),bits(-10),0,0,1,now]
                    rows[1] = [2,bits(-10),bits(-30),bits(-20),bits(-10),0,0,1,now]
                    buffer_states[0][1:3],buffer_states[1][1:3] = [-1000,1],[-9000,0]
                o.write(OBJ,'<II',h[0],h[1])
                o.write(OBJ+0x808,'<BBHHHIB',*[int(v) for v in h[2:9]])
                o.write(OBJ+0x818,'<i',h[9]); o.write(USED,'<i',h[10])
                for i,r in enumerate(rows):
                    o.write(OBJ+8+i*32,FMT,pointer(r[0]),*r[1:])
                before_buffers = [s.copy() for s in buffer_states]
                trace.clear(); sleeps = 0
                result = -2
                if op in [4,6]:
                    params = [pointer(identity)] + ([bits(finish)] if op == 6 else [])
                    o.call(FUNCTIONS[op],*params,this=OBJ)
                elif op == 5:
                    result = o.call(FUNCTIONS[op],pointer(identity),bits(finish),duration&0xffffffff,stop,this=OBJ)&255
                elif op == 8:
                    result = o.call(FUNCTIONS[op],OBJ)
                else:
                    raw = o.call(FUNCTIONS[op],this=OBJ)
                    if op == 9:
                        result = raw&255
                values = [op,identity,bits(finish),duration,stop,*map(int,h),*env,
                          *[v for s in before_buffers for v in s],*[v for r in rows for v in r],result,
                          *header(o),*[v for s in buffer_states for v in s],*[v for r in requests(o) for v in r],len(trace),*trace]
                output.write(' '.join(map(str,values))+'\n')
                count += 1
    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Audio/AESmoothFadeThread.cpp',
        'cases':count,'method':'Original queue/worker/math instructions, PC24/SSE2 CRT; controlled DirectSound/kernel/clock services',
    },indent=2)+'\n')
    print(f'{count} smooth-fade cases, 64 requests, buffer state and ordered host-call traces')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

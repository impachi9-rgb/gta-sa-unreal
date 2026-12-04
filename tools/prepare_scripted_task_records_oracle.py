"""Original CPedScriptedTaskRecord instructions; explicit reference/task services.

Primary source: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Peds/PedTaskRecord.cpp. Service hooks record call order and live record state;
they do not implement any record algorithm. Fixtures contain identities, never pointers.
"""
import argparse
import hashlib
import itertools
import json
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_ESI

RECORDS = 0xc0b1e8
PED, INTELLIGENCE, GROUP, TASK, EVENT = 0x4000000,0x4010000,0x4020000,0x4030000,0x4040000
FUNCTIONS = [0x608330,0x608350,0x608390,0x6083e0,0x608440,0x6084a0,
             0x608500,0x608520,0x608540,0x608580,0x6085e0,0x608750,0x608710]


def pointer(base, identity):
    return base+identity*0x100 if identity else 0


def identity(base, address):
    if not address:
        return 0
    index,rem = divmod(address-base,0x100)
    if rem or not 1 <= index <= 8:
        raise ValueError(f'Unexpected identity {address:x} for {base:x}')
    return index


def snapshot(o,index):
    command,event,task,ped,stage = o.read(RECORDS+20*index,'<iIIIi')
    return [command,identity(EVENT,event),identity(TASK,task),identity(PED,ped),stage]


def prepare(args):
    o = Oracle(args.exe)
    o.uc.mem_map(PED,0x60000)
    trace = []
    states = []

    def service(uc,address,size,user):
        esp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        ret,arg = o.read(esp,'<II')
        slot = -1
        record = [0]*5
        item = 0
        pop = 0
        if address in [0x571a00,0x571b70]:
            code = 1 if address == 0x571a00 else 2
            owner = identity(PED,ecx)
            slot,rem = divmod(arg-RECORDS-12,20)
            if rem or not 0 <= slot < 128:
                raise ValueError('Reference is not bound to a record ped field')
            record = snapshot(o,slot)
            result,pop = 0,4
        elif address == 0x4ab6a0:
            code = 3
            owner = identity(INTELLIGENCE,ecx-0x68)
            item = identity(EVENT,arg)
            slot = (uc.reg_read(UC_X86_REG_ESI)-RECORDS-12)//20
            record = snapshot(o,slot)
            result,pop = states[owner-1][0],4
        elif address in [0x6357c0,0x5f7e80]:
            owner = identity(PED,arg)
            if address == 0x6357c0:
                code,result = 4,pointer(TASK,states[owner-1][1])
            else:
                code,result = 5,pointer(GROUP,owner) if states[owner-1][2] else 0
        elif address == 0x5f8690:
            code = 6
            owner = identity(PED,arg)
            if ecx != pointer(GROUP,owner)+0x30:
                raise ValueError('Unexpected group intelligence')
            result,pop = pointer(TASK,states[owner-1][3]),4
        elif address == 0x681720:
            code = 7
            owner = identity(INTELLIGENCE,ecx-4)
            result = pointer(TASK,states[owner-1][4])
        elif address == 0x681820:
            code = 8
            owner = identity(INTELLIGENCE,ecx-4)
            item = identity(TASK,arg)
            result,pop = states[owner-1][10],4
        else:
            raise ValueError(hex(address))
        trace.extend([code,owner,item,slot,*record])
        uc.reg_write(UC_X86_REG_EAX,result)
        uc.reg_write(UC_X86_REG_ESP,esp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    for address in [0x571a00,0x571b70,0x4ab6a0,0x6357c0,0x5f7e80,0x5f8690,0x681720,0x681820]:
        o.uc.hook_add(UC_HOOK_CODE,service,begin=address,end=address)
    rng = random.Random(0x2426085e0)
    count = 0
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def case(op,index,owner,command,item,records,inputs):
            nonlocal states,count
            states = inputs
            trace.clear()
            for i,r in enumerate(records):
                c,e,t,p,s = r
                o.write(RECORDS+20*i,'<iIIIi',c,pointer(EVENT,e),pointer(TASK,t),pointer(PED,p),s)
            for p,state in enumerate(states,1):
                intelligence = pointer(INTELLIGENCE,p)
                o.write(pointer(PED,p)+0x47c,'<I',intelligence)
                o.write(intelligence+4,'<5I',*(pointer(TASK,t) for t in state[5:10]))
            address = FUNCTIONS[op]
            result = -2
            this = RECORDS+20*index
            if op < 2:
                raw = o.call(address,this=this)
                if op == 0:
                    result = (raw-RECORDS)//20
            elif op < 6:
                o.call(address,pointer(PED,owner),command&0xffffffff,pointer(EVENT if op == 2 else TASK,item),this=this)
            elif op < 8:
                o.call(address,pointer(EVENT if op == 6 else TASK,item),this=this)
            elif op == 8:
                raw = o.call(address)
                result = raw if raw < 0x80000000 else raw-0x100000000
            elif op == 9:
                raw = o.call(address,pointer(EVENT,item))
                result = (raw-RECORDS)//20 if raw else -1
            elif op == 10:
                o.call(address)
            elif op == 11:
                result = o.call(address,pointer(PED,owner))
            else:
                raw = o.call(address,pointer(PED,owner),command&0xffffffff)
                result = raw if raw < 0x80000000 else raw-0x100000000
            values = [op,index,owner,command,item]
            values.extend(v for r in records for v in r)
            values.extend(v for s in inputs for v in s)
            values.extend([result,*[v for i in range(128) for v in snapshot(o,i)],len(trace),*trace])
            output.write(' '.join(map(str,values))+'\n')
            count += 1

        def random_states():
            return [[rng.randrange(2),rng.randrange(9),rng.randrange(2),rng.randrange(9),
                     rng.randrange(9),*[rng.randrange(9) for _ in range(5)],rng.randrange(2)] for _ in range(4)]

        def random_records():
            return [[rng.choice([-1,0,1560,0x7fffffff,-2147483648]),rng.randrange(9),rng.randrange(9),
                     rng.randrange(5),rng.randrange(-1,9)] for _ in range(128)]

        for op in range(13):
            for trial in range(96):
                records = random_records()
                if trial%4 == 0:
                    records = [[71,0,0,0,7] for _ in range(128)]
                elif trial%4 == 1:
                    records = [[71,1,2,1,3] for _ in range(128)]
                    records[(trial//4)%128] = [999,0,0,0,-1]
                index = [0,127,rng.randrange(128)][trial%3]
                case(op,index,rng.randrange(1,5) if op < 11 else rng.randrange(6),
                     rng.choice([-1,0,1560,0x7fffffff,-2147483648]),rng.randrange(9),records,random_states())
        # All priority topologies: a later matching response slot is hidden by the first non-null.
        for primary in itertools.product(range(3),repeat=5):
            for active in range(3):
                records = [[-1,0,0,0,3] for _ in range(128)]
                index = rng.choice([0,64,127])
                records[index] = [1560,0,2,1,1]
                states = random_states()
                states[0] = [1,2,1,2,active,*primary,1]
                case(10,index,1,0,0,records,states)
        # Explicit group/brain matches and mismatches, event precedence, orphan/owner-only records.
        for stage in [-1,0,1,2,3,4,5,6,7,2147483647]:
            for mask in range(64):
                records = [[-1,0,0,0,3] for _ in range(128)]
                records[127] = [42,3 if mask&1 else 0,2 if mask&2 else 0,1 if mask&4 else 0,stage]
                states = random_states()
                states[0] = [int(bool(mask&8)),2 if mask&16 else 1,int(bool(mask&32)),
                             2 if mask&16 else 1,0,0,0,0,0,0,int(bool(mask&8))]
                case(10,127,1,0,0,records,states)
        for index in [0,1,63,64,126,127]:
            records = [[71,1,2,1,3] for _ in range(128)]
            records[index] = [999,0,0,0,-1]
            case(8,index,1,0,0,records,random_states())
            records = [[71,0,0,0,3] for _ in range(128)]
            records[index] = [999,3,2,4,7]
            case(9,index,1,0,3,records,random_states())
            case(11,index,4,0,0,records,random_states())
            # GetStatus(ped, command), 0x608710: the first record with the ped and the command
            # (or any command for -1) gives its stage; an earlier record of the ped with another
            # command does not stop the search; a null ped can match an empty record.
            records = [[71,0,0,4,2] for _ in range(128)]
            records[index] = [999,3,2,4,6]
            for command in [999,71,-1,1000,0]:
                case(12,index,4,command,0,records,random_states())
            case(12,index,0,999,0,[[999,0,0,0,5] for _ in range(128)],random_states())
    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Peds/PedTaskRecord.cpp',
        'cases':count,'method':'Original record instructions, PC24; reference/event/task service hooks with ordered live-state traces',
    },indent=2)+'\n')
    print(f'{count} scripted-task-record cases, 128 records and ordered service traces per case')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

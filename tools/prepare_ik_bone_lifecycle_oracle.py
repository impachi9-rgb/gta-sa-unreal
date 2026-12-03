"""Original BoneNode lifecycle, lists, limits and enabled/disabled clamps in Unicorn.

Adaptation source: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Ragdoll/BoneNode.cpp. No algorithm, list or math calls are substituted.
Only caller-owned synthetic nodes, keyframe, table and debug switches are prepared.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct
from surfaces_handling_oracle import Oracle, bits

BASE,FRAME,OUT,TABLE = 0x4000000,0x4001000,0x4002000,0x8d26d0
FUNCTIONS = [0x616b30,0x616b80,0x616bd0,0x616bf0,0x616c50,0x616cb0,0x616cc0,
             0x617050,0x617530,0x6175d0,0x6177b0]
OFFSETS = [0,4,8,12,*range(16,44,4),44,48,52,56,
           60,64,68,76,80,84,92,96,100,108,112,116,72,*range(124,152,4)]
LINKS = {0,1,11,12,13}


def ptr(index):
    return 0 if index < 0 else BASE+index*0x98


def node_values(o,index):
    values = []
    for field,offset in enumerate(OFFSETS):
        value, = o.read(ptr(index)+offset,'<I')
        if field in LINKS:
            value = (value-BASE)//0x98 if value else -1
        elif field == 3:
            value = (value-FRAME)//32 if value else -1
        elif field in [2,14] and value >= 0x80000000:
            value -= 0x100000000
        values.append(value)
    return values


def prepare(args):
    o = Oracle(args.exe)
    o.uc.mem_map(0,0x1000) # native constructor/destructor SEH through fs:[0]
    o.write(0,'<I',0xffffffff)
    o.uc.mem_map(BASE,0x4000)
    rng = random.Random(0x150616b30)
    count = 0
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def case(op,index,arg,a,b,unique=False):
            nonlocal count
            table = []
            for row in range(32):
                # Duplicated and negative tags test signed comparison and first-match lookup.
                tag = -32768+row*2001 if unique else [-32768,-1,0,1,5,21,6553][row%7]
                table.append([tag,row-1,*[bits(rng.uniform(-180,180)) for _ in range(9)]])
                o.write(TABLE+row*40,'<hh9I',*table[-1])
            nodes = []
            for i in range(8):
                values = [rng.randrange(-1,8),rng.randrange(-1,8),table[i][0],rng.randrange(-1,8),
                          *[bits(v) for v in [0,0,0,1]],*[bits(rng.uniform(-100,100)) for _ in range(3)],
                          rng.randrange(-1,8),rng.randrange(-1,8),rng.randrange(-1,8),rng.randrange(8),
                          *[bits(rng.uniform(-100,100)) for _ in range(12)],rng.getrandbits(32),
                          *[bits(rng.uniform(-180,180)) for _ in range(6)],rng.getrandbits(32)]
                q = [rng.uniform(-1,1) for _ in range(4)]
                length = math.sqrt(sum(v*v for v in q))
                q = [bits(v/length) for v in q]
                values[4:8] = q
                nodes.append(values)
            if op == 5:
                nodes[index][34] = a
            if op == 2:
                index = 0
                child = arg
                for v in nodes:
                    v[0] = v[1] = v[11] = v[12] = v[13] = -1; v[14] = 0
                for i in range(1,child):
                    nodes[i][11] = 0
                    nodes[i][0] = i+1 if i+1 < child else -1
                    nodes[i][1] = i-1 if i > 1 else -1
                if child > 1:
                    nodes[0][12:15] = [child-1,1,child-1]
            if op in [8,10]:
                nodes[index][2] = table[arg%32][0]
                if op == 10:
                    arg = nodes[index][2]
            for i,values in enumerate(nodes):
                o.uc.mem_write(ptr(i),b'\xa5'*0x98)
                for field,(offset,value) in enumerate(zip(OFFSETS,values)):
                    if field in LINKS:
                        value = ptr(value)
                    elif field == 3:
                        value = FRAME+value*32 if value >= 0 else 0
                    o.write(ptr(i)+offset,'<I',value&0xffffffff)
            key = [bits(rng.uniform(-1,1)) for _ in range(7)]
            o.write(FRAME+a*32 if op == 10 else FRAME,'<7I',*key)
            o.write(0x8d2bd0,'<BB',int(bool(a)),int(bool(a)))
            o.write(OUT,'<II',0xdeadbeef,0x12345678)
            result = -2
            if op < 2:
                raw = o.call(FUNCTIONS[op],this=ptr(index))
                if op == 0:
                    result = (raw-BASE)//0x98
            elif op == 2:
                o.call(FUNCTIONS[op],ptr(arg),this=ptr(index))
            elif op == 3:
                o.call(FUNCTIONS[op],arg&0xffffffff,OUT,OUT if a else OUT+4,this=ptr(index))
            elif op == 4:
                o.call(FUNCTIONS[op],arg&0xffffffff,a,b,this=ptr(index))
            elif op == 5:
                result = o.floating(FUNCTIONS[op],this=ptr(index))
            elif op == 6:
                o.call(FUNCTIONS[op],a,this=ptr(index))
            elif op == 7:
                raw = o.call(FUNCTIONS[op],arg&0xffffffff)
                result = raw if raw < 0x80000000 else raw-0x100000000
            elif op in [8,9]:
                o.call(FUNCTIONS[op],int(bool(arg&1)),int(bool(arg&2)),int(bool(arg&4)),this=ptr(index))
            else:
                result = o.call(FUNCTIONS[op],arg&0xffffffff,FRAME+a*32,this=ptr(index))&255
            values = [op,index,arg,a,b,*key,*[v for row in table for v in row],*[v for node in nodes for v in node],
                      result,*o.read(OUT,'<II'),*[v for i in range(8) for v in node_values(o,i)]]
            output.write(' '.join(map(str,values))+'\n')
            count += 1

        for op in range(11):
            for trial in range(160):
                arg = rng.choice([-2147483648,-2,-1,0,1,2,3,2147483647])
                a,b = rng.getrandbits(32),rng.getrandbits(32)
                if op == 2:
                    arg = 1+trial%7
                elif op == 3:
                    a = trial%2
                elif op == 7:
                    arg = [-32768,-1,0,1,5,21,6553,32767,65535,65536][trial%10]
                elif op in [8,9]:
                    arg,a = trial%8,(trial//8)%2
                elif op == 10:
                    arg,a = trial%32,trial%8
                case(op,trial%8,arg,a,b)
        special = [0,0x80000000,1,0x807fffff,0x7f7fffff,0x7f800000,0xff800000,
                   0x7fc12345,0x7f812345,0xff812345]
        for value in special:
            case(5,0,0,value,0)
            case(6,7,0,value,0)
            for axis in range(3):
                case(4,3,axis,value,value^0x80000000)
        for row in range(32):
            case(7,0,-32768+row*2001,0,0,unique=True)
            case(10,row%8,row,row%8,0,unique=True)
    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Ragdoll/BoneNode.cpp',
        'cases':count,'method':'Original instructions including lists, InitLimits and QuatToEuler; synthetic caller inputs, PC24',
    },indent=2)+'\n')
    print(f'{count} bone lifecycle cases, eight complete node states and limit/speed outputs')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

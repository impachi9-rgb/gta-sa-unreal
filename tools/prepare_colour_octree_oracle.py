"""Original COctTree, constructors/destructors and external-memory pool in Unicorn.

Primary: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Clothes/OctTree.cpp. No allocator/algorithm/float routines are mocked.
Caller actions reset traversal globals and prepare inline Chop/leaf inputs explicitly.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX

BASE,ROOT,BUFFER,PALETTE = 0x4000000,0x4001000,0x4010000,0x4030000
POOL,LEVEL,FAILED,REDUCIBLE,NUMBER = 0xbc12e4,0xbc12e0,0xbc12dc,0xbc12d8,0xbc12d4


def address(node):
    return ROOT if node == -1 else BUFFER+node*40


def node_id(pointer):
    if not pointer:
        return -2
    if pointer == ROOT:
        return -1
    index,remainder = divmod(pointer-BUFFER,40)
    if remainder or not 0 <= index < 1024:
        raise ValueError(f'Unexpected node pointer {pointer:x}')
    return index


def node(o,index):
    p = address(index)
    count, = o.read(p+4,'<i')
    leaf, = o.read(p+8,'<B')
    return [count,leaf,*o.read(p+10,'<8h'),*o.read(p+28,'<3I')]


def prepare(args):
    o = Oracle(args.exe)
    o.uc.mem_map(BASE,0x40000)
    rng = random.Random(0x2845a75b0)
    initialized = set()
    count = 0

    def constructor(uc,a,s,u):
        pointer = uc.reg_read(UC_X86_REG_ECX)
        if pointer != ROOT:
            initialized.add(node_id(pointer))
    o.uc.hook_add(UC_HOOK_CODE,constructor,begin=0x5a6db0,end=0x5a6db0)
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def action(kind,*parameters):
            nonlocal count
            result = -2
            if kind in ['I','J']:
                capacity,remainder = parameters
                initialized.clear()
                o.uc.mem_write(BUFFER,b'\xa5'*(capacity*41+41))
                if kind == 'I':
                    o.write(LEVEL,'<i',0); o.write(FAILED,'<B',0)
                    o.write(REDUCIBLE,'<I',0); o.write(NUMBER,'<i',0)
                    o.uc.mem_write(ROOT,b'\xa5'*40)
                o.call(0x5a7460,BUFFER,capacity*41+remainder)
                if kind == 'I':
                    o.call(0x5a6db0,this=ROOT)
            elif kind == 'T':
                o.write(LEVEL,'<i',0); o.write(FAILED,'<B',0)
                result = o.call(0x5a75b0,*parameters,this=ROOT)&255
            elif kind == 'R':
                o.write(LEVEL,'<i',0); o.write(REDUCIBLE,'<I',0); o.write(NUMBER,'<i',parameters[0])
                o.call(0x5a7040,this=ROOT)
            elif kind == 'K':
                # Inline Chop is caller preparation; the actual RemoveChildren runs.
                o.write(address(parameters[0])+8,'<B',1)
                o.call(0x5a74f0,this=address(parameters[0]))
            elif kind == 'P':
                o.write(LEVEL,'<i',0)
                o.uc.mem_write(PALETTE,b'\xcc'*2048)
                o.call(0x5a70f0,PALETTE,this=address(parameters[0]))
            elif kind == 'N':
                result = o.call(0x5a71e0,*parameters,this=ROOT)
                result = result if result < 0x80000000 else result-0x100000000
            elif kind == 'H':
                result = o.call(0x5a6de0,this=address(parameters[0]))
            elif kind == 'E':
                o.call(0x5a6fc0,this=address(parameters[0]))
            elif kind == 'M':
                o.call(0x5a74f0,this=address(parameters[0]))
            elif kind == 'D':
                o.call(0x5a7490,parameters[1],this=address(parameters[0]))
            elif kind == 'C':
                o.call(0x5a6db0,this=address(parameters[0]))
            elif kind == 'A':
                raw = o.call(0x5a7410)
                result = node_id(raw) if raw else -1
                if raw:
                    o.call(0x5a6db0,this=raw)
            elif kind == 'B':
                index,cc,red,green,blue = parameters
                o.write(address(index)+4,'<i',cc)
                o.write(address(index)+8,'<B',1)
                o.write(address(index)+28,'<3I',red,green,blue)
            elif kind == 'S':
                o.call(0x5a6f70)
            else:
                raise ValueError(kind)
            size,cursor = o.read(POOL+8,'<ii')
            level, = o.read(LEVEL,'<i')
            failed, = o.read(FAILED,'<B')
            reducible, = o.read(REDUCIBLE,'<I')
            number, = o.read(NUMBER,'<i')
            values = [kind,len(parameters),*parameters,result,size,cursor,level,failed,node_id(reducible),number,*node(o,-1)]
            flag_pointer, = o.read(POOL+4,'<I')
            for index in range(size):
                flag, = o.read(flag_pointer+index,'<B')
                values.extend([flag,int(index in initialized)])
                if index in initialized:
                    values.extend(node(o,index))
            if kind == 'P':
                values.extend(o.uc.mem_read(PALETTE,2048))
            output.write(' '.join(map(str,values))+'\n')
            count += 1
            return result

        for capacity in [1,2,7,8,16,31,64,128,256]:
            for pattern in range(4):
                action('I',capacity,rng.randrange(41))
                accepted = []
                for step in range(24):
                    rgb = [(19,37,59),tuple(255 if step&(1<<axis) else 0 for axis in range(3)),
                           (step,step*2,step*3),tuple(rng.randrange(256) for _ in range(3))][pattern]
                    action('T',*rgb)
                    failed, = o.read(FAILED,'<B')
                    if failed:
                        action('R',0x7fffffff)
                        candidate = node_id(o.read(REDUCIBLE,'<I')[0])
                        if candidate != -2:
                            action('K',candidate)
                            action('T',*rgb)
                            failed, = o.read(FAILED,'<B')
                    if not failed:
                        accepted.append(rgb)
                action('H',-1)
                action('R',0)
                candidate = node_id(o.read(REDUCIBLE,'<I')[0])
                if candidate != -2:
                    action('K',candidate)
                for rgb in accepted[:4]:
                    action('N',*rgb) # before palette conversion this returns the leaf's count
                action('P',-1)
                for rgb in accepted[:4]:
                    action('N',*rgb)
                action('P',-1) # destructive count -> palette-index conversion is not undone
                action('E',-1)
                index = action('A')
                if index >= 0:
                    action('H',index)
                    action('D',index,1)
                action('D',-1,0)
                action('J',capacity,rng.randrange(41)) # preserve traversal globals across pool reinit
                action('C',-1)
                action('S')
        for cc in [0,1,2,3,-1,16777217,2147483647]:
            for red in [0,255,0x7fffffff,0x80000000,0xffffffff]:
                action('I',1,0)
                index = action('A')
                action('B',index,cc,red,(red+17)&0xffffffff,(red+123)&0xffffffff)
                action('P',index)
                action('D',index,1)
                action('S')
        action('I',1,0)
        for _ in range(140): # free-slot generation wraps modulo 128, including failed insert cleanup
            action('T',19,37,59)
        action('S'); action('S')
        action('I',0,40); action('H',-1); action('S')
    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Clothes/OctTree.cpp',
        'steps':count,'method':'Original tree/pool/CRT instructions, PC=24; only caller state preparation',
    },indent=2)+'\n')
    print(f'{count} colour-octree steps; all pool flags, initialized nodes, traversal state and palettes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

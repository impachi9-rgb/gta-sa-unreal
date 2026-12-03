"""Eight original projectile lifecycle functions on synthetic info/object/FX state.

Primary: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Weapons/ProjectileInfo.cpp. Host FX/explosion/radar/world/destructor
effects are recorded; table logic, pool references and flag writes run unmodified.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

BASE, INFOS, POINTERS = 0x4000000, 0xc891a8, 0xc89110
OBJECTS, FX, MATRICES, OWNERS = BASE+0x1000, BASE+0x6000, BASE+0x9000, BASE+0xa000
POOL, FLAGS, VTABLE, DESTRUCTOR = BASE+0xb000, BASE+0xb100, BASE+0xc000, BASE+0xc100
STRIDE = 0x19c


def pointer(handle,base,stride):
    return 0 if handle == -1 else base+handle*stride


def handle(address,base,stride,limit=32):
    if not address:
        return -1
    index,remainder = divmod(address-base,stride)
    if remainder or not 0 <= index < limit:
        raise ValueError(f'Unexpected handle {address:x}')
    return index


class RegistryOracle(Oracle):
    def __init__(self,exe):
        super().__init__(exe)
        self.uc.mem_map(BASE,0x20000)
        self.write(VTABLE,'<I',DESTRUCTOR)
        self.uc.mem_write(DESTRUCTOR,b'\xc3')
        self.write(0xb7449c,'<I',POOL)
        self.write(POOL,'<IIi',OBJECTS,FLAGS,32)
        self.events = []
        for address in [0x4a9810,0x4aa3f0,0x587c60,0x563280,DESTRUCTOR,0x736a50]:
            self.uc.hook_add(UC_HOOK_CODE,self.host,begin=address,end=address)
        self.uc.hook_add(UC_HOOK_MEM_WRITE,self.mark,begin=OBJECTS,end=OBJECTS+32*STRIDE-1)

    def masks(self):
        data = bytes(self.uc.mem_read(INFOS,32*36))
        pointers = self.read(POINTERS,'<32I')
        active = fx = objects = 0
        for index in range(32):
            active |= int(data[index*36+16] != 0)<<index
            fx |= int(struct.unpack_from('<I',data,index*36+32)[0] != 0)<<index
            objects |= int(pointers[index] != 0)<<index
        return active,fx,objects

    def event(self,kind,*args):
        self.events.append([kind,*args,*([0]*(10-len(args))),*self.masks()])

    def mark(self,uc,access,address,size,value,user):
        index,offset = divmod(address-OBJECTS,STRIDE)
        if offset == 0x1c and size == 4:
            self.event(6,index,value&0xffffffff)

    def host(self,uc,address,size,user):
        sp,this = uc.reg_read(UC_X86_REG_ESP),uc.reg_read(UC_X86_REG_ECX)
        ret, = self.read(sp,'<I')
        pop = 0
        if address == 0x4a9810:
            fx, = self.read(sp+4,'<I')
            self.event(1,handle(fx,FX,0x100))
            pop = 4
        elif address == 0x4aa3f0:
            self.event(2,handle(this,FX,0x100))
        elif address == 0x587c60:
            kind,reference = self.read(sp+4,'<2I')
            index = reference>>8
            if kind != 3 or index >= 32 or reference&255 != self.read(FLAGS+index,'<B')[0]:
                raise ValueError('Wrong object pool/radar reference')
            self.event(3,index)
        elif address == 0x563280:
            obj, = self.read(sp+4,'<I')
            self.event(4,handle(obj,OBJECTS,STRIDE))
        elif address == DESTRUCTOR:
            deleting, = self.read(sp+4,'<I')
            self.event(5,handle(this,OBJECTS,STRIDE),deleting)
            pop = 4
        else:
            args = list(self.read(sp+4,'<10I'))
            if args[0] != 0:
                raise ValueError('Unexpected explosion victim')
            args[0] = -1
            args[1] = handle(args[1],OWNERS,0x100,8)
            self.event(7,*args)
        uc.reg_write(UC_X86_REG_EAX,1)
        uc.reg_write(UC_X86_REG_ESP,sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    def setup(self,rows,objects,pool_flags):
        self.events = []
        self.uc.mem_write(FLAGS,bytes(pool_flags))
        for index,(kind,owner,target,fuse,active,x,y,z,fx,obj) in enumerate(rows):
            self.write(INFOS+index*36,'<iIIIB3s3II',kind,pointer(owner,OWNERS,0x100),
                       pointer(target,OWNERS,0x100),fuse,active,b'\xa5\xc3\x67',x,y,z,pointer(fx,FX,0x100))
            self.write(POINTERS+index*4,'<I',pointer(obj,OBJECTS,STRIDE))
        for index,(matrix,flags,x,y,z) in enumerate(objects):
            obj = OBJECTS+index*STRIDE
            self.write(obj,'<I',VTABLE)
            self.write(obj+0x1c,'<I',flags)
            self.write(obj+0x14,'<I',MATRICES+index*0x40 if matrix else 0)
            self.write(obj+4,'<3I',*([bits(1000.),bits(-1000.),bits(500.)] if matrix else [x,y,z]))
            self.write(MATRICES+index*0x40+0x30,'<3I',x,y,z)

    def snapshot(self):
        result = []
        for index in range(32):
            reference = self.call(0x737bf0,index)
            if reference != INFOS+index*36:
                raise ValueError('Wrong info reference')
            kind,owner,target,fuse,active,padding,x,y,z,fx = self.read(reference,'<iIIIB3s3II')
            if padding != b'\xa5\xc3\x67':
                raise ValueError('Info padding changed')
            obj, = self.read(POINTERS+index*4,'<I')
            result.extend([kind,handle(owner,OWNERS,0x100,8),handle(target,OWNERS,0x100,8),fuse,
                           active,x,y,z,handle(fx,FX,0x100),handle(obj,OBJECTS,STRIDE)])
        return result


def prepare(args):
    o = RegistryOracle(args.exe)
    rng = random.Random(0x167737b40)
    counts = {}
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def case(mode,rows,objects,flags,index=0,instant=0,remove=0,query=0,bounds=None):
            if bounds is None:
                bounds = [bits(-50.),bits(50.)]*3
            o.setup(rows,objects,flags)
            result = -1
            if mode == 'I':
                o.call(0x737b40)
            elif mode == 'X':
                o.call(0x737b80,instant,this=INFOS+index*36)
            elif mode == 'S':
                o.call(0x737bc0)
            elif mode == 'D':
                o.call(0x738860)
            elif mode == 'R':
                result = o.call(0x739860,*bounds,remove)&255
            elif mode == 'A':
                o.call(0x7399b0)
            else:
                result = o.call(0x739a40,pointer(query,OBJECTS,STRIDE))&255
            after = o.snapshot()
            object_flags = [o.read(OBJECTS+i*STRIDE+0x1c,'<I')[0] for i in range(32)]
            values = [mode,index,instant,remove,query,*bounds,*(v for row in rows for v in row),
                      *(v for row in objects for v in row),*flags,*after,*object_flags,result,len(o.events),
                      *(v for event in o.events for v in event)]
            output.write(' '.join(map(str,values))+'\n')
            counts[mode] = counts.get(mode,0)+1

        def inputs():
            rows,objects = [],[]
            for index in range(32):
                active = rng.randrange(2)
                rows.append([rng.choice([-1,15,16,17,18,19,20,21,39,58]),rng.randrange(-1,8),rng.randrange(-1,8),
                             rng.getrandbits(32),active,*(rng.getrandbits(32) for _ in range(3)),
                             index if rng.randrange(2) else -1,index if active or rng.randrange(2) else -1])
                objects.append([rng.randrange(2),rng.getrandbits(32),*(bits(rng.uniform(-75,75)) for _ in range(3))])
            return rows,objects,[rng.randrange(128) for _ in range(32)]

        for number in range(2048):
            rows,objects,flags = inputs()
            case('IXSDRAF'[number%7],rows,objects,flags,rng.randrange(32),number%2,number%2,rng.randrange(33))
        for index in range(32):
            for instant in [0,1]:
                rows,objects,flags = inputs()
                rows[index][8] = index
                case('X',rows,objects,flags,index=index,instant=instant)
        values = [0,0x80000000,1,0x80000001,bits(-1.)-1,bits(-1.),bits(-1.)+1,
                  bits(1.)-1,bits(1.),bits(1.)+1,0x7f800000,0xff800000,0x7fc01234]
        for axis in range(3):
            for value in values:
                for kind in [15,16,17,18,19,20,21,39]:
                    for remove in [0,1]:
                        rows,objects,flags = inputs()
                        for row in rows:
                            row[4] = 0
                        rows[31][0],rows[31][4],rows[31][9] = kind,1,31
                        objects[31][2:] = [0,0,0]
                        objects[31][2+axis] = value
                        case('R',rows,objects,flags,remove=remove,bounds=[bits(-1.),bits(1.)]*3)
        for active0 in [0,1]:
            for active31 in [0,1]:
                for query in [7,32]:
                    rows,objects,flags = inputs()
                    for row in rows:
                        row[4] = 0
                    rows[0][9] = rows[31][9] = 7
                    rows[0][4],rows[31][4] = active0,active31
                    case('F',rows,objects,flags,query=query)
        for axis in range(3):
            for low,high,coordinate in [(bits(1.),bits(-1.),0),(0x7fc01234,bits(1.),0),
                    (bits(-1.),0x7fc01234,0),(0x7f800000,0x7f800000,0x7f800000),
                    (0xff800000,0xff800000,0xff800000),(0,0,0x80000000)]:
                for remove in [0,1]:
                    rows,objects,flags = inputs()
                    for row in rows:
                        row[4] = 0
                    rows[31][0],rows[31][4],rows[31][9] = 16,1,31
                    objects[31][2:] = [0,0,0]
                    objects[31][2+axis] = coordinate
                    bounds = [bits(-1.),bits(1.)]*3
                    bounds[axis*2:axis*2+2] = [low,high]
                    case('R',rows,objects,flags,remove=remove,bounds=bounds)

    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Weapons/ProjectileInfo.cpp',
        'cases':counts,'method':'Original table/pool-reference logic, x87 PC=24; ordered host effects and metadata masks',
    },indent=2)+'\n')
    print(f'{sum(counts.values())} projectile registry cases: {counts}; full state and ordered host effects')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

"""Run the reviewed CPathFind x86 instructions on local nodes files in Unicorn.

Only stream reads/allocation and an obfuscator's balanced SS push/pop are substituted.
Generated fixtures and source identity belong under the ignored build directory.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
import subprocess

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP,
                              UC_X86_REG_EAX, UC_X86_REG_FPCW)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
REVISION = 'afbc26d70675b9138b740b857ffdcaeaa7c5ca7c'
SOURCES = {
    'PathFind.cpp': 'e56c09657f5247a4f1c5914e183a60c2def1d55c773bf488505837e71d4f5006',
    'PathFind.h': '357ab650168e37e361b942ed271e2221605b075899dc0a8f273b30c59dd6f331',
}
OBJECT = 0x96f050


def bits(value):
    return struct.unpack('<I',struct.pack('<f',value))[0]


def fnv(data):
    result = 2166136261
    for byte in data:
        result = ((result ^ byte)*16777619)&0xffffffff
    return result


class Oracle:
    def __init__(self, path):
        if hashlib.sha256(path.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable differs from reviewed 1.0 US image')
        self.image = Image(path)
        self.uc = Uc(UC_ARCH_X86,UC_MODE_32)
        for address,size in [(0x400000,0x1200000),(0x2000000,0x100000),
                             (0x3000000,0x100000),(0x4000000,0x4000000)]:
            self.uc.mem_map(address,size)
        for address,size,raw in self.image.sections:
            self.uc.mem_write(address,self.image.data[raw:raw+size])
        # FSTP after an emulated return consumes float results with native float rounding.
        self.uc.mem_write(0x3000000,b'\xd9\x1d\x40\x00\x02\x03')
        self.heap = 0x4000000
        self.uc.hook_add(UC_HOOK_CODE,lambda uc,a,s,d: uc.reg_write(UC_X86_REG_EIP,a+2),
                         begin=0xcb73f2,end=0xcb73f2)
        self.call(0x44d080)

    def read(self, address, fmt):
        return struct.unpack(fmt,self.uc.mem_read(address,struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address,struct.pack(fmt,*values))

    def call(self, address, *args):
        self.write(0x20f0000,'<'+'I'*(len(args)+1),0x3000000,*args)
        self.uc.reg_write(UC_X86_REG_ESP,0x20f0000)
        self.uc.reg_write(UC_X86_REG_ECX,OBJECT)
        self.uc.reg_write(UC_X86_REG_FPCW,0x7f)
        try:
            self.uc.emu_start(address,0x3000000,count=30000000)
        except Exception as error:
            raise RuntimeError(f'{address:x}: EIP={self.uc.reg_read(UC_X86_REG_EIP):x}') from error
        if self.uc.reg_read(UC_X86_REG_EIP) != 0x3000000:
            raise RuntimeError(f'Instruction limit in {address:x}')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def floating(self, address, *args):
        self.call(address,*args)
        self.uc.emu_start(0x3000000,0x3000006)
        return self.read(0x3020040,'<I')[0]

    def load(self, area, data):
        position = 0
        def service(uc,address,size,user):
            nonlocal position
            sp = uc.reg_read(UC_X86_REG_ESP)
            if address == 0x72f420:
                count, = self.read(sp+4,'<I')
                result = self.heap
                self.heap += (count+15)&~15
            else:
                stream,target,count = self.read(sp+4,'<3I')
                if position+count > len(data):
                    raise ValueError('Truncated nodes stream')
                uc.mem_write(target,data[position:position+count])
                position += count
                result = count
            ret, = self.read(sp,'<I')
            uc.reg_write(UC_X86_REG_EAX,result)
            uc.reg_write(UC_X86_REG_ESP,sp+4)
            uc.reg_write(UC_X86_REG_EIP,ret)
        hooks = [self.uc.hook_add(UC_HOOK_CODE,service,begin=a,end=a) for a in [0x72f420,0x7ec9d0]]
        try:
            self.call(0x4529f0,1,area)
        finally:
            for hook in hooks:
                self.uc.hook_del(hook)

    def node(self, packed):
        area,index = packed&65535,packed>>16
        pointer, = self.read(OBJECT+0x804+area*4,'<I')
        return pointer+index*28

    def position(self, packed):
        return tuple(x*.125 for x in self.read(self.node(packed)+8,'<3h'))

    def link(self, packed, index):
        base, = self.read(self.node(packed)+16,'<h')
        pointer, = self.read(OBJECT+0xa44+(packed&65535)*4,'<I')
        return self.read(pointer+(base+index)*4,'<I')[0]

    def nearest(self, p, kind, maximum, off, marked, boats):
        self.call(0x44f460,0x3020000,*map(bits,p),kind,bits(maximum),off,0,marked,boats,1)
        return self.read(0x3020000,'<I')[0]

    def snapshot(self, area):
        counts = [self.read(OBJECT+offset+area*4,'<I')[0] for offset in [0xfa4,0x10c4,0x11e4,0x1304,0x1424]]
        n,c,p,nav,links = counts
        pointers = [self.read(OBJECT+offset+area*4,'<I')[0] for offset in [0x804,0x924,0xa44,0xda4,0xb64,0xc84]]
        vertices = b''.join(bytes(self.uc.mem_read(pointers[0]+i*28+8,20)) for i in range(n))
        sizes = [nav*14,(links+192)*4 if links else 0,links*2,links+192 if links else 0,links+192 if links else 0]
        dynamic = [fnv(self.uc.mem_read(OBJECT+offset+area*64,64)) for offset in [0x1544,0x2544]]
        return counts + [fnv(vertices)] + [fnv(self.uc.mem_read(ptr,size)) for ptr,size in zip(pointers[1:],sizes)] + dynamic

    def flags(self):
        values = []
        for a in range(64):
            count, = self.read(OBJECT+0xfa4+a*4,'<I')
            ptr, = self.read(OBJECT+0x804+a*4,'<I')
            values.extend(self.uc.mem_read(ptr+i*28+24,4) for i in range(count))
        return fnv(b''.join(values))


def queries(o, emit, rng, addresses):
    for index in range(240):
        address = rng.choice(addresses)
        p = tuple(v+rng.uniform(-30,30) for v in o.position(address))
        p = struct.unpack('<3f',struct.pack('<3f',*p))
        kind,off,marked,boats = rng.randrange(2),rng.randrange(2),rng.randrange(2),int(index%7==0)
        maximum = rng.choice([5.,50.,500.,999999.875])
        emit('C',*map(bits,p),kind,bits(maximum),off,marked,boats,o.nearest(p,kind,maximum,off,marked,boats))
    for i in range(24):
        p = o.position(rng.choice(addresses))
        kind,nth = rng.randrange(2),rng.randrange(5)
        o.write(0x3020004,'<I',0xffffffff)
        o.call(0x44f8c0,0x3020000,*map(bits,p),kind,bits(999999.875),1,0,nth,0,1,0x3020004)
        emit('N',*map(bits,p),kind,nth,*o.read(0x3020000,'<2I'))
    wide = [a for a in addresses if o.read(o.node(a)+22,'<B')[0]][:24]
    for i in range(100+len(wide)):
        address = rng.choice(addresses) if i<100 else wide[i-100]
        other = o.link(address,0)
        if i&1:
            o.call(0x450780,0x3020000,address,other,0x3020020,0x3020024)
            emit('S',1,address,other,*o.read(0x3020000,'<3I'),*o.read(0x3020020,'<I'))
        else:
            o.call(0x4505e0,0x3020000,address,0x3020024)
            emit('S',0,address,other,*o.read(0x3020000,'<3I'),0)
        emit('O',address,o.floating(0x450320,address))
        p = o.position(address)
        radius = rng.choice([0.,10.,50.,1000.])
        emit('W',*map(bits,p),bits(radius),o.call(0x450de0,*map(bits,p),bits(radius))&255)
        emit('A',address,other,*[o.call(f,address,other)&255 for f in [0x44d230,0x44d790,0x44d480]])
    for i in range(30):
        p = o.position(rng.choice(addresses))
        kind,off,boats = rng.randrange(2),rng.randrange(2),int(i%8==0)
        minimum,maximum = rng.choice([0.,5.,50.]),rng.choice([50.,500.,10000.])
        o.write(0x3020008,'<I',bits(123))
        o.call(0x44fee0,*map(bits,p),kind,0x3020000,0x3020004,0x3020008,
               bits(minimum),bits(maximum),off,0,boats)
        emit('P',*map(bits,p),kind,bits(minimum),bits(maximum),off,boats,*o.read(0x3020000,'<3I'))


def searches(o, emit, rng, addresses):
    for i in range(200):
        origin = rng.choice(addresses)
        target = origin
        for j in range(rng.randrange(1,24)):
            links = o.read(o.node(target)+24,'<B')[0]&15
            if not links:
                break
            target = o.link(target,rng.randrange(links))
        if i%10 == 9:
            target = rng.choice(addresses)
        p,q = o.position(origin),o.position(target)
        kind = 0 if (origin>>16)<o.read(OBJECT+0x10c4+(origin&65535)*4,'<I')[0] else 1
        capacity,depth = rng.choice([0,1,8,16,64]),rng.choice([0.,5.,100.,999999.875])
        one,transitions,boats = rng.randrange(2),rng.randrange(2),int(i%11==0)
        forbidden = o.link(target,0) if i%5==0 and (o.read(o.node(target)+24,'<B')[0]&15) else 65535
        hinted = i%3!=0
        o.write(0x3020500,'<HfI',0,1234.,target if hinted else 65535)
        o.call(0x4515d0,kind,*map(bits,p),origin if hinted else 65535,*map(bits,q),
               0x3021000 if capacity else 0,0x3020500,capacity,0x3020502,bits(999999.875),
               0x3020506,bits(depth),one,forbidden,transitions,boats)
        count, = o.read(0x3020500,'<H')
        distance, = o.read(0x3020502,'<I')
        nodes = o.read(0x3021000,'<'+str(count)+'I')
        emit('R',kind,*map(bits,p),*map(bits,q),origin if hinted else 65535,target if hinted else 65535,
             capacity,bits(depth),one,forbidden,transitions,boats,distance,count,*nodes)
        if i<20:
            o.write(0x3020800,'<6fI',*p,*q,origin)
            o.call(0x452760,kind,0x3020800,0x302080c,0x3020818,0x3020900)
            count, = o.read(0x3020900,'<I')
            emit('K',kind,*map(bits,p),*map(bits,q),origin,count,*o.read(0x3020904,'<'+str(count)+'I'))
        if i<50:
            emit('H',kind,*map(bits,p),*map(bits,q),o.call(0x452000,*map(bits,p),kind,*map(bits,q))&255)


def switches(o, emit, rng, addresses):
    for i in range(10):
        p = o.position(rng.choice(addresses))
        box = [p[0]-10,p[0]+10,p[1]-10,p[1]+10,p[2]-5,p[2]+5]
        off,cars,original = int(i%3!=2),i&1,int(i%4==3)
        o.call(0x452c80,*map(bits,box),off,cars,original)
        count, = o.read(OBJECT+0x3568,'<I')
        emit('B',*map(bits,box),off,cars,original,o.flags(),count)
        for j in range(count):
            row = o.read(OBJECT+0x356c+j*28,'<6I2Bxx')
            emit(*row)
    for coordinate,original in [(10000.,0),(11000.,0),(12000.,0),(13000.,0),(9999.,1)]:
        end = 10002. if original else coordinate+1
        box = [coordinate,end,0.,1.,0.,1.]
        o.call(0x452c80,*map(bits,box),1,0,original)
        count, = o.read(OBJECT+0x3568,'<I')
        emit('B',*map(bits,box),1,0,original,o.flags(),count)
        for j in range(count):
            emit(*o.read(OBJECT+0x356c+j*28,'<6I2Bxx'))
    for box,enabled in [([-3000.,3000.,-3000.,3000.],1),([-100.,100.,-100.,100.],0)]:
        o.call(0x44d960,*map(bits,box),enabled)
        nav_flags = []
        for area in range(64):
            ptr, = o.read(OBJECT+0x924+area*4,'<I')
            count, = o.read(OBJECT+0x1304+area*4,'<I')
            nav_flags.extend(o.uc.mem_read(ptr+n*14+12,2) for n in range(count))
        emit('L',*map(bits,box),enabled,fnv(b''.join(nav_flags)))
    o.call(0x44d3b0)
    emit('T',o.read(OBJECT+0x3568,'<I')[0])
    p = o.position(rng.choice(addresses))
    o.call(0x450560,*map(bits,p))
    emit('D',*map(bits,p),o.flags())
    o.call(0x44d400)
    emit('U',o.flags())


def prepare(args):
    hashes = {}
    if args.upstream:
        revision = subprocess.check_output(['git','-C',str(args.upstream),'rev-parse','HEAD'],text=True).strip()
        if revision != REVISION:
            raise ValueError('Review the path oracle before changing upstream revision')
        for name,wanted in SOURCES.items():
            actual = hashlib.sha256((args.upstream/'source/game_sa'/name).read_bytes()).hexdigest()
            if actual != wanted:
                raise ValueError(f'{name} differs from reviewed source')
            hashes[name] = actual
    o = Oracle(args.exe)
    data_hashes,addresses = {},[]
    for area in range(64):
        path = args.data/f'nodes{area}.dat'
        data = path.read_bytes()
        data_hashes[path.name] = hashlib.sha256(data).hexdigest()
        o.load(area,data)
        count, = o.read(OBJECT+0xfa4+area*4,'<I')
        addresses.extend(area|(n<<16) for n in range(count) if o.read(o.node(area|(n<<16))+24,'<B')[0]&15)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    operation_counts = {}
    with args.output.open('w',encoding='ascii',newline='\n') as stream:
        def emit(*values):
            if values and isinstance(values[0],str):
                operation_counts[values[0]] = operation_counts.get(values[0],0)+1
            stream.write(' '.join(map(str,values))+'\n')
        for area in range(64):
            emit(*o.snapshot(area))
        rng = random.Random(0x50415448)
        queries(o,emit,rng,addresses)
        searches(o,emit,rng,addresses)
        switches(o,emit,rng,addresses)
    identity = {'executable_sha256':EXE_HASH,'upstream_revision':REVISION,'source_sha256':hashes,
                'data_sha256':data_hashes,'unicorn_version':UNICORN_VERSION,
                'operation_counts':operation_counts,
                'fixture_sha256':hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method':'Original x86 instructions, x87 PC=24; stream/allocation services replaced; '
                         'balanced PUSH SS/POP SS at 0xCB73F2 skipped without changing stack/flags',
                'limits':'64 exterior areas resident; no full game process or native runtime FPU trace'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity,indent=2)+'\n',encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

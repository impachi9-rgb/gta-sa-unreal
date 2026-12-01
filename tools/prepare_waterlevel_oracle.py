"""Execute the reviewed 1.0 US water routines in Unicorn, with host file/scanf services.

Only generated oracle data is written. No executable bytes or game data are distributed.
Needs unicorn and capstone; the portable C++ build does not depend on either package.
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
from unicorn.x86_const import (UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX,
                               UC_X86_REG_ESI, UC_X86_REG_FPCW)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
REVISION = 'afbc26d70675b9138b740b857ffdcaeaa7c5ca7c'
SOURCES = {
    'WaterLevel.cpp': '382208350c75aabde3c84dd725dccc7deecc96cca82dd15ad62ebc8c99936502',
    'WaterLevel.h': '9ebaa60891b5ac173fc39707cae1e554f9e37392714c1b0092286d103e7d3afb',
    'Maths.cpp': '97719a87c09224753cf4d9fbab9af5b025492ba0380553a9f1bbce75742f2b17',
    'Camera.cpp': 'bf288196f8c432dc10d48e93325fdd6225ea4b243dade012162088096f185f2e',
    'Weather.cpp': '4260a7a8a92827e4fdd73cbb6c36741561ceaca8a4bc084c58e09018594b6266',
}

class Oracle:
    def __init__(self, executable):
        if hashlib.sha256(executable.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable bytes differ from reviewed 1.0 US image')
        self.image = Image(executable)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(0x3000000, 0x100000)
        for va, size, raw in self.image.sections:
            self.uc.mem_write(va, self.image.data[raw:raw+size])
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7f)
        self.call(0x59ac90)

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def call(self, address, *args, count=2000000):
        stack = 0x20f0000
        self.write(stack, '<'+'I'*(len(args)+1), 0x3000000, *args)
        self.uc.reg_write(UC_X86_REG_ESP, stack)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7f)
        try:
            self.uc.emu_start(address, 0x3000000, count=count)
        except Exception as e:
            raise RuntimeError(f'{address:x}: ip {self.uc.reg_read(UC_X86_REG_EIP):x}') from e
        if self.uc.reg_read(UC_X86_REG_EIP) != 0x3000000:
            raise RuntimeError(f'Instruction limit: {self.uc.reg_read(UC_X86_REG_EIP):x}')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def cstring(self, addr):
        return bytes(self.uc.mem_read(addr, 512)).split(b'\0')[0].decode('ascii')

    def init(self, text):
        # CFileLoader::LoadLine in binary mode: fgets chunks, then sanitization.
        chunks = []
        for line in text.splitlines(keepends=True):
            chunks.extend(line[i:i+511] for i in range(0,len(line),511))
        lines = iter(chunks)
        def hook(uc, addr, size, _):
            sp = uc.reg_read(UC_X86_REG_ESP)
            result = 0
            if addr == 0x538900:
                result = 1
            elif addr == 0x536f80:
                line = next(lines, None)
                if line is not None:
                    line = ''.join(' ' if c == ',' or ord(c) < 32 else c for c in line).lstrip(' ')
                    uc.mem_write(0x3010000, line.encode('ascii') + b'\0')
                    result = 0x3010000
            elif addr == 0x8220ad:
                buf, fmt = self.read(sp+4, '<2I')
                tokens = self.cstring(buf).split()
                formats = self.cstring(fmt).split()
                for index, (token, spec) in enumerate(zip(tokens, formats)):
                    try:
                        value = float(token) if spec == '%f' else int(token)
                    except ValueError:
                        break
                    target, = self.read(sp+12+index*4, '<I')
                    self.write(target, '<f' if spec == '%f' else '<i', value)
                    result += 1
            elif addr == 0x6eb5f4:
                uc.reg_write(UC_X86_REG_EIP, 0x3000000)
                return
            uc.reg_write(UC_X86_REG_EAX, result)
            ret, = self.read(sp, '<I')
            uc.reg_write(UC_X86_REG_ESP, sp+4)
            uc.reg_write(UC_X86_REG_EIP, ret)
        hooks = [self.uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a) for a in
                 [0x538900, 0x536f80, 0x8220ad, 0x5389d0, 0x6eb5f4]]
        try:
            self.call(0x6eae80, count=10000000)
        finally:
            for h in hooks:
                self.uc.hook_del(h)

    def query(self, x, y, z, waves=True, normal=False, touching=True, amplitudes=True):
        self.write(0x3020000, '<6f', 123,124,125,126,127,128)
        f = lambda v: struct.unpack('<I', struct.pack('<f', v))[0]
        args = [f(x),f(y),f(z),0x3020000]
        if waves:
            args += [int(touching),0x302000c if normal else 0]
        else:
            args += [0x3020004 if amplitudes else 0,0x3020008 if amplitudes else 0]
        result = self.call(0x6eb690 if waves else 0x6e8580,*args) & 255
        return result, self.read(0x3020000, '<6f')

    def waves(self, x, y, big, small, initial):
        self.write(0x3020000,'<6f',initial,0,0,0,0,0)
        self.call(0x6e6ef0,x & 0xffffffff,y & 0xffffffff,bits(big),bits(small),
                  0x3020000,0x3020010,0x3020014,0x3020004)
        return self.read(0x3020000,'<6f')

    def submersion(self, position, forward, previous):
        self.write(0x3030014, '<I', 0x3031000)
        self.write(0x3031010, '<3f', *forward)
        self.write(0x3031030, '<3f', *position)
        self.write(0xc81330, '<f', previous)
        self.uc.reg_write(UC_X86_REG_ESI, 0x3030000)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20f0000)
        def stop(uc, addr, size, data):
            uc.reg_write(UC_X86_REG_EIP, 0x3000000)
        hooks = [self.uc.hook_add(UC_HOOK_CODE,stop,begin=a,end=a)
                 for a in [0x52cd45,0x52cd6c,0x52cd7d]]
        try:
            self.uc.emu_start(0x52cc32,0x3000000,count=1000000)
            if self.uc.reg_read(UC_X86_REG_EIP) != 0x3000000:
                raise RuntimeError('Camera fragment did not complete')
        finally:
            for hook in hooks:
                self.uc.hook_del(hook)
        return self.read(0xc8132c,'<2f')

    def fog(self, alpha, fade, control, falling):
        self.write(0xb7c540,'<H',alpha)
        self.write(0xc81444,'<f',fade)
        self.write(0xc81338,'<f',control)
        self.write(0xc81440,'<B',falling)
        self.uc.reg_write(UC_X86_REG_ESP,0x20f0000)
        self.uc.emu_start(0x72c2c9,0x72c398,count=10000)
        return (*self.read(0xc81444,'<f'),*self.read(0xc81338,'<f'),*self.read(0xc81440,'<B'))


def bits(f):
    return struct.unpack('<I',struct.pack('<f',f))[0]


def f32(f):
    return struct.unpack('<f',struct.pack('<f',f))[0]


def environment(o, time, offset, wave, glare):
    for addr, fmt, value in [(0xb7cb84,'<I',time),(0xc228a4,'<I',offset),
                             (0xc812e8,'<f',wave),(0xc812e0,'<f',glare)]:
        o.write(addr,fmt,value)


def scene(o, emit):
    nt,nq,nv = o.read(0xc22884,'<3I')
    nl, = o.read(0xc215f0,'<I')
    emit(nv,nq,nt,nl)
    points = []
    for i in range(nv):
        x,y,z,big,small,fx,fy = o.read(0xc22910+i*20,'<hhfffbbxx')
        emit(x,y,bits(z),bits(big),bits(small),fx,fy)
        points.append((x,y,z))
    for n,size,start in [(nq,4,0xc21c90),(nt,3,0xc22854)]:
        for i in range(n):
            polygon = o.read(start+i*(size*2+2),'<'+str(size)+'HBx')
            emit(*polygon)
            coordinates = [o.read(0xc22910+index*20,'<hhf') for index in polygon[:-1]]
            center = tuple(sum(p[k] for p in coordinates)/size for k in range(3))
            points.extend([center,(center[0]+.125,center[1]+.25,center[2])])
    emit(*o.read(0xc21b70,'<144H'))
    emit(*o.read(0xc215f8,'<'+str(nl)+'H'))
    return points


def queries(o, emit, points, rng):
    positions = points + [(rng.uniform(-3100,3100),rng.uniform(-3100,3100),rng.uniform(-15,35))
                          for _ in range(600)]
    positions += [(x,y,z) for x in [-3000.001,-3000,-2500,0,2500,2999.999,3000]
                  for y in [-3000,0,3000] for z in [-7,0,20,21,1000]]
    emit(len(positions)*2+600)
    for p in positions:
        p = tuple(map(f32,p))
        for amplitudes in [False,True]:
            result, values = o.query(*p,waves=False,amplitudes=amplitudes)
            emit('N',*map(bits,p),int(amplitudes),result,*map(bits,values[:3]))
    for i in range(600):
        p = tuple(map(f32,rng.choice(positions)))
        time,offset = rng.getrandbits(32),rng.getrandbits(32)
        wave,glare = f32(rng.random()*2),f32(rng.random())
        touching,normal = bool(i&1),bool(i&2)
        environment(o,time,offset,wave,glare)
        o.write(0xb70152,'<B',i%60)
        result,values = o.query(*p,normal=normal,touching=touching)
        emit('W',*map(bits,p),time,offset,bits(wave),bits(glare),int(touching),int(normal),
             result,bits(values[0]),*map(bits,values[3:]))
    return len(positions)*2+600


def effects(o, emit, rng):
    emit(500)
    for i in range(500):
        x,y = rng.randint(-4000,4000),rng.randint(-4000,4000)
        if i == 0:
            x = -2147483648
        elif i == 1:
            x = 2147483647
        elif i == 2:
            y = -2147483648
        big,small,initial = map(f32,[rng.random()*2,rng.random(),rng.uniform(-5,5)])
        time,offset = rng.getrandbits(32),rng.getrandbits(32)
        wave,glare = f32(rng.random()*2),f32(rng.random())
        environment(o,time,offset,wave,glare)
        emit(x,y,bits(big),bits(small),bits(initial),time,offset,bits(wave),bits(glare),
             *map(bits,o.waves(x,y,big,small,initial)))
    emit(180)
    for i in range(180):
        p = (3100.,f32(rng.uniform(-100,100)),f32(rng.uniform(-1,1)))
        forward = (0.,f32(rng.uniform(-1,1)),f32(rng.uniform(-1,1)))
        previous = f32(rng.uniform(0,5))
        time,offset = rng.getrandbits(32),rng.getrandbits(32)
        wave = f32(rng.random())
        environment(o,time,offset,wave,0)
        emit(*map(bits,p),*map(bits,forward),bits(previous),time,offset,bits(wave),
             *map(bits,o.submersion(p,forward,previous)))
    emit(500)
    for i in range(500):
        alpha = rng.randint(0,120)
        fade,control = f32(rng.random()*1.2),f32(rng.random())
        falling = rng.getrandbits(1)
        a,b,c = o.fog(alpha,fade,control,falling)
        emit(alpha,bits(fade),bits(control),falling,bits(a),bits(b),c)


def prepare(args):
    source_hashes = {}
    if args.upstream:
        revision = subprocess.check_output(['git','-C',str(args.upstream),'rev-parse','HEAD'],text=True).strip()
        if revision != REVISION:
            raise ValueError('Review water oracle before changing upstream revision')
        for name, wanted in SOURCES.items():
            actual = hashlib.sha256((args.upstream/'source/game_sa'/name).read_bytes()).hexdigest()
            if actual != wanted:
                raise ValueError(f'{name} differs from reviewed source')
            source_hashes[name] = actual
    o = Oracle(args.exe)
    data = args.data.read_bytes()
    o.init(data.decode('ascii'))
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as stream:
        def emit(*values):
            stream.write(' '.join(map(str,values))+'\n')
        points = scene(o,emit)
        rng = random.Random(0x57415445)
        query_count = queries(o,emit,points,rng)
        effects(o,emit,rng)
    identity = {'executable_sha256':EXE_HASH,'data_sha256':hashlib.sha256(data).hexdigest(),
                'fixture_sha256':hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'unicorn_version':UNICORN_VERSION,
                'operations':{'queries':query_count,'direct_waves':500,'camera':180,'fog':500},
                'upstream_revision':REVISION,'source_sha256':source_hashes,
                'method':'Unicorn x86, x87 PC=24; original water/query/wave/block/camera/fog instructions; '
                         'host file services and numeric scanf substituted; textures not loaded',
                'limits':'Does not execute a full game process or establish its runtime FPU control word'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity,indent=2)+'\n',encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

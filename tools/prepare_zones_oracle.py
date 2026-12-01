"""Execute zone creation, IPL parsing, spatial queries and explicit state in the exe."""
import argparse
from pathlib import Path
import random

from zones_pedstats_oracle import ZonesPedOracle, bits, identity

SOURCES = {'FileLoader.cpp': '68e06bff37bf42e6c51a681e79179411894ec0ce61f852966a2bb2676e22db46',
 'Scripts/Commands/ZoneCommands.cpp': 'e748e393bd1a5dcd4ecc53484a7ca0e42782872bff5b22bb2552ddab64a8e564',
 'TheZones.cpp': '17ea5036ca6b53ee330380077828c81c4b94270f09fa8c9de0074318977c9e8b',
 'TheZones.h': '3a71e0986ca8890ba1a42d975d971d02dbf6cfe381bccb7a37ccc30308e273f6',
 'Zone.h': '6e68b4a81ee271b97e3ed2b1ce9a6fcc1ff87dd54ab7790cb908fb14c5624d93',
 'ZoneInfo.h': 'a862e582eb7c5cc77091244adb9da1b028db8d7b9ce63a65f3088fba48eb13b4'}


def counts(o):
    return o.read(0xba3794,'<H')[0],o.read(0xba1900,'<H')[0],o.read(0xba1de8,'<H')[0]


def snapshot(o, emit):
    nav,maps,infos = counts(o)
    emit('C',nav,maps,infos)
    for kind,count,start in [('N',nav,0xba3798),('M',maps,0xba1908)]:
        for i in range(count):
            emit(kind,i,*o.read(start+32*i,'<8I'))
    for i in range(infos):
        emit('I',i,*o.read(0xba1df0+17*i,'<17B'))


def query(o, emit, p):
    o.write(0x3030000,'<3f',*p)
    zero = o.call(0x572360,0x3030000,1)
    normal = o.call(0x572360,0x3030000,0)
    info = o.call(0x572400,0x3030000,0x3030100)
    out, = o.read(0x3030100,'<I')
    emit('Q',*map(bits,p),(normal-0xba3798)//32,(zero-0xba3798)//32,
         o.call(0x572300,0x3030000),(info-0xba1df0)//17,(out-0xba3798)//32)


def spatial(o, emit, rng, number):
    nav,maps,infos = counts(o)
    for _ in range(number):
        query(o,emit,(rng.uniform(-3400,3400),rng.uniform(-3400,3400),rng.choice([0.,100.,-2000.,2000.,2100.])))
    for _ in range(500):
        i=rng.randrange(nav)
        xyz=o.read(0xba3798+32*i+16,'<6h')
        query(o,emit,tuple(xyz[j+rng.choice([0,3])] for j in range(3)))
    for _ in range(1000):
        a,b=rng.randrange(nav),rng.randrange(nav)
        pa,pb=0xba3798+32*a,0xba3798+32*b
        emit('D',a,b,o.floating(0x5725b0,pa,pb),o.call(0x572220,pa,pb)&255)
    for i in range(nav):
        label=o.cstring(0xba3798+32*i)
        text=o.cstring(0xba3798+32*i+8)
        xyz=o.read(0xba3798+32*i+16,'<6h')
        p=tuple((xyz[j]+xyz[j+3])*.5 for j in range(3))
        o.write(0x3030000,'<3f',*p)
        for kind,name in [(2,label),(0,text),(1,label),(3,label)]:
            o.uc.mem_write(0x3030200,name.encode().ljust(8,b'\0'))
            low,high=o.read(0x3030200,'<2I')
            found=o.call(0x572b80,0x3030000,low,high,kind)&255
            index=o.call(0x572c40,0x3030200,kind)&65535
            emit('F',*map(bits,p),kind,name,found,index if index<32768 else index-65536)


def mutable(o, emit, rng):
    nav,maps,infos=counts(o)
    for case in range(100):
        index=rng.randrange(infos)
        values=[rng.randrange(256) for _ in range(17)]
        o.write(0xba1df0+17*index,'<17B',*values)
        emit('W',index,*values)
    for case in range(200):
        index=rng.randrange(nav)
        mode,r,g,b=[rng.randrange(256) for _ in range(4)]
        o.call(0x572cc0,index,mode,r,g,b)
        emit('R',index,mode,r,g,b)
        info=o.read(0xba3798+32*index+28,'<h')[0]
        emit('I',info,*o.read(0xba1df0+17*info,'<17B'))
    for case in range(15):
        disabled=case%2
        eligibility=[rng.randrange(2) for _ in range(infos)]
        o.eligibility=eligibility
        colours=[[rng.randrange(256) for _ in range(4)] for _ in range(3)]
        for channel in range(3):
            for gang in range(3):
                o.write(0x8d1344+channel*12+gang,'<B',colours[gang][channel])
        o.call(0x572440,disabled)
        emit('G',disabled,*(v for colour in colours for v in colour),*eligibility)
        for i in range(infos):
            emit('I',i,*o.read(0xba1df0+17*i,'<17B'))
    o.call(0x5720d0)
    emit('B')
    for i in range(infos):
        emit('I',i,*o.read(0xba1df0+17*i,'<17B'))


def state(o, emit, rng):
    o.call(0x572110)
    emit('E')
    clock=0
    for case in range(1000):
        clock=(clock+rng.choice([0,1,4999,5000,5001,13000,0xffff0000]))&0xffffffff
        area=rng.choice([0,0,0,1,2])
        off=rng.randrange(2)
        p=(rng.uniform(-2999,2999),rng.uniform(-2999,2999),rng.choice([0.,100.]))
        o.player=p
        o.write(0xb72914,'<i',area)
        o.write(0xa444a4,'<B',off)
        o.write(0xb7cb84,'<I',clock)
        direct=case%5==0
        o.call(0x572800 if direct else 0x572d10)
        emit('U',int(direct),*map(bits,p),clock,area,off,o.read(0xba6718,'<I')[0],
             o.read(0xba372c,'<i')[0],o.read(0xba6720,'<I')[0],o.read(0xba6724,'<I')[0]&1,
             bytes(o.uc.mem_read(0xba3730,100)).hex())
        emit('V',bits(p[0]),bits(p[1]),o.call(0x572130,bits(p[0]),bits(p[1]))&255)


def prepare(args):
    o=ZonesPedOracle(args.exe)
    o.call(0x572670)
    files=[args.data/'map.zon',args.data/'info.zon']
    for path in files:
        o.load_scene(path.read_text())
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as output:
        emit=lambda *v: output.write(' '.join(map(str,v))+'\n')
        rng=random.Random(0x5a4f4e45)
        snapshot(o,emit)
        spatial(o,emit,rng,2500)
        mutable(o,emit,rng)
        state(o,emit,rng)
        o.call(0x572670)
        emit('Z')
        records=[]
        for i in range(60):
            coords=[rng.uniform(-70000,70000) for _ in range(6)]
            record=f'lower{i%13}, {[0,1,2,0,3][i%5]}, '+', '.join(map(str,coords))+f', {i%4}, text{i%5}'
            records.append(record)
        text='# synthetic IPL\nunknown\nzonex\n'+'\n'.join(records)+'\nending\n'
        emit('L',text.encode().hex())
        o.load_scene(text)
        snapshot(o,emit)
        spatial(o,emit,rng,200)
    identity(args.exe,files,args.output,SOURCES,args.upstream)


if __name__ == '__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

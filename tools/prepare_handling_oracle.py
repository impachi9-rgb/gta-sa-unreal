"""Run handling parsing, conversions and transmission initialization in the original exe."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits, identity

SOURCES = {'cHandlingDataMgr.cpp': 'bb16a0d3068d4097ec97de44d457e089e4cec36ac62bab5fe9559b8f73643474', 'cHandlingDataMgr.h': 'a884fbd43e07fccff9812824d123ee35d1050e6902fcc6a559824dded809e31d', 'cTransmission.cpp': 'ab3049d8bfb1749b0481b8ddbf320e7817909a379d3d0fc7b5f1a3cdf952fa68', 'cTransmission.h': '9f210249131d23cce10edfa130c04453fc812b2924cddf8c2dddf59e4539b5ab', 'tHandlingData.h': 'ea37455813b823f871ec95d5d9a796246b66e91be7241a2858caf7731ad08105', 'tBikeHandlingData.h': '3dc9f6086dbe54afac6092a90baf4d882671300057111fbe75066926cfb415d8', 'tFlyingHandlingData.h': 'c9a07bcd69c7f8ca8b32c6f4407a1302c8f53d195cba0f73c4927e1406609559', 'tBoatHandlingData.h': '2b5c73cbc4516ec0d702ef11d61e083200177f25afadc47f3d3978da5181d5ea', 'VehicleAnimGroupData.cpp': '837cd1598ce22d4fe6051820c97ec8b408a5cf79a4af1dede38a3fb33f3c3e3a', 'VehicleAnimGroupData.h': '63f5c5c3f6e38e99cd5113afcd7557e7ee82a3654e31b03118ed50efc79e8915'}
OBJECT = 0xc2b9c8


def snapshot(o, emit):
    offset = 20
    for kind,count,words in [('V',210,56),('B',13,16),('F',24,22),('O',12,15)]:
        for i in range(count):
            emit(kind,i,*o.read(OBJECT+offset,'<'+'I'*words))
            offset += words*4
    for i in range(30):
        emit('A',i,*o.read(0xc1cdc0+148*i,'<37I'))


def prepare(args):
    o = Oracle(args.exe)
    o.call(0x854350)
    o.call(0x854390)
    data = args.data/'handling.cfg'
    text = data.read_text()
    o.load(0x5bd830,text,OBJECT)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str,v))+'\n')
        snapshot(o,emit)
        names = []
        for i in range(210):
            name = o.cstring(0x8d3978+i*14)
            names.extend([name,name+'_suffix'])
        for name in [*names,'not_a_handling','landstal']:
            o.uc.mem_write(0x3030000,name.encode()+b'\0')
            emit('N',name,o.call(0x6f4fd0,0x3030000,this=OBJECT),
                 o.call(0x6f4f30,0x3030000,0x8d3978,14,210,this=OBJECT))
        rng = random.Random(0x48414e44)
        for _ in range(200):
            i = rng.randrange(210)
            ptr = OBJECT+20+224*i
            if not o.read(ptr+0x76,'<B')[0]:
                continue
            o.uc.mem_write(0x3030000,bytes(o.uc.mem_read(ptr,224)))
            o.call(0x6f5010,0x3030000,this=OBJECT)
            emit('W',i,*o.read(0x3030000,'<56I'))
        for case in range(400):
            i = rng.randrange(210)
            source = OBJECT+20+224*i
            o.uc.mem_write(0x3030000,bytes(o.uc.mem_read(source,224)))
            o.write(0x3030000,'<i',[38,162,174,175,1][case%5])
            o.write(0x3030004,'<f',rng.uniform(20,20000))
            o.write(0x3030010,'<f',[0,.005,.009999,.01,1,120][case%6])
            o.write(0x3030020,'<B',rng.randrange(10,120))
            o.write(0x3030074,'<B',ord('4' if case%2 else 'R'))
            o.write(0x3030076,'<B',rng.randrange(1,6))
            o.write(0x303007c,'<f',rng.uniform(.1,25))
            o.write(0x3030084,'<f',rng.uniform(.01,500))
            o.write(0x3030094,'<f',rng.uniform(.01,12))
            o.write(0x30300c8,'<f',rng.uniform(.05,2))
            o.write(0x30300d0,'<I',0x1000000 if case%3 == 0 else 0)
            before = o.read(0x3030000,'<56I')
            o.call(0x6f5080,0x3030000,this=OBJECT)
            emit('D',*before,*o.read(0x3030000,'<56I'))
        for i in range(13):
            ptr = OBJECT+20+210*224+64*i
            o.uc.mem_write(0x3030000,bytes(o.uc.mem_read(ptr,64)))
            o.call(0x6f5240,0x3030000,this=OBJECT)
            emit('U',i,*o.read(0x3030000,'<16I'))
        for i in range(13):
            o.write(0x3030000,'<16I',0,*([0]*15))
            values = [rng.uniform(-75,75) for _ in range(4)]
            for offset,v in zip([20,24,44,48],values):
                o.write(0x3030000+offset,'<f',v)
            inputs = o.read(0x3030000,'<16I')
            o.call(0x6f5290,0x3030000,this=OBJECT)
            emit('C',*inputs,*o.read(0x3030000,'<16I'))
        for _ in range(100):
            gears = rng.randrange(1,6)
            speed,reverse = rng.uniform(.1,4),-rng.uniform(.05,.6)
            o.write(0x3030000,'<26I',*([0]*26))
            o.write(0x303004a,'<B',gears)
            o.write(0x3030058,'<f',speed)
            o.write(0x3030060,'<f',reverse)
            o.call(0x6d0460,this=0x3030000)
            emit('G',gears,bits(speed),bits(reverse),*o.read(0x3030000,'<26I'))
        cars = [line.split() for line in text.splitlines() if line and line[0].isalpha()]
        for case in range(50):
            tokens = list(rng.choice(cars))
            tokens[13] = ['1.2','18','35','2.75','0.7'][case%5]
            tokens[19] = ['0','1','2','256','-256'][case%5]
            tokens[32] = ['0','1000000','ffffffff'][case%3]
            line = ' '.join(tokens)
            emit('L',line)
            o.load(0x5bd830,line+'\n',OBJECT)
            o.uc.mem_write(0x3030000,tokens[0].encode()+b'\0')
            index = o.call(0x6f4f30,0x3030000,0x8d3978,14,210,this=OBJECT)
            emit('V',index,*o.read(OBJECT+20+224*index,'<56I'))
    identity(args.exe,[data],args.output,SOURCES,args.upstream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

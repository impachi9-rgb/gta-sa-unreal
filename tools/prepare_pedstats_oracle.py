"""Execute the reviewed pedstats/acquaintance loaders and queries in Unicorn."""
import argparse
from pathlib import Path
import random

from zones_pedstats_oracle import ZonesPedOracle, bits, identity

SOURCES = {'Acquaintance.cpp': 'c2cc53aadd7ca3ca10047c0e314bfcefec964eee7aced1eef1c2cc1db0a1cf20',
 'Acquaintance.h': 'ecb21449b54576f6faf5d7b64959d4a4354c308187afc764c591e059736caf2c',
 'Enums/ePedStats.h': '23c920410baa435805e913cde2447b67320ed9a9ad981e43b30b2df4e85fb1d0',
 'Enums/ePedType.h': '0660ac410e926ed66ff4cc5cb1abdeeb65057f465eab6efa2db27f66d1980947',
 'PedStats.cpp': '316086d716cc85f125b0553b32e7238f7aa22de251e42120f5d147313d4f6831',
 'PedStats.h': 'ca105a64fd965faeedb580a2fa6f5e6ca9ea0517f432201790e5a98c5acbd0a0',
 'PedType.cpp': '58517d3ce7524341a0194d4dfc83f22a1ac99c45fb83d46204735d3df7cfe1d1',
 'PedType.h': '9d6edca5d4da52e55e246c9ece7110179af658c1a24f954f21e2a8fa13317f68'}


def stat(o, index):
    pointer, = o.read(0xc0bbec,'<I')
    return pointer+52*index


def row(o, index):
    pointer, = o.read(0xc0bbe8,'<I')
    return pointer+20*index


def snapshot(o, emit):
    for i in range(43):
        emit('S',i,*o.read(stat(o,i),'<13I'))
    for i in range(32):
        emit('A',i,*o.read(row(o,i),'<5I'))


def names(o, emit):
    pointer, = o.read(0xc0bbec,'<I')
    for name in [*(o.cstring(stat(o,i)+4) for i in range(43)),'MISSING','stat_player','STAT_PLAYER_SUFFIX']:
        o.uc.mem_write(0x3030000,name.encode()+b'\0')
        found = o.call(0x608860,0x3030000)
        emit('N',name,o.call(0x6088d0,0x3030000),(found-pointer)//52 if found else -1)
    for i in range(32):
        p, = o.read(0x8d23b8+4*i,'<I')
        name = o.cstring(p)
        for text in [name,name.lower(),name+'_X']:
            o.uc.mem_write(0x3030000,text.encode()+b'\0')
            emit('F',text,o.call(0x608790,0x3030000))
    for i in [-100,-33,-32,-1,*range(36)]:
        emit('G',i,o.call(0x608830,i&0xffffffff),o.call(0x608a40,i&0xffffffff)&255)


def prepare(args):
    o = ZonesPedOracle(args.exe)
    files = [args.data/'pedstats.dat',args.data/'ped.dat']
    o.load(0x5bf9d0,files[0].read_text(),0)
    o.load(0x608e40,files[1].read_text(),0)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str,v))+'\n')
        snapshot(o,emit)
        names(o,emit)
        rng = random.Random(0x50454453)
        for _ in range(2000):
            ped,kind,mask = rng.randrange(32),rng.randrange(5),rng.getrandbits(32)
            operation = rng.choice('RTCX')
            if operation == 'R':
                o.call(0x608960,kind,mask,this=row(o,ped))
            elif operation == 'T':
                o.call(0x608e20,kind,ped,mask)
            elif operation == 'C':
                o.call(0x608a20,kind,ped)
            else:
                o.call(0x6089f0,kind,ped,mask)
            emit(operation,ped,kind,mask,*o.read(row(o,ped),'<5I'),o.call(0x6089d0,kind,ped))
        for case in range(30):
            records=[]
            for i in range(3):
                fields = [f'SYN{case%7}_{i}',str(rng.uniform(0,50)),str(rng.uniform(0,20)),
                          *(str(rng.randrange(-512,513)) for _ in range(4)),
                          str(rng.uniform(.1,5)),str(rng.uniform(.1,3)),
                          str(rng.randrange(-100000,100001)),str(rng.randrange(-512,513))]
                records.append(' '.join(fields))
            text='\n'.join(records)+'\n'
            emit('L',text.encode().hex())
            o.load(0x5bb890,text,0)
            for i in range(3):
                emit('S',i,*o.read(stat(o,i),'<13I'))
        for case in range(50):
            source = rng.randrange(32)
            p, = o.read(0x8d23b8+source*4,'<I')
            name = o.cstring(p)
            targets=[]
            for _ in range(4):
                p, = o.read(0x8d23b8+rng.randrange(32)*4,'<I')
                targets.append(o.cstring(p))
            text=name+'\n'+rng.choice(['Hate','Dislike','Like','Respect'])+' '+' '.join(targets)+' UNKNOWN\n'
            emit('P',text.encode().hex())
            o.load(0x608b30,text,0)
            emit('A',source,*o.read(row(o,source),'<5I'))
    identity(args.exe,files,args.output,SOURCES,args.upstream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

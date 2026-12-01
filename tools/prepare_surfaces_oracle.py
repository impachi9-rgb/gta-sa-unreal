"""Compare surface loading and every getter with hash-checked executable instructions."""
import argparse
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits, identity

SOURCES = {'SurfaceInfos_c.cpp': '30387a4b7f8617e667ca06e0b8bb289fa47ab588f4dcf0aae2bb923791d8c785', 'SurfaceInfos_c.h': '8cdb13c3fe037873934f042e18dceaa747d2b322495f83aae0f40fbfc8b234cd', 'SurfaceInfo_c.h': '725c90fdea84a77fb830b656a1374374a70f6d791cad065dad9531f331d320de', 'Enums/eSurfaceType.h': 'de02d948d327b524fa9f1315674ec47dfc3f95960de35babe8693291055f88b1'}
OBJECT = 0x3040000
GETTERS = [0x55e5c0,0x55e630,0x55e650,0x55e670,*range(0x55e690,0x55eb31,0x20)]


def snapshot(o, emit):
    for i in range(256):
        tyre,wet,flags1,flags2 = o.read(OBJECT+0x90+12*i,'<bbxxII')
        emit('S',i,tyre,wet,flags1,flags2)


def prepare(args):
    o = Oracle(args.exe)
    files = [args.data/name for name in ['surface.dat','surfinfo.dat','surfaud.dat']]
    for address,path in zip([0x55d0e0,0x55eb90,0x55f2b0],files):
        o.load(address,path.read_text(),OBJECT)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str,v))+'\n')
        snapshot(o,emit)
        for row in range(6):
            for col in range(6):
                emit('T',row,col,o.read(OBJECT+(row*6+col)*4,'<I')[0])
        names = [line.split()[0] for line in files[1].read_text().splitlines()
                 if line.strip() and not line.lstrip().startswith('#')]
        for name in [*names,'default','NOT_A_SURFACE','TARMAC_extra']:
            o.uc.mem_write(0x3030000,name.encode()+b'\0')
            emit('N',name,o.call(0x55d220,0x3030000,this=OBJECT))
        for i in range(256):
            for wet in [0,.5,1]:
                o.write(0xc81308,'<f',wet)
                emit('Q',i,bits(wet),o.floating(0x55e5e0,i,this=OBJECT),
                     o.floating(0x55e600,i,this=OBJECT),
                     *(o.call(address,i,this=OBJECT)&0xffffffff for address in GETTERS))
        rng = random.Random(0x53555246)
        for _ in range(2000):
            a,b = rng.randrange(256),rng.randrange(256)
            o.write(0x3030020,'<B',a)
            o.write(0x3030023,'<B',b)
            emit('A',a,b,o.floating(0x55eb50,0x3030000,this=OBJECT))
        for _ in range(200):
            flags = [rng.randrange(-3,7) for _ in range(29)]
            name = rng.choice(names)
            group = rng.choice(['RUBBER','HARD','ROAD','LOOSE','SAND','WET','unknown'])
            tokens = [name,group,str(rng.randrange(-12,13)/10),str(rng.randrange(-80,81)/100),
                      rng.choice(['DEFAULT','SANDY','MUDDY','unknown']),rng.choice(['NONE','SPARKS','unknown']),
                      *map(str,flags),rng.choice(['NONE','SPARKS','SAND','WOOD','DUST','unknown'])]
            line = ' '.join(tokens)
            emit('L',line)
            o.load(0x55eb90,line+'\n',OBJECT)
            # Query the actual ID from a separate buffer, as sscanf has its own scratch storage.
            o.uc.mem_write(0x3030000,name.encode()+b'\0')
            i = o.call(0x55d220,0x3030000,this=OBJECT)
            emit('S',i,*o.read(OBJECT+0x90+12*i,'<bbxxII'))
    identity(args.exe,files,args.output,SOURCES,args.upstream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

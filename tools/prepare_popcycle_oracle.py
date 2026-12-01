"""Execute native popcycle loader/update/selection with explicit host inputs."""
import argparse
from pathlib import Path
import random
from population_oracle import (PopulationOracle, SOURCES, bits, identity, info, signed,
                               setup_groups, state, update)


def tables(o, emit):
    bases = [0xc0e798,0xc0e5b8,0xc0e3d8,0xc0e1f8,0xc0e018,0xc0de38]
    for time in range(12):
        for week in range(2):
            for zone in range(20):
                index = (time*2+week)*20+zone
                emit('T',time,week,zone,*(o.read(a+index,'<B')[0] for a in bases),
                     *o.read(0xc0bc78+18*index,'<18B'))


def prepare(args):
    o = PopulationOracle(args.exe)
    o.load(0x5bc090,(args.data/'popcycle.dat').read_text(),0)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str,v))+'\n')
        tables(o,emit)
        models = setup_groups(o,args.data,emit)
        rng = random.Random(0x504f5053)
        for case in range(1200):
            densities = [rng.randrange(40) if case%4 else 0 for _ in range(10)]
            if case%8 == 0:
                densities[rng.randrange(10)] = rng.randrange(1,11)
            dealer = rng.randrange(15) if case%4 == 0 else rng.randrange(256)
            flags, races = rng.randrange(20)|(128 if case%7==0 else 0), rng.randrange(16)
            info(o,densities,dealer,flags,races)
            values = [rng.getrandbits(32),rng.randrange(24),rng.randrange(8),
                      bits(rng.choice([0.,949.,950.,1000.])),bits(rng.choice([0.,.01,.1,.25,.7,1.])),
                      bits(rng.choice([0.,.49,.5,1.])),rng.randrange(2),int(case%4!=0),
                      int(case%17==0),int(case%13==0),case*60000,case*60000-1 if case else 0]
            update(o,values)
            emit('U',*values,*densities,dealer,flags,races,*state(o),o.rand())
            # rand consumption of update compared above; selectors start with independent seeds.
            o.seed = values[0]
            group = o.call(0x610420)
            emit('R',values[0],group,o.rand())
            gang_counts = [rng.randrange(20) for _ in range(10)]
            o.write(0xc0ec3c,'<10i',*gang_counts)
            cheat = int(case%5==0)
            o.write(0x96915b,'<B',cheat)
            o.seed = values[0]
            gang = o.call(0x60f8d0)
            emit('G',values[0],cheat,*gang_counts,gang,o.rand())
            model = rng.choice(models)
            world = rng.randrange(3)
            o.write(0xc0fcbc,'<I',world)
            emit('A',model[0],world,o.call(0x610150,model[0])&255)
            # Choice integrates desired numbers with counts and delegated occupation queries.
            if case%3 == 0:
                ped_selection(o,emit,rng,models,values[0],world)
            if case%2 == 0:
                car_selection(o,emit,rng,models,values[0])
        synthetic = '\n'.join(' '.join(map(str,[rng.randrange(-512,769) for _ in range(24)]))
                              for _ in range(480))+'\n'
        emit('L',synthetic.encode().hex())
        o.load(0x5bc090,synthetic,0)
        tables(o,emit)
    identity(args.exe,[args.data/n for n in ('popcycle.dat','pedgrp.dat','cargrp.dat')],
             args.output,SOURCES,args.upstream)


def ped_selection(o,emit,rng,models,seed,world):
    counts = [rng.randrange(20) for _ in range(4)]
    gangs = [rng.randrange(5) for _ in range(10)]
    o.write(0xc0ec38,'<i',counts[0])
    o.write(0xc0ec68,'<3i',*counts[1:])
    o.write(0xc0ec3c,'<10i',*gangs)
    flags = [rng.randrange(2) for _ in range(9)]
    station,only,ng,nc,no_gangs,no_cops,war,cheat,interior = flags
    o.write(0xc0fcb2,'<3B',ng,only,nc)
    o.write(0xc0fcb6,'<B',station)
    o.write(0x96915b,'<B',cheat)
    o.write(0xb72914,'<I',interior)
    o.gang_war = war
    slots = [rng.choice(models)[0] for _ in range(8)]
    o.write(0x8e4c00,'<8i',*slots)
    o.zone_streaming = True
    o.seed = seed
    o.write(0x4004000,'<2i',-1,-1)
    result = o.call(0x60fbd0,0x4004000,0x4004004,no_gangs,no_cops)&255
    emit('F',seed,world,*counts,*gangs,*flags,*slots,result,
         *o.read(0x4004000,'<2i'),o.rand())


def car_selection(o,emit,rng,models,seed):
    empty,cheat,ng,nc,war = [rng.randrange(2) for _ in range(5)]
    slots = [rng.choice(models)[0] for _ in range(23)]
    gang_pool = [rng.choice(models)[0] for _ in range(rng.randrange(6))]
    for gang in range(10):
        o.write(0xc0ea28+gang*46,'<23h',*gang_pool,*([-1]*(23-len(gang_pool))))
    o.write(0xc0e9f8,'<23h',*slots)
    o.write(0x96917a,'<B',empty)
    o.write(0x96915b,'<B',cheat)
    o.write(0xc0fcb2,'<B',ng)
    o.write(0xc0fcb4,'<B',nc)
    o.write(0xa4448c,'<i',-1)
    o.gang_war = war
    o.swat = o.fbi = o.army = False
    o.write(0x9654be,'<B',0)
    o.write(0xba6718,'<I',0)
    o.seed = seed
    o.write(0x4004000,'<i',-1)
    result = signed(o.call(0x424ce0,0x4004000))
    emit('V',seed,empty,cheat,ng,nc,war,*slots,len(gang_pool),*gang_pool,
         o.read(0x4004000,'<i')[0],result,o.rand())


if __name__ == '__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

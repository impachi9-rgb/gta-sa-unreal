"""Native group loaders and model selection; IDE/streaming/script inputs are injected."""
import argparse
from pathlib import Path
import random
from population_oracle import (PopulationOracle, SOURCES, bits, identity, info, signed,
                               setup_groups, snapshot_groups)


def civilian(o, emit, rng, models):
    for _ in range(1000):
        slots = rng.sample(models, 8)
        allowed, attractor = rng.randrange(2), rng.randrange(2)
        for source in slots:
            row = source.copy()
            row[2:10] = [rng.choice([4,5,6,7,17,18,21,23]),rng.randrange(43),rng.randrange(4),
                         rng.randrange(5),rng.randrange(-1,8),rng.randrange(1,20),rng.randrange(10),
                         rng.randrange(-128,128)]
            row[10:] = [rng.randrange(2),rng.randrange(2),attractor]
            o.set_model(row)
            emit('m',*row)
        area,budget = rng.randrange(2),rng.choice([10,20,21,40])
        rain = rng.choice([0.,.09999,.1,.5,1.])
        races = rng.randrange(16)
        info(o,[0]*10,0,5,races)
        o.write(0xc0bc68,'<I',0xba1df0)
        o.write(0xb72914,'<I',area)
        o.write(0x8d253c,'<I',budget)
        o.write(0xc81324,'<f',rain)
        ids = [r[0] for r in slots]
        o.write(0x8e4c00,'<8i',*ids)
        o.zone_streaming,o.attractor_allowed = allowed,attractor
        male,female,onfoot,test,at = [rng.randrange(2) for _ in range(5)]
        anim,exclude,stat = rng.choice([-1,-1,0,1,2]),rng.choice([-1,*ids]),rng.choice([-1,-1,14,18,24,38])
        result = signed(o.call(0x612f90,male,female,anim&0xffffffff,exclude&0xffffffff,
                               stat&0xffffffff,onfoot,test,at,0))
        emit('O',area,budget,bits(rain),races,allowed,male,female,anim,exclude,stat,onfoot,test,at,
             *ids,result)


def queries(o,emit,rng,models):
    ids = [r[0] for r in models]
    for _ in range(500):
        seed,gang,world,override = rng.getrandbits(32),rng.randrange(10),rng.randrange(3),rng.randrange(2)
        o.seed = seed
        o.write(0xc0fcbc,'<I',world)
        o.write(0xc091f0+16*gang,'<B',0 if override else 255)
        result = signed(o.call(0x5de5a0,gang))
        emit('G',seed,gang,world,override,result,o.rand())
        seed,group = rng.getrandbits(32),rng.randrange(34)
        o.seed = seed
        result = signed(o.call(0x421900,group))
        emit('D',seed,group,result,o.rand())
        model,group = rng.choice(ids),rng.randrange(33)
        emit('B',model,group,o.call(0x610210,model,group)&255)
    for a in range(-1,44):
        for b in range(-1,44):
            emit('H',a,b,o.call(0x610f50,a&0xffffffff,b&0xffffffff)&255)


def cars(o,emit,rng,models):
    for _ in range(600):
        slots = rng.sample(models,rng.randrange(1,24))
        o.suppressed,o.blocked,o.phased = set(),set(),set()
        for source in slots:
            row = source.copy()
            row[6:10] = [rng.randrange(6),rng.randrange(0,15),rng.randrange(-1,10),rng.randrange(-128,128)]
            o.set_model(row)
            flags = [rng.randrange(5)==0 for _ in range(3)]
            for flag,items in zip(flags,(o.suppressed,o.blocked,o.phased)):
                if flag: items.add(row[0])
            emit('m',*row)
            emit('b',row[0],*(int(v) for v in flags))
        ids = [r[0] for r in slots]
        o.write(0x4005000,'<23h',*ids,*([-1]*(23-len(ids))))
        seed,not_many,normal,limit = rng.getrandbits(32),rng.randrange(2),rng.randrange(2),rng.randrange(-128,128)
        o.seed=seed
        picked=signed(o.call(0x611c50,not_many,normal,this=0x4005000))
        nxt=o.rand()
        least=signed(o.call(0x611e90,limit&0xffffffff,this=0x4005000))
        emit('W',seed,not_many,normal,limit,len(ids),*ids,picked,nxt,least)
    # Selection of police cars also exercises protected default-model lookup.
    for case in range(400):
        for i in [280,281,282,283,284,285,286,287,427,432,433,490,523,596,597,598,599]:
            row = next(r for r in models if r[0]==i).copy()
            row[10] = rng.randrange(2)
            o.set_model(row)
            emit('m',*row)
        seed,level = rng.getrandbits(32),rng.randrange(4)
        swat,fbi,army,bike,ignore = [rng.randrange(2) for _ in range(5)]
        o.swat,o.fbi,o.army = swat,fbi,army
        o.write(0xba6718,'<I',level)
        o.write(0x9654be,'<B',bike)
        o.seed=seed
        selected=signed(o.call(0x421980,ignore))
        nxt=o.rand()
        default=signed(o.call(0x407c50,ignore))
        emit('Q',seed,level,swat,fbi,army,bike,ignore,selected,nxt,default)


def prepare(args):
    o=PopulationOracle(args.exe)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as output:
        emit=lambda *v: output.write(' '.join(map(str,v))+'\n')
        models=setup_groups(o,args.data,emit)
        snapshot_groups(o,emit)
        rng=random.Random(0x47524f55)
        civilian(o,emit,rng,models)
        queries(o,emit,rng,models)
        cars(o,emit,rng,models)
        for ped in (True,False):
            text='# header\nunknown\n'+('unknown '*20)+' '+models[0][1]+' '+models[1][1]+'\n'
            text+=', '.join(row[1] for row in models[2:28])+' # tail\n'
            emit('L',int(ped),text.encode().hex())
            o.group_load(0x5bcfe0 if ped else 0x5bd1a0,text)
            snapshot_groups(o,emit)
    identity(args.exe,[args.data/n for n in ('pedgrp.dat','cargrp.dat')],args.output,SOURCES,args.upstream)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    prepare(parser.parse_args())

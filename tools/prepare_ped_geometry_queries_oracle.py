"""Remaining PedGeometry queries: native callees, synthetic collision models, world LOS service only."""
import random
from exe_oracle import ExeOracle, Fixture, bits, f32, oracle_arguments
from prepare_ped_avoidance_oracle import (AvoidanceOracle, make_entity, entity_line, near,
    ENTITY, PED, PED_MATRIX, SCRATCH, ROUTE, RADIUS)


def main():
    args = oracle_arguments(__doc__,seed=101)
    o = ExeOracle(args.exe,regions=((ENTITY,0x10000),))
    rng = random.Random(args.seed)
    calls=[]
    def los(oracle,arg):
        calls.extend([*o.read(arg(0),'<3I'),*o.read(arg(1),'<3I')])
        return 0
    o.service(0x56BA00,los)
    with Fixture(args.fixture) as f:
        for case in range(192):
            e=make_entity(rng,'car' if case%2 else 'small')
            if case < 32:
                e.update(right=[1,0,0],forward=[0,1,0],up=[0,0,1],position=[0,0,0],
                         min=[-1,-1,-1],max=[1,1,1],bound=2,object=False)
            AvoidanceOracle.set_entity(o,e)
            f.emit('E',*map(int,entity_line(e).split()[1:]))
            z=f32(e['position'][2]+rng.uniform(-1,1))
            radius=f32(rng.choice([0,0.175,0.35,0.7]))
            o.write(RADIUS,'<f',radius)
            o.call(0x5F3650,bits(z),ENTITY,SCRATCH)
            f.emit('C',bits(z),bits(radius),*o.read(SCRATCH,'<12I'))
            o.call(0x5F36A0,bits(z),ENTITY,SCRATCH,SCRATCH+0x40)
            o.call(0x5F3B40,bits(z),ENTITY,SCRATCH+0x60)
            f.emit('G',bits(z),bits(radius),*o.read(SCRATCH,'<12I'),*o.read(SCRATCH+0x40,'<4I'),*o.read(SCRATCH+0x60,'<3I'))
            for i in range(4):
                point=near(rng,e,8)
                if i==0: point=list(e['position'])
                if i==1: point=[e['position'][0],e['position'][1],f32(e['position'][2]+3)]
                if case < 32 and i==2: point=[2,0,0]  # exactly the bounding-sphere radius
                ped=near(rng,e,5)
                AvoidanceOracle.set_ped(o,ped,e['forward'])
                if i%2:
                    o.write(PED+0x14,'<I',0); o.write(PED+4,'<3f',*ped)
                o.write(SCRATCH,'<3f',*point)
                target_radius=f32(rng.choice([0,0.5,1,2,-1]))
                inside=o.call(0x5F3880,PED,SCRATCH,ENTITY)&255
                blocking=o.call(0x5F3970,ENTITY,SCRATCH,bits(target_radius))&255
                hit=o.call(0x5F3BC0,PED,ENTITY)
                f.emit('Q',bits(radius),*map(bits,ped+point),bits(target_radius),inside,blocking,hit)
            # Native physical-to-velocity wrapper, with well-defined finite orthonormal ped axes.
            AvoidanceOracle.set_ped(o,e['position'],e['forward'])
            velocity=[f32(rng.uniform(-10,10)) for _ in range(3)]
            if case%8==0: velocity=[0,0,0]
            if case < 32 and case%2: velocity=[1,1,0]  # equal best directions: the later side wins
            o.write(SCRATCH+0x44,'<3f',*velocity)
            hit=o.call(0x5F3640,PED,SCRATCH)
            f.emit('H',*o.read(PED_MATRIX,'<3I'),*o.read(PED_MATRIX+0x10,'<3I'),*map(bits,velocity),hit)
            ped=near(rng,e,6); target=near(rng,e,6)
            AvoidanceOracle.set_ped(o,ped)
            if case%2:
                o.write(PED+0x14,'<I',0); o.write(PED+4,'<3f',*ped)
            o.write(SCRATCH,'<3f',*target); o.zero(ROUTE,0x64)
            calls.clear(); force=case%3
            result=o.call(0x5F6110,PED,ENTITY,SCRATCH,ROUTE,force)
            count=o.read(ROUTE,'<i')[0]
            assert 0<=count<=8
            f.emit('T',bits(radius),*map(bits,ped+target),force,result,count,
                *o.read(ROUTE+4,f'<{count*3}I'),len(calls)//6,*calls)


if __name__=='__main__': main()

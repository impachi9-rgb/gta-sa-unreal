"""Generate crew/seat/animation comparisons from the reviewed 1.0 US executable."""
import argparse
import math
from pathlib import Path
import random
import struct
from traffic_occupants_oracle import CrewOracle, CAR, MATRIX, HANDLING, STRUCT, PED, info, bits, identity

SOURCES = {
    "Population.cpp": "3b139d2c23810d3356dee85626f0700b1ce431b24729e9ec0d91e1b9cd133383",
    "Population.h": "49a7b66162734ff4480da6f02bfa09b2c7b34034a4b27382258bf301e482a711",
    "CarCtrl.cpp": "1a0aef54451e4fbd48a21500d1a8c89e8d2fae89492a01d6ff3dcf358e3886dc",
    "CarCtrl.h": "86b87ecba1290da82af8ed81d34e3528925e25fade3ffd961483e679f3391d6b",
    "Entity/Vehicle/Vehicle.cpp": "9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042",
    "Entity/Ped/Ped.cpp": "516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604",
    "Entity/Ped/CopPed.cpp": "0247b381342dbd6c89596c2aa66337c40c872b1b07c5df38a02509c7202006a8",
    "CarEnterExit.cpp": "50d859ece212614ece0a4e09892cbc4dcd24e0709bb1a0ab978c6e4794ecdabc",
    "Models/VehicleModelInfo.cpp": "6a81a2c8c78ebef9848853ab299043ef68708ff0853ed703bc90502193053b60",
    "Streaming.cpp": "1046cb54fff2a5d863a12951b2d16b04c619a388b703a90213e3752d78b391f0"
}


def metadata(o, emit, rng):
    for i in range(150,158):
        values=[i,rng.choice([4,5,7,20]),rng.randrange(8),rng.randrange(2),
                rng.randrange(65536),rng.randrange(2),0,rng.randrange(5)]
        o.meta(*values)
        emit('M',*values)


def choices(o,emit,rng):
    slots=list(range(150,158))
    o.write(0x8e4c00,'<8i',*slots)
    for case in range(1200):
        metadata(o,emit,rng)
        cls, male, theme, allowed, races = rng.randrange(-1,12),rng.randrange(2),rng.randrange(2),rng.randrange(2),rng.randrange(16)
        o.vehicle(492,cls)
        o.zone_streaming=allowed
        info(o,[0]*10,0,5,races)
        o.write(0x969157,'<B',theme)
        inside=[rng.choice([-1,*slots]) for _ in range(4)]
        for i,model in enumerate(inside):
            ptr=PED+i*0x800 if model>=0 else 0
            o.write(CAR+0x460+i*4,'<I',ptr)
            if ptr:o.write(ptr+0x22,'<H',model)
        result=o.call(0x613260,male,CAR)
        emit('C',cls,male,theme,allowed,races,*inside,result)


def crews(o,emit,rng):
    vehicles=[400,407,409,416,420,423,427,428,430,431,432,433,437,438,463,481,490,492,497,508,523,570,596,597,598,599]
    o.write(0x969157,'<B',0)
    for case in range(1000):
        for i in range(600):o.write(o.model(i)+8,'<h',0)
        emit('R')
        metadata(o,emit,rng)
        seed=rng.getrandbits(32)
        model,cls=rng.choice(vehicles),rng.randrange(9)
        rating=rng.choice([0,13,14,15,16,17,18,19,20,21,22,23,25])
        max_p,minimum,limit=rng.randrange(4),rng.randrange(3),rng.choice([0,1,2,3,99])
        male,criminal,level,van=rng.randrange(2),rng.randrange(2),rng.randrange(4),rng.randrange(2)
        bus=int(model in (431,437))
        if bus:max_p=8
        o.vehicle(model,cls,max_p,flags=2 if bus else 0,van=van)
        o.write(0xba6718,'<I',level)
        o.write(0xc0fcbc,'<I',0)
        o.write(0x965524,'<I',0)
        o.zone_streaming=True
        info(o,[0]*10,0,5,15)
        o.seed=seed
        o.call(0x4217c0,CAR,rating,minimum,male,criminal,limit)
        emit('S',seed,model,cls,max_p,rating,minimum,limit,male,criminal,level,van,
             *o.crew(),o.read(0x965524,'<I')[0],o.rand())


def geometry(o,emit,rng):
    for case in range(300):
        o.vehicle(492)
        angle=rng.uniform(-math.pi,math.pi)
        c,s=math.cos(angle),math.sin(angle)
        sx,cx=math.sin(.3*math.sin(angle)),math.cos(.3*math.sin(angle))
        sy,cy=math.sin(.2*math.cos(angle)),math.cos(.2*math.cos(angle))
        # Native matrix: four rows, every fourth dword is flags/padding.
        rows=[c*cy,s*cy,-sy,0,c*sy*sx-s*cx,s*sy*sx+c*cx,cy*sx,0,
              c*sy*cx+s*sx,s*sy*cx-c*sx,cy*cx,0,
              rng.uniform(-2000,2000),rng.uniform(-2000,2000),rng.uniform(-50,50),0]
        o.write(MATRIX,'<16f',*rows)
        front=[rng.uniform(.2,1),rng.uniform(-1,1),rng.uniform(-.8,.8)]
        back=[rng.uniform(.2,1),rng.uniform(-2,-.5),rng.uniform(-.8,.8)]
        o.write(STRUCT+0x30,'<6f',*front,*back)
        seat=rng.randrange(-1,8)
        anim=rng.choice([0,13])
        o.write(HANDLING+0xde,'<B',anim)
        o.write(PED+0x58c,'<I',CAR)
        if seat<3:o.write(CAR+0x460+(seat+1)*4,'<I',PED)
        o.call(0x5df910,this=PED)
        raw=struct.unpack('<16I',o.pose)
        emit('P',seat,anim,*(bits(v) for v in rows),*(bits(v) for v in front+back),*raw)
    for driver in (0,1):
        for low in (0,1):
            for kind in (0,5,9):
                for sit in (0,1):
                    for ride in (-1,12):
                        o.vehicle(492,kind=kind,flags=(4 if low else 0)|(0x400 if sit else 0))
                        o.ride_group=ride
                        o.call(0x64f720,CAR,PED,driver)
                        emit('I',driver,low,kind,sit,ride,*o.last_anim)
    for _ in range(200):
        model=rng.choice([400,407,425,431,437,441,492,508,564])
        kind,doors,tandem=rng.choice([0,2,5,9,10,11]),rng.randrange(7),rng.randrange(2)
        rear=[0.,0.,0.] if rng.randrange(2) else [0.,1.,0.]
        o.vehicle(model,kind=kind,flags=0x200 if tandem else 0)
        o.write(o.model(model)+0x4c,'<B',doors)
        o.write(0xc2b9dc+0xcc,'<I',0x200 if tandem else 0)
        o.write(STRUCT+0x3c,'<3f',*rear)
        emit('N',model,kind,doors,tandem,*(bits(v) for v in rear),o.call(0x4c89b0,model))


def drivers(o,emit,rng):
    for case in range(300):
        for model in [262,261,220,234,182,206]:
            values=[model,4,0,rng.randrange(2),65535,1,rng.choice([0,2,3]),0]
            o.meta(*values)
            emit('M',*values)
        model=rng.choice([409,420,438,423,428,448,481,463,492])
        seed,level,index=rng.getrandbits(32),rng.randrange(4),rng.randrange(6)
        o.seed=seed
        o.requests=[]
        o.write(0x965524,'<I',index)
        o.write(0xba6718,'<I',level)
        o.call(0x6117f0,model)
        emit('D',seed,model,level,index,len(o.requests),*o.requests,
             o.read(0x965524,'<I')[0],o.rand())


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--upstream',type=Path)
    args=parser.parse_args()
    o=CrewOracle(args.exe)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('w',encoding='ascii',newline='\n') as f:
        emit=lambda *v:f.write(' '.join(map(str,v))+'\n')
        rng=random.Random(0x44524956)
        choices(o,emit,rng)
        crews(o,emit,rng)
        geometry(o,emit,rng)
        drivers(o,emit,rng)
    identity(args.exe,[],args.output,SOURCES,args.upstream)


if __name__=='__main__':main()

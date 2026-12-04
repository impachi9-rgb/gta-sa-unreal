"""Base CEntity operations; only virtual renderer bindings/frame updates are services."""
import math
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments
OBJ=ExeOracle.DATA
SOURCE,RW,FRAME,VTABLE,FLAGS,STUB=(OBJ+n for n in (0x1000,0x2000,0x3000,0x4000,0x5000,0x6000))
MODEL=FRAME+16

def main():
    args=oracle_arguments(__doc__,seed=207)
    o=ExeOracle(args.exe);rng=random.Random(args.seed);trace=[];frame_id=[0]
    def bind(oracle,arg):
        trace.extend([1,arg(0),oracle.read(OBJ+0x22,'<H')[0]])
        oracle.write(OBJ+0x22,'<H',arg(0)&65535)
    def create(oracle,arg): trace.extend([2,0,oracle.read(OBJ+0x22,'<H')[0]])
    def frame(oracle,arg):
        assert arg(0)==FRAME
        trace.extend([3,frame_id[0],oracle.read(OBJ+0x22,'<H')[0]])
    o.service(STUB,bind,pop=4);o.service(STUB+16,create);o.service(0x7F0910,frame)
    o.write(VTABLE+0x18,'<II',STUB,STUB+16)
    angles=[0.,-0.,1.,-1.,math.pi,-math.pi,math.pi/2,-math.pi/2]
    with Fixture(args.fixture) as f:
        for case in range(1024):
            rw,matrix,alias=case%2,(case//2)%2,(case//4)%2
            kind=case%256;frame_id[0]=rng.randrange(1,0x100000000)
            old_model,new_model=rng.randrange(65536),rng.getrandbits(32)
            heading=bits(angles[case] if case<8 else rng.uniform(-math.pi,math.pi))
            position=[rng.getrandbits(32) for _ in range(3)]
            source=[rng.getrandbits(32) for _ in range(16)]
            modelling=[rng.getrandbits(32) for _ in range(16)]
            flags=[rng.randrange(256) for _ in range(4)]
            o.zero(OBJ,0x40)
            o.write(OBJ,'<I',VTABLE);o.write(OBJ+4,'<3I',*position);o.write(OBJ+16,'<I',heading)
            o.write(OBJ+0x14,'<I',(MODEL if alias else SOURCE) if matrix else 0)
            o.write(OBJ+0x18,'<I',RW if rw else 0);o.write(OBJ+0x22,'<H',old_model)
            o.write(OBJ+0x36,'<B',kind);o.write(RW+4,'<I',FRAME)
            o.write(SOURCE,'<16I',*source);o.write(MODEL,'<16I',*modelling);o.write(FLAGS,'<4B',*flags)
            before=o.read(OBJ,'<64B')
            for address in (0x403E40,0x403E50,0x403E60,0x403EB0): o.call(address,this=OBJ)
            collision=o.call(0x403E70,case%2,this=OBJ)&255
            o.call(0x403E80,*position,case%2,this=OBJ)
            o.call(0x403E90,0,case%2,FLAGS,FLAGS+1,FLAGS+2,FLAGS+3,this=OBJ)
            steps=o.call(0x403EA0,FLAGS,FLAGS+1,this=OBJ)&255
            assert o.read(OBJ,'<64B')==before and list(o.read(FLAGS,'<4B'))==flags
            physical=o.call(0x4DA030,this=OBJ)&255
            parent=o.call(0x46A2D0,this=OBJ)
            assert parent in (0,MODEL)
            trace.clear()
            o.call(0x446F90,this=OBJ)
            o.call(0x532AE0,new_model,this=OBJ)
            o.call(0x532B00,this=OBJ)
            f.emit('E',rw,matrix,alias,kind,frame_id[0],old_model,new_model,heading,*position,
                   *source,*modelling,*flags,collision,steps,physical,int(parent!=0),
                   *o.read(SOURCE,'<16I'),*o.read(MODEL,'<16I'),o.read(OBJ+0x22,'<H')[0],len(trace),*trace)
    print('entity base operations: 1024 cases, 13 functions; protected bodies execute unchanged')
if __name__=='__main__': main()

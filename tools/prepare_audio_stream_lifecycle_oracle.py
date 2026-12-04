"""Ten CAEStreamThread lifecycle functions: only OS and deallocation are services."""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments, s32
OBJ = ExeOracle.DATA
LOADER, STUB = OBJ+0x1000, OBJ+0x2000

def main():
    args=oracle_arguments(__doc__,seed=165)
    o=ExeOracle(args.exe)
    rng=random.Random(args.seed)
    trace=[]
    resources=[0,0]
    def snapshot():
        return [o.read(OBJ+0x10,'<B')[0],o.read(OBJ+0x11,'<B')[0],o.read(OBJ+0x16,'<B')[0],
                o.read(OBJ,'<I')[0], resources[0] if o.read(OBJ+12,'<I')[0] else 0,
                *o.read(OBJ+0x2C,'<3i')]
    def service(op):
        def run(oracle,arg):
            resource=arg(0)
            if op==4:
                assert resource==LOADER
                resource=resources[0]
            elif op==5:
                assert resource==OBJ+0x38
                resource=resources[1]
            trace.extend([op,resource,arg(1) if op==3 else 0,*snapshot()])
        return run
    for index,(iat,op,pop) in enumerate(((0x8580A4,1,4),(0x8580E4,2,4),(0x858088,3,8),(0x8580E0,5,4))):
        address=STUB+index*16
        o.write(iat,'<I',address)
        o.service(address,service(op),pop=pop)
    o.service(0x8214BD,service(4))
    with Fixture(args.fixture) as f:
        for case in range(1024):
            flags=[(0,1,2,255)[(case//(4**i))%4] for i in range(3)]
            thread=rng.getrandbits(32)
            mutex=rng.randrange(1,0x100000000)
            loader=rng.randrange(1,0x100000000) if (case//64)%2 else 0
            values=[rng.randrange(-2147483648,2147483648) for _ in range(3)]
            resources[:]=loader,mutex
            o.zero(OBJ,0x60);o.zero(LOADER,0x20)
            o.write(OBJ,'<I',thread)
            o.write(OBJ+12,'<I',LOADER if loader else 0)
            o.write(OBJ+0x10,'<BB',*flags[:2]);o.write(OBJ+0x16,'<B',flags[2])
            o.write(OBJ+0x2C,'<3i',*values)
            trace.clear()
            getters=[s32(o.call(a,this=OBJ)) for a in (0x4F1550,0x4F1560,0x4F1570)]
            for a in (0x4F1200,0x4F1210,0x4F1220,0x4F11F0,0x4F1580,0x4F1590,0x4F1590,0x4F11E0):
                o.call(a,this=OBJ)
            f.emit('S',*flags,thread,mutex,loader,*values,*getters,*snapshot(),len(trace),*trace)
    print('audio stream lifecycle: 1024 cases, 10 functions; loader destructor executes unchanged')
if __name__=='__main__': main()

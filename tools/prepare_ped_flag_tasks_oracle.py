"""Immediate ped flags: all native bodies, protected constructor followed without skipping code."""
import random
from exe_oracle import ExeOracle,Fixture,oracle_arguments
OBJ=ExeOracle.DATA;CLONE=OBJ+0x1000;PED=OBJ+0x2000


def main():
 args=oracle_arguments(__doc__,seed=263);o=ExeOracle(args.exe);rng=random.Random(args.seed);allow=False;allocations=[]
 def allocate(oracle,arg):
  allocations.append(arg(0));assert arg(0)==12
  o.uc.mem_write(CLONE,b'\xA5'*16)
  return CLONE if allow else 0
 o.service(0x61A5A0,allocate)
 entries=[(0x474620,0x4746A0,0x4746B0,0x622B50,0x474640,0x4748F0),(0x62F610,0x62F630,0x62F640,0x62F660,0x635C30,0x62F650)]
 with Fixture(args.fixture) as f:
  for kind,addresses in enumerate(entries):
   ctor,task_type,abort,process,clone,destroy=addresses
   for value in range(256):
    for available in range(2):
     allow=bool(available);flags=[rng.getrandbits(32),rng.getrandbits(32)];priority=[-1,0,1,2,2147483647][value%5]
     o.call(ctor,value,this=OBJ)
     o.write(PED+0x46C,'<I',flags[0]);o.write(PED+0x478,'<I',flags[1])
     processed=o.call(process,PED,this=OBJ)&255
     aborted=o.call(abort,PED,priority,0,this=OBJ)&255
     actual_type=o.call(task_type,this=OBJ)
     source=o.read(OBJ+8,'<B')[0]
     allocations.clear();copied=o.call(clone,this=OBJ)
     clone_values=[]
     if copied:
      assert copied==CLONE
      clone_values=[o.read(CLONE+8,'<B')[0],o.call(task_type,this=CLONE)]
      o.call(destroy,this=CLONE)
     o.call(destroy,this=OBJ)
     f.emit('C',kind,value,available,*flags,priority,source,actual_type,processed,aborted,
       o.read(PED+0x46C,'<I')[0],o.read(PED+0x478,'<I')[0],int(copied!=0),*clone_values,len(allocations))


if __name__=='__main__':main()

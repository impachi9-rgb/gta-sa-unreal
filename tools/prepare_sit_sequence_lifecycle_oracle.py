"""Sitting sequence clone/type/destruction; native base task code, streaming and allocation services only."""
import random
from exe_oracle import ExeOracle,Fixture,oracle_arguments
OBJ=ExeOracle.DATA;CLONE=OBJ+0x1000


def main():
 args=oracle_arguments(__doc__,seed=325);o=ExeOracle(args.exe);rng=random.Random(args.seed);events=[];index=0;allow=True
 def lookup(oracle,arg):
  assert bytes(o.uc.mem_read(arg(0),11))==b'attractors\0'
  return index
 def add(oracle,arg):
  events.extend([1,arg(0),o.read(OBJ+0x12,'<B')[0]])
 def remove(oracle,arg):
  events.extend([2,arg(0),o.read(OBJ+0x12,'<B')[0]])
 def request(oracle,arg):events.extend([3,arg(0),arg(1)])
 def allocate(oracle,arg):
  assert arg(0)==20
  events.extend([4,0,0]);o.uc.mem_write(CLONE,b'\xA5'*32)
  return CLONE if allow else 0
 for address,handler in [(0x4D3990,lookup),(0x4D3FB0,add),(0x4D3FD0,remove),(0x4087E0,request),(0x61A5A0,allocate)]:o.service(address,handler)
 with Fixture(args.fixture) as f:
  for case in range(128):
   duration=[-2147483648,-1,0,100,9999999,2147483647][case%6] if case<32 else rng.randrange(-2147483648,2147483648)
   step=case%2;instant=(case//2)%2;loaded=(case//4)%2;allow=bool((case//8)%2);index=case%16;passes=1+case%3
   o.call(0x631460,duration,step,instant,this=OBJ)
   o.write(0xB5D4B0+index*32,'<B',loaded)
   events.clear()
   for _ in range(passes):o.call(0x631730,0,this=OBJ)
   source=[o.read(OBJ+0xC,'<i')[0],*o.read(OBJ+0x10,'<3B'),o.call(0x631490,this=OBJ)]
   result=o.call(0x636390,this=OBJ)
   clone=[]
   if result:
    assert result==CLONE
    clone=[o.read(CLONE+0xC,'<i')[0],*o.read(CLONE+0x10,'<3B'),o.call(0x631490,this=CLONE),int(o.read(CLONE+8,'<I')[0]==0)]
    o.call(0x6314A0,this=CLONE)
   o.call(0x6314A0,this=OBJ)
   assert o.read(OBJ+0x12,'<B')[0]==0
   f.emit('C',duration,step,instant,loaded,int(allow),index,passes,*source,int(result!=0),*clone,len(events)//3,*events)


if __name__=='__main__':main()

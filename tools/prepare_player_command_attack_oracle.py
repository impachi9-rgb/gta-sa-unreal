"""Player-command allocator: native constructor/base constructor, type and inherited cleanup."""
import random
from exe_oracle import ExeOracle,Fixture,oracle_arguments
from unicorn.x86_const import UC_X86_REG_ECX
OBJ=ExeOracle.DATA;PEDS=[0,OBJ+0x1000,OBJ+0x2000]


def main():
 args=oracle_arguments(__doc__,seed=258);o=ExeOracle(args.exe);rng=random.Random(args.seed);events=[]
 def reference(kind,oracle,arg):
  slot={OBJ+4:1,OBJ+0xC:2}[arg(0)]
  entity=PEDS.index(o.uc.reg_read(UC_X86_REG_ECX))
  assert o.read(arg(0),'<I')[0]==PEDS[entity]
  events.extend([kind,entity,slot])
 o.service(0x571B70,lambda oracle,arg:reference(1,oracle,arg),pop=4)
 o.service(0x571A00,lambda oracle,arg:reference(2,oracle,arg),pop=4)
 with Fixture(args.fixture) as f:
  for case in range(256):
   target=case%3;player=(case//3)%3;focus=case%2;clear=(case//9)%4
   group=[-1,0,32768,65537,-2147483648,2147483647][case%6] if case<64 else rng.randrange(-2147483648,2147483648)
   ped_type=[-1,0,6,32768,-2147483648,2147483647][case%6] if case<64 else rng.randrange(-2147483648,2147483648)
   o.uc.mem_write(OBJ,b'\xA5'*32)
   o.write(0xB7CD74,'<B',focus)
   o.write(0xB7CD98,'<I',PEDS[player if focus==0 else (player+1)%3])
   o.write(0xB7CD98+0x190,'<I',PEDS[player if focus==1 else (player+1)%3])
   events.clear();result=o.call(0x69C480,PEDS[target],group,ped_type,this=OBJ)
   constructed=[int(result==OBJ),PEDS.index(o.read(OBJ+4,'<I')[0]),o.read(OBJ+8,'<i')[0],PEDS.index(o.read(OBJ+0xC,'<I')[0]),
     *o.read(OBJ+0x10,'<2I'),*o.read(OBJ+0x18,'<2B'),o.read(OBJ+0x1C,'<i')[0],o.call(0x69C4C0,this=OBJ)]
   for bit,offset in [(1,4),(2,0xC)]:
    if clear&bit:o.write(OBJ+offset,'<I',0)
   o.call(0x69C2D0,this=OBJ)
   f.emit('C',target,player,group,ped_type,clear,*constructed,len(events)//3,*events)


if __name__=='__main__':main()

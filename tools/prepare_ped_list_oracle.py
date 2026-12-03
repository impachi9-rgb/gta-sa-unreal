"""Nine original ped-list/scanner/placement functions on synthetic state, no content.

Primary: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
formation.cpp, pedplacement.cpp, PedIntelligence.cpp (paths in the system note).
List construction, filtering, pool traversal and compaction run unmodified.
Only ped intelligence/weapon/alive queries and the world services are answered.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random

from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

BASE = 0x4000000
PEDS, INTELLIGENCE, TASKS, TARGETS = BASE+0x10000, BASE+0x40000, BASE+0x50000, BASE+0x60000
LISTS, GROUP, COORDS, SCANNERS = BASE+0x80000, BASE+0x80300, BASE+0x80400, BASE+0x81000
POOL, FLAGS, ENTITIES = BASE+0x90000, BASE+0x90100, 0x5000000
PED_SIZE, PED_COUNT = 0x7c4, 64


def pointer(ped):
    return 0 if ped == -1 else PEDS+ped*PED_SIZE


def handle(address):
    if not address:
        return -1
    index, remainder = divmod(address-PEDS, PED_SIZE)
    if remainder or not 0 <= index < PED_COUNT:
        raise ValueError(f'Unexpected ped pointer {address:x}')
    return index


class PedListOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x100000)
        self.events = []
        self.peds = []
        self.world_result = -1
        for address in [0x601cc0,0x600ee0,0x73b1c0,0x5e0170,0x5ffa20,0x569e20]:
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)

    def event(self, kind, *args):
        self.events.append([kind,*args,*([0]*(11-len(args)))])

    def host(self, uc, address, size, user):
        sp, this = uc.reg_read(UC_X86_REG_ESP), uc.reg_read(UC_X86_REG_ECX)
        ret, = self.read(sp, '<I')
        result = pop = 0
        if address == 0x601cc0:
            ped = (this-INTELLIGENCE)//0x100
            self.event(1,ped)
            result = self.peds[ped][1]
        elif address == 0x600ee0:
            ped = (this-INTELLIGENCE)//0x100
            self.event(2,ped,self.read(sp+4,'<I')[0])
            result = TASKS+ped*0x100 if self.peds[ped][3] else 0
            pop = 4
        elif address == 0x73b1c0:
            ped = (this-PEDS)//PED_SIZE
            self.event(3,ped)
            result = self.peds[ped][6]
        elif address == 0x5e0170:
            ped = handle(this)
            self.event(4,ped)
            result = self.peds[ped][7]
        elif address == 0x5ffa20:
            mode, ped = self.read(sp+4,'<2I')
            self.event(5,(this-SCANNERS)//0x100,mode,handle(ped))
            pop = 8
        elif address == 0x569e20:
            arguments = list(self.read(sp+4,'<11I'))
            if arguments[4] != 0:
                raise ValueError('Unexpected ignored entity')
            arguments[4] = -1
            self.event(6,*arguments)
            result = 0 if self.world_result == -1 else ENTITIES+4*self.world_result
        uc.reg_write(UC_X86_REG_EAX,result)
        uc.reg_write(UC_X86_REG_ESP,sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    def state(self, lists, group, pool_size, flags, peds, position, world_result):
        self.events, self.peds, self.world_result = [], peds, world_result
        for index, (count, *members) in enumerate(lists):
            self.write(LISTS+index*0x100,'<i30I',count,*(pointer(p) for p in members))
        self.write(GROUP,'<I8I',0,*(pointer(p) for p in group))
        self.write(COORDS,'<3I',*position)
        self.write(0xb74490,'<I',POOL)
        self.write(POOL,'<IIi',PEDS,FLAGS,pool_size)
        self.uc.mem_write(FLAGS,bytes(flags))
        for ped, (ped_type,car,listen,task,target,target_type,melee,alive,weapon_slot) in enumerate(peds):
            address = pointer(ped)
            self.write(address+0x598,'<i',ped_type)
            self.write(address+0x474,'<I',0x20 if listen else 0)
            self.write(address+0x47c,'<I',INTELLIGENCE+ped*0x100)
            self.write(address+0x718,'<B',weapon_slot)
            self.write(TASKS+ped*0x100+0x10,'<I',TARGETS+ped*0x800 if target else 0)
            self.write(TARGETS+ped*0x800+0x598,'<i',target_type)

    def snapshot(self):
        result = []
        for index in range(2):
            count, *members = self.read(LISTS+index*0x100,'<i30I')
            result.extend([count,*(handle(p) for p in members)])
        return result


def prepare(args):
    o = PedListOracle(args.exe)
    rng = random.Random(0x31699db0)
    count = 0
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def case(operation, lists, group, flags, peds, argument=0, alias=0, pool_size=64,
                 ped=0, scanner=0, world_result=-1, position=(0,0,0)):
            nonlocal count
            o.state(lists,group,pool_size,flags,peds,position,world_result)
            result = -1
            address = {'E':0x699db0,'B':0x699dd0,'V':0x69a340,'T':0x69a3b0,
                       'L':0x69a420,'A':0x69a450,'X':0x69a4c0,'S':0x5ffef0,'W':0x6168e0}[operation]
            if operation in 'EL':
                o.call(address,this=LISTS)
            elif operation in 'BV':
                o.call(address,GROUP,this=LISTS)
            elif operation in 'TA':
                o.call(address,argument&0xffffffff,this=LISTS)
            elif operation == 'X':
                o.call(address,LISTS+(0 if alias else 0x100),this=LISTS)
            elif operation == 'S':
                o.call(address,pointer(ped),this=SCANNERS+scanner*0x100)
            else:
                raw = o.call(address,COORDS)
                result = (raw-ENTITIES)//4 if raw else -1
            values = [operation,argument,alias,pool_size,ped,scanner,world_result,*position,
                      *(v for row in lists for v in row),*group,*flags,*(v for row in peds for v in row),
                      *o.snapshot(),result,len(o.events),*(v for row in o.events for v in row)]
            output.write(' '.join(map(str,values))+'\n')
            count += 1

        def inputs():
            lists = []
            for _ in range(2):
                size = rng.randrange(31)
                lists.append([size,*(rng.randrange(64) for _ in range(size)),*([-1]*(30-size))])
            group = [rng.choice([-1,*range(64)]) for _ in range(8)]
            flags = [rng.randrange(256) for _ in range(64)]
            peds = [[rng.randrange(-1,4),rng.choice([0,1,0x80000000]),rng.randrange(2),rng.randrange(2),
                     rng.randrange(2),rng.randrange(-1,4),rng.randrange(2),rng.randrange(2),rng.randrange(13)]
                    for _ in range(64)]
            return lists,group,flags,peds

        for mask in range(128):
            lists,group,flags,peds = inputs()
            group = [i if mask&(1<<i) else -1 for i in range(7)]+[7]
            case('B',lists,group,flags,peds)
            case('V',lists,group,flags,peds)
        for mask in range(256):
            lists,group,flags,peds = inputs()
            lists[0] = [8,*range(8),*([-1]*22)]
            for ped in range(8):
                peds[ped][2] = int(bool(mask&(1<<ped)))
                peds[ped][3:6] = [1,1,1 if mask&(1<<ped) else 0]
            case('L',lists,group,flags,peds)
            case('A',lists,group,flags,peds,argument=1)
        for size in range(31):
            for destination in [0,29,30]:
                for pattern in range(3):
                    for alias in [0,1]:
                        lists,group,flags,peds = inputs()
                        lists[0] = [destination,*range(destination),*([-1]*(30-destination))]
                        lists[1] = [size,*range(size),*([-1]*(30-size))]
                        for ped in range(64):
                            peds[ped][6] = [0,1,ped%2][pattern]
                        case('X',lists,group,flags,peds,alias=alias)
        for pool_size in [0,1,29,30,31,64]:
            for target in [-1,0,7,32]:
                for pattern in range(3):
                    lists,group,flags,peds = inputs()
                    for ped in range(64):
                        flags[ped] = [0x00,0x7f,0x80 if ped%2 else 0x01][pattern]
                        peds[ped][0] = target
                    case('T',lists,group,flags,peds,argument=target,pool_size=pool_size)
        for operation in 'EBVT LAX'.replace(' ',''):
            for index in range(100):
                lists,group,flags,peds = inputs()
                # Dirty tail is read by FillUpHoles even beyond count; it must not recount.
                if index%5 == 0:
                    for row in lists:
                        row[-1] = 63
                case(operation,lists,group,flags,peds,argument=rng.randrange(-1,4),alias=index%2)
        for index in range(64):
            lists,group,flags,peds = inputs()
            case('S',lists,group,flags,peds,ped=index,scanner=index%8)
            position = [rng.getrandbits(32) for _ in range(3)]
            edges = [0,0x80000000,1,0x7f800000,0xff800000,0x7fc01234,0x7f801234,0x7f7fffff]
            if index < len(edges):
                position = [edges[(index+axis)%len(edges)] for axis in range(3)]
            case('W',lists,group,flags,peds,world_result=rng.choice([-1,index]),position=position)

    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8',
        'cases':count,'method':'Original list/scanner/placement instructions, x87 PC=24; explicit host queries',
    },indent=2)+'\n')
    print(f'{count} ped-list cases: both lists, counts, all 30 slots and ordered host arguments')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

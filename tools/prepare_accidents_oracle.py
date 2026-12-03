"""Original accident manager, ResetPanel and five PC bridge functions; EXE only.

Primary source: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Core/accident.cpp, src/Game/Vehicles/door.cpp, src/Game/Control/bridge.cpp.
Only allocation and reference registration are substituted. Constructors, lazy
cache, queries, floating point, bridge bodies and patched entry trampolines run.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random

from zones_pedstats_oracle import ZonesPedOracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

BASE = 0x4000000
MANAGER, PEDS, MATRICES, QUERY, PANEL = BASE+0x1000, BASE+0x3000, BASE+0x14000, BASE+0x15000, BASE+0x16000


def pointer(ped):
    return 0 if ped == -1 else PEDS+0x800*ped


def handle(address):
    if not address:
        return -1
    index, remainder = divmod(address-PEDS,0x800)
    if remainder or not 0 <= index < 32:
        raise ValueError(f'Unexpected ped pointer {address:x}')
    return index


def accident_slot(address):
    if not address:
        return -1
    index, remainder = divmod(address-MANAGER,8)
    if remainder or not 0 <= index < 16:
        raise ValueError(f'Unexpected accident pointer {address:x}')
    return index


class AccidentOracle(ZonesPedOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE,0x20000)
        self.events = []
        self.allocations = 0
        self.success = True
        for address in [0x571b70,0x82119a]:
            self.uc.hook_add(UC_HOOK_CODE,self.host,begin=address,end=address)

    def host(self, uc, address, size, user):
        if address not in [0x571b70,0x82119a]:
            return super().host(uc,address,size,user)
        sp, this = uc.reg_read(UC_X86_REG_ESP), uc.reg_read(UC_X86_REG_ECX)
        ret, argument = self.read(sp,'<2I')
        result = pop = 0
        if address == 0x571b70:
            slot = accident_slot(argument)
            ped, dealt, healed = self.read(argument,'<IBB')
            self.events.append([slot,handle(this),handle(ped),dealt,healed])
            pop = 4
        else:
            if argument != 128:
                raise ValueError('Unexpected allocation size')
            self.allocations += 1
            result = MANAGER if self.success else 0
        uc.reg_write(UC_X86_REG_EAX,result)
        uc.reg_write(UC_X86_REG_ESP,sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP,ret)

    def table(self, rows):
        self.events = []
        for slot, (ped,dealt,healed) in enumerate(rows):
            self.write(MANAGER+slot*8,'<IBB2s',pointer(ped),dealt,healed,b'\xa5\xc3')

    def snapshot(self):
        values = []
        for slot in range(16):
            ped,dealt,healed,padding = self.read(MANAGER+slot*8,'<IBB2s')
            if padding != b'\xa5\xc3':
                raise ValueError('Native padding changed')
            values.extend([handle(ped),dealt,healed])
        return values

    def people(self, rows):
        for ped,(creator,revive,water,head,matrix,x,y,z) in enumerate(rows):
            address = pointer(ped)
            self.write(address+0x484,'<B',creator)
            self.write(address+0x46c,'<I',(0x80000000 if revive else 0)|(0x8000 if head else 0))
            self.write(address+0x40,'<I',0x100 if water else 0)
            self.write(address+0x14,'<I',MATRICES+ped*0x40 if matrix else 0)
            self.write(address+4,'<3I',*([bits(999.),bits(-999.),bits(500.)] if matrix else [x,y,z]))
            self.write(MATRICES+ped*0x40+0x30,'<3I',x,y,z)


def prepare(args):
    o = AccidentOracle(args.exe)
    rng = random.Random(0x5656ce80)
    counts = dict(M=0,I=0,P=0)
    args.fixture.parent.mkdir(parents=True,exist_ok=True)
    with args.fixture.open('w',encoding='ascii',newline='\n') as output:
        def emit(tag,*values):
            output.write(' '.join(map(str,[tag,*values]))+'\n')
            counts[tag] += 1

        def case(mode,table,peds,ped=0,excluded=-1,head=0,position=(0,0,0)):
            o.table(table)
            o.people(peds)
            o.write(QUERY,'<3I',*position)
            if mode == 'R':
                o.call(0x56ce80,pointer(ped),this=MANAGER)
            free = o.call(0x56cee0,this=MANAGER)
            nearest = accident_slot(o.call(0x56cf90,QUERY,MANAGER+excluded*8 if excluded >= 0 else 0,head,this=MANAGER))
            wrapped = accident_slot(o.call(0x56d050,QUERY,head,this=MANAGER))
            emit('M',mode,ped,excluded,head,*position,*(v for row in table for v in row),
                 *(v for row in peds for v in row),*o.snapshot(),free,nearest,wrapped,len(o.events),
                 *(v for row in o.events for v in row))

        def inputs():
            table = [[rng.choice([-1,*range(32)]),rng.randrange(2),rng.randrange(2)] for _ in range(16)]
            peds = [[rng.randrange(256),rng.randrange(2),rng.randrange(2),rng.randrange(2),rng.randrange(2),
                     *(bits(rng.uniform(-500,500)) for _ in range(3))] for _ in range(32)]
            return table,peds

        for index in range(2048):
            table,peds = inputs()
            case('R' if index%2 else 'Q',table,peds,rng.randrange(32),rng.randrange(-1,16),index%2,
                 tuple(bits(rng.uniform(-500,500)) for _ in range(3)))
        for slot in range(16):
            for mask in range(32):
                table,peds = inputs()
                table = [[-1,0,0] for _ in range(16)]
                table[slot] = [0 if mask&1 else -1,int(bool(mask&2)),int(bool(mask&4))]
                peds[0][2:4] = [int(bool(mask&8)),int(bool(mask&16))]
                case('Q',table,peds,excluded=(slot+1)%16,head=1)
        for creator in range(256):
            for revive in [0,1]:
                table,peds = inputs()
                table[0] = [-1,1,1]
                for row in table[1:]:
                    row[0] = 1
                peds[0][:2] = [creator,revive]
                case('R',table,peds)
        for hole in range(16):
            for duplicate in [-1,0,15]:
                table,peds = inputs()
                table = [[1,1,1] for _ in range(16)]
                table[hole] = [-1,1,1]
                if duplicate >= 0:
                    table[duplicate][0] = 0
                peds[0][:2] = [1,1]
                case('R',table,peds)
        table,peds = inputs()
        table = [[1,1,1] for _ in range(16)]
        table[0] = table[15] = [-1,1,1]
        peds[0][:2] = [1,1]
        case('R',table,peds)

        # Ties, squared-distance threshold, exponent range, NaN and compare-before-store.
        edges = [0,1,0x80000001,bits(1.),bits(2.**-75),bits(2.**-74),bits(2.**63),bits(2.**64),
                 0x7f7fffff,0x7f800000,0x7fc01234]
        for value in edges:
            for excluded in [-1,0,1]:
                table,peds = inputs()
                table = [[-1,0,0] for _ in range(16)]
                table[0],table[1] = [0,0,0],[1,0,0]
                for row in peds:
                    row[2:4] = [0,0]
                    row[5:] = [0,0,0]
                peds[0][5:] = [value,value,value]
                peds[1][5:] = [value,0,0]
                case('Q',table,peds,excluded=excluded)
        table,peds = inputs()
        table = [[-1,0,0] for _ in range(16)]
        table[0],table[1] = [0,0,0],[1,0,0]
        peds[0][2:4] = peds[1][2:4] = [0,0]
        peds[0][5:] = [bits(2.**-12),bits(1.),bits(2.**-12)]
        peds[1][5:] = [0,bits(1.),0]
        case('Q',table,peds)
        # First minimum stores as one subnormal unit. The next candidate is
        # 0.625 units: less before store, equal after float rounding.
        peds[0][5:] = [bits(2.**-75),bits(2.**-75),0]
        peds[1][5:] = [bits(2.**-75),bits(2.**-76),0]
        case('Q',table,peds)
        table[1] = [0,0,0]
        case('Q',table,peds,excluded=0)

        for present in [0,1]:
            for success in [0,1]:
                for _ in range(32):
                    table,_ = inputs()
                    o.table(table)
                    o.write(0xb9b7d0,'<I',MANAGER if present else 0)
                    o.success,o.allocations = success,0
                    first = o.call(0x56cf20)
                    second = o.call(0x56cf20)
                    if first not in [0,MANAGER] or second not in [0,MANAGER]:
                        raise ValueError('Unexpected singleton pointer')
                    emit('I',present,success,*(v for row in table for v in row),*o.snapshot(),
                         o.allocations,int(bool(first)),int(bool(second)),int(first==second))

        for _ in range(512):
            before = [rng.getrandbits(32) for _ in range(8)]
            o.write(PANEL,'<8I',*before)
            o.call(0x6f4910,this=PANEL)
            after = o.read(PANEL,'<8I')
            model = rng.getrandbits(32)
            globals_before = rng.randbytes(40)
            o.uc.mem_write(0x969018,globals_before)
            for address in [0x41bc70,0x41bc80,0x41bca0]:
                o.call(address)
            flashing = o.call(0x41bc90)&255
            moving = o.call(0x41bcb0,model)&255
            if bytes(o.uc.mem_read(0x969018,40)) != globals_before:
                raise ValueError('Bridge globals changed')
            emit('P',*before,*after,model,flashing,moving)

    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256':hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8',
        'cases':counts,'method':'Original instructions and constructors, x87 PC=24; allocation/reference services',
    },indent=2)+'\n')
    print(f'{counts["M"]} accident states/queries; {counts["I"]} lazy-instance cases; {counts["P"]} panel/bridge cases')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe',type=Path)
    parser.add_argument('fixture',type=Path)
    prepare(parser.parse_args())

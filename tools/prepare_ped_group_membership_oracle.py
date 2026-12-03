"""Run ten CPedGroupMembership functions from the reviewed EXE on synthetic state.

Primary source: gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
src/Game/Peds/PedGroup.cpp. Hook only rand, reference registration, ped-side
RemoveMember cleanup, IsAlive and SetPedDecisionMakerType; preserve membership logic.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from surfaces_handling_oracle import Oracle, bits
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

BASE = 0x4000000
MEMBERSHIP = BASE
PEDS = BASE + 0x10000
PED_COUNT = 12


def pointer(ped):
    return 0 if ped == -1 else PEDS + ped * 0x2000


def handle(address):
    if not address:
        return -1
    index, remainder = divmod(address-PEDS, 0x2000)
    if remainder or not 0 <= index < PED_COUNT:
        raise ValueError(f'Unexpected ped pointer {address:x}')
    return index


class MembershipOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x40000)
        self.events = []
        self.peds = []
        self.random = self.draws = 0
        for address in [0x821b1e, 0x571b70, 0x5e0170, 0x600b50, 0x5f80d0]:
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)

    def event(self, kind, slot, ped, argument=0):
        owner, = self.read(MEMBERSHIP, '<i')
        separation, = self.read(MEMBERSHIP+0x24, '<I')
        observed = handle(self.read(MEMBERSHIP+4+4*slot, '<I')[0]) if slot >= 0 else -1
        self.events.append((kind, slot, ped, argument, observed, owner, separation))

    def host(self, uc, address, size, user):
        sp, this = uc.reg_read(UC_X86_REG_ESP), uc.reg_read(UC_X86_REG_ECX)
        ret, = self.read(sp, '<I')
        result = pop = 0
        if address == 0x821b1e:
            self.draws += 1
            result = self.random
        elif address == 0x571b70:
            reference, = self.read(sp+4, '<I')
            slot = (reference-MEMBERSHIP-4)//4
            self.event(1, slot, handle(this))
            pop = 4
        elif address == 0x5e0170:
            result = self.peds[handle(this)][0]
        elif address == 0x600b50:
            argument, = self.read(sp+4, '<I')
            self.event(2, -1, handle(this-0x1000), argument)
            pop = 4
        elif address == 0x5f80d0:
            slot, = self.read(sp+4, '<I')
            ped = handle(self.read(this+4+4*slot, '<I')[0])
            self.event(3, slot, ped)
            self.write(this+4+4*slot, '<I', 0)
            pop = 4
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def state(self, groups, peds):
        self.events = []
        self.peds = peds
        for group, (owner, separation, *members) in enumerate(groups):
            self.write(MEMBERSHIP+group*0x100, '<I8II', owner, *(pointer(p) for p in members), separation)
        for ped, (alive, player, never, area, matrix, x, y, z) in enumerate(peds):
            address = pointer(ped)
            self.write(address+0x598, '<I', 0 if player else 4)
            self.write(address+0x474, '<I', 0x4000 if never else 0)
            self.write(address+0x47c, '<I', address+0x1000)
            self.write(address+0x2f, '<B', area)
            self.write(address+0x14, '<I', address+0x800 if matrix else 0)
            self.write(address+4, '<3I', *([bits(1234.0), bits(5678.0), bits(90.0)] if matrix else [x,y,z]))
            self.write(address+0x830, '<3I', x,y,z)

    def snapshot(self):
        result = []
        for group in range(2):
            owner, *members, separation = self.read(MEMBERSHIP+group*0x100, '<10I')
            result.extend([owner, separation, *(handle(p) for p in members)])
        return result

    def queries(self):
        result = []
        for group in range(2):
            this = MEMBERSHIP+group*0x100
            result.append(handle(self.call(0x5f69a0, this=this)))
            result.extend(handle(self.call(0x5f69b0, slot, this=this)) for slot in range(8))
            result.append(self.call(0x5f6a50, this=this))
            result.extend(self.call(0x5f69e0, pointer(ped), this=this)&255 for ped in [-1, *range(PED_COUNT)])
        return result


def prepare(args):
    o = MembershipOracle(args.exe)
    rng = random.Random(0x1035fba60)
    records = cases = 0
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open('w', encoding='ascii', newline='\n') as output:
        def emit(*values):
            nonlocal records
            output.write(' '.join(map(str, values))+'\n')
            records += 1

        # All 16-bit samples, not a random subset. High bits must be discarded.
        for sample in range(65536):
            o.random = sample | 0xabcd0000
            smoke, drink = [(0x8001,0xffff),(301,302)][sample%2]
            o.write(0x8cd72c, '<H', smoke)
            o.write(0x8cd728, '<H', drink)
            o.draws = 0
            result = o.call(0x5f6950)
            if o.draws != 1:
                raise ValueError('Expected exactly one rand call')
            emit('R', o.random, smoke, drink, result if result < 0x80000000 else result-0x100000000)

        def case(operation, groups, peds, slot=0, ped=0, source=1):
            nonlocal cases
            cases += 1
            o.state(groups, peds)
            if operation == 'A':
                o.call(0x5f6ae0, pointer(ped), slot, this=MEMBERSHIP)
            elif operation == 'C':
                o.call(0x5f7fe0, MEMBERSHIP+source*0x100, this=MEMBERSHIP)
            elif operation == 'F':
                o.call(0x5fb160, this=MEMBERSHIP)
            elif operation == 'L':
                o.call(0x5fb240, this=MEMBERSHIP)
            elif operation == 'P':
                o.call(0x5fba60, this=MEMBERSHIP)
            emit('M', operation, slot, ped, source,
                 *(v for group in groups for v in group), *(v for row in peds for v in row),
                 *o.snapshot(), len(o.events), *(v for event in o.events for v in event), *o.queries())

        def inputs():
            groups = [[rng.randrange(100), bits(rng.choice([0.,60.,120.,-60.])),
                       *(rng.choice([-1,*range(PED_COUNT)]) for _ in range(8))] for _ in range(2)]
            peds = [[rng.randrange(2),rng.randrange(2),rng.randrange(2),rng.randrange(3),rng.randrange(2),
                     *(bits(rng.uniform(-150,150)) for _ in range(3))] for _ in range(PED_COUNT)]
            return groups, peds

        for occupied in range(256):
            groups, peds = inputs()
            groups[0][2:] = [i if occupied&(1<<i) else -1 for i in range(8)]
            for operation in ['Q','F','L','P']:
                case(operation, groups, peds)
        for index in range(768):
            groups, peds = inputs()
            operation = ['A','C','P'][index % 3]
            source = index%2
            if operation == 'C':
                groups[source][2:] = [rng.randrange(PED_COUNT) for _ in range(8)]
            case(operation, groups, peds, rng.randrange(8), rng.randrange(PED_COUNT), source)

        # Thresholds, x87 exponent range, sum order, NaN, dead-player leader and area guard.
        values = [0,1,0x80000001,bits(1.),bits(60.)-1,bits(60.),bits(60.)+1,
                  bits(120.),0x7f7fffff,0xff7fffff,0x7f800000,0x7fc01234]
        for axis in range(3):
            for position in values:
                for separation in [bits(60.), 1, 0x7f7fffff, 0x7fc01234]:
                    for area in [0,1]:
                        groups, peds = inputs()
                        groups[0] = [99,separation,0,-1,-1,-1,-1,-1,-1,7]
                        for row in peds:
                            row[:4] = [1,0,0,0]
                            row[5:] = [0,0,0]
                        peds[0][5+axis] = position
                        peds[0][3] = area
                        case('P', groups, peds)

        # Rounding-order witness: (2^-24 + 2^-24) + 1 > 1, but
        # (1 + 2^-24) + 2^-24 rounds back to 1 at PC=24, ties to even.
        for coordinates, separation in [
                ([bits(1.), bits(2.**-12), bits(2.**-12)], bits(1.)),
                ([0x7f7fffff]*3, 0x7f7fffff), ([1]*3, 1)]:
            groups, peds = inputs()
            groups[0] = [99,separation,0,-1,-1,-1,-1,-1,-1,7]
            for row in peds:
                row[:4] = [1,0,0,0]
                row[5:] = [0,0,0]
            peds[0][5:] = coordinates
            case('P', groups, peds)
        for player in [0,1]:
            groups, peds = inputs()
            groups[0] = [99,bits(60.),0,1,-1,-1,-1,-1,-1,7]
            for row in peds:
                row[:4] = [1,0,0,0]
                row[5:] = [0,0,0]
            peds[0][:2] = [0,1]  # A dead player in a follower slot is still removed.
            peds[7][:2] = [0,player]
            case('P', groups, peds)

    args.fixture.with_suffix('.identity.json').write_text(json.dumps({
        'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(),
        'fixture_sha256': hashlib.sha256(args.fixture.read_bytes()).hexdigest(),
        'primary_source': 'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Peds/PedGroup.cpp',
        'random_samples': 65536, 'membership_cases': cases, 'records': records,
        'method': 'Original membership instructions; x87 PC=24; explicit host service boundaries',
    }, indent=2)+'\n')
    print(f'65536 random samples; {cases} membership cases, states, queries and ordered host effects')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('fixture', type=Path)
    prepare(parser.parse_args())

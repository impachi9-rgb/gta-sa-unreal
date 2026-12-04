"""Execute bus/dry-weather waiting tasks over generated task, player and factory state."""
import argparse
from pathlib import Path
import random
from surfaces_handling_oracle import Oracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

DRY, BUS, SUB, DCLONE, BCLONE, CREATED = 0x5000000, 0x5000100, 0x5000200, 0x5001000, 0x5001100, 0x5001200
VTABLE, ACTOR, PLAYER, DATA, VEHICLE = 0x5003000, 0x5004000, 0x5005000, 0x5006000, 0x5007000
TYPE_STUB, DELETE_STUB, FIRST_STUB = 0x3000300, 0x3000400, 0x3000500


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_map(0, 0x1000)  # original SEH chain
    o.uc.mem_map(DRY, 0x10000)
    o.write(VTABLE, '<I', DELETE_STUB)
    o.write(VTABLE+0x10, '<I', TYPE_STUB)
    o.write(PLAYER+0x480, '<I', DATA)
    events, rows = [], []
    kind = current_type = 0
    allocate = passenger = driver = has_player = mutate = False
    request = [0]*6

    def entity(pointer):
        return {0: 0, VEHICLE: 2, PLAYER: 3}[pointer]

    def child(pointer):
        assert pointer in (0, SUB)
        return int(bool(pointer))

    def dry_state(pointer=DRY):
        parent, sub = o.read(pointer+4, '<II')
        return [parent, child(sub)]

    def bus_state(pointer=BUS):
        parent, sub, vehicle = o.read(pointer+4, '<III')
        return [parent, child(sub), entity(vehicle)]

    def actor_state():
        return [o.read(ACTOR+0x46C, '<I')[0], o.read(ACTOR+0x1C, '<I')[0]]

    def service(uc, address, size, user):
        nonlocal request
        sp = uc.reg_read(UC_X86_REG_ESP)
        this = uc.reg_read(UC_X86_REG_ECX)
        arg = lambda i: o.read(sp+4+4*i, '<I')[0]
        result = pop = 0
        if address == 0x61A5A0:
            assert arg(0) == {1: 12, 2: 16, 3: 32, 4: 12, 5: 80}[kind]
            events.extend([1, kind, *dry_state(), *bus_state(), *actor_state()])
            result = (DCLONE if kind == 1 else BCLONE if kind == 2 else CREATED) if allocate else 0
        elif address == TYPE_STUB:
            result = current_type & 0xFFFFFFFF
        elif address == DELETE_STUB:
            assert this == SUB and arg(0) == 1
            events.extend([2, 1, *dry_state()])
            if mutate:
                o.write(DRY+4, '<II', (o.read(DRY+4, '<I')[0]+7)&0xFFFFFFFF, 0)
            pop = 4
        elif address == FIRST_STUB:
            events.append(9)
            result, pop = 99, 4
        elif address == 0x640340:
            request = [5, entity(arg(0)), arg(1), arg(2), 0, 0]
            events.extend([6, *request[1:4]])
            result, pop = this, 12
        elif address == 0x56E210:
            events.extend([3, arg(0), *actor_state()])
            result = PLAYER if has_player else 0
        else:
            assert address in (0x6D1BD0, 0x6D1C40)
            events.extend([4 if address == 0x6D1BD0 else 5, entity(this), entity(arg(0))])
            result, pop = int(passenger if address == 0x6D1BD0 else driver), 4
        ret, = o.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in [0x61A5A0, TYPE_STUB, DELETE_STUB, FIRST_STUB, 0x640340, 0x56E210, 0x6D1BD0, 0x6D1C40]:
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    rng = random.Random(274)
    rains = [0, 0x80000000, 0x3E4CCCCC, 0x3E4CCCCD, 0x3E4CCCCE, 0x3F800000,
             0x7FC00001, 0xFFC00001, 0x7F800000, 0xFF800000]
    for case in range(512):
        parent, source_child = rng.getrandbits(32), case%2
        initial_bus, found_bus = 2, 2 if case%3 else 0
        current_type = [0xEE, 0x2BC, 0, 0xFFFFFFFF][case%4]
        has_player, passenger, driver = case%5 != 0, bool((case//4)%2), bool((case//8)%2)
        if not has_player:
            driver = False  # native null-player + true IsDriver dereferences address zero
        allocate, override, mutate = case%3 != 0, case%7 == 0, case%2 == 0
        ped_flags, entity_flags = rng.getrandbits(32), rng.getrandbits(32)
        fares = 0xFFFFFFFD if case%8 == 1 else rng.getrandbits(32)
        rain = rains[case%len(rains)]
        inputs = [parent, source_child, initial_bus, found_bus, current_type, int(has_player),
                  int(passenger), int(driver), int(allocate), int(override), int(mutate),
                  ped_flags, entity_flags, fares, rain]
        events.clear()
        o.write(SUB, '<III', VTABLE, 0, VEHICLE if found_bus else 0)
        o.write(DCLONE+4, '<II', 1234, SUB)
        o.write(BCLONE+4, '<III', 1234, SUB, VEHICLE)
        o.write(BUS+4, '<III', parent, SUB if source_child else 0, VEHICLE)
        o.write(ACTOR+0x46C, '<I', ped_flags)
        o.write(ACTOR+0x1C, '<I', entity_flags)
        o.write(DATA+0x80, '<I', fares)
        o.call(0x632800, this=DRY)
        output = [*dry_state(), o.call(0x632820, this=DRY), o.call(0x632920, this=BUS)]
        o.write(DRY+4, '<II', parent, SUB if source_child else 0)
        output += [child(o.call(0x6328F0, ACTOR, this=DRY)), child(o.call(0x632A40, ACTOR, this=BUS))]

        def create(address, allocation_kind, this):
            nonlocal kind, request
            kind, request = allocation_kind, [0]*6
            result = o.call(address, ACTOR, this=this)
            if result == CREATED:
                if kind == 3:
                    request = [3, 0, o.read(CREATED+8, '<I')[0], *o.read(CREATED+24, '<2B'), o.read(CREATED+28, '<I')[0]]
                elif kind == 4:
                    request = [4, entity(o.read(CREATED+8, '<I')[0]), 0, 0, 0, 0]
                handle = 10+kind
            else:
                assert result in (0, 99)
                handle = result
            return [handle, *request]

        output += create(0x632860, 3, DRY)
        o.write(0xC81324, '<I', rain)
        o.write(0x86E160+0x24, '<I', FIRST_STUB if override else 0x632860)
        output += create(0x632840, 3, DRY)
        kind = 1
        copied = o.call(0x636A10, this=DRY)
        output += [int(bool(copied)), *dry_state(DCLONE)]
        o.call(0x632830, this=DRY)
        output += dry_state()
        output += create(0x638940, 4, BUS)
        o.write(BUS+8, '<I', SUB)
        output += create(0x632940, 5, BUS)
        output += [*bus_state(), *actor_state(), o.read(DATA+0x80, '<I')[0]]
        kind = 2
        copied = o.call(0x636A60, this=BUS)
        output += [int(bool(copied)), *bus_state(BCLONE)]
        rows.append(' '.join('%x' % v for v in inputs)+' | '+
                    ' '.join('%x' % v for v in [*output, len(events), *events]))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text('\n'.join(rows)+'\n', encoding='ascii')
    print('ped waiting tasks: 512 generated lifecycle scenarios')


if __name__ == '__main__':
    main()

"""Original stuck-car instructions with generated vehicles and explicit world-call stubs."""
import argparse
import hashlib
import json
from pathlib import Path
import random
import math
from surfaces_handling_oracle import Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

CHECK, POOL, FLAGS, VEHICLES, MATRICES = 0x5000000, 0x5001000, 0x5002000, 0x5100000, 0x5200000
MODEL, COL = 0x5004000, 0x5005000
TIME = 0xB7CB84


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    o = Oracle(args.exe)
    o.uc.mem_write(0x3000200, bytes.fromhex('d90580000203c20400'))  # fld float; ret 4
    o.uc.mem_map(CHECK, 0x10000)
    o.uc.mem_map(VEHICLES, 0x100000)
    o.uc.mem_map(MATRICES, 0x10000)
    o.write(0xB74494, '<I', POOL)
    o.write(POOL, '<II', VEHICLES, FLAGS)
    o.write(0xA9B0C8, '<I', MODEL)
    o.write(MODEL+0x14, '<I', COL)
    o.write(COL+0x24, '<f', 2.5)
    events, rows = [], []
    headings = [0]*16
    cfg = [0]*17
    current_node = 0

    def vehicle_index(pointer):
        index, remainder = divmod(pointer-VEHICLES, 0xA18)
        assert remainder == 0 and 0 <= index < 16
        return index

    def position(index):
        return list(o.read(MATRICES+0x100*index+0x30, '<3I'))

    def vector(pointer):
        return list(o.read(pointer, '<3I'))

    def service(uc, address, size, user):
        nonlocal current_node
        sp = uc.reg_read(UC_X86_REG_ESP)
        this = uc.reg_read(UC_X86_REG_ECX)
        arg = lambda i: o.read(sp+4+4*i, '<I')[0]
        result, pop = 0, 0
        if address == 0x463830:  # upside-down predicate
            events.extend([1, vehicle_index(arg(0))])
            result, pop = cfg[6], 4
        elif address == 0x534250:  # bound centre (a host geometry boundary)
            result, pop = arg(0), 4
            o.write(result, '<3I', *position(vehicle_index(this)))
        elif address == 0x420D40:  # complete vehicle-bound visibility predicate
            events.extend([2, *vector(arg(0)), arg(1)])
            result, pop = cfg[8], 8
        elif address == 0x420C40:  # frustum test, including the mirror pass when enabled
            mirror = int(arg(2) == 0xB6FABC)
            assert arg(2) in (0xB6FA74, 0xB6FABC)
            events.extend([3, *vector(arg(0)), arg(1), mirror])
            result, pop = cfg[10] if mirror else cfg[9], 12
            if not mirror and current_node < cfg[15]:
                result = 1
        elif address == 0x569240:
            events.extend([4, *vector(arg(0)), *vector(arg(1)), arg(3), arg(4), arg(5), arg(6), arg(7)])
            o.write(arg(2), '<h', cfg[11])
        elif address == 0x4342A0:
            index = vehicle_index(arg(0))
            events.extend([5, index, arg(1), arg(2), arg(3), arg(4), arg(5)])
            o.write(MATRICES+0x100*index+0x30, '<3I', arg(1), arg(2), arg(3))
        elif address == 0x59B020:
            index = (this-MATRICES)//0x100
            events.extend([6, index, arg(0)])
            headings[index] = arg(0)
            pop = 4
        elif address == 0x450780:
            events.extend([7, arg(1), arg(2)])
            current_node = 0
            result, pop = arg(0), 20
            o.write(result, '<3f', 100, 200, 300)
            o.write(arg(3), '<I', cfg[16])
            o.write(arg(4), '<B', cfg[14])
        elif address == 0x44F8C0:
            events.extend([8, arg(1), arg(2), arg(3), *[arg(i) for i in range(4, 12)]])
            current_node = arg(8)
            result, pop = arg(0), 48
            o.write(result, '<I', 0x10000+current_node)
        elif address == 0x4505E0:
            events.extend([9, arg(1)])
            result, pop = arg(0), 12
            o.write(result, '<3f', 100+current_node, 200, 300)
            o.write(arg(2), '<B', bool(cfg[13] & (1 << current_node)))
        elif address == 0x450320:
            events.extend([10, arg(0)])
            # Return the generated heading in x87 ST(0), without emulating path data.
            o.write(0x3020080, '<I', cfg[16])
            uc.reg_write(UC_X86_REG_EIP, 0x3000200)
            return
        ret, = o.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in [0x463830, 0x534250, 0x420D40, 0x420C40, 0x569240, 0x4342A0,
                    0x59B020, 0x450780, 0x44F8C0, 0x4505E0, 0x450320]:
        o.uc.hook_add(UC_HOOK_CODE, service, begin=address, end=address)

    def state(result):
        values = [result & 0xFFFFFFFF]
        for i in range(16):
            base = CHECK+36*i
            values.extend(o.read(base, '<7I'))
            values.extend(o.read(base+28, '<6B'))
        for i in range(16):
            values.extend([*position(i), headings[i]])
        values.extend([len(events), *events])
        return values

    def record(operation, values=()):
        nonlocal cfg, current_node, headings
        events.clear()
        result = 0
        if operation == 'world':
            cfg = list(values)
            for i in range(16):
                base, matrix = VEHICLES+i*0xA18, MATRICES+i*0x100
                o.write(base+0x14, '<I', matrix)
                o.write(matrix+0x30, '<3I', *cfg[:3])
                o.write(base+0x460, '<I', cfg[3])
                o.write(base+0x40, '<I', 0x100 if cfg[4] else 0)
                o.write(base+0x390, '<II', 0x20001, 0x30002)
                o.write(FLAGS+i, '<B', 1 if cfg[5] else 0x81)
            o.write(0xB6F998, '<B', cfg[7])
        elif operation == 'reset':
            headings = [0]*16
            o.call(0x4639E0, this=CHECK)
        elif operation == 'add':
            o.write(TIME, '<I', values[0])
            o.call(0x465970, *values[1:], this=CHECK)
        elif operation == 'process':
            o.write(TIME, '<I', values[0])
            o.call(0x465680, this=CHECK)
        elif operation == 'warp':
            current_node = 0
            o.write(0x5006000, '<3I', *values[:3])
            result = o.call(0x463A60, VEHICLES, 0x5006000, values[3], this=CHECK) & 0xFF
        else:
            address = {'remove': 0x463B80, 'has': 0x463C00, 'clear': 0x463C40, 'contains': 0x463C70}[operation]
            value = o.call(address, *values, this=CHECK)
            if operation in ('has', 'contains'):
                result = value & 0xFF
        rows.append(operation+' '+ ' '.join('%x' % (v & 0xFFFFFFFF) for v in values) +
                    ' | '+' '.join('%x' % v for v in state(result)))

    rng = random.Random(379)
    for scenario in range(96):
        record('reset')
        cfg = [bits(rng.uniform(-50, 50)) for _ in range(3)] + [1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 15, 1, 0, bits(90)]
        cfg[3:12] = [rng.randrange(2) for _ in range(9)]
        cfg[5] = 1
        cfg[13:17] = [rng.randrange(16), rng.randrange(2), rng.randrange(4), bits(rng.uniform(-720, 720))]
        record('world', cfg)
        now = rng.choice([0, 1000, 0xFFFFFFF0])
        interval = rng.choice([0, 20, 100, 0xFFFFFFFF])
        for i in range(3):
            record('add', [now, 1 if i < 2 else 0x101, bits(0 if i == 0 else 100), interval,
                           1, scenario%2, (scenario//2)%2, (scenario//4)%2, [0, 1, 3, 0xFF][scenario%4]])
        for delta in [0, interval, (interval+1)&0xFFFFFFFF, 1000]:
            record('process', [(now+delta)&0xFFFFFFFF])
            record('has', [1])
        record('clear', [1])
        record('has', [1])
        record('contains', [0x101])
        record('remove', [1])
        cfg[5] = 0
        record('world', cfg)
        record('process', [1234])
        record('contains', [0x101])

    # Full array, duplicate handles, first-match query, stale handles and strict boundaries.
    record('reset')
    cfg = [0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 15, 1, 0, bits(90)]
    record('world', cfg)
    for i in range(17):
        record('add', [0, 1, bits(i), 10, 0, 0, 0, 0, 0])
    record('process', [10])
    record('process', [11])
    record('has', [1])  # first entry radius 0 is false, later entries are stuck
    record('clear', [1])
    record('remove', [1])
    record('add', [1, 2, bits(10), 0, 1, 1, 1, 1, 3])  # stale generation
    for new_position in [(3, 4, 0), (0, 0, 5), (0, 0, 4.9999995)]:
        record('reset')
        record('world', cfg)
        record('add', [0, 1, bits(5), 10, 0, 0, 0, 0, 0])
        cfg[:3] = [bits(v) for v in new_position]
        record('world', cfg)
        record('process', [11])
        record('has', [1])
        cfg[:3] = [0, 0, 0]
    # Round-to-float thresholds exercise the PC24 sum and square-root boundary.
    for _ in range(32):
        xyz = [f32(rng.uniform(-100, 100)) for _ in range(3)]
        square = [f32(v*v) for v in xyz]
        distance = f32(math.sqrt(f32(f32(square[2]+square[1])+square[0])))
        for radius in [bits(distance)-1, bits(distance), bits(distance)+1]:
            record('reset')
            cfg = [0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 15, 1, 0, bits(90)]
            record('world', cfg)
            record('add', [0, 1, radius, 10, 0, 0, 0, 0, 0])
            cfg[:3] = [bits(v) for v in xyz]
            record('world', cfg)
            record('process', [11])
            record('has', [1])
    record('reset')
    cfg = [0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 15, 1, 0, bits(90)]
    record('world', cfg)
    record('add', [0, 1, bits(5), 10, 0, 0, 0, 0, 0])
    record('process', [11])
    cfg[3], cfg[0] = 0, bits(9)
    record('world', cfg)
    record('process', [100])
    record('has', [1])
    record('contains', [0xFFFFFFFF])
    # Force successful process-driven warps, not just direct AttemptToWarp calls.
    for nodes in [0xFF, 3]:
        for found in [0, 1]:
            record('reset')
            cfg = [0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0,
                   15 if found else 0, found, 1 if nodes == 3 else 0, bits(90)]
            record('world', cfg)
            record('add', [0, 1, bits(5), 0, 1, 1, 0, 0, nodes])
            record('process', [1])
    cfg[15] = 0  # direct warps must reach the mirror/world branches
    for scenario in range(64):
        cfg[7], cfg[9], cfg[10], cfg[11] = (scenario & 1), ((scenario>>1)&1), ((scenario>>2)&1), ((scenario>>3)&3)
        record('world', cfg)
        record('warp', [bits(rng.uniform(-1e5, 1e5)) for _ in range(3)]+[bits(rng.uniform(-360, 360))])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text('\n'.join(rows)+'\n', encoding='ascii')
    manifest = {'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(),
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'unicorn_version': UNICORN_VERSION, 'seed': 379, 'cases': len(rows),
                'method': 'Original instructions, x87 PC24; synthetic pool and explicit camera/path/world stubs'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf-8')
    print(f'stuck cars: {len(rows)} state/call-order comparisons')


if __name__ == '__main__':
    main()

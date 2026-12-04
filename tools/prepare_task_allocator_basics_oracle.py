"""Allocator helpers and lifetime; all original gameplay callees execute."""
import random
from exe_oracle import ExeOracle, Fixture, oracle_arguments, s32
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ECX
A = ExeOracle.DATA
PED, REFS, INTEL, GROUP = A+0x1000, A+0x2000, A+0x3000, A+0x4000

def main():
    args = oracle_arguments(__doc__, seed=346)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    trace = []
    for address, marker in ((0x571B70, 1), (0x571A00, 2)):
        o.uc.hook_add(UC_HOOK_CODE, lambda uc, addr, size, data: trace.append(data),
                      user_data=marker, begin=address, end=address)
    def observe(uc, address, size, data):
        obj = uc.reg_read(UC_X86_REG_ECX)
        target, group = o.read(obj+4, '<Ii')
        trace.extend([3, int(target != 0), group, *o.read(A+16, '<II'), o.read(A+24, '<B')[0]])
    o.uc.hook_add(UC_HOOK_CODE, observe, begin=0x69BCA0, end=0x69BCA0)
    with Fixture(args.fixture) as f:
        for case in range(512):
            tasks = [rng.getrandbits(32) if case & (1 << i) else 0 for i in range(8)]
            o.zero(INTEL, 0x400)
            for i, task in enumerate(tasks): o.write(INTEL+16+i*20, '<I', task)
            before = o.read(A, '<12I')
            o.call(0x5F68E0, this=A)
            base = o.call(0x69BB50, INTEL, this=A)
            assert o.read(A, '<12I') == before
            f.emit('F', *tasks, base, o.call(0x69C3C0, INTEL, this=A)&255, o.call(0x69C2C0, this=A))
        for case in range(512):
            present, resolve = case % 2, (case//2)%2
            handle = rng.randrange(1, 0x100000000)
            group = rng.randrange(-2147483648, 2147483648)
            o.zero(PED, 0x600)
            o.write(PED+0x36, '<B', 3)
            for i in range(8): o.write(REFS+i*8, '<II', REFS+(i+1)*8 if i<7 else 0, 0)
            o.write(0xBA1768, '<I', REFS)
            trace.clear()
            o.call(0x69BB80, PED if present else 0, group, this=A)
            target, actual_group = o.read(A+4, '<Ii')
            expected = [handle if target else 0, actual_group, o.call(0x69BBE0, this=A)]
            if resolve: o.call(0x571A40, this=PED)
            expected.append(handle if o.read(A+4, '<I')[0] else 0)
            o.call(0x69BBF0, this=A)
            f.emit('L', handle, present, resolve, group, *expected, len(trace), *trace)
        for case in range(256):
            now, group = rng.getrandbits(32), rng.randrange(-2147483648, 2147483648)
            o.zero(INTEL, 0x400)
            o.zero(GROUP, 0x400)
            o.write(INTEL, '<I', GROUP)  # empty group, no leader or followers
            o.zero(A, 0x40)
            o.write(A+8, '<i', group)
            o.write(0xB7CB84, '<I', now)
            trace.clear()
            o.call(0x69C3F0, INTEL, this=A)
            f.emit('A', now, group, *o.read(A+16, '<II'), o.read(A+24, '<B')[0], len(trace), *trace)
    print('task allocator basics: 1280 cases, 8 functions; no gameplay substitutions')
if __name__ == '__main__': main()

"""Boat component helpers; native logic with RenderWare, FX, audio and sprintf services only."""
import random
import struct
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_ESP

BOAT = ExeOracle.DATA
NODES = BOAT + 0x5B0
MODEL, PED, MATRIX, OUT, ATOMIC, HANDLING = [BOAT+i for i in (0x1000,0x2000,0x3000,0x4000,0x5000,0x6000)]


def main():
    args = oracle_arguments(__doc__, seed=215)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    events, supplied = [], []

    def fill(oracle, arg):
        assert arg(1) == NODES
        events.extend([arg(0), *o.read(NODES, '<12I')])
        o.write(NODES, '<12I', *supplied)

    def frame(oracle, arg):
        events.append(arg(0))
        return MATRIX

    def effect(oracle, arg):
        events.extend([1, o.uc.reg_read(UC_X86_REG_ECX)])

    def audio(oracle, arg):
        assert o.uc.reg_read(UC_X86_REG_ECX) == BOAT+0x138
        events.extend([2, 1])

    def formatting(oracle, arg):
        assert arg(1) in (0x8722BC, 0x8722A8)
        events.extend([int(arg(1) == 0x8722BC), arg(2), arg(3)])
        return 0

    for address, callback in [(0x4C5440, fill),(0x7F0990, frame),(0x4AA3F0, effect),(0x4FB8C0,audio),(0x821BB5,formatting)]:
        o.service(address, callback)
    with Fixture(args.fixture) as f:
        for flags in range(256):
            o.write(ATOMIC+2, '<B', flags)
            o.write(OUT, '<I', 77)
            result = o.call(0x6F00D0, ATOMIC, OUT)
            f.emit('A', flags, int(result == ATOMIC), int(o.read(OUT,'<I')[0] == ATOMIC), int(o.read(OUT,'<I')[0] == 77))
        for case in range(64):
            o.zero(BOAT, 0x700)
            effects = [rng.choice([0,17,29]) for _ in range(3)]
            if case < 8:
                effects = [17 if case&(1<<i) else 0 for i in range(3)]
            o.write(BOAT+0x57C,'<I',effects[0]); o.write(BOAT+0x628,'<2I',*effects[1:])
            events.clear()
            o.write(0,'<I',0xFFFFFFFF)
            o.uc.reg_write(UC_X86_REG_ECX,BOAT)
            o.uc.reg_write(UC_X86_REG_ESP,o.STACK+o.STACK_SIZE-0x1000)
            # The boat-specific body ends here. No stub for the gameplay base destructor:
            # its execution and effects are explicitly outside this oracle's scope.
            o.run(0x6F00F0,0x6F0163)
            f.emit('D',*effects,o.read(BOAT+0x57C,'<I')[0],*o.read(BOAT+0x628,'<2I'),*events)
        for case in range(128):
            before = [rng.getrandbits(32) for _ in range(12)]
            supplied[:] = [rng.randrange(1,100) if rng.getrandbits(1) else 0 for _ in range(12)]
            o.write(NODES,'<12I',*before); o.write(BOAT+0x18,'<I',55)
            events.clear(); o.call(0x6F01A0,this=BOAT)
            f.emit('S',*before,*supplied,*o.read(NODES,'<12I'),*events)
            index = case%12
            values = [rng.getrandbits(32) for _ in range(3)]
            o.write(MATRIX+0x30,'<3I',*values)
            events.clear(); o.call(0x6F01D0,index,OUT,this=BOAT)
            f.emit('P',index,*supplied,*values,*o.read(OUT,'<3I'),*events)
        for case in range(128):
            o.zero(BOAT,0x700)
            selected = case%2
            is_player = case%3 != 0
            starts = [rng.choice([0,0,1,0xFFFF]) for _ in range(2)]
            left, old = [rng.choice([0,0,1,0xFFFF]) for _ in range(2)]
            model_handling = rng.randrange(256)
            previous = rng.randrange(256)
            before = [rng.getrandbits(32) for _ in range(12)]
            supplied[:] = [rng.randrange(50) for _ in range(12)]
            o.write(BOAT+0x63D,'<B',selected); o.write(BOAT+0x22,'<h',100)
            o.write(BOAT+0x18,'<I',55); o.write(NODES,'<12I',*before)
            o.write(BOAT+0x384,'<I',0xC2B9DC+previous*0xE0)
            o.write(0xA9B0C8+100*4,'<I',MODEL); o.write(MODEL+0x4A,'<B',model_handling)
            o.write(0xB7CD74,'<B',0); o.write(0xB7CD98,'<I',PED)
            o.write(PED+0x46C,'<I',0x100); o.write(PED+0x58C,'<I',BOAT if is_player else BOAT+0x800)
            for i,start in enumerate(starts): o.write(0xB73458+i*0x134+0x18,'<H',start)
            o.write(0xB73458+0x14,'<H',left); o.write(0xB73458+0x44,'<H',old)
            events.clear(); o.call(0x6F0D00,this=BOAT)
            f.emit('B',int(is_player),starts[selected],left,old,model_handling,previous,*before,*supplied,
                   (o.read(BOAT+0x384,'<I')[0]-0xC2B9DC)//0xE0,*o.read(NODES,'<12I'),*events)
        for case in range(256):
            field = case if case < 128 else 4
            plus = case%2
            steering = bits(rng.uniform(-180,180)) if case < 250 else [0,0x80000000,0x7F800000,0xFF800000,0x4B800000,0xCB800000][case-250]
            o.write(BOAT+0x384,'<I',HANDLING); o.write(BOAT+0x63C,'<B',field)
            o.write(HANDLING+0xA0,'<I',steering); o.write(OUT,'<B',plus)
            o.call(0x6F0DE0,OUT,this=BOAT)
            f.emit('M',field,plus,steering,o.read(HANDLING+0xA0,'<I')[0])
            mass,accel = [bits(rng.uniform(-1e10,1e10)) for _ in range(2)]
            o.write(HANDLING+4,'<I',mass); o.write(HANDLING+0x7C,'<I',accel)
            events.clear(); o.call(0x6F0D90,this=BOAT)
            f.emit('F',mass,accel,o.read(HANDLING+0xA0,'<I')[0],*events)
        for component in [0,1,11,12,0xFFFFFFFF,0x7FFFFFFF]:
            o.write(BOAT,'<I',0x11223344)
            result = o.call(0x6F0200,component,this=BOAT)&255
            o.call(0x6F0190,0,0,0,0,0,this=BOAT)
            f.emit('N',component,result,o.read(BOAT,'<I')[0])


if __name__ == '__main__':
    main()

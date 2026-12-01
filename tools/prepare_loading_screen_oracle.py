"""Run the executable's CLoadingScreen on generated loads: Init with LoadSplashes (srand of a given
QueryPerformanceCounter value, the splash order from rand()), DoPCTitleFadeIn / FadeOut and 140
NewChunkLoaded calls at given RsTimer times. RenderSplash and RenderLoadingBar run unmodified;
the RenderWare calls, the texture dictionary and the sprites' drawing are host services that
record what the screen draws, frame by frame."""
import argparse
from pathlib import Path
import random
import struct

from population_oracle import PopulationOracle
from surfaces_handling_oracle import bits, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

RW_TABLE, RW_STUB, RGB = 0x4050000, 0x4050100, 0x4050200
SPRITES = 0xBAB35C
QPC_CALL = 0x5900FF


class LoadingOracle(PopulationOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.clock = 0
        self.qpc = 0
        self.frames = []
        self.textures = {}
        hooked = [QPC_CALL, 0x821B11, 0x821BB5, 0x727270, 0x619410, 0x7EE190, 0x7EE180, 0x734750, 0x619440,
                  RW_STUB, 0x727350, 0x728350, 0x727B60, 0x58FEA0, 0x728640, 0x5078A0, 0x727240, 0x731850,
                  0x731C80, 0x7320B0, 0x731A00, 0x7316A0, 0x7319C0, 0x7316B0, 0x58FF60, 0x590370]
        for address in hooked:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)
        self.write(0xC97B24, '<I', RW_TABLE)
        self.write(RW_TABLE + 0x20, '<I', RW_STUB)
        self.write(RGB, '<4B', 11, 22, 33, 255)

    def ret(self, uc, sp, result, pop):
        uc.reg_write(UC_X86_REG_EAX, result & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def statics(self):
        return [self.read(0x8D093C, '<i')[0], *self.read(0xBAB31C, '<4B'), self.read(0xBAB33D, '<B')[0],
                self.read(0xBAB320, '<B')[0], self.read(0xBAB330, '<I')[0]]

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        this = uc.reg_read(UC_X86_REG_ECX)
        if address == QPC_CALL:
            # CALL [QueryPerformanceCounter]: the case's counter, stdcall, six bytes.
            self.write(self.read(sp, '<I')[0], '<II', self.qpc, 0)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, QPC_CALL + 6)
            return
        if address == 0x821B11:
            self.seed = arg(0)
            return self.ret(uc, sp, 0, 0)
        if address == 0x821BB5:
            fmt = self.cstring(arg(1))
            text = fmt.replace('%d', str(struct.unpack('<i', struct.pack('<I', arg(2)))[0])) if '%d' in fmt else fmt
            uc.mem_write(arg(0), text.encode('ascii') + b'\0')
            return self.ret(uc, sp, len(text), 0)
        if address == 0x727270:
            self.textures[(this - SPRITES) // 4] = self.cstring(arg(0))
            return self.ret(uc, sp, 0, 4)
        if address == 0x619410:
            return self.ret(uc, sp, self.clock, 0)
        if address == 0x7EE190:
            return self.ret(uc, sp, 1, 0)
        if address == 0x58FF60:
            # RenderSplash: a new frame, with the statics it sees; then the real function runs.
            self.frames.append({'statics': self.statics(), 'draws': [], 'bar': None, 'tune': self.tune})
            self.tune = None
            return
        if address == 0x590370:
            self.frames[-1]['bar'] = []
            return
        if address == 0x728350:
            rect = self.read(arg(0), '<4I')
            colour = self.read(arg(1), '<4B')
            self.frames[-1]['draws'].append(('S', (this - SPRITES) // 4, *rect, *colour))
            return self.ret(uc, sp, 0, 8)
        if address == 0x727B60:
            rect = self.read(arg(0), '<4I')
            colour = self.read(arg(1), '<4B')
            self.frames[-1]['draws'].append(('R', -1, *rect, *colour))
            return self.ret(uc, sp, 0, 0)
        if address == 0x58FEA0:
            self.frames[-1]['bar'].append(('C', arg(1)))
            return self.ret(uc, sp, RGB, 8)
        if address == 0x728640:
            values = self.read(sp + 4, '<2IHxxBxxxIbxxxBxxxBxxx4B4B')
            self.frames[-1]['bar'].append(('B', *values))
            return self.ret(uc, sp, 0, 0)
        if address == 0x5078A0:
            self.tune = self.read(sp + 4, '<I')[0]
            return self.ret(uc, sp, 0, 4)
        if address == 0x731850:
            return self.ret(uc, sp, 0xffffffff, 0)
        if address in (0x727240,):
            return self.ret(uc, sp, 0, 0)
        if address in (0x7316A0, 0x7316B0, 0x727350, 0x7EE180, 0x734750, 0x619440, RW_STUB,
                       0x7320B0, 0x731A00, 0x7319C0, 0x731C80):
            return self.ret(uc, sp, 0, 0)
        raise RuntimeError(hex(address))


def frame_lines(o, emit):
    for f in o.frames:
        emit('f', *f['statics'], -1 if f['tune'] is None else f['tune'], len(f['draws']),
             -1 if f['bar'] is None else len(f['bar']))
        for d in f['draws']:
            emit('d', *d)
        for b in f['bar'] or []:
            emit('b', *b)
    o.frames = []


def loads(o, emit, rng):
    for case in range(60):
        width, height = rng.choice([(640, 480), (800, 600), (1280, 720), (1920, 1080), (2560, 1440)])
        o.write(0xC17044, '<2i', width, height)
        # The statics as the image holds them before the game's first load.
        o.write(0xBAB318, '<B', 0)
        o.write(0x8D093C, '<i', 0)
        o.write(0x8D0940, '<2i', -1, -1)
        o.uc.mem_write(0xBAB31C, bytes(0x40 - 0x1C))
        o.uc.mem_write(SPRITES, bytes(28))
        o.textures = {}
        o.tune = None
        o.qpc = rng.getrandbits(32)
        o.clock = rng.randrange(1000, 100000)
        emit('L', case, width, height, o.qpc, o.clock)
        o.call(0x5902B0, 1, 0)
        emit('t', *[o.textures.get(i, '-') for i in range(7)])
        o.call(0x590860)
        frame_lines(o, emit)
        # The front end: a while in the menu.
        o.clock += rng.choice([1000, 5000, 6000, 30000])
        emit('T', o.clock)
        o.call(0x590990)
        frame_lines(o, emit)
        style = case % 3
        for chunk in range(141):
            o.clock += [rng.randrange(0, 20), rng.randrange(0, 600), rng.choice([0, 0, 0, 3000])][style]
            emit('C', o.clock)
            o.call(0x590D00)
            frame_lines(o, emit)
        emit('E', o.read(0xBAB318, '<B')[0], *o.read(0x8D0940, '<2i'), o.rand())


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = LoadingOracle(a.exe)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as f:
        emit = lambda *v: f.write(' '.join(map(str, v)) + '\n')
        loads(o, emit, random.Random(0x10AD5C))
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()

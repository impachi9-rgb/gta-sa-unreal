"""Run CCustomCarPlateMgr's arithmetic of gta_sa.exe 1.0 US in Unicorn (bug 292).

- 'C' GetCharacterPositionInCharSet (0x6FD7C0, the character in AL) for every byte: column, row.
- 'T' GeneratePlateText (0x6FD5B0) with length 8 for rand() seeds: the eight bytes and the
  rand() state afterwards.
- 'D' SetupMaterialPlatebackTexture (0x6FDE50) with design 0xFF and CGame::currLevel
  (0xC81314) 0..6, and with designs 0..2: which of plateback1..3 (0xC3EF60..68) goes on the
  material (RpMaterialSetTexture 0x74DBC0 replaced).
Only rand() (0x821B1E) and RpMaterialSetTexture are replaced; ftol (0x821B40) runs as is.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
RETURN = 0x3000000
STACK = 0x20f0000
SCRATCH = 0x3020000
PLATEBACKS = (0x5000010, 0x5000020, 0x5000030)


class PlateOracle:
    def __init__(self, path):
        if hashlib.sha256(path.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable differs from reviewed 1.0 US image')
        image = Image(path)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        for address, size in [(0x400000, 0x1200000), (0x2000000, 0x100000), (0x3000000, 0x100000),
                              (0x5000000, 0x1000)]:
            self.uc.mem_map(address, size)
        for address, size, raw in image.sections:
            self.uc.mem_write(address, image.data[raw:raw + size])
        self.uc.mem_write(RETURN, b'\x90')
        self.seed = 1
        self.texture = 0
        for address in (0x821b1e, 0x74dbc0):
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)
        for i, value in enumerate(PLATEBACKS):
            self.write(0xc3ef60 + 4 * i, '<I', value)

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = self.read(sp, '<I')
        if address == 0x821b1e:
            self.seed = (self.seed * 214013 + 2531011) & 0xffffffff
            result = (self.seed >> 16) & 0x7fff
        else:
            # RpMaterialSetTexture(material, texture), cdecl
            self.texture = self.read(sp + 8, '<I')[0]
            result = self.read(sp + 4, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def call(self, address, *args, eax=0):
        self.write(STACK, '<' + 'I' * (len(args) + 1), RETURN, *args)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_EAX, eax)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7f)
        self.uc.emu_start(address, RETURN, count=1000000)
        return self.uc.reg_read(UC_X86_REG_EAX)


def prepare(args):
    o = PlateOracle(args.exe)
    rng = random.Random(0x504c4154)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as stream:
        for char in range(256):
            o.write(SCRATCH, '<2i', -7, -7)
            o.call(0x6fd7c0, SCRATCH, SCRATCH + 4, eax=0xabcdef00 | char)
            stream.write(f'C {char} {" ".join(map(str, o.read(SCRATCH, "<2i")))}\n')
        for i in range(400):
            seed = rng.getrandbits(32) if i else 1
            o.seed = seed
            o.uc.mem_write(SCRATCH, b'DEFAULT\0')
            o.call(0x6fd5b0, SCRATCH, 8)
            text = o.uc.mem_read(SCRATCH, 8)
            stream.write(f'T {seed} {" ".join(map(str, text))} {o.seed}\n')
        for level in range(7):
            o.write(0xc81314, '<I', level)
            for design in (0xff, 0, 1, 2):
                o.texture = 0
                o.call(0x6fde50, 0x5000800, design)
                stream.write(f'D {level} {design} {PLATEBACKS.index(o.texture)}\n')
    identity = {'executable_sha256': EXE_HASH,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Original x86 of 0x6FD7C0, 0x6FD5B0, 0x6FDE50; rand and RpMaterialSetTexture replaced'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

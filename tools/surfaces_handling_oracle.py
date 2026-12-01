"""Shared x86 runner for the reviewed surface and handling executable oracles.

Host file and CRT text parsing are substituted; gameplay instructions are unmodified.
"""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP,
                              UC_X86_REG_ESP, UC_X86_REG_FPCW)

EXE_HASH = '237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059'
REVISION = 'afbc26d70675b9138b740b857ffdcaeaa7c5ca7c'


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def identity(exe, data, output, sources, upstream):
    if upstream:
        rev = subprocess.check_output(['git', '-C', str(upstream), 'rev-parse', 'HEAD'], text=True).strip()
        if rev != REVISION:
            raise ValueError('Review the oracle before changing the upstream revision')
        for name, expected in sources.items():
            if hashlib.sha256((upstream / 'source/game_sa' / name).read_bytes()).hexdigest() != expected:
                raise ValueError(f'Upstream source differs: {name}')
    manifest = {'exe_sha256': hashlib.sha256(exe.read_bytes()).hexdigest(),
                'upstream_revision': REVISION, 'source_sha256': sources,
                'source_hashes_verified': bool(upstream), 'unicorn_version': UNICORN_VERSION,
                'data_sha256': {str(p.name): hashlib.sha256(p.read_bytes()).hexdigest() for p in data},
                'fixture_sha256': hashlib.sha256(output.read_bytes()).hexdigest(),
                'method': 'Original x86 instructions, x87 PC=24; host file and CRT text services'}
    output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf-8')


class Oracle:
    def __init__(self, exe):
        if hashlib.sha256(exe.read_bytes()).hexdigest() != EXE_HASH:
            raise ValueError('Executable differs from reviewed 1.0 US image')
        self.image = Image(exe)
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.uc.mem_map(0x400000, 0x1200000)
        self.uc.mem_map(0x2000000, 0x100000)
        self.uc.mem_map(0x3000000, 0x100000)
        for va, size, raw in self.image.sections:
            self.uc.mem_write(va, self.image.data[raw:raw+size])
        self.uc.mem_write(0x3000000, b'\xd9\x1d\x40\x00\x02\x03')
        self.uc.mem_write(0x3000100, b'\xdd\x05\x80\x00\x02\x03\xc3')
        self.next_token = 0
        self.lines = iter(())
        self.uc.hook_add(UC_HOOK_CODE, self.service, begin=0x536f80, end=0x536f80)
        for address in [0x5387d0, 0x538900, 0x5389d0, 0x8220ad, 0x82244b, 0x82258e, 0x823cee]:
            self.uc.hook_add(UC_HOOK_CODE, self.service, begin=address, end=address)

    def read(self, address, fmt):
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def cstring(self, address):
        return bytes(self.uc.mem_read(address, 4096)).split(b'\0')[0].decode('ascii')

    def call(self, address, *args, this=0):
        self.write(0x20f0000, '<'+'I'*(len(args)+1), 0x3000000, *args)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20f0000)
        self.uc.reg_write(UC_X86_REG_ECX, this)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7f)
        try:
            self.uc.emu_start(address, 0x3000000, count=30000000)
        except Exception as error:
            raise RuntimeError(f'{address:x}: EIP={self.uc.reg_read(UC_X86_REG_EIP):x}') from error
        if self.uc.reg_read(UC_X86_REG_EIP) != 0x3000000:
            raise RuntimeError(f'Instruction limit in {address:x}')
        return self.uc.reg_read(UC_X86_REG_EAX)

    def floating(self, address, *args, this=0):
        self.call(address, *args, this=this)
        self.uc.emu_start(0x3000000, 0x3000006)
        return self.read(0x3020040, '<I')[0]

    def load(self, address, text, this):
        chunks = []
        for line in text.splitlines(keepends=True):
            chunks.extend(line[i:i+511] for i in range(0, len(line), 511))
        self.lines = iter(chunks)
        return self.call(address, this=this)

    def scan(self, source, fmt, targets):
        position = count = output = 0
        for spec in re.finditer(r'%([*]?)([0-9]*)([sdfx])', fmt):
            skip, width, kind = spec.groups()
            tail = source[position:].lstrip()
            position = len(source)-len(tail)
            match = re.match({'s': r'[^\s]+', 'd': r'[+-]?[0-9]+',
                              'x': r'(?:0[xX])?[0-9a-fA-F]+',
                              'f': r'[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?'}[kind], tail)
            if not match:
                break
            token = match[0][:int(width)] if width else match[0]
            position += len(token)
            if skip:
                continue
            target = targets(output)
            if kind == 's':
                self.uc.mem_write(target, token.encode('ascii')+b'\0')
            elif kind == 'f':
                self.write(target, '<f', float(token))
            else:
                self.write(target, '<I', int(token, 16 if kind == 'x' else 10)&0xffffffff)
            count += 1
            output += 1
        return count

    def service(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp+4+4*i, '<I')[0]
        result = 0
        if address == 0x538900:
            result = 1
        elif address == 0x536f80:
            line = next(self.lines, None)
            if line is not None:
                line = ''.join(' ' if c == ',' or ord(c)<32 else c for c in line).lstrip(' ')
                uc.mem_write(0x3010000, line.encode('ascii')+b'\0')
                result = 0x3010000
        elif address == 0x8220ad:
            result = self.scan(self.cstring(arg(0)), self.cstring(arg(1)), lambda i: arg(i+2))
        elif address == 0x82244b:
            current = arg(0) or self.next_token
            delimiters = self.cstring(arg(1))
            if current:
                text = self.cstring(current)
                start = 0
                while start<len(text) and text[start] in delimiters:
                    start += 1
                end = start
                while end<len(text) and text[end] not in delimiters:
                    end += 1
                result = current+start if start<len(text) else 0
                self.next_token = current+end+1 if end<len(text) else 0
                if end<len(text):
                    uc.mem_write(current+end, b'\0')
        elif address == 0x82258e:
            match = re.match(r'\s*[+-]?[0-9]+', self.cstring(arg(0)))
            result = int(match[0])&0xffffffff if match else 0
        elif address == 0x823cee:
            match = re.match(r'\s*[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?', self.cstring(arg(0)))
            self.write(0x3020080, '<d', float(match[0]) if match else 0)
            uc.reg_write(UC_X86_REG_EIP, 0x3000100)
            return
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4)
        uc.reg_write(UC_X86_REG_EIP, ret)

"""Shared pieces of a quick-path executable oracle: gta_sa.exe 1.0 US in Unicorn.

A tools/prepare_<feature>_oracle.py script runs the executable's own instructions over generated
cases and writes a fixture; tests/<feature>_comparison.cpp replays the cases on the port and
compares bit for bit (AGENTS.md, "Porting a feature"). tools/new_oracle.py generates such a pair
on top of this module. Older oracles keep their own copies of these pieces; any script may import
this one instead.

What it gives:
  check_exe(path)       the reviewed 1.0 US image (SHA-256), else ValueError
  ExeOracle(exe)        the image mapped at its addresses, a stack, a data area, and
    .call(address, *args, this=0)      run a function to its return (x87 PC=24, the game's 0x7F);
                                       returns EAX
    .call_float(address, *args, this=0)  the same for a function returning a float in ST0;
                                       returns its bits (an exact uint32, never a Python float)
    .run(start, stop)                  run an instruction range of a longer function
    .service(address, handler, pop=0)  replace a callee (an allocator, a file read) by Python
    .skip(address, length)             step over instructions Unicorn cannot run (push ss/pop ss)
    .read(address, fmt) / .write(address, fmt, *values) / .map(address, size)
  Fixture(path)         writes `<tag> <value>...` lines; floats as their bits (bits())
  oracle_arguments(doc) the usual command line: <gta_sa.exe> <fixture> [--seed N]

The expected values of a fixture come from the executable only, never from the port.
Needs unicorn (pip install unicorn capstone).
"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import struct
from typing import Callable

from exe_disasm import Image
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_EIP,
                               UC_X86_REG_ESP, UC_X86_REG_FPCW)

EXE_HASH = "237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059"
PRECISION_24 = 0x7F   # the x87 control word the game runs with: 24-bit precision, exceptions masked


def check_exe(path: Path | str) -> bytes:
    """The executable's bytes, if it is the reviewed gta_sa.exe 1.0 US."""
    data = Path(path).read_bytes()
    if hashlib.sha256(data).hexdigest() != EXE_HASH:
        raise ValueError(f"{path}: not the reviewed gta_sa.exe 1.0 US (SHA-256 {EXE_HASH[:8]}…)")
    return data


def bits(value: float) -> int:
    """The bits of a float32, as written in fixtures."""
    return struct.unpack("<I", struct.pack("<f", value))[0]


def from_bits(value: int) -> float:
    return struct.unpack("<f", struct.pack("<I", value & 0xFFFFFFFF))[0]


def f32(value: float) -> float:
    """A Python float rounded to float32."""
    return from_bits(bits(value))


def s32(value: int) -> int:
    """An integer wrapped to a signed 32-bit value."""
    return ((value + 0x80000000) & 0xFFFFFFFF) - 0x80000000


class ExeOracle:
    IMAGE, IMAGE_SIZE = 0x400000, 0x1200000   # every section of the 1.0 US image
    DATA, DATA_SIZE = 0x2000000, 0x100000     # synthetic objects of a case
    STACK, STACK_SIZE = 0x3000000, 0x10000
    STOP = 0x3100000                          # the return address of call(); never executed
    FLOAT_OUT = STOP + 0x800

    def __init__(self, exe: Path | str, regions: tuple[tuple[int, int], ...] = (), fs_page: bool = True):
        check_exe(exe)
        self.image = Image(Path(exe))
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        if fs_page:
            # FS is 0 in Unicorn: fs:[0], the SEH chain of C++ constructors and destructors, reads
            # page 0. -1 ends the chain.
            self.uc.mem_map(0, 0x1000)
            self.write(0, "<I", 0xFFFFFFFF)
        self.uc.mem_map(self.IMAGE, self.IMAGE_SIZE)
        for va, size, raw in self.image.sections:
            self.uc.mem_write(va, self.image.data[raw:raw + size])
        self.uc.mem_map(self.DATA, self.DATA_SIZE)
        self.uc.mem_map(self.STACK, self.STACK_SIZE)
        self.uc.mem_map(self.STOP, 0x1000)
        # fstp dword [FLOAT_OUT]: stores ST0 after a float-returning call.
        self.uc.mem_write(self.STOP, b"\xd9\x1d" + struct.pack("<I", self.FLOAT_OUT))
        for address, size in regions:
            self.map(address, size)
        self._services: dict[int, tuple[Callable, int]] = {}

    # Memory -------------------------------------------------------------------------------------

    def map(self, address: int, size: int) -> None:
        self.uc.mem_map(address, (size + 0xFFF) & ~0xFFF)

    def read(self, address: int, fmt: str) -> tuple:
        return struct.unpack(fmt, self.uc.mem_read(address, struct.calcsize(fmt)))

    def write(self, address: int, fmt: str, *values) -> None:
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def zero(self, address: int, size: int) -> None:
        self.uc.mem_write(address, bytes(size))

    # Running ------------------------------------------------------------------------------------

    def call(self, address: int, *args: int, this: int = 0, edx: int = 0, count: int = 1_000_000) -> int:
        """Call a cdecl, stdcall or thiscall (this in ECX) function; its result in EAX."""
        sp = self.STACK + self.STACK_SIZE - 0x100 - 4 * (len(args) + 1)
        self.uc.mem_write(sp, struct.pack("<I", self.STOP)
                          + b"".join(struct.pack("<I", a & 0xFFFFFFFF) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, sp)
        self.uc.reg_write(UC_X86_REG_ECX, this & 0xFFFFFFFF)
        self.uc.reg_write(UC_X86_REG_EDX, edx & 0xFFFFFFFF)
        self.uc.reg_write(UC_X86_REG_EAX, 0)
        self.uc.reg_write(UC_X86_REG_FPCW, PRECISION_24)
        try:
            self.uc.emu_start(address, self.STOP, count=count)
        except Exception as error:
            raise RuntimeError(f"{address:#x} stopped at EIP={self.uc.reg_read(UC_X86_REG_EIP):#x}") from error
        if self.uc.reg_read(UC_X86_REG_EIP) != self.STOP:
            raise RuntimeError(f"{address:#x} did not return within {count} instructions")
        return self.uc.reg_read(UC_X86_REG_EAX)

    def call_float(self, address: int, *args: int, this: int = 0, count: int = 1_000_000) -> int:
        """Call a function that returns a float in ST0; the bits of that float32."""
        self.call(address, *args, this=this, count=count)
        self.uc.emu_start(self.STOP, self.STOP + 6)
        return self.read(self.FLOAT_OUT, "<I")[0]

    def run(self, start: int, stop: int, count: int = 100_000) -> None:
        """Run the instructions from start up to stop (a range of a longer function). Set the
        registers it reads first; the x87 control word is set here."""
        self.uc.reg_write(UC_X86_REG_FPCW, PRECISION_24)
        self.uc.emu_start(start, stop, count=count)
        if self.uc.reg_read(UC_X86_REG_EIP) != stop:
            raise RuntimeError(f"{start:#x} did not reach {stop:#x}")

    def service(self, address: int, handler: Callable[["ExeOracle", Callable[[int], int]], int | None],
                pop: int = 0) -> None:
        """Replace the function at address: handler(oracle, arg) runs instead, where arg(i) reads
        the i-th stack argument, and its result goes to EAX. pop is the bytes of arguments the
        callee removes (stdcall and thiscall with arguments: 4 per argument; cdecl: 0).
        Substitute only host services (allocation, files, rendering), never the logic under test."""
        self._services[address] = (handler, pop)
        self.uc.hook_add(UC_HOOK_CODE, self._service, begin=address, end=address)

    def _service(self, uc, address, size, user) -> None:
        handler, pop = self._services[address]
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = self.read(sp, "<I")
        result = handler(self, lambda index: self.read(sp + 4 + 4 * index, "<I")[0])
        uc.reg_write(UC_X86_REG_EAX, (result or 0) & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def skip(self, address: int, length: int) -> None:
        """Step over length bytes of instructions at address (the copy protection's push ss /
        pop ss pair, which Unicorn cannot execute; say so in the note)."""
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: uc.reg_write(UC_X86_REG_EIP, address + length),
                         begin=address, end=address)


class Fixture:
    """Writes the fixture: one case per line, `<tag> <value> <value>...`, ASCII, LF.

    Integers are written as they are, floats as their float32 bits (bits()), so the comparison
    reads exact values. Lines starting with # are comments the reader skips."""

    def __init__(self, path: Path | str):
        self.path = Path(path)
        self.counts: dict[str, int] = {}
        self._file = None

    def __enter__(self) -> "Fixture":
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self._file = self.path.open("w", encoding="ascii", newline="\n")
        return self

    def emit(self, tag: str, *values: int) -> None:
        if not tag or any(c.isspace() for c in tag):
            raise ValueError(f"bad tag {tag!r}")
        for value in values:
            if not isinstance(value, int):
                raise TypeError(f"{tag}: write {value!r} as an int (floats as bits(value))")
        self._file.write(" ".join([tag, *map(str, values)]) + "\n")
        self.counts[tag] = self.counts.get(tag, 0) + 1

    def comment(self, text: str) -> None:
        self._file.write(f"# {text}\n")

    def __exit__(self, kind, value, traceback) -> None:
        self._file.close()
        if kind is not None:
            self.path.unlink(missing_ok=True)   # a half-written fixture must not pass for a whole one
            return
        print(f"{self.path.name}: " + ", ".join(f"{n} {t}" for t, n in sorted(self.counts.items())))


def oracle_arguments(doc: str | None = None, seed: int = 1) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=(doc or "").split("\n\n")[0])
    parser.add_argument("exe", type=Path, help="gta_sa.exe 1.0 US")
    parser.add_argument("fixture", type=Path, help="the fixture to write (in the build tree)")
    parser.add_argument("--seed", type=int, default=seed)
    return parser.parse_args()

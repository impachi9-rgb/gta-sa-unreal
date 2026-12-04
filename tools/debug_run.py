"""Runs a program under a minimal Win32 debugger and reports its exceptions and exit code.

Usage: python tools/debug_run.py [--all] [--stack N] -- <exe> [arguments...]

For a process that dies in a way its own log does not show (an exit code set by a crash handler,
a fault in a thread nobody logs): every exception the process raises is printed with its code,
address, thread and the module that holds the address, also when that module was unloaded
before (the module is named from the load and unload events). For an access violation, the
faulting thread's stack is scanned for return addresses into known modules (no symbols needed;
look them up in the module's PDB afterwards). DLL loads and unloads after the first exception of
interest are printed too, so the order of events at exit is visible.

--all prints every first-chance exception (C++ throws, thread names are skipped by default).
The debuggee runs at Normal priority; the caller takes the GPU lock (tools/gpu_lock.ps1) when the
program is the game. Windows only (ctypes, kernel32).
"""
from __future__ import annotations

import argparse
import ctypes
import ctypes.wintypes as wt
import glob
import subprocess
import sys
import time

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

DEBUG_ONLY_THIS_PROCESS = 0x2
CREATE_NEW_CONSOLE = 0x10
NORMAL_PRIORITY_CLASS = 0x20
DBG_CONTINUE = 0x00010002
DBG_EXCEPTION_NOT_HANDLED = 0x80010001
INFINITE = 0xFFFFFFFF

EXCEPTION_DEBUG_EVENT = 1
CREATE_THREAD_DEBUG_EVENT = 2
CREATE_PROCESS_DEBUG_EVENT = 3
EXIT_THREAD_DEBUG_EVENT = 4
EXIT_PROCESS_DEBUG_EVENT = 5
LOAD_DLL_DEBUG_EVENT = 6
UNLOAD_DLL_DEBUG_EVENT = 7
OUTPUT_DEBUG_STRING_EVENT = 8

QUIET_CODES = {
    0x406D1388,  # MS_VC_EXCEPTION: thread name
    0xE06D7363,  # C++ throw
    0x40010006, 0x4001000A,  # DBG_PRINTEXCEPTION(_WIDE)
    0x80000003, 0x4000001F,  # breakpoint, WOW64 breakpoint
}


class EXCEPTION_RECORD(ctypes.Structure):
    pass


EXCEPTION_RECORD._fields_ = [
    ("ExceptionCode", wt.DWORD), ("ExceptionFlags", wt.DWORD),
    ("ExceptionRecord", ctypes.c_void_p), ("ExceptionAddress", ctypes.c_void_p),
    ("NumberParameters", wt.DWORD), ("ExceptionInformation", ctypes.c_uint64 * 15)]


class EXCEPTION_DEBUG_INFO(ctypes.Structure):
    _fields_ = [("ExceptionRecord", EXCEPTION_RECORD), ("dwFirstChance", wt.DWORD)]


class CREATE_PROCESS_DEBUG_INFO(ctypes.Structure):
    _fields_ = [("hFile", wt.HANDLE), ("hProcess", wt.HANDLE), ("hThread", wt.HANDLE),
                ("lpBaseOfImage", ctypes.c_void_p), ("dwDebugInfoFileOffset", wt.DWORD),
                ("nDebugInfoSize", wt.DWORD), ("lpThreadLocalBase", ctypes.c_void_p),
                ("lpStartAddress", ctypes.c_void_p), ("lpImageName", ctypes.c_void_p),
                ("fUnicode", wt.WORD)]


class CREATE_THREAD_DEBUG_INFO(ctypes.Structure):
    _fields_ = [("hThread", wt.HANDLE), ("lpThreadLocalBase", ctypes.c_void_p),
                ("lpStartAddress", ctypes.c_void_p)]


class LOAD_DLL_DEBUG_INFO(ctypes.Structure):
    _fields_ = [("hFile", wt.HANDLE), ("lpBaseOfDll", ctypes.c_void_p),
                ("dwDebugInfoFileOffset", wt.DWORD), ("nDebugInfoSize", wt.DWORD),
                ("lpImageName", ctypes.c_void_p), ("fUnicode", wt.WORD)]


class UNLOAD_DLL_DEBUG_INFO(ctypes.Structure):
    _fields_ = [("lpBaseOfDll", ctypes.c_void_p)]


class EXIT_PROCESS_DEBUG_INFO(ctypes.Structure):
    _fields_ = [("dwExitCode", wt.DWORD)]


class OUTPUT_DEBUG_STRING_INFO(ctypes.Structure):
    _fields_ = [("lpDebugStringData", ctypes.c_void_p), ("fUnicode", wt.WORD),
                ("nDebugStringLength", wt.WORD)]


class _U(ctypes.Union):
    _fields_ = [("Exception", EXCEPTION_DEBUG_INFO), ("CreateThread", CREATE_THREAD_DEBUG_INFO),
                ("CreateProcessInfo", CREATE_PROCESS_DEBUG_INFO),
                ("ExitProcess", EXIT_PROCESS_DEBUG_INFO), ("LoadDll", LOAD_DLL_DEBUG_INFO),
                ("UnloadDll", UNLOAD_DLL_DEBUG_INFO), ("DebugString", OUTPUT_DEBUG_STRING_INFO),
                ("pad", ctypes.c_byte * 160)]


class DEBUG_EVENT(ctypes.Structure):
    _fields_ = [("dwDebugEventCode", wt.DWORD), ("dwProcessId", wt.DWORD),
                ("dwThreadId", wt.DWORD), ("u", _U)]


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [("cb", wt.DWORD), ("lpReserved", wt.LPWSTR), ("lpDesktop", wt.LPWSTR),
                ("lpTitle", wt.LPWSTR), ("dwX", wt.DWORD), ("dwY", wt.DWORD),
                ("dwXSize", wt.DWORD), ("dwYSize", wt.DWORD), ("dwXCountChars", wt.DWORD),
                ("dwYCountChars", wt.DWORD), ("dwFillAttribute", wt.DWORD),
                ("dwFlags", wt.DWORD), ("wShowWindow", wt.WORD), ("cbReserved2", wt.WORD),
                ("lpReserved2", ctypes.c_void_p), ("hStdInput", wt.HANDLE),
                ("hStdOutput", wt.HANDLE), ("hStdError", wt.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [("hProcess", wt.HANDLE), ("hThread", wt.HANDLE),
                ("dwProcessId", wt.DWORD), ("dwThreadId", wt.DWORD)]


# x64 CONTEXT: 1232 bytes, 16-byte aligned; only the fields read here are named.
CONTEXT_SIZE = 1232
CONTEXT_FLAGS_OFFSET = 0x30
CONTEXT_FULL = 0x10000B
RSP_OFFSET = 0x98
RIP_OFFSET = 0xF8

kernel32.GetFinalPathNameByHandleW.argtypes = [wt.HANDLE, wt.LPWSTR, wt.DWORD, wt.DWORD]
kernel32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p,
                                       ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
kernel32.GetThreadContext.argtypes = [wt.HANDLE, ctypes.c_void_p]
kernel32.ContinueDebugEvent.argtypes = [wt.DWORD, wt.DWORD, wt.DWORD]
kernel32.WaitForDebugEvent.argtypes = [ctypes.POINTER(DEBUG_EVENT), wt.DWORD]
kernel32.CloseHandle.argtypes = [wt.HANDLE]


def path_of(handle) -> str:
    buf = ctypes.create_unicode_buffer(1024)
    n = kernel32.GetFinalPathNameByHandleW(handle, buf, 1024, 0)
    return buf.value[4:] if n and buf.value.startswith("\\\\?\\") else (buf.value or "?")


def image_size(process, base: int) -> int:
    header = read(process, base, 0x400)
    if not header or header[:2] != b"MZ":
        return 0x1000
    pe = int.from_bytes(header[0x3C:0x40], "little")
    return int.from_bytes(header[pe + 0x50:pe + 0x54], "little")


def read(process, address: int, size: int) -> bytes:
    buf = ctypes.create_string_buffer(size)
    got = ctypes.c_size_t(0)
    if not kernel32.ReadProcessMemory(process, ctypes.c_void_p(address), buf, size,
                                      ctypes.byref(got)):
        return b""
    return buf.raw[:got.value]


class Modules:
    def __init__(self):
        self.loaded: dict[int, tuple[str, int]] = {}
        self.unloaded: list[tuple[int, str, int, float]] = []

    def name(self, address: int) -> str:
        for base, (path, size) in self.loaded.items():
            if base <= address < base + size:
                return f"{path.rsplit(chr(92), 1)[-1]}+0x{address - base:X}"
        for base, path, size, when in reversed(self.unloaded):
            if base <= address < base + size:
                return f"UNLOADED {path.rsplit(chr(92), 1)[-1]}+0x{address - base:X} (unloaded at {when:.3f} s)"
        return "?"


class Symbols:
    """Names an address of the live debuggee from the PDBs beside its modules (dbghelp).

    A dbghelp from Visual Studio is preferred when one is found: the system one may not read
    newer PDBs. Without symbols the name is empty; the module+offset is printed anyway."""
    _instance = None

    def __new__(cls, process):
        if cls._instance is None:
            self = super().__new__(cls)
            self.dll = None
            for path in glob.glob(r"C:/Program Files*/Microsoft Visual Studio/*/*/Common7/IDE/"
                                  r"Extensions/TestPlatform/Extensions/Cpp/x64/dbghelp.dll") + ["dbghelp"]:
                try:
                    self.dll = ctypes.WinDLL(path)
                    break
                except OSError:
                    continue
            self.process = process
            self.dll.SymSetOptions(0x2 | 0x10)  # SYMOPT_UNDNAME | SYMOPT_LOAD_LINES
            self.dll.SymInitializeW.argtypes = [wt.HANDLE, wt.LPCWSTR, wt.BOOL]
            self.ok = bool(self.dll.SymInitializeW(process, None, True))
            cls._instance = self
        return cls._instance

    def name(self, address: int) -> str:
        if not self.ok:
            return ""
        class SYMBOL_INFOW(ctypes.Structure):
            _fields_ = [("SizeOfStruct", wt.ULONG), ("TypeIndex", wt.ULONG),
                        ("Reserved", ctypes.c_uint64 * 2), ("Index", wt.ULONG), ("Size", wt.ULONG),
                        ("ModBase", ctypes.c_uint64), ("Flags", wt.ULONG), ("Value", ctypes.c_uint64),
                        ("Address", ctypes.c_uint64), ("Register", wt.ULONG), ("Scope", wt.ULONG),
                        ("Tag", wt.ULONG), ("NameLen", wt.ULONG), ("MaxNameLen", wt.ULONG),
                        ("Name", ctypes.c_wchar * 512)]
        info = SYMBOL_INFOW()
        info.SizeOfStruct = 88
        info.MaxNameLen = 500
        displacement = ctypes.c_uint64()
        if not self.dll.SymFromAddrW(wt.HANDLE(self.process), ctypes.c_uint64(address),
                                     ctypes.byref(displacement), ctypes.byref(info)):
            return ""
        return f"{info.Name}+0x{displacement.value:X}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--all", action="store_true", help="print every first-chance exception")
    parser.add_argument("--stack", type=int, default=24, help="return addresses to list")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = [c for c in args.command if c != "--"] if args.command[:1] == ["--"] else args.command
    if not command:
        parser.error("no program given")

    si = STARTUPINFOW()
    si.cb = ctypes.sizeof(si)
    pi = PROCESS_INFORMATION()
    line = subprocess.list2cmdline(command)
    if not kernel32.CreateProcessW(None, ctypes.create_unicode_buffer(line), None, None, False,
                                   DEBUG_ONLY_THIS_PROCESS | NORMAL_PRIORITY_CLASS, None, None,
                                   ctypes.byref(si), ctypes.byref(pi)):
        print(f"CreateProcess failed: {ctypes.get_last_error()}")
        return 2
    start = time.monotonic()
    process = pi.hProcess
    threads: dict[int, int] = {pi.dwThreadId: pi.hThread}
    modules = Modules()
    interesting = False
    event = DEBUG_EVENT()
    exit_code = None
    while exit_code is None:
        if not kernel32.WaitForDebugEvent(ctypes.byref(event), INFINITE):
            print(f"WaitForDebugEvent failed: {ctypes.get_last_error()}")
            return 2
        now = time.monotonic() - start
        status = DBG_CONTINUE
        code = event.dwDebugEventCode
        if code == CREATE_PROCESS_DEBUG_EVENT:
            info = event.u.CreateProcessInfo
            base = info.lpBaseOfImage or 0
            modules.loaded[base] = (path_of(info.hFile), image_size(process, base))
            threads[event.dwThreadId] = info.hThread
            if info.hFile:
                kernel32.CloseHandle(info.hFile)
        elif code == CREATE_THREAD_DEBUG_EVENT:
            threads[event.dwThreadId] = event.u.CreateThread.hThread
        elif code == EXIT_THREAD_DEBUG_EVENT:
            threads.pop(event.dwThreadId, None)
        elif code == LOAD_DLL_DEBUG_EVENT:
            info = event.u.LoadDll
            base = info.lpBaseOfDll or 0
            path = path_of(info.hFile)
            modules.loaded[base] = (path, image_size(process, base))
            if info.hFile:
                kernel32.CloseHandle(info.hFile)
            if interesting:
                print(f"{now:9.3f} load   {path} at 0x{base:X}")
        elif code == UNLOAD_DLL_DEBUG_EVENT:
            base = event.u.UnloadDll.lpBaseOfDll or 0
            path, size = modules.loaded.pop(base, ("?", 0x1000))
            modules.unloaded.append((base, path, size, now))
            print(f"{now:9.3f} unload {path} at 0x{base:X} (thread {event.dwThreadId})")
        elif code == EXCEPTION_DEBUG_EVENT:
            record = event.u.Exception.ExceptionRecord
            first = event.u.Exception.dwFirstChance
            exc = record.ExceptionCode
            address = record.ExceptionAddress or 0
            if exc not in QUIET_CODES or args.all:
                interesting = True
                detail = ""
                if exc == 0xC0000005 and record.NumberParameters >= 2:
                    kind = {0: "read", 1: "write", 8: "execute"}.get(record.ExceptionInformation[0], "?")
                    detail = f" ({kind} of 0x{record.ExceptionInformation[1]:X})"
                print(f"{now:9.3f} exception 0x{exc:08X}{detail} at 0x{address:X} "
                      f"[{modules.name(address)}] thread {event.dwThreadId} "
                      f"{'first' if first else 'SECOND'} chance")
                handle = threads.get(event.dwThreadId)
                if handle and exc == 0xC0000005:
                    raw = ctypes.create_string_buffer(CONTEXT_SIZE + 16)
                    aligned = (ctypes.addressof(raw) + 15) & ~15
                    ctypes.c_uint32.from_address(aligned + CONTEXT_FLAGS_OFFSET).value = CONTEXT_FULL
                    if not kernel32.GetThreadContext(handle, ctypes.c_void_p(aligned)):
                        print(f"            GetThreadContext failed: {ctypes.get_last_error()}")
                    else:
                        symbols = Symbols(process)
                        rip = ctypes.c_uint64.from_address(aligned + RIP_OFFSET).value
                        print(f"            rip 0x{rip:X} {symbols.name(rip)}")
                        rsp = ctypes.c_uint64.from_address(aligned + RSP_OFFSET).value
                        stack = b""
                        while len(stack) < 0x8000:  # page by page: the stack may end sooner
                            chunk = read(process, rsp + len(stack), 0x1000 - (rsp + len(stack)) % 0x1000)
                            if not chunk:
                                break
                            stack += chunk
                        listed = 0
                        for i in range(0, len(stack) - 7, 8):
                            value = int.from_bytes(stack[i:i + 8], "little")
                            where = modules.name(value)
                            if where != "?" and not where.startswith("UNLOADED") and listed < args.stack:
                                print(f"            rsp+0x{i:04X}: [{where}] {symbols.name(value)}")
                                listed += 1
                            elif where.startswith("UNLOADED") and listed < args.stack:
                                print(f"            rsp+0x{i:04X}: [{where}]")
                                listed += 1
            if exc in (0x80000003, 0x4000001F) or (exc in QUIET_CODES and first):
                status = DBG_CONTINUE if exc in (0x80000003, 0x4000001F, 0x406D1388) else DBG_EXCEPTION_NOT_HANDLED
            elif first:
                status = DBG_EXCEPTION_NOT_HANDLED
            else:
                status = DBG_EXCEPTION_NOT_HANDLED
        elif code == EXIT_PROCESS_DEBUG_EVENT:
            exit_code = event.u.ExitProcess.dwExitCode
            print(f"{now:9.3f} exit code {exit_code} (0x{exit_code:X})")
        kernel32.ContinueDebugEvent(event.dwProcessId, event.dwThreadId, status)
    return 0


if __name__ == "__main__":
    sys.exit(main())

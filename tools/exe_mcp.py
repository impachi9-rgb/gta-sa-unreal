"""MCP server that answers questions about gta_sa.exe 1.0 US from a Ghidra analysis.

The executable is the source of truth of this project; this server lets an agent read it
without hand-computing file offsets: decompile a function, list who calls it, read a constant.
Names come from gtasa-pc-matching first (data/compact-to-us.txt, tools/compact_map.py; ADR 0181)
and from gta-reversed (tools/exe_names.py); `matching_source` prints a function's
gtasa-pc-matching source. Names are a map; the executable stays the reference for behaviour.

One-time preparation (about ten minutes, writes the Ghidra project beside Ghidra):
    python tools/exe_names.py <gta-reversed>
    <venv>/python tools/exe_mcp.py --analyse
Serving (stdio, started by Claude Code through .mcp.json; any Python hands over to the venv
SA_TOOLS_DIR/exe-mcp-venv):
    python tools/exe_mcp.py
One-off query without MCP:
    <venv>/python tools/exe_mcp.py --call decompile 0x540390

Paths come from the environment or ~/.sa-unreal/paths.json (tools/sa_paths.py):
    SA_TOOLS_DIR        Ghidra, the JDK, the exe-mcp venv and the name index
    SA_EXE              the executable (read only; default SA_GAME_DIR/gta_sa.exe)
    SA_GHIDRA_DIR       the Ghidra installation
    SA_GHIDRA_PROJECT   the directory that holds the analysed project
    JAVA_HOME           a JDK 25 (Ghidra 12.2 refuses anything older)

A Ghidra project can be open in one process only, and every agent session starts its own
server, so a server works on a private copy of the analysed project and removes it on exit.
Ghidra starts on the first tool call, not when the server starts.
"""
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile

from sa_paths import sa_path
import compact_map

TOOLS = sa_path("SA_TOOLS_DIR")

# .mcp.json starts this file with whichever `python` is on PATH; the server itself needs the
# venv that has pyghidra (SA_TOOLS_DIR/exe-mcp-venv), so hand over to it with the same stdio.
if __name__ == "__main__":
    import importlib.util
    if importlib.util.find_spec("pyghidra") is None:
        _venv = TOOLS / "exe-mcp-venv" / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        if _venv.exists() and Path(sys.executable).resolve() != _venv.resolve():
            import subprocess
            sys.exit(subprocess.call([str(_venv), str(Path(__file__).resolve()), *sys.argv[1:]]))

EXE = sa_path("SA_EXE")
GHIDRA = Path(os.environ.get("SA_GHIDRA_DIR", TOOLS / "ghidra_12.2_PUBLIC"))
PROJECT_DIR = Path(os.environ.get("SA_GHIDRA_PROJECT", TOOLS / "ghidra-projects"))
PROJECT_NAME = "gta_sa"
PROGRAM_PATH = "/gta_sa.exe"
NAMES = TOOLS / "exe-names.json"
DEFAULT_JAVA = next(iter(sorted(TOOLS.glob("jdk-25*"), reverse=True)), TOOLS / "jdk-25")

_state = {}


def _start_ghidra():
    if "JAVA_HOME" not in os.environ and DEFAULT_JAVA.exists():
        os.environ["JAVA_HOME"] = str(DEFAULT_JAVA)
    if "JAVA_HOME" in os.environ:
        # pyghidra asks whichever `java` is first on PATH where the JDK is; an old system Java
        # there cannot run Ghidra's LaunchSupport.
        os.environ["PATH"] = str(Path(os.environ["JAVA_HOME"]) / "bin") + os.pathsep + os.environ["PATH"]
    import pyghidra
    if not pyghidra.started():
        pyghidra.start(install_dir=GHIDRA)
    return pyghidra


def _names() -> dict:
    if "names" not in _state:
        _state["names"] = (
            {int(a): e for a, e in json.loads(NAMES.read_text(encoding="utf-8")).items()} if NAMES.exists() else {}
        )
    return _state["names"]


def analyse() -> int:
    """Imports the executable, applies the gta-reversed names and runs Ghidra's analysis."""
    pyghidra = _start_ghidra()
    from ghidra.program.model.symbol import SourceType
    from ghidra.app.cmd.disassemble import DisassembleCommand
    from ghidra.app.cmd.function import CreateFunctionCmd
    from ghidra.app.util import NamespaceUtils
    from ghidra.util.task import TaskMonitor

    PROJECT_DIR.mkdir(parents=True, exist_ok=True)
    for stale in (PROJECT_DIR / f"{PROJECT_NAME}.gpr", PROJECT_DIR / f"{PROJECT_NAME}.rep"):
        if stale.is_dir():
            shutil.rmtree(stale)
        elif stale.exists():
            stale.unlink()
    project = pyghidra.open_project(str(PROJECT_DIR), PROJECT_NAME, create=True)
    try:
        with pyghidra.program_loader().project(project).source(str(EXE)).name("gta_sa.exe").load() as results:
            program = results.getPrimaryDomainObject()
            space = program.getAddressFactory().getDefaultAddressSpace()
            memory = program.getMemory()
            named = labelled = failed = 0
            with pyghidra.transaction(program, "gta-reversed names"):
                for value, entry in sorted(_names().items()):
                    address = space.getAddress(value)
                    block = memory.getBlock(address)
                    if block is None:
                        failed += 1
                        continue
                    *scope, leaf = entry["name"].split("::")
                    leaf = leaf.replace("~", "destructor_")
                    try:
                        namespace = program.getGlobalNamespace()
                        if scope:
                            namespace = NamespaceUtils.createNamespaceHierarchy(
                                "::".join(scope), None, program, SourceType.IMPORTED)
                        if block.isExecute():
                            DisassembleCommand(address, None, True).applyTo(program, TaskMonitor.DUMMY)
                            CreateFunctionCmd(address).applyTo(program, TaskMonitor.DUMMY)
                            function = program.getFunctionManager().getFunctionAt(address)
                            if function is not None:
                                function.setParentNamespace(namespace)
                                function.setName(leaf, SourceType.IMPORTED)
                                named += 1
                                continue
                        program.getSymbolTable().createLabel(address, leaf, namespace, SourceType.IMPORTED)
                        labelled += 1
                    except Exception as error:  # a clashing or invalid name must not stop the import
                        failed += 1
                        print(f"0x{value:X} {entry['name']}: {error}", file=sys.stderr)
            print(f"names: {named} functions, {labelled} labels, {failed} not applied", file=sys.stderr)
            pyghidra.analyze(program)
            print(f"functions after analysis: {program.getFunctionManager().getFunctionCount()}", file=sys.stderr)
            results.save(TaskMonitor.DUMMY)
            _export_functions(program)
    finally:
        project.close()
    return 0


def mend_split_functions(program) -> int:
    """Joins functions that the executable's relocated fragments made Ghidra cut apart.

    This build of gta_sa.exe keeps a few instructions of many functions in gaps elsewhere in
    .text: the function jumps out to the fragment and the fragment jumps back (for example
    CCamera::StartTransition at 0x51520A -> 0x40479B -> 0x51520F). Ghidra takes each jump for a
    tail call and makes the fragment and the remainder functions of their own, which leaves the
    real function a stub. A function is a fragment when nothing calls it, gta-reversed does not
    name it and every reference to it is a JMP from one other function; it is removed, the jump
    becomes an ordinary jump again and the owner's body is recomputed.
    """
    from ghidra.app.cmd.function import CreateFunctionCmd
    from ghidra.program.model.listing import FlowOverride
    from ghidra.util.task import TaskMonitor
    functions = program.getFunctionManager()
    references = program.getReferenceManager()
    listing = program.getListing()
    names = _names()
    mended = 0
    changed = True
    while changed:
        changed = False
        for function in list(functions.getFunctions(True)):
            entry = function.getEntryPoint()
            if functions.getFunctionAt(entry) is None:
                continue  # removed earlier in this pass
            if entry.getOffset() in names or function.isThunk() or function.isExternal():
                continue
            jumps, owners, fragment = [], set(), True
            for reference in references.getReferencesTo(entry):
                instruction = listing.getInstructionAt(reference.getFromAddress())
                owner = functions.getFunctionContaining(reference.getFromAddress())
                if instruction is None or str(instruction.getMnemonicString()) != "JMP" or owner is None or owner.getEntryPoint() == entry:
                    fragment = False
                    break
                jumps.append(instruction)
                owners.add(owner.getEntryPoint())
            if not fragment or not jumps or len(owners) != 1:
                continue
            functions.removeFunction(entry)
            for instruction in jumps:
                instruction.setFlowOverride(FlowOverride.NONE)
            owner = next(iter(owners))
            try:
                CreateFunctionCmd.fixupFunctionBody(program, functions.getFunctionAt(owner), TaskMonitor.DUMMY)
            except Exception as error:
                print(f"0x{owner.getOffset():X}: body not recomputed: {error}", file=sys.stderr)
            mended += 1
            changed = True
    return mended


def _export_functions(program):
    """Writes every function's first and last address for tools/port_coverage.py."""
    ranges = []
    for function in program.getFunctionManager().getFunctions(True):
        body = function.getBody()
        ranges.append([function.getEntryPoint().getOffset(), body.getMaxAddress().getOffset()])
    (TOOLS / "exe-functions.json").write_text(json.dumps(ranges), encoding="utf-8")


def apply_types(pdb_path: Path) -> int:
    """Loads the structure layouts of tools/exe_types.py's PDB into the analysed project.

    Only data types are taken from the PDB. A gta-reversed namespace that has a structure of the
    same name becomes a class, which is what makes the decompiler type `this` in its methods.
    """
    pyghidra = _start_ghidra()
    from java.io import File
    from ghidra.app.util import NamespaceUtils
    from ghidra.app.util.bin.format.pdb2.pdbreader import PdbParser, PdbReaderOptions
    from ghidra.app.util.importer import MessageLog
    from ghidra.app.util.pdb.pdbapplicator import DefaultPdbApplicator, PdbApplicatorControl, PdbApplicatorOptions
    from ghidra.program.model.data import Structure
    from ghidra.program.model.listing import GhidraClass
    from ghidra.util.task import TaskMonitor

    project = pyghidra.open_project(str(PROJECT_DIR), PROJECT_NAME)
    program, consumer = pyghidra.consume_program(project, PROGRAM_PATH)
    try:
        manager = program.getDataTypeManager()
        log = MessageLog()
        with pyghidra.transaction(program, "relocated fragments"):
            print(f"fragments joined to their functions: {mend_split_functions(program)}", file=sys.stderr)
        with pyghidra.transaction(program, "plugin-sdk layouts"):
            pdb = PdbParser.parse(File(str(pdb_path)), PdbReaderOptions(), TaskMonitor.DUMMY)
            try:
                pdb.deserialize()
                options = PdbApplicatorOptions()
                options.setProcessingControl(PdbApplicatorControl.DATA_TYPES_ONLY)
                DefaultPdbApplicator(pdb, program, manager, program.getImageBase(), options, TaskMonitor.DUMMY, log).applyNoAnalysisState()
            finally:
                pdb.close()
            structures = set()
            for data_type in manager.getAllDataTypes():
                if isinstance(data_type, Structure) and not data_type.isNotYetDefined():
                    structures.add(str(data_type.getName()))
            classes = 0
            for name in sorted(structures):
                namespace = program.getSymbolTable().getNamespace(name, program.getGlobalNamespace())
                if namespace is not None and not isinstance(namespace, GhidraClass):
                    NamespaceUtils.convertNamespaceToClass(namespace)
                    classes += 1
            methods = 0
            for function in program.getFunctionManager().getFunctions(True):
                if (isinstance(function.getParentNamespace(), GhidraClass)
                        and str(function.getCallingConventionName()) == "unknown"
                        and _reads_this(program, function)):
                    function.setCallingConvention("__thiscall")
                    methods += 1
        print(f"structures: {len(structures)}, namespaces made classes: {classes}, "
              f"methods given a typed this: {methods}", file=sys.stderr)
        program.save("plugin-sdk layouts", TaskMonitor.DUMMY)
        _export_functions(program)
    finally:
        program.release(consumer)
        project.close()
    return 0


def _reads_this(program, function) -> bool:
    """Whether a function uses ECX before setting it, which is how a member function starts.

    gta-reversed's hook list does not say which functions are static. `PUSH ECX` does not count:
    the compiler uses it to reserve four bytes of stack.
    """
    family = {"ECX", "CX", "CL", "CH"}
    instruction = program.getListing().getInstructionAt(function.getEntryPoint())
    for _ in range(48):
        if instruction is None:
            return False
        reads = {str(item) for item in instruction.getInputObjects()} & family
        if reads and not (str(instruction.getMnemonicString()) == "PUSH" and str(instruction.getDefaultOperandRepresentation(0)) == "ECX"):
            return True
        if {str(item) for item in instruction.getResultObjects()} & family:
            return False
        if not instruction.getFlowType().isFallthrough():
            return False
        instruction = instruction.getNext()
    return False


def _program():
    """The analysed program, opened from this process's private copy of the project."""
    if "program" in _state:
        return _state["program"]
    if not (PROJECT_DIR / f"{PROJECT_NAME}.gpr").exists():
        raise RuntimeError(f"no analysed project in {PROJECT_DIR}; run tools/exe_mcp.py --analyse first")
    pyghidra = _start_ghidra()
    _remove_stale_copies()
    private = Path(tempfile.mkdtemp(prefix=f"sa-exe-mcp-{os.getpid()}-"))
    shutil.copy2(PROJECT_DIR / f"{PROJECT_NAME}.gpr", private / f"{PROJECT_NAME}.gpr")
    shutil.copytree(PROJECT_DIR / f"{PROJECT_NAME}.rep", private / f"{PROJECT_NAME}.rep",
                    ignore=shutil.ignore_patterns("*.lock", "*.lock~"))
    project = pyghidra.open_project(str(private), PROJECT_NAME)
    program, consumer = pyghidra.consume_program(project, PROGRAM_PATH)

    def close():
        try:
            program.release(consumer)
            project.close()
        finally:
            shutil.rmtree(private, ignore_errors=True)

    _state["close"] = close
    _state["program"] = program
    return program


def _remove_stale_copies():
    """Removes the private copies of servers that were killed before they could clean up."""
    import ctypes
    for copy in Path(tempfile.gettempdir()).glob("sa-exe-mcp-*-*"):
        try:
            owner = int(copy.name.split("-")[3])
        except (IndexError, ValueError):
            continue
        handle = ctypes.windll.kernel32.OpenProcess(0x1000, False, owner) if os.name == "nt" else None
        if handle:
            ctypes.windll.kernel32.CloseHandle(handle)
            continue  # the owner is alive
        if os.name == "nt":
            shutil.rmtree(copy, ignore_errors=True)


def _finish(code: int):
    """Closes the project and ends the process; the JVM's threads would otherwise keep it alive."""
    try:
        if "close" in _state:
            _state["close"]()
    finally:
        sys.stdout.flush()
        sys.stderr.flush()
        os._exit(code)


def _address(text):
    """Accepts 0x540390, 540390 (hexadecimal) or a name such as CPad::MeleeAttackJustDown."""
    program = _program()
    text = str(text).strip()
    try:
        value = int(text, 16)
    except ValueError:
        wanted = text.lower()
        # gtasa-pc-matching's names first (ADR 0181), then gta-reversed's
        exact = [e.us for e in compact_map.find(text, data=False) if e.name.lower() == wanted]
        exact += [a for a, e in _names().items() if e["name"].lower() == wanted]
        if not exact:
            partial = [f"0x{e.us:X} {e.name}" for e in compact_map.find(text, data=False)][:20]
            partial += [f"0x{a:X} {e['name']}" for a, e in _names().items() if wanted in e["name"].lower()][:20]
            raise ValueError(f"no function named {text!r}" + (": did you mean\n" + "\n".join(partial) if partial else ""))
        value = exact[0]
    return program.getAddressFactory().getDefaultAddressSpace().getAddress(value)


def _describe(function) -> str:
    value = function.getEntryPoint().getOffset()
    entry = _names().get(value)
    matching = compact_map.functions().get(value) or compact_map.containing(value)
    if matching and value not in (matching.us, matching.body):
        matching = None
    names = []
    if matching:
        moved = f", code in .HOODLUM at 0x{matching.body:X}" if matching.body else ""
        names.append(f"  [gtasa-pc-matching {matching.unit}{moved}]")
    if entry:
        names.append(f"  [gta-reversed {entry['file']}:{entry['line']}]")
    # The index is rebuilt daily from gta-reversed; the names inside the Ghidra project are those
    # of the day it was analysed.
    name = matching.name if matching else entry["name"] if entry else function.getName(True)
    shown = matching.us if matching else value
    return f"0x{shown:X} {name}{''.join(names)}"


def _function(text):
    address = _address(text)
    # The crack moved 500 functions into .HOODLUM and left a jmp at the entry: read the code.
    manager = _program().getFunctionManager()
    moved = compact_map.functions().get(address.getOffset())
    if moved and moved.body and manager.getFunctionContaining(address.getNewAddress(moved.body)) is not None:
        address = address.getNewAddress(moved.body)
    function = manager.getFunctionContaining(address)
    if function is None:
        hint = (f"; its code is at 0x{moved.body:X} in .HOODLUM, which the analysis has no function for: "
                f"disassemble 0x{moved.body:X}, or read matching_source") if moved and moved.body else ""
        raise ValueError(f"no function at 0x{address.getOffset():X}{hint}")
    return function


def decompile(function: str) -> str:
    """Decompiles the function that contains an address (hexadecimal) or has a gtasa-pc-matching
    or gta-reversed name. Read its gtasa-pc-matching source first (matching_source).

    The C text is Ghidra's reading of the machine code: use it to see structure, then confirm
    float widths, rounding and operation order with `disassemble` before porting.
    """
    target = _function(function)  # starts Ghidra, which makes its packages importable
    from ghidra.app.decompiler import DecompInterface
    from ghidra.util.task import TaskMonitor
    if "decompiler" not in _state:
        interface = DecompInterface()
        interface.openProgram(_program())
        _state["decompiler"] = interface
    result = _state["decompiler"].decompileFunction(target, 120, TaskMonitor.DUMMY)
    if not result.decompileCompleted():
        return f"{_describe(target)}\ndecompilation failed: {result.getErrorMessage()}"
    text = "\n".join(line for line in str(result.getDecompiledFunction().getC()).splitlines() if line.strip())
    return f"// {_describe(target)}\n{text}"


def disassemble(address: str, instructions: int = 60) -> str:
    """Lists instructions from an address or name. Call targets and data references are named."""
    program = _program()
    start = _address(address)
    listing = program.getListing()
    functions = program.getFunctionManager()
    lines = []
    instruction = listing.getInstructionAt(start) or listing.getInstructionAfter(start)
    while instruction is not None and len(lines) < max(1, min(int(instructions), 400)):
        note = ""
        for reference in instruction.getReferencesFrom():
            target = reference.getToAddress()
            callee = functions.getFunctionAt(target)
            if callee is not None:
                note = f"  ; {callee.getName(True)}"
            elif reference.getReferenceType().isData():
                symbol = program.getSymbolTable().getPrimarySymbol(target)
                if symbol is not None:
                    note = f"  ; {symbol.getName(True)}"
        lines.append(f"{instruction.getAddress().getOffset():08X}  {instruction}{note}")
        instruction = instruction.getNext()
    return "\n".join(lines)


def xrefs_to(address: str, limit: int = 200) -> str:
    """Lists the references to an address or name: who calls a function, who reads a global."""
    program = _program()
    target = _address(address)
    functions = program.getFunctionManager()
    lines = []
    for reference in program.getReferenceManager().getReferencesTo(target):
        source = reference.getFromAddress()
        owner = functions.getFunctionContaining(source)
        where = _describe(owner) if owner is not None else "(no function)"
        lines.append(f"{source.getOffset():08X}  {reference.getReferenceType()}  in {where}")
        if len(lines) >= limit:
            lines.append(f"... more than {limit}")
            break
    return "\n".join(lines) or "no references"


def calls_from(function: str) -> str:
    """Lists the functions a function calls, in address order of the call sites."""
    program = _program()
    target = _function(function)
    functions = program.getFunctionManager()
    lines = [f"// {_describe(target)}"]
    for instruction in program.getListing().getInstructions(target.getBody(), True):
        if not instruction.getFlowType().isCall():
            continue
        callees = [functions.getFunctionAt(r.getToAddress()) for r in instruction.getReferencesFrom()]
        names = ", ".join(_describe(c) for c in callees if c is not None) or "(computed)"
        lines.append(f"{instruction.getAddress().getOffset():08X}  {names}")
    return "\n".join(lines)


def read_data(address: str, count: int = 1, kind: str = "u32") -> str:
    """Reads initialised data from the image: kind is u8, i8, u16, i16, u32, i32, f32, f64 or str.

    Values are the file's, before any code has run; a global a function writes at start-up is
    whatever the image holds, not its run-time value.
    """
    import struct
    import jpype
    formats = {"u8": "B", "i8": "b", "u16": "H", "i16": "h", "u32": "I", "i32": "i", "f32": "f", "f64": "d"}
    program = _program()
    start = _address(address)
    memory = program.getMemory()
    if kind == "str":
        buffer = jpype.JArray(jpype.JByte)(max(1, min(int(count), 16)) * 256)
        got = memory.getBytes(start, buffer)
        raw = bytes(b & 0xFF for b in buffer[:got])
        return raw.split(b"\0", 1)[0].decode("latin-1")
    if kind not in formats:
        raise ValueError(f"kind must be one of {', '.join(formats)} or str")
    size = struct.calcsize(formats[kind])
    count = max(1, min(int(count), 1024))
    buffer = jpype.JArray(jpype.JByte)(size * count)
    memory.getBytes(start, buffer)
    raw = bytes(b & 0xFF for b in buffer)
    values = struct.unpack(f"<{count}{formats[kind]}", raw)
    lines = []
    for index, value in enumerate(values):
        chunk = raw[index * size:(index + 1) * size]
        shown = repr(value) if kind.startswith("f") else f"{value} (0x{int.from_bytes(chunk, 'little'):X})"
        lines.append(f"{start.getOffset() + index * size:08X}  {shown}  bytes {chunk.hex()}")
    return "\n".join(lines)


def matching_source(function: str) -> str:
    """Prints the gtasa-pc-matching source (ADR 0181: the first source of every port, C++ that
    compiles back into the exe byte for byte) of the function or variable at a 1.0 US address
    (hexadecimal) or with a name, with the comment block above it. Needs no Ghidra."""
    import contextlib
    import io
    import matching_source as source
    text = str(function).strip()
    out = io.StringIO()
    saved = sys.argv
    try:
        sys.argv = ["matching_source.py", text]
        with contextlib.redirect_stdout(out):
            source.main()
    except SystemExit:
        pass
    finally:
        sys.argv = saved
    return out.getvalue().rstrip() or f"nothing for {text!r}"


def find_name(text: str, limit: int = 60) -> str:
    """Finds functions and variables by part of a gtasa-pc-matching or gta-reversed name, or names
    the function at an address."""
    text = str(text).strip()
    try:
        return _describe(_function(text)) if text.lower().startswith("0x") else _find(text, limit)
    except ValueError as error:
        return str(error)


def _find(text: str, limit: int) -> str:
    wanted = text.lower()
    found = [e.describe() for e in compact_map.find(text)]
    found += [f"0x{a:X}  {e['name']}  [gta-reversed {e['file']}:{e['line']}]"
              for a, e in sorted(_names().items()) if wanted in e["name"].lower()]
    extra = f"\n... {len(found) - limit} more" if len(found) > limit else ""
    return "\n".join(found[:limit]) + extra if found else f"nothing named like {text!r}"


def find_string(text: str, limit: int = 40) -> str:
    """Finds strings in the image that contain a text and lists the functions that use them."""
    program = _program()
    functions = program.getFunctionManager()
    references = program.getReferenceManager()
    wanted = text.lower()
    lines = []
    for data in program.getListing().getDefinedData(True):
        if not data.hasStringValue():
            continue
        value = str(data.getValue())
        if wanted not in value.lower():
            continue
        users = []
        for reference in references.getReferencesTo(data.getAddress()):
            owner = functions.getFunctionContaining(reference.getFromAddress())
            users.append(_describe(owner) if owner is not None else f"0x{reference.getFromAddress().getOffset():X}")
        lines.append(f"{data.getAddress().getOffset():08X}  {value!r}\n    " + ("\n    ".join(sorted(set(users))) or "no references"))
        if len(lines) >= limit:
            break
    return "\n".join(lines) or f"no string contains {text!r}"


def port_status(function: str) -> str:
    """Says where the port cites a function and each function it calls, or that nothing does.

    Use it before porting to see which callees already exist in Source/SaGameCore and which the
    brief or the note has to list as not ported. A citation is an address written in the port's
    source; see tools/port_coverage.py.
    """
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import port_coverage
    program = _program()
    target = _function(function)
    _, cited = port_coverage.citations()
    functions = program.getFunctionManager()

    def status(entry):
        places = cited.get(entry.getEntryPoint().getOffset())
        return f"{_describe(entry)}\n      " + (", ".join(places[:4]) if places else "NOT CITED")

    lines = [status(target), "calls:"]
    seen = set()
    for instruction in program.getListing().getInstructions(target.getBody(), True):
        if not instruction.getFlowType().isCall():
            continue
        for reference in instruction.getReferencesFrom():
            callee = functions.getFunctionAt(reference.getToAddress())
            if callee is not None and callee.getEntryPoint() not in seen:
                seen.add(callee.getEntryPoint())
                lines.append("  " + status(callee))
    return "\n".join(lines)


TOOL_FUNCTIONS = (decompile, disassemble, xrefs_to, calls_from, read_data, find_name, find_string, port_status,
                  matching_source)


def serve() -> int:
    from mcp.server.mcpserver import MCPServer
    server = MCPServer(
        "sa-exe",
        instructions=(
            "Reads gta_sa.exe 1.0 US through a Ghidra analysis. Addresses are hexadecimal virtual "
            "addresses; names are gtasa-pc-matching's (the byte-matching decompilation, the first "
            "source of every port, ADR 0181) and gta-reversed's. matching_source prints a "
            "function's gtasa-pc-matching C++ and needs no Ghidra. The first Ghidra call starts "
            "Ghidra and takes about half a minute."),
    )
    for function in TOOL_FUNCTIONS:
        server.tool()(function)
    server.run("stdio")
    return 0


def main() -> int:
    arguments = sys.argv[1:]
    if arguments[:1] == ["--analyse"]:
        return analyse()
    if arguments[:1] == ["--types"]:
        code = apply_types(Path(arguments[1]) if len(arguments) > 1 else TOOLS / "exe-types" / "layouts.pdb")
        sys.stderr.flush()
        os._exit(code)
    if arguments[:1] == ["--call"]:
        table = {function.__name__: function for function in TOOL_FUNCTIONS}
        converted = [int(a) if a.isdigit() and len(a) < 5 else a for a in arguments[2:]]
        code = 0
        try:
            print(table[arguments[1]](*converted))
        except Exception as error:
            print(f"error: {error}", file=sys.stderr)
            code = 1
        _finish(code)
    try:
        serve()
    finally:
        _finish(0)


if __name__ == "__main__":
    sys.exit(main())

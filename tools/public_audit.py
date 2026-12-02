"""Finds what must not be in a public repository: personal data, files derived from the
original game, secrets and third-party code (docs/plan-public-launch.ru.md, stage 1).

    python tools/public_audit.py                 the working tree (tracked files), as --tree
    python tools/public_audit.py --tree          the same
    python tools/public_audit.py --history       every blob and commit reachable from any ref
    python tools/public_audit.py --tree --history
    options: --category personal,secret,...   only these categories
             --summary                        counts per category and file instead of every line
             --json FILE                      also write the findings as JSON

Categories:
  personal       author/committer e-mails that are not a noreply address, user profile paths
                 (a drive's Users folder, /home/<name>), other absolute local paths (drive
                 letter paths outside Program Files/Windows), e-mail addresses in text, and the
                 login name and git e-mail of whoever runs the audit (read at run time, never
                 stored here)
  original-media images, video, audio and game asset formats (frames of the original included)
  binary         any other binary blob (exe bytes, dumps); the project's own icon is allowed
  exe-table      a run of literal-only data lines (long or dense) next to a citation of gta_sa.exe, an address
                 of it or a game data file: a table copied from the executable or the game data
               (reviewed exceptions, each with its reason, are in ALLOWED_TABLES; every file under
                 data/ is checked whatever its extension, and the one list of exe addresses there is
                 allowed by ADDRESS_LISTS only while it holds nothing but address pairs, the
                 map of gtasa-pc-matching's names by COMPACT_MAPS only while it holds its rows;
                 reviewed paths and addresses that are not personal are in ALLOWED_PERSONAL)
  secret         tokens, keys, private keys and webhook URLs
  third-party    files that THIRD_PARTY_NOTICES.md says adapt gta-reversed, and files that carry
                 the Plugin-SDK attribution header (--tree only). An inventory, not a failure: since
                 ADR 0174 adapted upstream code is allowed with its attribution, so this category
                 runs only when asked for (--category third-party)

Each finding prints its category, the place (file:line, and in --history the first commit that
introduced that blob plus how many versions repeat it) and the matched text. The exit code is 1
when anything is found, 0 when the scan is clean, 2 on a usage error.

Heuristics, not proof: the exe-table check looks for literal tables of MIN_RUN lines or
MIN_VALUES numbers, so a table smaller than both or one built by code is missed, and a long
generated test table that cites an address is reported.
Data looked up by hand in the reference installation cannot be told apart from our own numbers;
review such notes by eye.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
import fnmatch
import getpass
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import threading

REPO = Path(__file__).resolve().parent.parent

MEDIA_EXT = {".png", ".jpg", ".jpeg", ".webp", ".bmp", ".tga", ".dds", ".gif", ".tif", ".tiff",
             ".wav", ".mp3", ".ogg", ".flac", ".mp4", ".avi", ".mkv", ".webm", ".mov",
             ".txd", ".dff", ".img", ".col", ".ifp", ".ipl", ".ide", ".gxt", ".scm", ".dat",
             ".uasset", ".umap"}
# Binary files that are ours (the application icon is drawn for the project; the converter's
# example box is an original model its create_box.py writes, no game file in it).
ALLOWED_BINARY = {"build/Windows/Application.ico", "Build/Windows/Application.ico",
                  "converter/extras/examples/box/objects/rs_example_box.glb"}
# Reviewed "personal" findings that are not personal: (path prefix, regex on the finding's text)
# -> why. Example folders in documentation and test inputs, and upstream authors' addresses in
# their own attribution.
ALLOWED_PERSONAL = {
    # Drive letters are written as [D]: so that this file does not match its own rules.
    ("converter/", re.compile(r"(?i)^([D]:[\\/](GTA SA original files|original game|converted game|"
                              r"my mod|own game( other)?)|[C]:/Users/player/|[C]:/elsewhere/|[Z]:/own_missing/)")):
        "placeholder folders of the converter's README, modding guide and VFS/Blender tests",
    ("converter/vendor/", re.compile(r"@")):
        "authors' e-mail addresses in the attribution of vendored third-party code (miniz)",
}
TEXT_EXT_TABLES = {".h", ".hpp", ".cpp", ".c", ".inl", ".inc", ".py", ".cs", ".usf", ".ush"}
MAX_TEXT = 8 * 1024 * 1024

# --- personal data -------------------------------------------------------------------------
PLACEHOLDER = r"(?:<|%|\$|\.\.\.|…|\{)"
USERS_PATH = re.compile(
    r"(?i)(?<![\w])[A-Z]:(?:\\\\|\\|/)+Users(?:\\\\|\\|/)+(?!Public\b|Default\b|All Users\b|" + PLACEHOLDER
    + r")[^\\/\s\"'`<>|*?]+")
UNIX_HOME = re.compile(r"(?<![\w.:/])/(?:c/Users|home|Users)/(?!runner\b|user\b|" + PLACEHOLDER + r")[A-Za-z0-9._-]+/")
# A drive letter, a separator and a folder name of two or more characters ("C:\x\a.exe" in a
# usage line and "m:\n" in a format string are not paths of this machine).
LOCAL_ABS = re.compile(
    r"(?<![\w%$/\\])[A-Za-z]:(?:\\\\|\\|/)(?!Users\b|Program Files|ProgramData\b|Windows\b|"
    r"path(?:\\\\|\\|/)to\b|" + PLACEHOLDER + r")[^\s\"'`<>|*?,;:()\[\]\\/]{2,}")
EMAIL = re.compile(r"(?<![\w.+-])[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}\b")
# Reserved names (RFC 2606, RFC 6761) can never reach a person: example.com/org/net and the .test,
# .example, .invalid and .localhost top-level domains, as test fixtures use them.
EMAIL_OK = re.compile(r"(?i)(noreply|no-reply)[@.]|@(?:example\.(?:com|org|net)|localhost)\b|"
                      r"@[A-Za-z0-9.-]*\.(?:test|example|invalid|localhost)\b|^git@")

# --- secrets -------------------------------------------------------------------------------
SECRETS = [
    ("github token", re.compile(r"\b(?:gh[pousr]_[A-Za-z0-9]{36,}|github_pat_[A-Za-z0-9_]{40,})")),
    ("anthropic/openai key", re.compile(r"\bsk-(?:ant-)?[A-Za-z0-9_-]{24,}")),
    ("aws key", re.compile(r"\bAKIA[0-9A-Z]{16}\b")),
    ("google key", re.compile(r"\bAIza[0-9A-Za-z_-]{35}\b")),
    ("slack token", re.compile(r"\bxox[abprs]-[A-Za-z0-9-]{10,}")),
    ("discord bot token", re.compile(r"\b[MNO][A-Za-z\d_-]{23,25}\.[A-Za-z\d_-]{6}\.[A-Za-z\d_-]{27,38}\b")),
    ("webhook url", re.compile(r"(?i)https?://(?:\w+\.)?(?:discord(?:app)?\.com/api/webhooks/\d+/[\w-]+|"
                               r"hooks\.slack\.com/services/[\w/]+|outlook\.office\.com/webhook/\S+)")),
    ("private key", re.compile(r"-----BEGIN (?:RSA |EC |DSA |OPENSSH |PGP )?PRIVATE KEY")),
    ("assigned secret", re.compile(
        r"(?i)\b(?:api[_-]?key|secret|token|passw(?:or)?d|auth)\w*\s*[:=]\s*['\"][A-Za-z0-9+/_=.-]{20,}['\"]")),
]

# --- tables from the executable or the game data -------------------------------------------
CITATION = re.compile(
    r"(?i)gta_sa\.exe|\bexecutable\b|237dcd1b|\b0x[4-9a-c][0-9a-f]{5}\b|"
    r"\b[\w-]+\.(?:dat|cfg|ide|ipl|gxt|zon)\b|\bdump(?:ed)?\b|\bextracted\b")
LITERAL_LINE = re.compile(r"^[\s{}\[\](),;:+\-.0-9a-fA-FxXuUlL]*$")
STRING_LIT = re.compile(r'"(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\'')
NUMBER = re.compile(r"(?<![\w.])(?:0[xX][0-9a-fA-F]+|\d+\.?\d*(?:[eE][+-]?\d+)?|\.\d+)[fFuUlL]*")
# A run is a table when it is long (MIN_RUN lines) or dense (MIN_VALUES numbers): the 92 cheat
# hash keys, eight to a line, are twelve lines, which the line count alone let through.
MIN_RUN = 24
MIN_VALUES = 64

# Literal tables that were reviewed and are not copied from the executable or the game data:
# (path, the start of the table's first line) -> why. Only the run that starts with that line is
# let through; any other table in the same file is still reported.
ALLOWED_TABLES = {
    ("tests/cheat_comparison.cpp", '{"LXGIWYL", 0}, {"KJKSZPJ", 1},'):
        "the publicly known cheat codes and the row each must run: the executable holds no code "
        "strings, only their CRC-32 keys, and the test expects the port to key these to the rows",
    ("Source/SaGameCore/Private/Radar.cpp", "0, 0, 0, 0, 0, 1, 1, 1, 2, 1, 1, 1, 2, 2, 1, 2,"):
        "the port's own reading of CRadar::DisplayThisBlip's jump table (0x583BE4): which of four "
        "code paths each sprite takes, not bytes of the image (ADR 0134)",
    ("tests/menu_settings_behavior.cpp", "0x0a, 0xd7, 0xa3, 0x39, 0x01, 0x00, 0x00, 0x1c,"):
        "the menu settings after the controller table of a gta_sa.set file, a test input in the "
        "format CMenuManager::SaveSettings writes, with values the test chose",
    ("tests/settings_file_robustness.cpp", "0x0a, 0xd7, 0xa3, 0x39, 0x01, 0x00, 0x00, 0x1c,"):
        "the same synthetic gta_sa.set tail as tests/menu_settings_behavior.cpp",
    ("tools/prepare_fx_oracle.py", "0x1001: 0, 0x1004: 2, 0x1008: 2, 0x1010: 2,"):
        "which interpolation class each FX info type allocates, the oracle's own key for choosing "
        "cases; it is checked against the vtables the executable loads at run time",
    ("converter/src/converter/convert/surface_names.cpp", '"DEFAULT", "TARMAC", "TARMAC_FUCKED",'):
        "the names of eSurfaceType, which glb extras use instead of numbers; the same list as "
        "Source/SaGameCore/Private/SurfaceInfosQueries.cpp, identifiers rather than data values",
    ("converter/src/vehicle/surface_names.cpp", '"DEFAULT", "TARMAC", "TARMAC_FUCKED",'):
        "the same surface names for the plugin's vehicle loader",
}
# Files that may hold a list of gta_sa.exe addresses and nothing else (ADR 0160): where functions
# start and end, facts of the kind plugin-sdk publishes, with no bytes, values or names of the game.
# The whole file is allowed only while each line is "XXXXXXXX XXXXXXXX" (scan_address_list); a
# line of anything else in it is still reported as exe-table.
ADDRESS_LISTS = {
    "data/exe-functions.txt":
        "the entry point and last address of each function Ghidra finds in gta_sa.exe, so that CI "
        "can count the port's coverage without the analysis (tools/export_exe_functions.py)",
}
ADDRESS_PAIR = re.compile(r"([0-9A-F]{8}) ([0-9A-F]{8})")
# The one list of addresses with names (ADR 0181): gtasa-pc-matching's functions and named
# variables at their 1.0 US addresses. The names and source paths are that GPL-3.0 project's, not
# the game's; the file is allowed only while each line is an address pair, a size, a kind, an
# optional address, a source path and an identifier-like name (scan_compact_map), so the
# allowance never covers a value, a byte or a string of the game.
COMPACT_MAPS = {
    "data/compact-to-us.txt":
        "gtasa-pc-matching's names and source files for 1.0 US addresses (tools/compact_map.py)",
}
COMPACT_LINE = re.compile(r"[0-9A-F]{8} [0-9A-F]{8} [0-9A-F]{1,8} (?:(?:same|patched|moved)[?!]?|data) "
                          r"(?:[0-9A-F]{8}|-) [\w./+-]+ [\w:<>,~`'*&\[\]()+=!/%^|.?@${} -]+")

# --- third-party ---------------------------------------------------------------------------
# The attribution header as Plugin-SDK and gta-reversed write it: a comment line of its own,
# "Plugin-SDK file" or "Plugin-SDK (Grand Theft Auto San Andreas) header file". A mention inside
# code or prose (this tool's own pattern and docstring) is not a header.
PLUGIN_SDK = re.compile(
    r"(?m)^[ \t]*(?:/\*+|\*|//+|#)?[ \t]*Plugin-SDK(?:[ \t]+\([^)\n]*\))?(?:[ \t]+(?:header|source))?"
    r"[ \t]+file[ \t]*$")


def git(*args: str, binary: bool = False):
    out = subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, check=True).stdout
    return out if binary else out.decode("utf-8", "replace")


def runtime_tokens() -> list[tuple[str, re.Pattern]]:
    """The login name and git e-mail of whoever runs the audit: personal by definition."""
    tokens = []
    try:
        login = getpass.getuser()
    except Exception:  # noqa: BLE001 - no login name on this platform
        login = ""
    if len(login) >= 4 and login.lower() not in {"user", "runner", "admin", "root", "build", "test"}:
        tokens.append(("login name", re.compile(r"(?i)(?<![A-Za-z0-9])" + re.escape(login) + r"(?![A-Za-z0-9])")))
    try:
        email = git("config", "user.email").strip()
    except subprocess.CalledProcessError:
        email = ""
    if email and not EMAIL_OK.search(email):
        tokens.append(("git e-mail", re.compile(re.escape(email), re.I)))
    return tokens


class Finding(dict):
    """category, path, line, kind, text; commit and versions in --history."""


def line_of(text: str, pos: int) -> int:
    return text.count("\n", 0, pos) + 1


def scan_personal(text: str, tokens) -> list[tuple[int, str, str]]:
    found = []
    for kind, rx in (("user profile path", USERS_PATH), ("home path", UNIX_HOME), ("local path", LOCAL_ABS)):
        for m in rx.finditer(text):
            end = text.find("\n", m.start())
            rest = text[m.start():end if end >= 0 else len(text)]
            found.append((line_of(text, m.start()), kind, re.split(r"[`\"'<>|]", rest)[0][:80].rstrip()))
    for m in EMAIL.finditer(text):
        if not EMAIL_OK.search(m.group(0)):
            found.append((line_of(text, m.start()), "e-mail", m.group(0)))
    for kind, rx in tokens:
        for m in rx.finditer(text):
            found.append((line_of(text, m.start()), kind, m.group(0)))
    # one finding per place: a profile path also matches the login name and the local path rule;
    # the most specific kind wins
    rank = {"user profile path": 0, "home path": 1, "e-mail": 2, "git e-mail": 3, "local path": 4, "login name": 5}
    seen, out = set(), []
    for ln, kind, s in sorted(found, key=lambda f: (f[0], rank.get(f[1], 9))):
        key = (ln, s.lower())
        if any(ln == l2 and (s.lower() in t2 or t2 in s.lower()) for l2, t2 in seen):
            continue
        seen.add(key)
        out.append((ln, kind, s))
    return out


def scan_secrets(text: str) -> list[tuple[int, str, str]]:
    out = []
    for kind, rx in SECRETS:
        for m in rx.finditer(text):
            out.append((line_of(text, m.start()), kind, m.group(0)[:60]))
    return out


def strip_line(line: str, py: bool) -> str:
    line = STRING_LIT.sub("0", line)
    cut = line.find("#" if py else "//")
    return line[:cut] if cut >= 0 else line


CODE_ADDRESS = re.compile(r"\b0x(?:[4-7][0-9a-fA-F]{5}|8[0-4][0-9a-fA-F]{4})\b")


def is_data_line(line: str, py: bool) -> bool:
    """A line made only of literals. Not data: one string alone (a text spread over lines) and,
    in the Python oracle drivers, lines naming code addresses (lists of functions to run or skip)."""
    body = strip_line(line, py)
    if not (body.strip() and LITERAL_LINE.match(body)):
        return False
    if STRING_LIT.search(line) and re.fullmatch(r"\s*0\s*[,;+]?\s*", body):
        return False
    if py and CODE_ADDRESS.search(line):
        return False
    return True


def scan_address_list(text: str) -> list[tuple[int, str, str]]:
    """An ADDRESS_LISTS file: every line that is not a "#" comment must be two hexadecimal
    addresses of eight digits, a function's entry and its last address. Anything else is reported,
    so the allowance never covers a value, a byte or a name."""
    out = []
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith("#"):
            continue
        match = ADDRESS_PAIR.fullmatch(line)
        if not match or int(match.group(2), 16) < int(match.group(1), 16):
            out.append((number, "not an address pair in an address list", line[:80]))
    return out


def scan_compact_map(text: str) -> list[tuple[int, str, str]]:
    """A COMPACT_MAPS file: every line that is not a "#" comment must be one of
    tools/compact_map.py's rows; anything else is reported."""
    out = []
    for number, line in enumerate(text.splitlines(), 1):
        if not line.startswith("#") and not COMPACT_LINE.fullmatch(line):
            out.append((number, "not a row of the compact-to-us map", line[:80]))
    return out


def scan_tables(path: str, text: str) -> list[tuple[int, str, str]]:
    if path in ADDRESS_LISTS:
        return scan_address_list(text)
    if path in COMPACT_MAPS:
        return scan_compact_map(text)
    # Every file under data/ is data, whatever its extension.
    if Path(path).suffix.lower() not in TEXT_EXT_TABLES and not path.startswith("data/"):
        return []
    py = path.endswith(".py") or path.startswith("data/")
    lines = text.splitlines()
    head = "\n".join(lines[:20])
    out, i = [], 0
    while i < len(lines):
        if is_data_line(lines[i], py) and re.search(r"\d", strip_line(lines[i], py)):
            j = i
            while j < len(lines) and is_data_line(lines[j], py):
                j += 1
            values = sum(len(NUMBER.findall(strip_line(STRING_LIT.sub("", lines[k]), py))) for k in range(i, j))
            if j - i >= MIN_RUN or values >= MIN_VALUES:
                context = "\n".join(lines[max(0, i - 15):i])
                cite = CITATION.search(context) or CITATION.search(head)
                first = lines[i].strip()
                allowed = any(p == path and first.startswith(start) for p, start in ALLOWED_TABLES)
                if cite and not allowed:
                    out.append((i + 1, f"{j - i}-line literal table of {values} values", f"cites '{cite.group(0)}'"))
            i = j
        else:
            i += 1
    return out


def is_binary(data: bytes) -> bool:
    return b"\0" in data[:8192]


def scan_blob(path: str, data: bytes, tokens, categories) -> list[Finding]:
    out = []
    suffix = Path(path).suffix.lower()
    if "original-media" in categories and suffix in MEDIA_EXT:
        out.append(Finding(category="original-media", path=path, line=0, kind=suffix[1:], text="media or game file"))
        return out
    if is_binary(data):
        if "binary" in categories and path not in ALLOWED_BINARY:
            out.append(Finding(category="binary", path=path, line=0, kind="binary", text=f"{len(data)} bytes"))
        return out
    if len(data) > MAX_TEXT:
        return out
    text = data.decode("utf-8", "replace")
    if "personal" in categories:
        for ln, kind, s in scan_personal(text, tokens):
            if any(path.startswith(prefix) and rx.search(s) for prefix, rx in ALLOWED_PERSONAL):
                continue
            out.append(Finding(category="personal", path=path, line=ln, kind=kind, text=s))
    if "secret" in categories:
        for ln, kind, s in scan_secrets(text):
            out.append(Finding(category="secret", path=path, line=ln, kind=kind, text=s))
    if "exe-table" in categories:
        for ln, kind, s in scan_tables(path, text):
            out.append(Finding(category="exe-table", path=path, line=ln, kind=kind, text=s))
    return out


# --- third-party ---------------------------------------------------------------------------
def notice_adaptations(tracked: list[str]) -> list[Finding]:
    """Files that THIRD_PARTY_NOTICES.md says adapt gta-reversed code."""
    notices = REPO / "THIRD_PARTY_NOTICES.md"
    if not notices.exists():
        return []
    lines = notices.read_text(encoding="utf-8").splitlines()
    sources = [p for p in tracked if p.startswith(("Source/", "tests/"))]
    out, para, start = [], [], 0

    def flush():
        text = " ".join(para)
        if not (re.search(r"\badapt(?:s|ed|ing)?\b", text) and "gta-reversed" in text):
            return
        for token in re.findall(r"`([^`\s]+)`", text):
            if "/" in token and ("game_sa" in token or token.startswith(("http", "source/"))):
                continue
            for pattern in expand_braces(token):
                if not re.search(r"\.(?:\*|h|hpp|cpp|inl|inc)$", pattern):
                    continue
                for path in sources:
                    if fnmatch.fnmatch(path, pattern) or fnmatch.fnmatch(path, "*/" + pattern):
                        out.append(Finding(category="third-party", path=path, line=0, kind="adapts gta-reversed",
                                           text=f"THIRD_PARTY_NOTICES.md:{start + 1}"))

    for i, line in enumerate(lines):
        if line.strip() == "" or line.startswith("#"):
            if para:
                flush()
            para, start = [], i + 1
        else:
            if not para:
                start = i
            para.append(line)
    if para:
        flush()
    unique = {}
    for f in out:
        unique.setdefault(f["path"], f)
    return list(unique.values())


def expand_braces(token: str) -> list[str]:
    m = re.search(r"\{([^{}]*)\}", token)
    if not m:
        return [token]
    return [r for alt in m.group(1).split(",")
            for r in expand_braces(token[:m.start()] + alt + token[m.end():])]


def third_party(tracked: list[str]) -> list[Finding]:
    out = notice_adaptations(tracked)
    listed = {f["path"] for f in out}
    for path in tracked:
        if Path(path).suffix.lower() not in TEXT_EXT_TABLES or path in listed:
            continue
        p = REPO / path
        try:
            text = p.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        m = PLUGIN_SDK.search(text)
        if m:
            out.append(Finding(category="third-party", path=path, line=line_of(text, m.start()),
                               kind="Plugin-SDK header", text="carries the upstream attribution header"))
    return out


# --- modes ---------------------------------------------------------------------------------
def scan_tree(categories, tokens) -> list[Finding]:
    tracked = [p for p in git("ls-files", "-z").split("\0") if p]
    out = []
    for path in tracked:
        p = REPO / path
        if not p.is_file():
            continue  # deleted in the working tree
        out.extend(scan_blob(path, p.read_bytes(), tokens, categories))
    if "third-party" in categories:
        out.extend(third_party(tracked))
    return out


def first_commits() -> dict[str, tuple[str, str]]:
    """blob -> (first commit that wrote it, path there), oldest commit first."""
    log = git("log", "--all", "--reverse", "-m", "--raw", "--no-abbrev", "--no-renames", "--format=%x01%H")
    first, commit = {}, ""
    for line in log.splitlines():
        if line.startswith("\x01"):
            commit = line[1:]
        elif line.startswith(":"):
            meta, _, path = line.partition("\t")
            blob = meta.split()[3]
            if blob not in first and set(blob) != {"0"}:
                first[blob] = (commit, path)
    return first


def scan_history(categories, tokens) -> list[Finding]:
    out = []
    # commit metadata
    log = git("log", "--all", "--format=%H%x00%an%x00%ae%x00%cn%x00%ce%x00%B%x1e")
    emails = defaultdict(list)
    for record in log.split("\x1e"):
        record = record.strip("\n")
        if not record:
            continue
        h, an, ae, cn, ce, body = record.split("\x00", 5)
        for role, email in (("author", ae), ("committer", ce)):
            if not EMAIL_OK.search(email):
                emails[(role, email)].append(h)
        if "personal" in categories:
            for ln, kind, s in scan_personal(body, tokens):
                if not EMAIL_OK.search(s):
                    out.append(Finding(category="personal", path="<commit message>", line=ln, kind=kind, text=s,
                                       commit=h[:10], versions=1))
        if "secret" in categories:
            for ln, kind, s in scan_secrets(body):
                out.append(Finding(category="secret", path="<commit message>", line=ln, kind=kind, text=s,
                                   commit=h[:10], versions=1))
    if "personal" in categories:
        for (role, email), commits in sorted(emails.items()):
            out.append(Finding(category="personal", path=f"<commit {role}>", line=0, kind="commit e-mail",
                               text=email, commit=commits[-1][:10], versions=len(commits)))
    # blobs
    first = first_commits()
    listing = git("rev-list", "--all", "--objects")
    blobs = {}
    for line in listing.splitlines():
        sha, _, path = line.partition(" ")
        if path:
            blobs.setdefault(sha, path)
    # entries with a path are blobs or trees; keep the blobs
    check = subprocess.run(["git", "-C", str(REPO), "cat-file", "--batch-check"],
                           input="\n".join(blobs).encode(), capture_output=True, check=True).stdout.decode()
    blob_ids = [ln.split()[0] for ln in check.splitlines() if ln.split()[1:2] == ["blob"]]
    proc = subprocess.Popen(["git", "-C", str(REPO), "cat-file", "--batch"], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE)
    # feed the ids from a thread: cat-file writes while it reads, and a full output pipe would
    # otherwise block it and this writer forever
    def feed() -> None:
        proc.stdin.write("\n".join(blob_ids).encode() + b"\n")
        proc.stdin.close()

    threading.Thread(target=feed, daemon=True).start()
    for _ in blob_ids:
        header = proc.stdout.readline().split()
        sha, size = header[0].decode(), int(header[2])
        data = proc.stdout.read(size)
        proc.stdout.read(1)
        commit, path = first.get(sha, ("", blobs[sha]))
        for f in scan_blob(path, data, tokens, categories):
            f["commit"], f["blob"] = commit[:10], sha
            out.append(f)
    proc.wait()
    # one finding per (category, path, kind, text): later versions of a file repeat it
    merged = {}
    for f in out:
        key = (f["category"], f["path"], f["kind"], f["text"])
        if key in merged:
            merged[key]["versions"] = merged[key].get("versions", 1) + 1
        else:
            f.setdefault("versions", 1)
            merged[key] = f
    return list(merged.values())


def report(title: str, findings: list[Finding], summary: bool) -> None:
    print(f"== {title}: {len(findings)} finding(s)")
    if summary:
        counts = defaultdict(int)
        for f in findings:
            counts[(f["category"], f["path"])] += 1
        for (cat, path), n in sorted(counts.items()):
            print(f"{cat:15} {n:5}  {path}")
        return
    for f in sorted(findings, key=lambda f: (f["category"], f["path"], f["line"])):
        place = f["path"] + (f":{f['line']}" if f["line"] else "")
        extra = ""
        if "commit" in f:
            extra = f"  [first {f['commit'] or '?'}" + (f", {f['versions']} versions" if f["versions"] > 1 else "") + "]"
        print(f"{f['category']:15} {place}{extra}  {f['kind']}: {f['text']}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tree", action="store_true", help="scan the tracked files of the working tree")
    ap.add_argument("--history", action="store_true", help="scan every blob and commit of every ref")
    ap.add_argument("--category", default="", help="comma-separated categories to keep")
    ap.add_argument("--summary", action="store_true", help="counts per category and file")
    ap.add_argument("--json", type=Path, help="also write the findings to this file")
    args = ap.parse_args()
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass
    all_cats = {"personal", "original-media", "binary", "exe-table", "secret", "third-party"}
    # third-party lists adapted upstream code, which ADR 0174 allows: only on request.
    categories = set(args.category.split(",")) if args.category else all_cats - {"third-party"}
    if not categories <= all_cats:
        ap.error(f"unknown category: {', '.join(sorted(categories - all_cats))}")
    if not args.tree and not args.history:
        args.tree = True
    tokens = runtime_tokens()
    result = {}
    if args.tree:
        result["tree"] = scan_tree(categories, tokens)
        report("working tree", result["tree"], args.summary)
    if args.history:
        result["history"] = scan_history(categories - {"third-party"}, tokens)
        report("history (all refs)", result["history"], args.summary)
    if args.json:
        args.json.write_text(json.dumps(result, indent=1, ensure_ascii=False), encoding="utf-8")
    return 1 if any(result.values()) else 0


if __name__ == "__main__":
    sys.exit(main())

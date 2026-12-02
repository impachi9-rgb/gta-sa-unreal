#!/usr/bin/env python3
"""Prints the strings of GXT keys from a San Andreas text file (american.gxt and the others).

    python tools/gxt_lookup.py <file.gxt> FEP_RES FEH_MAP ...
    python tools/gxt_lookup.py <file.gxt> --prefix FEC_ --keys keys.txt

The main table only (the one the menus read). Keys are hashed as CKeyGen::GetUppercaseKey does
(a CRC-32 of the upper-case key, started at 0xFFFFFFFF and not inverted), so a key is found only by
its name: --prefix with --keys tries the names in a file, one per line. 8-bit text is printed as
Latin-1; the game's own characters above 0x7F follow its font table, not Latin-1.
"""
import argparse
import struct
import sys


def uppercase_key(name: str) -> int:
    key = 0xFFFFFFFF
    for ch in name.upper().encode("latin-1"):
        entry = (key ^ ch) & 0xFF
        for _ in range(8):
            entry = (0xEDB88320 ^ (entry >> 1)) if entry & 1 else entry >> 1
        key = (key >> 8) ^ entry
    return key


def read_main_table(data: bytes) -> dict:
    # Version word pair, then TABL (name[8], offset) entries; the first table is MAIN.
    offset = 4
    if data[offset:offset + 4] != b"TABL":
        raise ValueError("no TABL chunk")
    size = struct.unpack_from("<I", data, offset + 4)[0]
    main_offset = struct.unpack_from("<I", data, offset + 8 + 8)[0]
    offset = main_offset
    if data[offset:offset + 4] != b"TKEY":
        raise ValueError("the main table has no TKEY")
    key_size = struct.unpack_from("<I", data, offset + 4)[0]
    keys = [struct.unpack_from("<II", data, offset + 8 + 8 * i) for i in range(key_size // 8)]
    offset += 8 + key_size
    if data[offset:offset + 4] != b"TDAT":
        raise ValueError("the main table has no TDAT")
    tdat = offset + 8
    table = {}
    for text_offset, hashed in keys:
        end = data.index(b"\0", tdat + text_offset)
        table[hashed] = data[tdat + text_offset:end].decode("latin-1")
    del size
    return table


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("gxt")
    parser.add_argument("names", nargs="*")
    parser.add_argument("--keys", help="a file of key names to try, one per line")
    args = parser.parse_args()
    with open(args.gxt, "rb") as f:
        table = read_main_table(f.read())
    names = list(args.names)
    if args.keys:
        with open(args.keys, encoding="utf-8") as f:
            names += [line.strip() for line in f if line.strip()]
    for name in names:
        text = table.get(uppercase_key(name))
        print(f"{name}\t{'<missing>' if text is None else text}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

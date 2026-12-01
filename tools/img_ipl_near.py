"""List the instances of a binary stream IPL inside a GTA SA IMG archive near a point.

Reads the archive only. Compares two installations' map data at one spot, e.g. the
installation a trace of the original was recorded in against the clean one:

    python tools/img_ipl_near.py <gta3.img> lae_stream2.ipl 2266.7 -1276.9 --radius 5 --model 1226

Also searches modloader folders (--modloader DIR) for loose copies of the IPL.
"""
import argparse
from pathlib import Path
import struct


def img_entries(path):
    with open(path, 'rb') as f:
        head = f.read(8)
        if head[:4] != b'VER2':
            raise ValueError('not an IMG version 2 archive')
        count, = struct.unpack('<I', head[4:])
        for _ in range(count):
            offset, streaming, size, name = struct.unpack('<IHH24s', f.read(32))
            yield name.split(b'\0')[0].decode('ascii', 'replace'), offset * 2048, (size or streaming) * 2048


def read_entry(path, wanted):
    for name, offset, size in img_entries(path):
        if name.lower() == wanted.lower():
            with open(path, 'rb') as f:
                f.seek(offset)
                return f.read(size)
    return None


def binary_instances(data):
    """The 'bnry' stream IPL: instances of 40 bytes (position, quaternion, id, interior, lod)."""
    if data[:4] != b'bnry':
        raise ValueError('not a binary IPL')
    count, = struct.unpack_from('<I', data, 4)
    offset, = struct.unpack_from('<I', data, 0x1C)
    for i in range(count):
        x, y, z, qx, qy, qz, qw, model, area, lod = struct.unpack_from('<7f3i', data, offset + 40 * i)
        yield i, model, area, lod, (x, y, z), (qx, qy, qz, qw)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('img', type=Path)
    parser.add_argument('ipl')
    parser.add_argument('x', type=float)
    parser.add_argument('y', type=float)
    parser.add_argument('--radius', type=float, default=5.0)
    parser.add_argument('--model', type=int)
    parser.add_argument('--modloader', type=Path)
    args = parser.parse_args()
    data = read_entry(args.img, args.ipl)
    if data is None:
        print(f'{args.ipl}: not in {args.img}')
    else:
        found = 0
        for i, model, area, lod, pos, quat in binary_instances(data):
            if args.model is not None and model != args.model:
                continue
            if (pos[0] - args.x) ** 2 + (pos[1] - args.y) ** 2 > args.radius ** 2:
                continue
            found += 1
            print(f'{args.img.parent.parent.name}: [{i}] model {model} area {area:#x} lod {lod} '
                  f'at ({pos[0]:.3f}, {pos[1]:.3f}, {pos[2]:.3f}) q ({quat[0]:.3f}, {quat[1]:.3f}, {quat[2]:.3f}, {quat[3]:.3f})')
        print(f'{args.img.parent.parent.name}: {found} instance(s) within {args.radius} m')
    if args.modloader:
        for loose in args.modloader.rglob('*'):
            if loose.name.lower() == args.ipl.lower():
                print(f'modloader copy: {loose}')


if __name__ == '__main__':
    main()

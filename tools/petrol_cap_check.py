"""Where a shot at a vehicle's petrol cap lands on its collision (bug 136).

CVehicle::InflictDamage (0x6D7E92) blows a vehicle up when the player's shot hits within 0.25 m
(0x858C84) of the model's petrol cap dummy (m_avDummyPos[8]). For every vehicle in the converted
content this casts a ray from the cap's side (x) towards the cap, at the cap's height and length,
against the collision spheres and reports how far the hit is from the cap. The glb's own frame
is used throughout (y up), which keeps distances right. Faces are not tested; vehicles are mostly
spheres. Reads the content only.

    python tools/petrol_cap_check.py "<content>/vehicles" [--all]
"""
import argparse
import glob
import json
import math
import os
import struct

REACH = 0.25


def load(path):
    data = open(path, 'rb').read()
    length = struct.unpack_from('<I', data, 12)[0]
    return json.loads(data[20:20 + length])


def check(path):
    gltf = load(path)
    cap = None
    spheres = []
    for node in gltf['nodes']:
        info = node.get('extras', {}).get('gtasa', {})
        matrix = node.get('matrix')
        position = node.get('translation') or (matrix[12:15] if matrix else [0.0, 0.0, 0.0])
        if info.get('dummy') == 'petrolCap':
            cap = position
        collision = info.get('collision', {})
        if collision.get('shape') == 'sphere':
            spheres.append((position, collision['radius']))
    if cap is None or not spheres:
        return None
    side = 1.0 if cap[0] > 0 else -1.0
    origin = (cap[0] + side * 5.0, cap[1], cap[2])
    direction = (-side, 0.0, 0.0)
    nearest = None
    for centre, radius in spheres:
        offset = [origin[i] - centre[i] for i in range(3)]
        b = sum(offset[i] * direction[i] for i in range(3))
        c = sum(v * v for v in offset) - radius * radius
        disc = b * b - c
        if disc >= 0.0:
            t = -b - math.sqrt(disc)
            if t > 0.0 and (nearest is None or t < nearest):
                nearest = t
    if nearest is None:
        return math.inf
    hit = [origin[i] + direction[i] * nearest for i in range(3)]
    return math.dist(hit, cap)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicles')
    parser.add_argument('--all', action='store_true', help='list every vehicle, not only the misses')
    args = parser.parse_args()
    results = []
    for path in sorted(glob.glob(os.path.join(args.vehicles, '*.glb'))):
        distance = check(path)
        if distance is not None:
            results.append((os.path.basename(path), distance))
    within = sum(1 for _, d in results if d < REACH)
    print(f'{len(results)} vehicles with a petrol cap; the side shot lands within {REACH} m on {within}')
    for name, distance in results:
        if args.all or distance >= REACH:
            print(f'  {name}: {distance:.3f} m' if math.isfinite(distance) else f'  {name}: no sphere on the line')


if __name__ == '__main__':
    main()

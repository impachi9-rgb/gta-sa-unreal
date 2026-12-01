"""CCollision::ProcessColModels runs on pairs of the player's collision models, for
prepare_collision_oracle.py. A line holds both models (file and name), A's added lines,
both matrices, the flag and initial line touches, then the executable's results."""
import math
import struct

PROCESS_COL_MODELS = 0x4185C0
TRIANGLE_PLANE_SET = 0x411660


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


def build(oracle, model, lines):
    """CColModel and CCollisionData in emulator memory, with planes from the original Set."""
    m = model
    spheres = b''.join(struct.pack('<4f4B', *s['centre'], s['radius'], *s['surface']) for s in m['spheres'])
    boxes = b''.join(struct.pack('<6f4B', *b['min'], *b['max'], *b['surface']) for b in m['boxes'])
    line_data = b''.join(struct.pack('<8f', *start, 0, *end, 0) for start, end in lines)
    vertices = b''.join(struct.pack('<3h', *v) for v in m['vertices'])
    groups = m.get('groups', [])
    faces = b''.join(struct.pack('<3H2B', *t) for t in m['triangles'])
    sp = oracle.alloc(spheres) if spheres else 0
    bp = oracle.alloc(boxes) if boxes else 0
    lp = oracle.alloc(line_data) if line_data else 0
    vp = oracle.alloc(vertices) if vertices else 0
    tp = 0
    if faces:
        prefix = b''.join(struct.pack('<6f2H', *g['min'], *g['max'], g['first'], g['last']) for g in groups)
        if groups:
            prefix += struct.pack('<I', len(groups))
        block = oracle.alloc(prefix + faces)
        tp = block + len(prefix)
    planes = 0
    if m['triangles']:
        planes = oracle.alloc(bytes(10 * len(m['triangles'])))
        for index in range(len(m['triangles'])):
            oracle.call(TRIANGLE_PLANE_SET, vp, tp + 8 * index, ecx=planes + 10 * index)
    flags = 2 if groups else 0
    data = struct.pack('<3hBB6I', len(m['spheres']), len(m['boxes']), len(m['triangles']), len(lines), flags,
                       sp, bp, lp, vp, tp, planes) + bytes(16)
    cd = oracle.alloc(data)
    colmodel = struct.pack('<6f4f', *m['boxMin'], *m['boxMax'], *m['sphereCentre'], m['sphereRadius'])
    colmodel += bytes(4) + struct.pack('<I', cd) + bytes(16)
    return oracle.alloc(colmodel)


def rotation(rng):
    heading, tilt, roll = rng.uniform(-math.pi, math.pi), rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6)
    ch, sh, ct, st, cr, sr = (math.cos(heading), math.sin(heading), math.cos(tilt), math.sin(tilt),
                              math.cos(roll), math.sin(roll))
    # Rz(heading) * Rx(tilt) * Ry(roll): orthonormal rows for right, forward, up.
    right = (ch * cr - sh * st * sr, sh * cr + ch * st * sr, -ct * sr)
    forward = (-sh * ct, ch * ct, st)
    up = (ch * sr + sh * st * cr, sh * sr - ch * st * cr, ct * cr)
    return [tuple(f32(v) for v in axis) for axis in (right, forward, up)]


def matrix_bytes(m):
    return struct.pack('<16f', *m[0], 0, *m[1], 0, *m[2], 0, *m[3], 0) + bytes(8)


def transform(m, p):
    return tuple(m[0][i] * p[0] + m[1][i] * p[1] + m[2][i] * p[2] + m[3][i] for i in range(3))


def run(oracle, out, rng, models, count):
    candidates = [m for m in models if m['model']['triangles'] or m['model']['boxes'] or m['model']['spheres']]
    movers = [m for m in candidates if m['model']['spheres'] or m['model']['boxes']]
    mark = oracle.top
    for index in range(count):
        a = rng.choice(movers)
        b = rng.choice(candidates)
        ma, mb = a['model'], b['model']
        # A's lines: two short vertical lines inside A's box, like suspension lines.
        lines = []
        if index % 3 == 0:
            for _ in range(2):
                x = f32(rng.uniform(ma['boxMin'][0], ma['boxMax'][0]))
                y = f32(rng.uniform(ma['boxMin'][1], ma['boxMax'][1]))
                top = f32(rng.uniform(ma['boxMin'][2], ma['boxMax'][2]))
                lines.append(((x, y, top), (x, y, f32(top - rng.uniform(0.3, 3)))))
        rb = rotation(rng)
        position_b = tuple(f32(rng.uniform(-2000, 2000)) for _ in range(2)) + (f32(rng.uniform(-20, 100)),)
        matrix_b = rb + [position_b]
        # A near a random point of B's bounding sphere.
        target = transform(matrix_b, tuple(c + rng.uniform(-1, 1) * mb['sphereRadius'] for c in mb['sphereCentre']))
        ra = rotation(rng)
        centre_a = transform(ra + [(0.0, 0.0, 0.0)], ma['sphereCentre'])
        position_a = tuple(f32(target[i] - centre_a[i] + rng.uniform(-0.5, 0.5) * ma['sphereRadius'])
                           for i in range(3))
        matrix_a = ra + [position_a]
        return_all = index % 2
        touches = [f32(1.0) for _ in lines]
        pa = build(oracle, ma, lines)
        pb = build(oracle, mb, [])
        mat_a = oracle.alloc(matrix_bytes(matrix_a))
        mat_b = oracle.alloc(matrix_bytes(matrix_b))
        sphere_points = oracle.alloc(bytes(0x2C * 32))
        line_points = oracle.alloc(bytes(0x2C * max(1, len(lines))))
        touch = oracle.alloc(struct.pack(f'<{max(1, len(lines))}f', *(touches or [1.0])))
        found = oracle.call(PROCESS_COL_MODELS, mat_a, pa, mat_b, pb, sphere_points, line_points, touch,
                            return_all)
        results = []
        for i in range(found):
            p = oracle.read(sphere_points + 0x2C * i, '<3f4x3f4x6B2xf')
            results.append(hexes(p[:6] + (p[12],)) + ' ' + ' '.join(map(str, p[6:12])))
        line_results = []
        for i in range(len(lines)):
            p = oracle.read(line_points + 0x2C * i, '<3f4x3f4x6B2xf')
            line_results.append(hexes(oracle.read(touch + 4 * i, '<f') + p[:6]) + ' ' + ' '.join(map(str, p[6:12])))
        line_text = ' '.join(hexes(start + end) for start, end in lines)
        out.write(f"pcm {a['file']} {a['name']} {b['file']} {b['name']} {len(lines)} {line_text} "
                  f"{hexes([v for row in matrix_a for v in row])} {hexes([v for row in matrix_b for v in row])} "
                  f"{return_all} = {found} {' | '.join(results)} || {' | '.join(line_results)}\n")
        oracle.top = mark

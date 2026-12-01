"""Random-input runs of single CCollision primitives in the executable, for
prepare_collision_oracle.py. Each fixture line is: name, input bits, '=', outputs."""
import struct

TEST_SPHERE_BOX = 0x4120C0
TEST_SPHERE_SPHERE = 0x411E70
PROCESS_SPHERE_SPHERE = 0x416450
PROCESS_SPHERE_BOX = 0x412130
TEST_SPHERE_TRIANGLE = 0x4165B0
PROCESS_SPHERE_TRIANGLE = 0x416BA0
TRIANGLE_PLANE_SET = 0x411660


def triangle(oracle, rng):
    """Three int16 vertices, a triangle record and the original plane for it."""
    vertices = [rng.randrange(-700, 700) for _ in range(9)]
    if rng.random() < 0.2:  # flat or axis-aligned triangles
        axis = rng.randrange(3)
        for i in range(3):
            vertices[3 * i + axis] = vertices[axis]
    material, light = rng.randrange(0, 180), rng.randrange(0, 255)
    vp = oracle.alloc(struct.pack('<9h', *vertices))
    tp = oracle.alloc(struct.pack('<3H2B', 0, 1, 2, material, light))
    pp = oracle.alloc(b'\0' * 12)
    oracle.call(TRIANGLE_PLANE_SET, vp, tp, ecx=pp)
    return vertices, (material, light), vp, tp, pp


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


def sphere(rng, spread, radius):
    return [f32(rng.uniform(-spread, spread)) for _ in range(3)] + [f32(rng.uniform(0.05, radius))]


def surface(rng):
    return [rng.randrange(0, 180), rng.randrange(0, 20), rng.randrange(0, 255), rng.randrange(0, 255)]


def read_point(oracle, address):
    point = oracle.read(address, '<3f4x3f4x6B2xf')
    return list(point[:6]), list(point[6:12]), point[12]


def run(oracle, out, rng, count):
    mark = oracle.top
    for index in range(count):
        # Sphere against box.
        s = sphere(rng, 6, 4)
        lo = [f32(rng.uniform(-5, 2)) for _ in range(3)]
        hi = [f32(v + rng.uniform(0.1, 5)) for v in lo]
        sp = oracle.alloc(struct.pack('<4f4B', *s, 0, 0, 0, 0))
        bx = oracle.alloc(struct.pack('<6f4B', *lo, *hi, 0, 0, 0, 0))
        hit = oracle.call(TEST_SPHERE_BOX, sp, bx) & 0xFF
        out.write(f'tsb {hexes(s + lo + hi)} = {hit}\n')
        # Sphere against sphere, test and process.
        a, b = sphere(rng, 5, 4), sphere(rng, 5, 4)
        sa, sb = surface(rng), surface(rng)
        pa = oracle.alloc(struct.pack('<4f4B', *a, *sa))
        pb = oracle.alloc(struct.pack('<4f4B', *b, *sb))
        hit = oracle.call(TEST_SPHERE_SPHERE, pa, pb) & 0xFF
        out.write(f'tss {hexes(a + b)} = {hit}\n')
        max_touch = f32(1e24 if index % 3 else rng.uniform(0, 6))
        cp = oracle.alloc(b'\0' * 0x2C)
        touch = oracle.alloc(struct.pack('<f', max_touch))
        hit = oracle.call(PROCESS_SPHERE_SPHERE, pa, pb, cp, touch) & 0xFF
        floats, surfaces, depth = read_point(oracle, cp)
        out.write(f'pss {hexes(a + b)} {" ".join(map(str, sa + sb))} {hexes([max_touch])} = {hit} '
                  f'{hexes(oracle.read(touch, "<f"))} {hexes(floats + [depth])} {" ".join(map(str, surfaces))}\n')
        # Sphere against box, process: centres inside, beside and near corners.
        s = sphere(rng, 4, 3)
        ss, bs = surface(rng), surface(rng)
        sp = oracle.alloc(struct.pack('<4f4B', *s, *ss))
        bx = oracle.alloc(struct.pack('<6f4B', *lo, *hi, *bs))
        max_touch = f32(1e24 if index % 3 else rng.uniform(0, 4))
        cp = oracle.alloc(b'\0' * 0x2C)
        touch = oracle.alloc(struct.pack('<f', max_touch))
        hit = oracle.call(PROCESS_SPHERE_BOX, sp, bx, cp, touch) & 0xFF
        floats, surfaces, depth = read_point(oracle, cp)
        out.write(f'psb {hexes(s + lo + hi)} {" ".join(map(str, ss + bs))} {hexes([max_touch])} = {hit} '
                  f'{hexes(oracle.read(touch, "<f"))} {hexes(floats + [depth])} {" ".join(map(str, surfaces))}\n')
        # Sphere against triangle: centres near the plane, inside and beyond each edge.
        vertices, (material, light), vp, tp, pp = triangle(oracle, rng)
        corner = [vertices[3 * rng.randrange(3) + i] / 128 for i in range(3)]
        s = [f32(corner[i] + rng.uniform(-4, 4)) for i in range(3)] + [f32(rng.uniform(0.05, 4))]
        sp = oracle.alloc(struct.pack('<4f4B', *s, *surface(rng)))
        hit = oracle.call(TEST_SPHERE_TRIANGLE, sp, vp, tp, pp) & 0xFF
        plane = oracle.read(pp, '<4hB')
        out.write(f'tst {hexes(s)} {" ".join(map(str, vertices))} {" ".join(map(str, plane))} = {hit}\n')
        # Sphere against triangle, process (same triangle and sphere).
        max_touch = f32(1e24 if index % 3 else rng.uniform(0, 8))
        cp = oracle.alloc(bytes(0x2C))
        touch = oracle.alloc(struct.pack('<f', max_touch))
        hit = oracle.call(PROCESS_SPHERE_TRIANGLE, sp, vp, tp, pp, cp, touch) & 0xFF
        floats, surfaces, depth = read_point(oracle, cp)
        sphere_surface = oracle.read(sp + 16, '<4B')
        out.write(f'pst {hexes(s)} {" ".join(map(str, vertices))} {" ".join(map(str, plane))} '
                  f'{" ".join(map(str, sphere_surface))} {material} {light} {hexes([max_touch])} = {hit} '
                  f'{hexes(oracle.read(touch, "<f"))} {hexes(floats + [depth])} {" ".join(map(str, surfaces))}\n')
        oracle.top = mark

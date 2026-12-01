"""Read what the vehicle physics needs from a converted vehicles/<name>.glb.

The collision model is compiled as the Resource System loader does (format.md section 11):
spheres, boxes and meshes in node order, depth first below the root; a sphere is centred on
its node with the radius times the node's scale; mesh corners take the nearest 1/128 m step
and corners on one step share a vertex; faces follow faceOrder; the bounds are the root's
collisionBounds. The wheel positions are the wheel dummy frames (GetWheelPosn, 0x4C7D20,
reads their local positions), the wheel sizes the data's wheel scales (IDE wheel scale,
CVehicleModelInfo::m_fWheelSizeFront / Rear) and the handling line the data's legacyName.
Only the player's own content is read; nothing is written.
"""
import math
from pathlib import Path
import re
import struct

from world_glb import read_glb

ROOT = Path(__file__).resolve().parents[1]
WHEEL_SIDES = ('lf', 'lr', 'rf', 'rr')  # CAR_WHEEL_FRONT_LEFT, REAR_LEFT, FRONT_RIGHT, REAR_RIGHT
DEFAULT_LIGHTING = 0xFF  # vehicles: day 15, night 15 (format.md 11)
COMPONENTS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}
FORMATS = {5126: 'f', 5125: 'I', 5123: 'H', 5121: 'B'}


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def surface_names():
    """SurfaceInfos kNames (surfinfo.dat order), read from the core's own table."""
    text = (ROOT / 'Source/SaGameCore/Private/SurfaceInfosQueries.cpp').read_text(encoding='utf-8')
    block = text[text.index('kNames'):]
    block = block[:block.index('};')]
    return re.findall(r'"([A-Z0-9_]+)"', block)


def local_matrix(node):
    """A node's transform as a row-major 4x4 (column vectors), glTF axes."""
    if 'matrix' in node:
        m = node['matrix']
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = node.get('translation', [0, 0, 0])
    x, y, z, w = node.get('rotation', [0, 0, 0, 1])
    s = node.get('scale', [1, 1, 1])
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
           [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
           [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[rot[r][0] * s[0], rot[r][1] * s[1], rot[r][2] * s[2], t[r]] for r in range(3)] + [[0, 0, 0, 1]]


def multiply(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def apply(m, p, w=1.0):
    return [m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3] * w for r in range(3)]


def to_gta(v):
    return (v[0], -v[2], v[1])


def accessor(document, binary, index):
    a = document['accessors'][index]
    view = document['bufferViews'][a['bufferView']]
    width = COMPONENTS[a['type']]
    fmt = FORMATS[a['componentType']]
    size = struct.calcsize(fmt)
    stride = view.get('byteStride', width * size)
    start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
    values = []
    for i in range(a['count']):
        values.append(struct.unpack_from('<' + fmt * width, binary, start + i * stride))
    return values


def nearest_step(value):
    scaled = f32(f32(value) * 128.0)
    return int(math.copysign(math.floor(abs(scaled) + 0.5), scaled))


def load_vehicle(path):
    document, chunks = read_glb(Path(path))
    binary = chunks[0][1] if chunks else b''
    nodes = document['nodes']
    gtasa = [n.get('extras', {}).get('gtasa', {}) for n in nodes]
    root = next(i for i, g in enumerate(gtasa) if g.get('role') == 'root')
    data = gtasa[root]
    names = surface_names()

    def surface(owner, piece=0, light=0):
        name = owner.get('surface', 'DEFAULT')
        lighting = owner.get('lighting', {})
        day = lighting.get('day', DEFAULT_LIGHTING & 15)
        night = lighting.get('night', DEFAULT_LIGHTING >> 4)
        return (names.index(name), piece, day | night << 4, light)

    spheres, boxes, vertices, triangles = [], [], [], []
    welded = {}
    wheels = {}
    frames = {}

    def visit(index, world):
        for child in nodes[index].get('children', []):
            m = multiply(world, local_matrix(nodes[child]))
            g = gtasa[child]
            shape = g.get('collision')
            if shape:
                kind = shape.get('shape')
                if kind == 'sphere':
                    centre = to_gta(apply(m, (0, 0, 0)))
                    scale = math.sqrt(sum(m[r][0] ** 2 for r in range(3)))
                    spheres.append({'centre': tuple(f32(v) for v in centre),
                                    'radius': f32(f32(shape['radius']) * scale),
                                    'surface': surface(shape, shape.get('piece', 0), shape.get('light', 0))})
                elif kind == 'box':
                    raise ValueError('collision boxes on vehicles are not read here')
                elif kind == 'mesh' and shape.get('role') != 'shadow':
                    add_mesh(nodes[child], m, shape)
                continue
            name = nodes[child].get('name', '')
            side = g.get('side')
            if g.get('role') in ('wheel', 'forks') and side in ('front', 'rear'):
                frames[g['role'] + '_' + side] = tuple(f32(v) for v in to_gta(apply(m, (0, 0, 0))))
            if g.get('role') == 'dummy':
                frames[g.get('dummy')] = tuple(f32(v) for v in to_gta(apply(m, (0, 0, 0))))
            if name.startswith('wheel_') and name.endswith('_dummy') and side in WHEEL_SIDES:
                wheels[side] = tuple(f32(v) for v in to_gta(apply(m, (0, 0, 0))))
            visit(child, m)

    def add_mesh(node, m, shape):
        primitives = []
        for primitive in document['meshes'][node['mesh']]['primitives']:
            material = document['materials'][primitive['material']].get('extras', {}).get('gtasa', {})
            material_surface = surface(material)
            positions = accessor(document, binary, primitive['attributes']['POSITION'])
            indices = [i[0] for i in accessor(document, binary, primitive['indices'])] \
                if 'indices' in primitive else list(range(len(positions)))
            faces = []
            for i in range(0, len(indices) - 2, 3):
                corners = []
                for c in range(3):
                    p = to_gta(apply(m, positions[indices[i + c]]))
                    step = tuple(nearest_step(v) for v in p)
                    if step not in welded:
                        welded[step] = len(vertices)
                        vertices.append(step)
                    corners.append(welded[step])
                faces.append((*corners, material_surface[0], material_surface[2]))
            primitives.append(faces)
        order = shape.get('faceOrder') or [[p, len(f)] for p, f in enumerate(primitives)]
        taken = [0] * len(primitives)
        for p, count in order:
            triangles.extend(primitives[p][taken[p]:taken[p] + count])
            taken[p] += count

    identity = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]]
    visit(root, identity)
    if len(triangles) > 80:
        raise ValueError(f'{path}: more than 80 collision faces need face groups, which are not compiled here')
    bounds = data['collisionBounds']
    model = {'boxMin': tuple(f32(v) for v in bounds['min']), 'boxMax': tuple(f32(v) for v in bounds['max']),
             'sphereCentre': tuple(f32(v) for v in bounds['center']), 'sphereRadius': f32(bounds['radius']),
             'spheres': spheres, 'boxes': boxes, 'vertices': vertices, 'triangles': triangles, 'groups': []}
    if data.get('vehicleType') in ('bike', 'bmx'):
        # CBike: the frames SetupSuspensionLines reads and the front seat dummy (frames in
        # model space, the glTF matrices concatenated).
        return {'name': Path(path).stem, 'modelId': data.get('legacyId'), 'vehicleType': data['vehicleType'],
                'handling': data['handling']['legacyName'], 'model': model, 'frames': frames,
                'bikeSteerAngle': f32(data['wheels']['bikeSteerAngle']),
                'wheelSizeFront': f32(data['wheels']['scaleFront']), 'wheelSizeRear': f32(data['wheels']['scaleRear'])}
    return {'name': Path(path).stem, 'modelId': data.get('legacyId'), 'vehicleType': data.get('vehicleType'),
            'handling': data['handling']['legacyName'], 'model': model,
            # Boats have no wheel dummies.
            'wheels': [wheels[s] for s in WHEEL_SIDES] if all(s in wheels for s in WHEEL_SIDES) else None,
            'wheelSizeFront': f32(data.get('wheels', {}).get('scaleFront', 1.0)),
            'wheelSizeRear': f32(data.get('wheels', {}).get('scaleRear', 1.0))}


if __name__ == '__main__':
    import sys
    v = load_vehicle(sys.argv[1])
    print(v['name'], v['modelId'], v['handling'], v['wheels'], v['wheelSizeFront'], v['wheelSizeRear'])
    print(len(v['model']['spheres']), 'spheres', len(v['model']['triangles']), 'faces', len(v['model']['vertices']))

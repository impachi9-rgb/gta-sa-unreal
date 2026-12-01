"""3D marker x86 oracle (Source/SaGameCore/Public/Markers3d.h, docs/notes/markers.ru.md).

Runs gta_sa.exe 1.0 US's C3dMarkers::PlaceMarker (0x725120), PlaceMarkerSet (0x725BA0),
PlaceMarkerCone (0x726D40), CTheScripts::HighlightImportantArea (0x485E00), C3dMarkers::Update
(0x7227B0) and C3dMarkers::Render (0x725040) unmodified, C3dMarker::AddMarker and
C3dMarker::Render included. Substituted: the RenderWare clump/atomic/frame services (a fake atomic
per clone with the case's bounding radius, identity frames), the lights, the world queries (water,
collision, ground, line of sight: the answers each call gets are written to the fixture) and
CCamera::IsSphereVisible. RpAtomicRender is captured: the frame matrix and material colour drawn.

    python tools/prepare_markers_oracle.py gta_sa.exe fixture.txt
"""
import argparse
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_ECX

MARKERS = 0xC7DD58
SIZE = 0xA0
CLUMPS = {0: 0x1001, 1: 0x1002, 4: 0x1004}  # diamond, cylinder, hoop as RpClump stand-ins
MODEL_OF_CLUMP = {0x1001: 1, 0x1002: 2, 0x1004: 3}  # MarkerModel
STUB_RENDER = 0x3000900
THUNK = 0x3000A00
HEAP = 0x4100000


class MarkersOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0x4000000, 0x400000)
        self.uc.mem_map(0, 0x1000)
        # RwEngineInstance->RwRenderStateSet at +0x20: a bare return.
        self.write(0xC97B24, '<I', 0x4000000)
        self.write(0x4000020, '<I', 0x3000800)
        self.uc.mem_write(0x3000800, b'\xc3')
        self.uc.mem_write(STUB_RENDER, b'\xc3')
        self.uc.mem_write(THUNK, b'\xd9\x05' + struct.pack('<I', 0x3000B00) + b'\xc3')
        self.write(0xC7C6DC, '<7I', CLUMPS[0], CLUMPS[1], 0, 0, CLUMPS[4], CLUMPS[0], CLUMPS[0])
        # The shared geometry: flags at +8, the material list at +0x20 -> [material].
        self.geometry = 0x4000100
        self.material = 0x4000200
        self.write(self.geometry + 0x20, '<I', 0x4000180)
        self.write(0x4000180, '<I', self.material)
        self.centre = 0x4000300
        self.heap = HEAP
        self.answers = {}
        self.radii = {}
        self.draws = []
        self.visible = lambda address: True
        hooks = [0x56E250, 0x6E8580, 0x410CE0, 0x5696C0, 0x569660, 0x56BA00, 0x749B70, 0x749E60, 0x7F0410,
                 0x74BF20, 0x7328A0, 0x749DC0, 0x7F05A0, 0x7F0910, 0x735C80, 0x735D50, 0x735D70, 0x735BD0,
                 0x735C40, 0x723240, 0x7211F0, 0x420C40, STUB_RENDER]
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def alloc(self, size):
        address = self.heap
        self.heap += (size + 15) & ~15
        self.uc.mem_write(address, bytes(size))
        return address

    def frame(self):
        frame = self.alloc(0x60)
        self.write(frame + 0x10, '<16f', 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0)
        return frame

    def ret_float(self, value):
        # A fixed thunk (FLD the value; RET) entered with the caller's return address on the stack.
        self.write(0x3000B00, '<f', value)
        self.uc.reg_write(UC_X86_REG_EIP, THUNK)

    def hook(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        farg = lambda i: self.read(sp + 4 + 4 * i, '<f')[0]
        result = 0
        pop = 0
        a = self.answers
        if address == 0x56E250:
            result = self.centre
        elif address == 0x6E8580:
            result = a['water']
            if result:
                self.write(arg(3), '<f', a['level'])
        elif address == 0x410CE0:
            result = a['loaded']
        elif address == 0x5696C0:
            if arg(3):
                self.write(arg(3), '<B', a['ground_found'])
            self.ret_float(a['ground'])
            return
        elif address == 0x569660:
            self.ret_float(a['ground2d'])
            return
        elif address == 0x56BA00:
            result = a['los']
            if result:
                self.write(arg(2) + 8, '<f', a['los_z'])
        elif address == 0x749B70:
            self.write(arg(2), '<I', arg(0))
        elif address == 0x749E60:
            atomic = self.alloc(0x50)
            source = arg(0)
            self.write(atomic + 0x18, '<I', self.geometry)
            self.write(atomic + 0x28, '<f', self.radii[MODEL_OF_CLUMP[source]])
            self.write(atomic + 0x48, '<I', STUB_RENDER)
            self.write(atomic + 0x4C, '<I', MODEL_OF_CLUMP[source])  # past RpAtomic: the oracle's tag
            result = atomic
        elif address == 0x7F0410:
            result = self.frame()
        elif address == 0x74BF20:
            self.write(arg(0) + 4, '<I', arg(1))
        elif address == 0x420C40:
            result = 1 if self.visible(arg(0)) else 0
            pop = 12
        elif address == STUB_RENDER:
            atomic = arg(0)
            frame = self.read(atomic + 4, '<I')[0]
            matrix = self.read(frame + 0x10, '<16I')
            rows = matrix[0:3] + matrix[4:7] + matrix[8:11] + matrix[12:15]
            colour = self.read(self.material + 4, '<4B')
            self.draws.append((self.read(atomic + 0x4C, '<I')[0], *rows, *colour))
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def init(self):
        self.uc.mem_write(MARKERS, bytes(SIZE * 32))
        for i in range(32):
            base = MARKERS + i * SIZE
            self.write(base + 0x50, '<H', 0x101)
            self.write(base + 0x58, '<4B', 255, 255, 255, 255)
            self.write(base + 0x5C, '<Hh', 0x400, 5)
            self.write(base + 0x64, '<5f', 0.25, 1, 1, 1, 0)
            self.write(base + 0x78, '<3f', 0, 0, 1)
            self.write(base + 0x84, '<h', 30000)
            self.write(base + 0x8C, '<f', 65535.0)
        self.write(0xC7C700, '<f', 0.0)
        self.write(0xC7C704, '<B', 0)
        self.write(0x8D5E44, '<B', 0)

    def marker(self, i):
        base = MARKERS + i * SIZE
        m = self.read(base, '<16I')
        rows = m[0:3] + m[4:7] + m[8:11] + m[12:15]
        atomic = self.read(base + 0x48, '<I')[0]
        model = self.read(atomic + 0x4C, '<I')[0] if atomic else 0
        t, used, must, ident = self.read(base + 0x50, '<HBBI')
        colour = self.read(base + 0x58, '<4B')
        period, rotate, start = self.read(base + 0x5C, '<HhI')
        floats = self.read(base + 0x64, '<8I')  # fraction stdSize size brightness range normal
        mapx, mapy = self.read(base + 0x84, '<hh')
        roof, lx, ly, lz, test = self.read(base + 0x8C, '<4II')
        return [*rows, model, t, used, must, ident, *colour, period, rotate, start, *floats, mapx, mapy,
                roof, lx, ly, lz, test]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = MarkersOracle(a.exe)
    rng = random.Random(0x725120)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    pos = 0x4000400
    with a.output.open('w', encoding='ascii') as out:
        for case in range(240):
            o.init()
            o.heap = HEAP
            radii = {1: f32(rng.uniform(0.5, 2.0)), 2: f32(rng.uniform(0.5, 2.0)), 3: f32(rng.uniform(0.5, 2.0))}
            o.radii = radii
            centre = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(0, 50))]
            camera = [f32(centre[0] + rng.uniform(-6, 6)), f32(centre[1] + rng.uniform(-6, 6)), f32(centre[2] + 3)]
            o.write(o.centre, '<3f', *centre)
            o.write(0xB6F03C, '<I', 0)
            o.write(0xB6F02C, '<3f', *camera)
            force = int(case % 9 == 4)
            o.write(0xC7C704, '<B', force)
            ids = [rng.randrange(1, 1 << 31) for _ in range(rng.choice([1, 2, 3, 6, 40]))]
            time = rng.randrange(0, 1 << 30)
            out.write('C ' + ' '.join(map(str, [case, *map(bits, centre), *map(bits, camera), force,
                                               *(bits(radii[k]) for k in (1, 2, 3))])) + '\n')
            frames = rng.choice([1, 4, 12, 30])
            for frame in range(frames):
                step = f32(rng.choice([1.0, 0.5, 1.6666666, 3.0, 0.0]))
                time += rng.choice([0, 16, 33, 2500])
                o.write(0xB7CB84, '<I', time)
                o.write(0xB7CB5C, '<f', step)
                for call in range(rng.choice([0, 1, 2, 4, 12, 36])):
                    op = rng.choice([0, 0, 0, 1, 1, 2, 3])
                    ident = rng.choice(ids)
                    kind = rng.choice([0, 1, 1, 2, 3, 4, 5, 6, 7])
                    near = rng.random() < 0.7
                    spread = rng.choice([0.5, 3, 12, 30, 140, 400])
                    x = f32(centre[0] + rng.uniform(-spread, spread)) if near else f32(rng.choice([centre[0], 0.0, 100.25]))
                    y = f32(centre[1] + rng.uniform(-spread, spread)) if near else f32(rng.choice([centre[1], 0.0, -7.5]))
                    z = f32(rng.choice([centre[2] + rng.uniform(-5, 5), -100.0, -150.0, 20.0]))
                    size = f32(rng.choice([0.5, 1.0, 2.0, 3.5, rng.uniform(0.1, 6)]))
                    colour = [rng.randrange(256) for _ in range(4)]
                    period = rng.choice([0x400, 0x800, 0])
                    fraction = f32(rng.choice([0.2, 0.1, 0.25, 0.0]))
                    rotate = rng.choice([0, 5, 1, -3, 100])
                    normal = [f32(v) for v in rng.choice([(0, 0, 1), (0, 0, 0), (1, 0, 0), (0.6, 0.0, 0.8),
                                                          (0.3, -0.4, 0.866)])]
                    zcheck = rng.randrange(2)
                    ans = {'water': int(rng.random() < 0.2), 'level': f32(z + rng.uniform(-3, 3)),
                           'loaded': int(rng.random() < 0.8), 'ground_found': int(rng.random() < 0.85),
                           'ground': f32(z + rng.uniform(-10, 2)), 'ground2d': f32(rng.uniform(-5, 40)),
                           'los': int(rng.random() < 0.3), 'los_z': f32(z + rng.uniform(-1, 1))}
                    o.answers = ans
                    o.write(pos, '<3f', x, y, z)
                    if op == 0:
                        o.call(0x725120, ident, kind, pos, bits(size), *colour, period, bits(fraction),
                               rotate & 0xFFFF, *map(bits, normal), zcheck)
                    elif op == 1:
                        o.call(0x725BA0, ident, kind, pos, bits(size), *colour, period, bits(fraction), rotate & 0xFFFF)
                    elif op == 2:
                        o.call(0x726D40, ident, pos, bits(size), *colour[:4], period, bits(fraction),
                               rotate & 0xFFFF, zcheck)
                    else:
                        x2 = f32(x + rng.uniform(-8, 8))
                        y2 = f32(y + rng.uniform(-8, 8))
                        o.call(0x485E00, ident, bits(x), bits(y), bits(x2), bits(y2), bits(z))
                        size, normal = x2, [y2, 0.0, 0.0]  # carried in the record's size and normal fields
                    after = o.read(pos, '<3I')
                    out.write('P ' + ' '.join(map(str, [op, ident, kind, bits(x), bits(y), bits(z), bits(size), *colour,
                        period, bits(fraction), rotate, *map(bits, normal), zcheck, ans['water'], bits(ans['level']),
                        ans['loaded'], ans['ground_found'], bits(ans['ground']), bits(ans['ground2d']), ans['los'],
                        bits(ans['los_z']), *after])) + '\n')
                o.call(0x7227B0)
                mask = rng.randrange(1 << 32)
                o.visible = lambda address, mask=mask: (mask >> (((address - MARKERS - 0x30) // SIZE) & 31)) & 1
                o.draws.clear()
                o.call(0x725040)
                out.write('R ' + ' '.join(map(str, [bits(step), time, mask, o.read(0xC7C6D8, '<I')[0],
                                                     o.read(0x8D5E44, '<B')[0], bits(o.read(0xC7C700, '<f')[0]),
                                                     len(o.draws)])) + '\n')
                for draw in o.draws:
                    out.write('D ' + ' '.join(map(str, draw)) + '\n')
                for i in range(32):
                    out.write('M ' + ' '.join(map(str, o.marker(i))) + '\n')
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()

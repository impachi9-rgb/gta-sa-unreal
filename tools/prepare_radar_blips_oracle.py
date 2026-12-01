"""Radar blips x86 oracle: CRadar::DrawBlips (0x588050) runs unmodified over generated blips.

Everything DrawBlips draws goes through RwIm2DRenderPrimitive (0x734E90); the oracle records
the vertices it is given (position, colour, texture coordinates) with the texture raster last
set through RwRenderStateSet. CHudColours is built by its own constructor (0x58FDA0).

The services DrawBlips reads are answered by the oracle: FindPlayerPed, FindPlayerVehicle,
FindPlayerCentreOfWorldForMap, FindPlayerHeading, CPlayerPed::IsHidden, the vehicle, ped and
object pools' GetAt, the pickup index and CPickup::GetPosn, CPlaceable::GetHeading,
CTheScripts::IsPlayerOnAMission, CTheZones::GetCurrentZoneLockedOrUnlocked. SetupAirstripBlips
returns at once (airstrips are not ported). DisplayThisBlip starts with an obfuscated thunk
(0x408040) that reads CGame::currArea; the oracle answers it with 0xB72914 and resumes at
0x583B45. Searchlight and airstrip blips are not generated.

Each case: a `case` line with the inputs, `trace` lines for the blips, then `prim` lines (the
primitives in order), a `legend` line and an `end` line. Floats are written as bits.
"""
import argparse
import math
import random
import struct
from pathlib import Path
from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP

BASE = 0x4000000
PED = BASE + 0x1000
VEHICLE = BASE + 0x3000
ENGINE = BASE + 0x5000        # RwEngineInstance, its +0x20 is RwRenderStateSet
TEXTURES = BASE + 0x6000      # 64 fake RwTextures; the first dword is the raster
RASTER = BASE + 0x100000      # raster of sprite i is RASTER + i
ENTITIES = BASE + 0x10000     # 0x1000 bytes each
SCRATCH = BASE + 0x8000
THUNK = 0x3000900
STUB = 0x3000800

TRACES = 0xBA86F0


class BlipOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x400000)
        # The CHudColours constructor's static guard reads the zero page (as the help box oracle).
        self.uc.mem_map(0, 0x1000)
        self.write(0, '<I', 0xFFFFFFFF)
        self.uc.mem_write(STUB, b'\xc3')
        self.uc.mem_write(THUNK, b'\xd9\x05' + struct.pack('<I', SCRATCH) + b'\xc3')
        self.write(0xC97B24, '<I', ENGINE)
        self.write(ENGINE + 0x20, '<I', STUB)
        for i in range(64):
            self.write(TEXTURES + 0x10 * i, '<I', RASTER + i)
            self.write(0xBAA250 + 4 * i, '<I', TEXTURES + 0x10 * i)
        self.call(0x58FDA0, this=0xBAB22C)
        hooks = [0x587D20, STUB, 0x734E90, 0x56E210, 0x56E0D0, 0x56E400, 0x56E450, 0x609620, 0x464D50,
                 0x4048E0, 0x404910, 0x465040, 0x4552A0, 0x4549A0, 0x441DB0, 0x572130, 0x583B40,
                 0x43EA00, 0x584480, 0x4839A0, 0x727D60]
        for address in hooks:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)
        self.reset()

    def reset(self):
        self.prims = []
        self.raster = 0
        self.entities = {}     # (pool, handle) -> address
        self.headings = {}     # address -> heading
        self.pickups = {}      # handle -> (index, position)
        self.zones = {}        # (x bits, y bits) -> 0/1
        self.unexpected = []

    def fld_return(self, uc, sp, value, pop):
        # Return a float on the x87 stack through a fixed thunk (fld [SCRATCH]; ret). The thunk is
        # written once: Unicorn keeps translated code, so rewriting it per call is not reliable.
        assert pop == 0
        self.write(SCRATCH, '<f', value)
        uc.reg_write(UC_X86_REG_EIP, THUNK)

    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = 0
        pop = 0
        if address == STUB:
            if arg(0) == 1:
                self.raster = arg(1)
            return
        if address == 0x583B40:
            uc.reg_write(UC_X86_REG_EAX, self.read(0xB72914, '<I')[0])
            uc.reg_write(UC_X86_REG_EIP, 0x583B45)
            return
        if address == 0x734E90:
            count = arg(2)
            vertices = []
            for v in range(count):
                x, y, z, rhw, colour, u, w = struct.unpack('<4fI2f', self.uc.mem_read(arg(1) + 28 * v, 28))
                vertices.append((bits(x), bits(y), bits(u), bits(w), colour))
            texture = self.raster - RASTER if RASTER <= self.raster < RASTER + 64 else -1
            self.prims.append((arg(0), texture, vertices))
        elif address == 0x56E210:
            index = arg(0)
            result = PED if index in (0, 0xFFFFFFFF) else 0
        elif address == 0x56E0D0:
            index = arg(0)
            result = self.vehicle if index in (0, 0xFFFFFFFF) else 0
        elif address == 0x56E400:
            self.write(arg(0), '<3f', *self.centre)
            result = arg(0)
        elif address == 0x56E450:
            self.fld_return(uc, sp, self.heading, 0)
            return
        elif address == 0x441DB0:
            self.fld_return(uc, sp, self.headings[uc.reg_read(UC_X86_REG_ECX)], 0)
            return
        elif address == 0x609620:
            result = self.hidden
        elif address == 0x464D50:
            result = self.on_mission
        elif address in (0x4048E0, 0x404910, 0x465040):
            pool = {0x4048E0: 1, 0x404910: 2, 0x465040: 3}[address]
            result = self.entities.get((pool, arg(0)), 0)
            pop = 4
        elif address == 0x4552A0:
            result = self.pickups[arg(0)][0] if arg(0) in self.pickups else 0xFFFFFFFF
        elif address == 0x4549A0:
            index = (uc.reg_read(UC_X86_REG_ECX) - 0x9788C0) // 0x20
            position = next(p for i, p in self.pickups.values() if i == index)
            self.write(arg(0), '<3f', *position)
            result = arg(0)
            pop = 4
        elif address == 0x572130:
            result = self.zones[(arg(0), arg(1))]
        elif address == 0x587D20:
            pass  # SetupAirstripBlips: airstrips are not ported
        else:
            self.unexpected.append(address)
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)


def rnd_f(rng, low, high):
    return f32(rng.uniform(low, high))


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--cases', type=int, default=3000)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = BlipOracle(a.exe)
    rng = random.Random(0x588050)
    screens = [(640, 448), (1920, 1080), (1366, 768), (2560, 1440), (800, 600), (1280, 1024)]
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        for case in range(a.cases):
            o.reset()
            w, h = rng.choice(screens)
            drawing_map = int(rng.random() < 0.12)
            shows = [int(rng.random() < 0.85) for _ in range(4)]   # locations, contacts, mission, other
            radar_range = rng.choice([180.0, 350.0, rnd_f(rng, 180.0, 350.0), 2990.0 if drawing_map else 250.0])
            origin = (rnd_f(rng, -3000, 3000), rnd_f(rng, -3000, 3000))
            orientation = rnd_f(rng, -math.pi, math.pi)
            sin_o, cos_o = f32(math.sin(orientation)), f32(math.cos(orientation))
            if drawing_map:
                sin_o, cos_o, orientation = 0.0, 1.0, 0.0
            centre = (f32(origin[0] + rng.choice([0.0, rng.uniform(-30, 30)])),
                      f32(origin[1] + rng.choice([0.0, rng.uniform(-30, 30)])), rnd_f(rng, -10, 200))
            heading = rnd_f(rng, -math.pi, math.pi)
            top_down = int(rng.random() < 0.1)
            hidden = int(rng.random() < 0.1)
            in_vehicle = int(rng.random() < 0.3)
            subtype = rng.choice([0, 4, 4, 3])
            model = rng.choice([411, 539, 593])
            normal = int(rng.random() < 0.85)
            zoom = rng.choice([0, 0, 0, 0, 1, 50])
            show_all = int(rng.random() < 0.5)
            on_mission = int(rng.random() < 0.3)
            zones_revealed = rng.choice([0, 79, 80, 100])
            pause_ms = rng.randrange(1000, 100000)
            yah_timer = pause_ms - rng.choice([0, 199, 201, 499, 501, 900])
            yah_display = rng.randrange(2)

            o.write(0xC17044, '<2i', w, h)
            o.write(0xBA67A1, '<B', drawing_map)
            o.write(0xBA67C0, '<B', 0)          # m_bMapLoaded: the ruler is not drawn
            o.write(0xBA67AC, '<3f', 300.0, 320.0, 224.0)
            o.write(0xBA678D, '<B', shows[0])
            o.write(0xBA678E, '<B', shows[1])
            o.write(0xBA678F, '<B', shows[2])
            o.write(0xBA6790, '<B', shows[3])
            o.write(0xBA8314, '<f', radar_range)
            o.write(0xBAA248, '<2f', *origin)
            o.write(0xBA8308, '<3f', cos_o, sin_o, orientation)
            # CGame::currArea and the ped's area code; the world is both at 0.
            area, ped_area = (0, 0) if normal else rng.choice([(1, 0), (0, 1), (3, 3)])
            o.write(0xB72914, '<I', area)
            o.uc.mem_write(PED, bytes(0x800))
            o.write(PED + 0x2F, '<B', ped_area)
            o.write(0xB7CD98, '<I', PED)
            o.write(0xB7CD98 + 0x190, '<I', 0)
            o.uc.mem_write(VEHICLE, bytes(0x800))
            o.write(VEHICLE + 0x594, '<i', subtype)
            o.write(VEHICLE + 0x22, '<H', model)
            o.vehicle = VEHICLE if in_vehicle else 0
            o.centre = centre
            o.heading = heading
            o.hidden = hidden
            o.on_mission = on_mission
            o.write(0xB6F081, '<B', 0)
            o.write(0xB6F1A8, '<H', 1 if top_down else 4)
            o.write(0xA444A3, '<B', zoom)
            o.write(0xA444A2, '<B', show_all)
            o.write(0xA444A4, '<B', 0)
            o.write(0xBA372C, '<I', zones_revealed)
            o.write(0xB7CB7C, '<I', pause_ms)
            o.write(0xBAA358, '<I', yah_timer & 0xFFFFFFFF)
            o.write(0x8D0930, '<B', yah_display)
            o.write(0x859CF8, '<B', 0)
            o.uc.mem_write(0xBA8318, bytes(175 * 2))
            o.write(0xBA86B8, '<H', 0)

            o.uc.mem_write(TRACES, bytes(175 * 0x28))
            for i in range(175):
                o.write(TRACES + 0x28 * i + 0x25, '<B', 1)
            traces = []
            count = rng.choice([0, 1, 2, 3, 5, 8, 12])
            used = rng.sample(range(175), count)
            next_entity = 0
            for index in used:
                kind_type = rng.choice([1, 2, 3, 4, 4, 5, 7])
                display = rng.choice([0, 1, 2, 3, 3, 3])
                sprite = 0 if rng.random() < 0.5 else rng.choice([41, rng.randrange(1, 64)])
                colour = rng.choice([rng.randrange(0, 9), rng.randrange(0, 9), rng.getrandbits(32)])
                flags = 2 | (rng.getrandbits(8) & 0xFD) if rng.random() < 0.9 else rng.getrandbits(8) & 0xFD
                flags &= 0xDF if rng.random() < 0.7 else 0xFF
                kind = (rng.getrandbits(2) << 6) | (kind_type << 2) | display
                size = rng.choice([1, 1, 2, 3, 4, 0, 0xFFFF])
                spread = radar_range * rng.choice([0.3, 0.9, 1.2, 3.0, 8.0])
                pos = (f32(centre[0] + rng.uniform(-spread, spread)), f32(centre[1] + rng.uniform(-spread, spread)),
                       f32(centre[2] + rng.choice([0.0, rng.uniform(-10, 10), -2.0, 4.0, 2.0, -4.0])))
                handle = rng.randrange(1, 0x7FFF) << 8 | rng.randrange(256)
                exists, ent_pos, ent_heading = 0, (0.0, 0.0, 0.0), 0.0
                if kind_type in (1, 2, 3):
                    if rng.random() < 0.9:
                        exists = 1
                        address = ENTITIES + 0x1000 * next_entity
                        next_entity += 1
                        o.uc.mem_write(address, bytes(0x1000))
                        ent_pos = (f32(pos[0] + rng.uniform(-5, 5)), f32(pos[1] + rng.uniform(-5, 5)), pos[2])
                        ent_heading = rnd_f(rng, -math.pi, math.pi)
                        target = address
                        if kind_type == 2 and rng.random() < 0.3:
                            car = ENTITIES + 0x1000 * next_entity
                            next_entity += 1
                            o.uc.mem_write(car, bytes(0x1000))
                            o.write(address + 0x46C, '<I', 0x100)
                            o.write(address + 0x58C, '<I', car)
                            target = car
                        if rng.random() < 0.5:
                            o.write(target + 0x14, '<I', target + 0x800)
                            o.write(target + 0x800 + 0x30, '<3f', *ent_pos)
                        else:
                            o.write(target + 4, '<3f', *ent_pos)
                        o.headings[target] = ent_heading
                        o.entities[(kind_type, handle)] = address
                elif kind_type == 7:
                    if rng.random() < 0.9:
                        exists = 1
                        ent_pos = (f32(pos[0] + rng.uniform(-5, 5)), f32(pos[1] + rng.uniform(-5, 5)), pos[2])
                        o.pickups[handle] = (len(o.pickups), ent_pos)
                zone = rng.randrange(2)
                o.zones[(bits(pos[0]), bits(pos[1]))] = zone
                base = TRACES + 0x28 * index
                o.write(base, '<I', colour)
                o.write(base + 4, '<I', handle)
                o.write(base + 8, '<3f', *pos)
                o.write(base + 0x14, '<H', rng.randrange(1, 100))
                o.write(base + 0x18, '<f', 1.0)
                o.write(base + 0x1C, '<H', size)
                o.write(base + 0x20, '<I', 0)
                o.write(base + 0x24, '<bBB', sprite, flags, kind)
                traces.append((index, colour, handle, *map(bits, pos), size, sprite, flags, kind, exists,
                               *map(bits, ent_pos), bits(ent_heading), zone))
            o.call(0x588050)
            if o.unexpected:
                raise RuntimeError(f'case {case}: unexpected calls {[hex(x) for x in o.unexpected]}')
            out.write(' '.join(map(str, ['case', w, h, drawing_map, *shows, bits(radar_range), *map(bits, origin),
                                         bits(sin_o), bits(cos_o), bits(orientation), *map(bits, centre),
                                         bits(heading), top_down, hidden, in_vehicle, subtype, model, normal, zoom,
                                         show_all, on_mission, zones_revealed, pause_ms, yah_timer & 0xFFFFFFFF,
                                         yah_display])) + '\n')
            for t in traces:
                out.write(' '.join(map(str, ['trace', *t])) + '\n')
            for kind, texture, vertices in o.prims:
                out.write(' '.join(map(str, ['prim', kind, texture, len(vertices),
                                             *[x for v in vertices for x in v]])) + '\n')
            legend_count = o.read(0xBA86B8, '<H')[0]
            legend = o.read(0xBA8318, f'<{legend_count}h') if legend_count else ()
            out.write(' '.join(map(str, ['legend', legend_count, *legend, o.read(0xBAA358, '<I')[0],
                                         o.read(0x8D0930, '<B')[0]])) + '\n')
            out.write('end\n')
    identity(a.exe, [], a.output, {}, a.upstream)


if __name__ == '__main__':
    main()

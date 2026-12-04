"""Run the 1.0 US CCullZones functions in Unicorn over random zone sets.

AddCullZone (0x72DF70), AddTunnelAttributeZone (0x72DB50), AddMirrorAttributeZone (0x72DC10),
Init (0x72D6B0), FindAttributesForCoors (0x72D970), FindTunnelAttributesForCoors (0x72D9F0),
FindMirrorAttributesForCoors (0x72DA70), FindZoneWithStairsAttributeForPlayer (0x72DAD0, which asks
FindPlayerCoors for the point) and
Update (0x72DEC0) run unmodified on the zone arrays (attribute zones 0xC81F50, tunnel zones
0xC81C80, mirror zones 0xC815C0, counts 0xC87AC8/0xC87AC0/0xC87AC4, flags 0xC87AB8/0xC87ABC).
Update's services are replaced: CWorld::FindPlayerCoors, CCamera::GetGameCamPosition,
CWorld::FindPlayerPed and CPed::IsAlive answer with the case's values and
CPlayerPed::SetWantedLevelNoDrop is recorded.

Fixture lines (floats as their bits in hex, integers in decimal):
    reset                                       empty arrays, flags 0 (the oracle's own)
    add|tunnel <centre xyz> <v1x v1y minZ v2x v2y maxZ> <flags>
    mirror <centre xyz> <v1x v1y minZ v2x v2y maxZ> <flags> <mirrorV nx ny nz>
    init
    attr|tun <index> <the zone's nine signed shorts>       after each scene
    mir <index> <eight shorts> <mirrorV bits> <nx ny nz flags bytes>
    find <xyz> = <attributes> <tunnel attributes> <mirror index or -1> <stairs index or -1>
    update <frame> <military off> <alive> <camera xyz> <player xyz> = <camera> <player> <wanted>
Only generated fixture data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import Oracle
from prepare_ped_physics_oracle import EXE_HASH, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

INIT = 0x72D6B0
ADD_CULL_ZONE = 0x72DF70
ADD_TUNNEL = 0x72DB50
ADD_MIRROR = 0x72DC10
FIND_ATTRIBUTES = 0x72D970
FIND_TUNNEL = 0x72D9F0
FIND_MIRROR = 0x72DA70
FIND_STAIRS = 0x72DAD0
UPDATE = 0x72DEC0
FLAG_QUERIES = [0x72DD30,0x72DD40,0x72DD50,0x72DD60,0x72DD70,0x72DD80,0x72DDA0,0x72DDB0,0x72DDC0]
ARBITRARY_AREA = 0x72DDE0

ATTRIBUTE_ZONES, TUNNEL_ZONES, MIRROR_ZONES = 0xC81F50, 0xC81C80, 0xC815C0
NUM_ATTRIBUTE, NUM_TUNNEL, NUM_MIRROR = 0xC87AC8, 0xC87AC0, 0xC87AC4
FLAGS_CAMERA, FLAGS_PLAYER, MILITARY_OFF = 0xC87ABC, 0xC87AB8, 0xC87ACD
FRAME_COUNTER = 0xB7CB4C
# The arrays' capacities in the executable (they end where the next array starts).
MAX_ATTRIBUTE, MAX_TUNNEL, MAX_MIRROR = 1300, 40, 72

FIND_PLAYER_COORS = 0x56E010
GET_GAME_CAM_POSITION = 0x50AE50
FIND_PLAYER_PED = 0x56E210
IS_ALIVE = 0x5E0170
SET_WANTED_NO_DROP = 0x609F30
FAKE_PED = 0x5F00000


class CullOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.camera = self.alloc(bytes(12))
        self.player = (0.0, 0.0, 0.0)
        self.alive = 1
        self.wanted = []

        def ret(uc, value, pop):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_EAX, value)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])

        def player_coors(uc, *_):
            sp = uc.reg_read(UC_X86_REG_ESP)
            out, = struct.unpack('<I', uc.mem_read(sp + 4, 4))
            uc.mem_write(out, struct.pack('<3f', *self.player))
            ret(uc, out, 0)

        def wanted(uc, *_):
            sp = uc.reg_read(UC_X86_REG_ESP)
            self.wanted.append(struct.unpack('<i', uc.mem_read(sp + 4, 4))[0])
            ret(uc, 0, 4)

        hooks = {
            FIND_PLAYER_COORS: player_coors,
            GET_GAME_CAM_POSITION: lambda uc, *_: ret(uc, self.camera, 0),
            FIND_PLAYER_PED: lambda uc, *_: ret(uc, FAKE_PED, 0),
            IS_ALIVE: lambda uc, *_: ret(uc, self.alive, 0),
            SET_WANTED_NO_DROP: wanted,
        }
        for address, hook in hooks.items():
            self.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)

    def put(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def reset(self):
        for address in (NUM_ATTRIBUTE, NUM_TUNNEL, NUM_MIRROR, FLAGS_CAMERA, FLAGS_PLAYER):
            self.put(address, '<i', 0)

    def counts(self):
        return [self.read(a, '<i')[0] for a in (NUM_ATTRIBUTE, NUM_TUNNEL, NUM_MIRROR)]


def box(rng):
    """A centre and the two half vectors of a zone as the IPL files give them, sometimes wild."""
    def coordinate(span):
        if rng.random() < 0.03:  # beyond a short: the truncation wraps
            return f32(rng.uniform(-40000.0, 40000.0))
        return f32(rng.choice([rng.uniform(-span, span), round(rng.uniform(-span, span))]))
    centre = (coordinate(3000.0), coordinate(3000.0), f32(rng.uniform(-50.0, 300.0)))
    v1x, v1y = coordinate(60.0), coordinate(60.0)
    if rng.random() < 0.7:  # perpendicular halves, as the stock zones have
        scale = rng.uniform(0.2, 3.0)
        v2x, v2y = f32(-v1y * scale), f32(v1x * scale)
    else:
        v2x, v2y = coordinate(60.0), coordinate(60.0)
    low = f32(rng.uniform(-100.0, 100.0))
    high = f32(low + rng.choice([rng.uniform(0.5, 80.0), rng.uniform(-5.0, 0.0), 40000.0]))
    return centre, (v1x, v1y, low, v2x, v2y, high)


def flag_word(rng):
    return rng.choice([rng.getrandbits(16), 1 << rng.randrange(16), 0x0800, 0x0080, 0x0880, 0x1000, 0x0002,
                       0x0802, 0, rng.getrandbits(16) | 0x0002])


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


def probe(rng, zones):
    """A point inside, on the edge of or near a zone, or anywhere."""
    if zones and rng.random() < 0.8:
        centre, (v1x, v1y, low, v2x, v2y, high) = rng.choice(zones)
        def share():
            return rng.uniform(-0.95, 0.95) if rng.random() < 0.6 else rng.choice([rng.uniform(-1.1, 1.1), 1.0, -1.0])
        a, b = share(), share()
        inside = rng.uniform(low, high) if high > low else low
        z = inside if rng.random() < 0.7 else rng.choice([low, high, f32(low + 1.0), float(int(low)), float(int(high))])
        return (f32(centre[0] + a * v1x + b * v2x), f32(centre[1] + a * v1y + b * v2y), f32(z))
    return (f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-50, 300)))


def signed(value):
    return struct.unpack('<i', struct.pack('<I', value & 0xFFFFFFFF))[0]


def zone_words(o, address):
    return list(o.read(address, '<9h'))


def prepare(args):
    o = CullOracle(args.exe)
    rng = random.Random(0x72DF70)
    stats = {'scenes': 0, 'finds': 0, 'updates': 0, 'hits': 0, 'wanted': 0, 'queries': 0, 'areas': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        # Matching source: src/Game/Renderer/zonecull.cpp at
        # gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8.
        def area(point,corners):
            values = [*point,*[v for corner in corners for v in corner]]
            result = o.call(ARBITRARY_AREA,*(bits(v) for v in values))&255
            out.write(f'area {hexes(values)} = {result}\n')
            stats['areas'] += 1

        square = [(-1.,-1.),(-1.,1.),(1.,1.),(1.,-1.)]
        shapes = [square,list(reversed(square)),[(0.,0.)]*4,
                  [(0.,0.),(1.,0.),(2.,0.),(3.,0.)],
                  [(-1.,-1.),(1.,1.),(-1.,1.),(1.,-1.)],
                  [(-1.,-1.),(-1.,1.),(0.,0.),(1.,-1.)]]
        for shape in shapes:
            for x in [-2.,-1.,0.,1.,2.]:
                for y in [-2.,-1.,0.,1.,2.]:
                    area((x,y),shape)
        for value in [float('nan'),float('inf'),-float('inf'),-0.0]:
            area((value,0.),square)
            area((0.,value),square)
        # PC24 keeps the x87 exponent range: float intermediates would overflow/underflow.
        for scale in [struct.unpack('<f',struct.pack('<I',0x7f7fffff))[0],2.**-100]:
            diamond = [(-scale,0.),(0.,scale),(scale,0.),(0.,-scale)]
            for point in [(0.,0.),(scale,scale*0.5),(-scale,scale*0.5),(scale,0.)]:
                area(point,diamond)
        area_rng = random.Random(0x72dde0)
        for _ in range(128):
            area(tuple(f32(area_rng.uniform(-100,100)) for _ in range(2)),
                 [tuple(f32(area_rng.uniform(-100,100)) for _ in range(2)) for _ in range(4)])
        for _ in range(args.scenes):
            o.reset()
            out.write('reset\n')
            zones = []
            for _ in range(rng.randint(1, 40)):
                counts = o.counts()
                centre, rest = box(rng)
                kind = rng.choice(['add'] * 6 + ['tunnel', 'mirror'])
                flags = flag_word(rng)
                vec = o.alloc(struct.pack('<3f', *centre))
                if kind == 'mirror':
                    if counts[2] >= MAX_MIRROR:
                        continue
                    extra = (f32(rng.uniform(-500, 500)), f32(rng.uniform(-1.2, 1.2)), f32(rng.uniform(-1.2, 1.2)),
                             f32(rng.uniform(-1.2, 1.2)))
                    o.call(ADD_MIRROR, vec, *(bits(v) for v in rest), flags, *(bits(v) for v in extra))
                    out.write(f'mirror {hexes(centre + rest)} {flags} {hexes(extra)}\n')
                else:
                    if counts[0] >= MAX_ATTRIBUTE - 1 or counts[1] >= MAX_TUNNEL - 1:
                        continue
                    o.call(ADD_TUNNEL if kind == 'tunnel' else ADD_CULL_ZONE, vec, *(bits(v) for v in rest), flags)
                    out.write(f'{kind} {hexes(centre + rest)} {flags}\n')
                zones.append((centre, rest))
            if rng.random() < 0.1:
                o.call(INIT)
                out.write('init\n')
            attributes, tunnels, mirrors = o.counts()
            for i in range(attributes):
                out.write(f"attr {i} {' '.join(map(str, zone_words(o, ATTRIBUTE_ZONES + 0x12 * i)))}\n")
            for i in range(tunnels):
                out.write(f"tun {i} {' '.join(map(str, zone_words(o, TUNNEL_ZONES + 0x12 * i)))}\n")
            for i in range(mirrors):
                base = MIRROR_ZONES + 0x18 * i
                shorts = o.read(base, '<8h')
                mirror_v, = o.read(base + 0x10, '<I')
                tail = o.read(base + 0x14, '<3bB')
                out.write(f"mir {i} {' '.join(map(str, shorts))} {mirror_v:08x} {' '.join(map(str, tail))}\n")
            for _ in range(rng.randint(5, 40)):
                point = probe(rng, zones)
                args3 = [bits(v) for v in point]
                found = signed(o.call(FIND_ATTRIBUTES, *args3))
                tunnel = signed(o.call(FIND_TUNNEL, *args3))
                mirror = o.call(FIND_MIRROR, *args3)
                o.player = point  # the stairs search takes the player's position (FindPlayerCoors)
                stairs = o.call(FIND_STAIRS)
                mirror_index = -1 if mirror == 0 else (mirror - MIRROR_ZONES) // 0x18
                stairs_index = -1 if stairs == 0 else (stairs - ATTRIBUTE_ZONES) // 0x12
                stats['hits'] += found != 0
                out.write(f'find {hexes(point)} = {found} {tunnel} {mirror_index} {stairs_index}\n')
                stats['finds'] += 1
            for _ in range(rng.randint(1, 6)):
                frame = rng.choice([2, 6, rng.getrandbits(32), 10, 14])
                military_off, alive = int(rng.random() < 0.2), int(rng.random() < 0.85)
                camera, player = probe(rng, zones), probe(rng, zones)
                o.put(FRAME_COUNTER, '<I', frame)
                o.put(MILITARY_OFF, '<B', military_off)
                o.put(o.camera, '<3f', *camera)
                o.player, o.alive, o.wanted = player, alive, []
                o.call(UPDATE)
                flags_camera, flags_player = o.read(FLAGS_CAMERA, '<i')[0], o.read(FLAGS_PLAYER, '<i')[0]
                wanted = o.wanted[0] if o.wanted else 0
                stats['wanted'] += wanted != 0
                out.write(f'update {frame} {military_off} {alive} {hexes(camera)} {hexes(player)} = '
                          f'{flags_camera} {flags_player} {wanted}\n')
                stats['updates'] += 1
                answers = [o.call(address)&255 for address in FLAG_QUERIES]
                out.write('queries = '+' '.join(map(str,answers))+'\n')
                stats['queries'] += 1
            stats['scenes'] += 1
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **stats,
                'query_source':'Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8:src/Game/Renderer/zonecull.cpp',
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CCullZones functions; player, camera and '
                          'wanted-level services answered by the oracle'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(stats)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scenes', type=int, default=1500)
    prepare(parser.parse_args())

"""Run the reviewed gta_sa.exe 1.0 US CTrain in Unicorn and write a fixture for
tests/train_comparison.cpp.

CTrain::InitTrains (0x6F7440) reads the player's own data/paths/tracks*.dat through hooked
CFileMgr::LoadFile, operator new and sscanf. The queries FindClosestTrackNode (0x6F6BD0),
FindCoorsFromPositionOnTrack (0x6F59E0), FindNextStationPositionInDirection (0x6F5F00),
FindMaximumSpeedToStopAtStations (0x6F5BA0), FindPositionOnTrackFromCoors (0x6F6CC0) and
CTrain::ProcessControl (0x6F86A0) then run as the original instructions (x87 PC=24, the CRT pow
on its SSE2 path) on trains in scratch memory. Replaced: the pad getters, the timer and stat
values, rand, CWorld::ProcessVerticalLine (a hash of the point decides the hit and its
lighting), audio, RenderWare/world updates, the passenger functions and the free-body physics
of a derailed train. Only generated numbers are written.

Usage: python tools/prepare_train_oracle.py <gta_sa.exe> <content dir> <fixture.txt>
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from surfaces_handling_oracle import Oracle, bits, f32  # noqa: E402
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION  # noqa: E402
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP,  # noqa: E402
                               UC_X86_REG_MXCSR)

INIT_TRAINS, CLOSEST_NODE, COORS_ON_TRACK, NEXT_STATION = 0x6F7440, 0x6F6BD0, 0x6F59E0, 0x6F5F00
MAX_SPEED, POSITION_FROM_COORS, PROCESS_CONTROL = 0x6F5BA0, 0x6F6CC0, 0x6F86A0
TRACK_NODES, NUM_NODES, TRACK_LENGTH, STATION_DIST, STATION_COORS = 0xC38024, 0xC38014, 0xC37FEC, 0xC38034, 0x8D48F8
TIME_STEP, TIME_MS, DN_BALANCE, MODEL_VIEWER, MODEL_INFO = 0xB7CB5C, 0xB7CB84, 0x8D12C0, 0xBA6728, 0xA9B0C8
SSE2_AVAILABLE = 0xC9C400
HEAP, SCRATCH = 0x6000000, 0x5000000
TRAINS, MATRICES, MODELS, VTABLE, PAD, PLAYER_PED, OUT = (SCRATCH, SCRATCH + 0x8000, SCRATCH + 0x9000,
                                                        SCRATCH + 0xA000, SCRATCH + 0xB000, SCRATCH + 0xC000,
                                                        SCRATCH + 0xD000)
STUB = 0x3000200
FLOAT_RETURN = 0x3000100  # fld qword [0x3020080]; ret
LOAD_FILE, NEW, DELETE = 0x538890, 0x821195, 0x8213AE
VERTICAL_LINE, RAND, GET_STAT, GET_PAD, FIND_PLAYER_PED = 0x5674E0, 0x821B1E, 0x558E40, 0x53FB70, 0x56E210
GET_ACCELERATE, GET_BRAKE = 0x5403F0, 0x540080
AUDIO_EVENT, START_SHAKE, CAM_SHAKE = 0x4F6420, 0x53F920, 0x50A9F0
# Skipped services: address -> bytes the callee pops.
SKIPS = {0x502280: 0, 0x5485E0: 0, 0x542DD0: 0, 0x532B00: 0, 0x542560: 0, 0x6F6640: 0, 0x42CE40: 0,
         0x6F6850: 0, 0x6F8170: 0, 0x59AD70: 4, 0x54EF40: 4, DELETE: 0}
FILES = ['tracks.dat', 'tracks3.dat', 'tracks2.dat', 'tracks4.dat']
TRAIN_SIZE = 0x800


def line_hash(x, y, up):
    h = (bits(x) * 2654435761 ^ bits(y) * 40503 ^ (0x9E3779B9 if up else 0)) & 0xFFFFFFFF
    return (h ^ (h >> 15)) & 0xFFFFFFFF


class TrainOracle(Oracle):
    def __init__(self, exe, content):
        super().__init__(exe)
        self.content = content
        self.uc.mem_map(HEAP, 0x400000)
        self.uc.mem_map(SCRATCH, 0x10000)
        self.uc.mem_map(0, 0x1000)  # fs:[0]
        self.heap = HEAP
        self.rands, self.clacks, self.shakes, self.pad = [], 0, 0, (0, 0)
        self.stat = 0.0
        self.uc.mem_write(STUB, b'\xc2\x04\x00')
        for i in range(0x80):
            self.write(VTABLE + 4 * i, '<I', STUB)
        self.write(SSE2_AVAILABLE, '<I', 1)
        self.write(MODEL_VIEWER, '<B', 0)
        self.write(PLAYER_PED + 0x58C, '<I', 0)
        hooked = list(SKIPS) + [LOAD_FILE, NEW, VERTICAL_LINE, RAND, GET_STAT, GET_PAD, FIND_PLAYER_PED,
                                GET_ACCELERATE, GET_BRAKE, AUDIO_EVENT, START_SHAKE, CAM_SHAKE]
        for address in hooked:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)

    def call(self, address, *args, this=0):
        self.uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        return super().call(address, *args, this=this)

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result, pop = 0, SKIPS.get(address, 0)
        if address == LOAD_FILE:
            name = self.cstring(arg(0)).replace('\\', '/').split('/')[-1]
            data = (self.content / 'data' / 'Paths' / name).read_bytes()
            uc.mem_write(arg(1), data[:arg(2)])
            result = len(data)
        elif address == NEW:
            result = self.heap
            self.heap += (arg(0) + 31) & ~15  # zeroed, with a zero pad after each block
        elif address == VERTICAL_LINE:
            x, y, z = self.read(arg(0), '<3f')
            to_z, = self.read(sp + 8, '<f')
            h = line_hash(x, y, to_z > z)
            if to_z > z:
                result = int(h % 3 == 0)
            else:
                result = int(h % 7 != 0)
                if result:
                    self.write(arg(2) + 0x25, '<B', (h >> 8) & 0xFF)
        elif address == RAND:
            result = self.rands.pop(0)
        elif address == GET_STAT:
            self.write(0x3020080, '<d', self.stat)
            uc.reg_write(UC_X86_REG_EIP, FLOAT_RETURN)
            return
        elif address == GET_PAD:
            result = PAD
        elif address == FIND_PLAYER_PED:
            result = PLAYER_PED
        elif address == GET_ACCELERATE:
            result = self.pad[0] & 0xFFFF
        elif address == GET_BRAKE:
            result = self.pad[1] & 0xFFFF
        elif address == AUDIO_EVENT:
            self.clacks += 1
            pop = 8
        elif address == START_SHAKE:
            self.shakes += 1
            pop = 12
        elif address == CAM_SHAKE:
            pop = 16
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    # A CTrain at slot i: the fields the train code reads. state is the list train_state returns.
    def put_train(self, i, model, state, prev, nxt):
        base, matrix = TRAINS + TRAIN_SIZE * i, MATRICES + 0x80 * i
        self.uc.mem_write(base, bytes(TRAIN_SIZE))
        self.uc.mem_write(matrix, bytes(0x48))
        self.write(base, '<I', VTABLE)
        self.write(base + 0x14, '<I', matrix)
        info, col, handling = MODELS + 0x200 * i, MODELS + 0x200 * i + 0x40, MODELS + 0x200 * i + 0x100
        self.uc.mem_write(info, bytes(0x200))
        self.write(info + 0x14, '<I', col)
        self.write(col + 4, '<I', model[1])      # bounding box min.y
        self.write(col + 8, '<I', model[3])      # min.z
        self.write(col + 0x10, '<I', model[2])   # max.y
        self.write(handling + 0xBC, '<I', model[4])
        # model[0] marks a streak carriage (570, the model the passenger code asks for).
        index = 570 if model[0] else 2000 + i
        self.write(MODEL_INFO + 4 * index, '<I', info)
        self.write(base + 0x22, '<H', index)
        self.write(base + 0x384, '<I', handling)
        s = list(state)
        self.write(matrix, '<3I', *s[0:3])
        self.write(matrix + 0x10, '<3I', *s[3:6])
        self.write(matrix + 0x20, '<3I', *s[6:9])
        self.write(matrix + 0x30, '<3I', *s[9:12])
        self.write(base + 0x44, '<6I', *s[12:18])
        self.write(base + 0xD4, '<I', s[18])
        self.write(base + 0x12C, '<I', s[19])
        self.write(base + 0x1C, '<I', s[20])
        self.write(base + 0x40, '<I', s[21])
        self.write(base + 0x36, '<B', (s[22] << 3) | 2)
        self.write(base + 0x3D0, '<B', s[23])
        self.write(base + 0x429, '<B', 0x20 if s[24] else 0)
        self.write(base + 0x5A0, '<H', s[25])
        self.write(base + 0x5A4, '<5I', *s[26:31])
        self.write(base + 0x5B8, '<BB', s[31], s[32])
        self.write(base + 0x5BC, '<I', s[33])
        self.write(base + 0x5C0, '<B', s[34])
        self.write(base + 0x5CA, '<BB', s[35], s[36])
        self.write(base + 0x5D0, '<II', TRAINS + TRAIN_SIZE * prev if prev >= 0 else 0,
                   TRAINS + TRAIN_SIZE * nxt if nxt >= 0 else 0)
        return base

    def train_state(self, i):
        base, matrix = TRAINS + TRAIN_SIZE * i, MATRICES + 0x80 * i
        s = list(self.read(matrix, '<3I') + self.read(matrix + 0x10, '<3I') + self.read(matrix + 0x20, '<3I') +
                 self.read(matrix + 0x30, '<3I') + self.read(base + 0x44, '<6I'))
        s += self.read(base + 0xD4, '<I') + self.read(base + 0x12C, '<I') + self.read(base + 0x1C, '<I')
        s += self.read(base + 0x40, '<I')
        s += [self.read(base + 0x36, '<B')[0] >> 3, self.read(base + 0x3D0, '<B')[0],
              (self.read(base + 0x429, '<B')[0] >> 5) & 1, self.read(base + 0x5A0, '<H')[0]]
        s += self.read(base + 0x5A4, '<5I') + self.read(base + 0x5B8, '<BB') + self.read(base + 0x5BC, '<I')
        s += self.read(base + 0x5C0, '<B') + self.read(base + 0x5CA, '<BB')
        return s


def hexes(values):
    return ' '.join('%x' % v for v in values)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--seed', type=int, default=11)
    parser.add_argument('--steps', type=int, default=6000)
    args = parser.parse_args()
    oracle = TrainOracle(args.exe, args.content)
    rng = random.Random(args.seed)
    lines, data = [], {}
    for name in FILES:
        path = args.content / 'data' / 'Paths' / name
        data[name] = hashlib.sha256(path.read_bytes()).hexdigest()
        lines.append('file ' + str(path.resolve()))
    oracle.call(INIT_TRAINS)
    tracks = []
    for t in range(4):
        pointer, = oracle.read(TRACK_NODES + 4 * t, '<I')
        count, = oracle.read(NUM_NODES + 4 * t, '<i')
        nodes = [oracle.read(pointer + 10 * i, '<hhhH') for i in range(count)]
        length, = oracle.read(TRACK_LENGTH + 4 * t, '<I')
        tracks.append((nodes, struct.unpack('<f', struct.pack('<I', length))[0]))
        lines.append('track %d %d %x' % (t, count, length))
        lines.append('nodes ' + ''.join(struct.pack('<hhhH', *n).hex() for n in nodes))
    lines.append('stations ' + hexes(oracle.read(STATION_COORS, '<18I') + oracle.read(STATION_DIST, '<6I')))

    def node_point(t, i):
        x, y, z, _ = tracks[t][0][i]
        return x / 8, y / 8, z / 8

    for _ in range(300):
        if rng.random() < 0.8:
            t = rng.randrange(4)
            p = node_point(t, rng.randrange(len(tracks[t][0])))
            p = [f32(c + rng.uniform(-40, 40)) for c in p]
        else:
            p = [f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-3000, 3000)), f32(rng.uniform(-20, 100))]
        oracle.write(OUT, '<I', 0xDEAD)
        node = oracle.call(CLOSEST_NODE, bits(p[0]), bits(p[1]), bits(p[2]), OUT)
        lines.append('closest %s %d %x' % (hexes(bits(c) for c in p), node, oracle.read(OUT, '<I')[0]))
    for _ in range(400):
        t = rng.randrange(4)
        d = f32(rng.uniform(-50, tracks[t][1] + 50))
        oracle.write(OUT, '<3I', 1, 2, 3)
        oracle.call(COORS_ON_TRACK, bits(d), t, OUT)
        lines.append('coors %x %d %s' % (bits(d), t, hexes(oracle.read(OUT, '<3I'))))
    for _ in range(200):
        cw, d = rng.randrange(2), f32(rng.uniform(-100, tracks[0][1] + 100))
        oracle.call(NEXT_STATION, cw, bits(d), OUT, OUT + 4)
        lines.append('station %d %x %s' % (cw, bits(d), hexes(oracle.read(OUT, '<II'))))

    def random_model():
        length = rng.uniform(8, 22)
        back = -length / 2 + rng.uniform(-1, 1)
        return [0, bits(back), bits(back + length), bits(rng.uniform(-2.5, -0.5)), bits(rng.uniform(-0.6, 0.2))]

    def blank_state():
        return [bits(1), 0, 0, 0, bits(1), 0, 0, 0, bits(1)] + [0] * 28

    def place(state, t, flags):
        """A state somewhere on track t: node, rail distance and a matrix near the track."""
        nodes, total = tracks[t]
        node = rng.randrange(len(nodes))
        along = nodes[node][3] / 3 + rng.uniform(0, 12)
        roll = rng.random()
        if roll < 0.15:
            along += rng.uniform(-80, 80)   # some nodes to walk
        elif roll < 0.2:
            along += rng.choice([-1, 1]) * total * rng.randint(1, 2)  # wraps
        heading = rng.uniform(-math.pi, math.pi)
        p = node_point(t, node)
        state[0:3] = [bits(math.cos(heading)), bits(math.sin(heading)), 0]
        state[3:6] = [bits(-math.sin(heading)), bits(math.cos(heading)), 0]
        state[9:12] = [bits(p[0] + rng.uniform(-5, 5)), bits(p[1] + rng.uniform(-5, 5)), bits(p[2] + rng.uniform(0, 2))]
        state[25] = node
        state[27] = bits(along)
        state[31], state[34] = flags, t
        return state

    for _ in range(300):
        state = place(blank_state(), 0, rng.choice([0x89, 0xC9, 0x09, 0x49]))
        if rng.random() < 0.3:
            state[34] = rng.randrange(1, 4)
        oracle.put_train(0, random_model(), state, -1, -1)
        oracle.write(OUT, '<I', 0)
        result = oracle.call(MAX_SPEED, OUT, this=TRAINS) & 0xFF
        lines.append('maxspeed %x %x %d %d %x' % (state[27], state[31], state[34], result, oracle.read(OUT, '<I')[0]))

    def world_line(step, time, dn, stat, pad, rands, player):
        return 'world %x %d %x %x %d %d %d %s' % (bits(step), time, bits(dn), bits(stat), pad[0], pad[1], player,
                                                   ' '.join(str(r) for r in rands) if rands else '-')

    def set_world(step, time, dn, stat, pad, rands, player):
        oracle.write(TIME_STEP, '<f', step)
        oracle.write(TIME_MS, '<I', time)
        oracle.write(DN_BALANCE, '<f', dn)
        oracle.stat, oracle.pad, oracle.rands = stat, pad, list(rands)
        oracle.write(PLAYER_PED + 0x58C, '<I', TRAINS + TRAIN_SIZE * player if player >= 0 else 0)
        oracle.clacks = oracle.shakes = 0

    def emit(kind, world, models, states, links, calls, extra=''):
        lines.append('case %s %d %s%s' % (kind, len(states), ' '.join(str(c) for c in calls), extra))
        lines.append(world_line(*world))
        for i, (model, state, link) in enumerate(zip(models, states, links)):
            lines.append('in %s %d %d %s' % (hexes(model), link[0], link[1], hexes(state)))

    # FindPositionOnTrackFromCoors.
    for _ in range(600):
        t = rng.randrange(4)
        state = place(blank_state(), t, rng.choice([0x89, 0xC9]))
        nodes = tracks[t][0]
        node = state[25]
        a, b = node_point(t, node), node_point(t, (node + 1) % len(nodes))
        u = rng.uniform(-0.2, 1.2)
        off = rng.choice([0.5, 1.5, 2.5, 3.5, 8])
        state[9:12] = [bits(a[0] + (b[0] - a[0]) * u + rng.uniform(-off, off)),
                       bits(a[1] + (b[1] - a[1]) * u + rng.uniform(-off, off)), bits(a[2] + 1)]
        state[12:15] = [bits(rng.uniform(-1, 1)), bits(rng.uniform(-1, 1)), bits(rng.uniform(-0.1, 0.1))]
        model = random_model()
        world = (f32(50 / 30), 1000, f32(rng.random()), 0.0, (0, 0), [], -1)
        set_world(*world)
        emit('frompos', world, [model], [state], [(-1, -1)], [0])
        oracle.put_train(0, model, state, -1, -1)
        oracle.call(POSITION_FROM_COORS, this=TRAINS)
        lines.append('out %s 0 0' % hexes(oracle.train_state(0)))

    # ProcessControl on single random carriages and on whole trains, step after step.
    steps = [f32(50 / 30)] * 6 + [f32(1.0), f32(2.5), f32(0.8333333), f32(3.0)]
    states, models, links = [], [], []
    time = 500000
    for case in range(args.steps):
        if not states or rng.random() < 0.08:
            # A new train of one to four carriages.
            t = rng.choice([0, 0, 0, 1, 2, 3])
            count = rng.randint(1, 4)
            clockwise = rng.randrange(2)
            mission = rng.random() < 0.25
            player = rng.random() < 0.35
            streak = rng.random() < 0.5
            flags = 0x81 | (clockwise << 6) | (0x20 if mission else 0)
            if mission:
                flags &= 0x7F
            models = [random_model() for _ in range(count)]
            states, links = [], []
            for i in range(count):
                state = place(blank_state(), t, flags | (8 if i == 0 else 0) | (0x10 if i == count - 1 else 0))
                state[20] = rng.choice([0x80000001, 0x80000051])
                state[21] = 0x20004
                state[22] = 0 if player else 4
                state[23] = rng.randint(0, 60)
                state[24] = rng.randrange(2)
                state[26] = bits(rng.uniform(-1.3, 1.3) if player else rng.uniform(-0.6, 0.6))
                if rng.random() < 0.1:
                    state[26] = bits(rng.uniform(-0.002, 0.002))
                length = struct.unpack('<f', struct.pack('<I', models[i][2]))[0] - \
                    struct.unpack('<f', struct.pack('<I', models[i][1]))[0]
                state[28] = bits(-length if clockwise else length) if i else 0
                state[32] = rng.choice([0, 2, 2]) | (4 if streak else 0)
                state[33] = time - rng.choice([0, 5000, 9990, 12000, 17990, 19000, 21990, 23000, 27990, 29000, 31990,
                                               33000, 60000])
                state[35] = rng.choice([0, 1, 2, 3, 4])
                state[36] = rng.randrange(256)
                if i and streak and rng.random() < 0.7:
                    # A streak carriage; they share one model, so one set of bounds.
                    first = next((m for m in models[:i] if m[0]), None)
                    if first:
                        models[i] = list(first)
                    models[i][0] = 1
                    state[31] |= rng.choice([0, 2, 6])
                states.append(state)
                links.append((i - 1, i + 1 if i + 1 < count else -1))
            if count > 1 and rng.random() < 0.2:
                # A carriage cut loose from the one in front.
                links[1] = (-1, links[1][1])
                links[0] = (-1, -1)
        delta = rng.choice([33, 33, 34, 16, 50, 200, 1500])
        time += delta
        player_vehicle = rng.choice([-1, -1, rng.randrange(len(states))])
        world = (rng.choice(steps), time, f32(rng.random()), float(rng.choice([0, 0, 1, 2, 0.5])),
                 (rng.choice([0, 255, 128, rng.randint(0, 255)]), rng.choice([0, 0, 255, rng.randint(0, 255)])),
                 [rng.randrange(0x8000) for _ in range(8)], player_vehicle)
        calls = list(range(len(states)))
        set_world(*world)
        emit('step', world, models, states, links, calls)
        for i, (model, state, link) in enumerate(zip(models, states, links)):
            oracle.put_train(i, model, state, *link)
        results = []
        for i in calls:
            oracle.clacks = oracle.shakes = 0
            oracle.call(PROCESS_CONTROL, this=TRAINS + TRAIN_SIZE * i)
            results.append((oracle.clacks, oracle.shakes))
        states = [oracle.train_state(i) for i in range(len(states))]
        for state, result in zip(states, results):
            lines.append('out %s %d %d' % (hexes(state), result[0], result[1]))
        if any(s[32] & 1 for s in states):
            states = []  # derailed: the free physics is not part of the comparison
    args.output.write_text('\n'.join(lines) + '\n', encoding='ascii')
    manifest = {'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(), 'unicorn_version': UNICORN_VERSION,
                'data_sha256': data, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'seed': args.seed, 'steps': args.steps,
                'method': 'Original x86 instructions, x87 PC=24, CRT pow on its SSE2 path; host file, allocation, '
                          'sscanf, pad, timer, stat, rand, vertical line and world-update stubs'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

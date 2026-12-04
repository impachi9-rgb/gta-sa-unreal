"""Run the reviewed gta_sa.exe 1.0 US CVehicleRecording in Unicorn and write a fixture for
tests/vehicle_recording_comparison.cpp.

RegisterRecordingFile (0x459F80) and Load (0x45A8F0) read the player's own
content/recordings/carrecNNN.rrr through hooked RwStreamRead/RwStreamClose; CMemoryMgr::Malloc is
a bump allocator and Free a no-op. A vehicle lives in scratch memory (CMatrix, physical and
vehicle flags, autopilot recording id, a vtable of returning stubs). StartPlaybackRecordedCar
(0x45A980), Pause/Unpause (0x459740, 0x459850), SetPlaybackSpeed (0x459660),
ChangeCarPlaybackToUseAI (0x45A360), StopPlaybackRecordedCar (0x45A280) and
SaveOrRetrieveDataForThisFrame (0x45A610) run as the original instructions with x87 PC=24;
the world calls they make (RemoveAndAdd, UpdateRw*, collision, trains, entity references) return
at once. Only generated numbers are written.

Usage: python tools/prepare_vehicle_recording_oracle.py <gta_sa.exe> <content dir> <fixture.txt>
       python tools/prepare_vehicle_recording_oracle.py --query-only <gta_sa.exe> <fixture.txt>
The query fixture uses generated recordings only: status queries, skip/stop, initialization,
shutdown/unused cleanup and line rendering; no converted content is required.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from surfaces_handling_oracle import Oracle, bits  # noqa: E402
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION  # noqa: E402
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP  # noqa: E402

REGISTER, LOAD, START, STOP = 0x459F80, 0x45A8F0, 0x45A980, 0x45A280
PAUSE, UNPAUSE, SPEED, TO_AI, SERVICE = 0x459740, 0x459850, 0x459660, 0x45A360, 0x45A610
IS_GOING_ON, HAS_LOADED = 0x4594C0, 0x45A060
NUM_FILES, STREAMING_ARRAY = 0x97F630, 0x97D880
SLOT_VEHICLE, SLOT_BUFFER, SLOT_INDEX, SLOT_SIZE = 0x97D840, 0x97D800, 0x97D7C0, 0x97D780
SLOT_TIME, SLOT_SPEED, SLOT_GOING, SLOT_LOOPED, SLOT_PAUSED, SLOT_AI = (0x97D740, 0x97D700, 0x97D6F0, 0x97D6E0,
                                                                       0x97D6D0, 0x97D6C0)
SLOT_STREAMING = 0x97D670
TIME, PREVIOUS = 0xB7CB84, [0xB7CB78, 0xB7CB74, 0xB7CB70, 0xB7CB6C]
REPLAY_MODE = 0xA43088
HEAP, VEHICLE, VTABLE, MATRIX = 0x6000000, 0x5000000, 0x5002000, 0x5003000
STUB = 0x3000200
# Services: address -> bytes the callee pops (thiscall / stdcall args); cdecl pops 0.
SKIPS = {0x542560: 0, 0x446F90: 0, 0x532B00: 0, 0x6F6640: 0, 0x6F6CC0: 0, 0x821982: 0, 0x571B70: 4, 0x571A00: 4}
MALLOC, FREE, STREAM_READ, STREAM_CLOSE = 0x72F420, 0x72F430, 0x7EC9D0, 0x7ECE20
REQUEST_MODEL, REMOVE_MODEL = 0x4087E0, 0x4089A0
RECORDINGS = [706, 707, 1, 2, 3, 13]


class RecordingOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(HEAP, 0x2000000)
        self.uc.mem_map(VEHICLE, 0x10000)
        self.uc.mem_map(0, 0x1000)  # fs:[0]: the SEH frames of InterpolateInfoForCar's CMatrix temporaries
        self.heap = HEAP
        self.stream = b''
        self.removed, self.requested = [], []
        self.uc.mem_write(STUB, b'\xc2\x04\x00')
        for i in range(0x100):
            self.write(VTABLE + 4 * i, '<I', STUB)
        for address in list(SKIPS) + [MALLOC, FREE, STREAM_READ, STREAM_CLOSE, REQUEST_MODEL, REMOVE_MODEL]:
            self.uc.hook_add(UC_HOOK_CODE, self.services, begin=address, end=address)

    def services(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result, pop = 0, SKIPS.get(address, 0)
        if address == MALLOC:
            result = self.heap
            self.heap += (arg(0) + 15) & ~15
        elif address == STREAM_READ:
            data = self.stream[:arg(2)]
            uc.mem_write(arg(1), data)
            result = len(data)
        elif address == STREAM_CLOSE:
            result = 1
        elif address == REMOVE_MODEL:
            self.removed.append(arg(0))
        elif address == REQUEST_MODEL:
            self.requested.append(arg(0))
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def scan(self, source, fmt, targets):
        # sscanf with a literal prefix ("carrec%d", "CARREC%d"): the prefix must match exactly.
        prefix = fmt.split('%', 1)[0]
        if not source.startswith(prefix):
            return 0
        return super().scan(source[len(prefix):], fmt[len(prefix):], targets)

    def register(self, number):
        name = 0x5008000
        self.uc.mem_write(name, b'carrec%03d\0' % number)
        return self.call(REGISTER, name)

    def load(self, record_id, data):
        self.stream = data
        self.call(LOAD, 0x5009000, record_id, len(data))
        pointer, size = self.read(STREAMING_ARRAY + 16 * record_id + 4, '<II')
        return pointer, size

    def reset_vehicle(self, frame):
        self.uc.mem_write(VEHICLE, b'\0' * 0x1000)
        self.write(VEHICLE, '<I', VTABLE)
        self.write(VEHICLE + 0x14, '<I', MATRIX)
        self.uc.mem_write(MATRIX, b'\0' * 0x48)
        # A matrix and speeds the recording replaces, flags it must keep.
        self.write(MATRIX, '<3f', 1, 0, 0)
        self.write(MATRIX + 0x10, '<3f', 0, 1, 0)
        self.write(MATRIX + 0x20, '<3f', 0, 0, 1)
        self.write(MATRIX + 0x30, '<3f', *frame)
        self.write(VEHICLE + 0x40, '<I', 0x0A)   # bApplyGravity | bCollidable
        self.write(VEHICLE + 0x428, '<I', 0x30)  # bEngineOn | bIsHandbrakeOn
        self.write(VEHICLE + 0x424, '<B', 0xFF)
        self.write(VEHICLE + 0x590, '<I', 0)     # VEHICLE_TYPE_AUTOMOBILE
        self.write(VEHICLE + 0x594, '<I', 0)

    def vehicle_state(self):
        m = self.read(MATRIX, '<12I')
        right, forward, up, pos = m[0:3], m[4:7], m[8:11], self.read(MATRIX + 0x30, '<3I')
        speeds = self.read(VEHICLE + 0x44, '<6I')
        pedals = self.read(VEHICLE + 0x494, '<I') + self.read(VEHICLE + 0x49C, '<2I')
        flags = self.read(VEHICLE + 0x40, '<I') + self.read(VEHICLE + 0x428, '<I') + self.read(VEHICLE + 0x424, '<B')
        return list(right) + list(forward) + list(up) + list(pos) + list(speeds) + list(pedals) + list(flags)

    def slot_state(self, slot):
        return [self.read(SLOT_GOING + slot, '<B')[0], self.read(SLOT_PAUSED + slot, '<B')[0],
                self.read(SLOT_AI + slot, '<B')[0], self.read(SLOT_LOOPED + slot, '<B')[0],
                self.read(SLOT_INDEX + 4 * slot, '<I')[0], self.read(SLOT_TIME + 4 * slot, '<I')[0],
                self.read(SLOT_SPEED + 4 * slot, '<I')[0], self.read(SLOT_SIZE + 4 * slot, '<I')[0],
                self.read(SLOT_VEHICLE + 4 * slot, '<I')[0] == VEHICLE]


def write_query_fixture(oracle, output):
    # The scenarios in QueryChecks use the recording API to set up the equivalent slot states.
    other = VEHICLE + 0x1000
    record_id_offset = 0x424
    oracle.write(other + record_id_offset, '<B', 0)  # unrelated car with slot 0 in its recording id
    rows = []

    def record(label, car=VEHICLE):
        going = oracle.call(IS_GOING_ON, car) & 0xFF
        if going not in (0, 1):
            raise ValueError(f"{label}: expected a boolean, got {going}")
        rows.append(f'{label} {going}')

    oracle.uc.mem_write(SLOT_GOING, bytes(16))
    oracle.uc.mem_write(SLOT_PAUSED, bytes(16))
    oracle.uc.mem_write(SLOT_VEHICLE, bytes(16 * 4))

    oracle.write(VEHICLE + record_id_offset, '<B', 0xFF)
    record('empty')
    cars = [VEHICLE] + [VEHICLE + 0x4000 + 0x800 * slot for slot in range(1, 16)]
    for slot, car in enumerate(cars):
        oracle.write(car + record_id_offset, '<B', slot)
        oracle.write(SLOT_VEHICLE + 4 * slot, '<I', car)
        oracle.write(SLOT_GOING + slot, '<B', 1)
    record('active-first')
    record('unrelated', other)
    oracle.write(SLOT_PAUSED + 15, '<B', 1)
    record('paused-last', cars[-1])
    oracle.write(SLOT_GOING, '<B', 0)
    oracle.write(SLOT_VEHICLE, '<I', 0)
    oracle.write(VEHICLE + record_id_offset, '<B', 0xFF)
    record('stopped-first')
    append_lifecycle_fixture(oracle, rows)
    output.write_text('\n'.join(rows) + '\n', encoding='ascii')


def append_lifecycle_fixture(o, rows):
    """Generated recordings only: no game content or copied executable tables."""
    collision_states, render_events = [], []
    capture_collision = False
    transform_result = 0

    def boundary(uc, address, size, user):
        if address == STUB:
            if capture_collision:
                collision_states.extend(o.slot_state(0) + o.vehicle_state())
                # A world call can change flags: cleanup must not overwrite this afterwards.
                o.write(VEHICLE + 0x40, '<I', o.read(VEHICLE + 0x40, '<I')[0] | 4)
            return  # the existing ret 4 stub handles thiscall
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: o.read(sp + 4 + 4*i, '<I')[0]
        if address == 0x7EF450:
            render_events.extend([1, arg(1), arg(2), arg(3)])
            count = max(0, arg(1)-1)*2
            render_events.extend(o.read(0xC4B958, '<' + 'H'*count))
        elif address == 0x7EF550:
            render_events.extend([2, arg(0), arg(2)])
        else:
            render_events.append(3)
        ret, = o.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, transform_result if address == 0x7EF450 else 0)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    for address in [STUB, 0x7EF450, 0x7EF550, 0x7EF520]:
        o.uc.hook_add(UC_HOOK_CODE, boundary, begin=address, end=address)

    def state():
        values = []
        for slot in range(16):
            values.extend(o.slot_state(slot))
            values.append(bool(o.read(SLOT_BUFFER + 4*slot, '<I')[0]))
        values.extend(o.vehicle_state())
        values.append(o.read(NUM_FILES, '<I')[0])
        for path in range(475):
            values.extend([bool(o.read(STREAMING_ARRAY + 16*path + 4, '<I')[0]),
                           o.read(STREAMING_ARRAY + 16*path + 12, '<B')[0]])
        values.extend([len(o.removed), *o.removed, len(collision_states), *collision_states])
        rows.append('life_state ' + ' '.join('%x' % int(v) for v in values))
        o.removed.clear()
        collision_states.clear()

    rng = random.Random(36)
    for scenario in range(48):
        rows.append('life_reset')
        o.heap = HEAP
        o.removed.clear()
        o.uc.mem_write(STREAMING_ARRAY, bytes(475*16))
        o.write(NUM_FILES, '<I', 0)
        for address in [SLOT_VEHICLE, SLOT_BUFFER, SLOT_INDEX, SLOT_SIZE, SLOT_TIME, SLOT_STREAMING]:
            o.uc.mem_write(address, bytes(16*4))
        for address in [SLOT_GOING, SLOT_PAUSED, SLOT_AI, SLOT_LOOPED]:
            o.uc.mem_write(address, bytes(16))
        for slot in range(16):
            o.write(SLOT_SPEED+4*slot, '<f', 1)
        o.reset_vehicle((0, 0, 0))
        # Duplicate XY and large Z distinguish the native 2D metric from 3D distance.
        frames = b''
        for i in range(9):
            x, y = ((0, 0) if i < 2 else (i*3.125, (i%3)*1.75))
            frames += struct.pack('<I3h3b3b3bB3f', i*101 if scenario < 24 else 0x80000000+i*101,
                                  100, -200, 300, 127, 0, 0, 0, 127, 0,
                                  -10, 70, 20, i%2, x, y, i*1000.0)
        for path in [0, 7, 474]:
            o.load(path, frames)
            rows.append(f'life_load {path} {frames.hex()}')
        o.call(START, VEHICLE, 0, scenario%2, (scenario//2)%2)
        rows.append(f'life_start {scenario%2} {(scenario//2)%2}')
        # Two simultaneous references: Stop must retain the shared recording.
        if scenario%8 == 0:
            o.call(START, VEHICLE, 0, scenario%2, 0)
            rows.append(f'life_start {scenario%2} 0')
        state()
        distances = [0.0, 0.125, 3.125, 9.0, 1e6, -0.0, -0.125, -10.0, -1e6]
        rng.shuffle(distances)
        for distance in distances:
            capture_collision = True
            o.call(0x459D10, VEHICLE, bits(distance))
            capture_collision = False
            rows.append('life_skip %x' % bits(distance))
            state()
        operation = (scenario//4)%4
        if operation == 0:
            o.call(0x45A160)
            rows.append('life_unused')
            state()
            capture_collision = True
            o.call(0x45A4A0, VEHICLE)
            capture_collision = False
            rows.append('life_end')
            state()
            o.call(0x459400)
            rows.append('life_shutdown')
        elif operation == 1:
            o.call(0x459400)
            rows.append('life_shutdown')
        elif operation == 2:
            o.call(0x459390)
            rows.append('life_init')
        else:
            o.call(0x45A1B0)
            rows.append('life_cold')
        state()
        # Repeated cleanup must not remove already empty entries.
        o.call(0x45A160)
        rows.append('life_unused')
        state()
        o.call(0x459F70)
        rows.append('life_render')
        state()

    for points in [-1, 0, 1, 2, 3, 17, 256, 257]:
        for transform_result in [0, 1]:
            render_events.clear()
            o.write(VEHICLE+0x9000, '<i', points)
            o.call(0x459F00, VEHICLE+0x9000)
            values = [o.read(VEHICLE+0x9000, '<I')[0], *render_events]
            rows.append(f'life_line {points} {transform_result} ' + ' '.join('%x' % v for v in values))
    print('vehicle recording: 48 lifecycle scenarios, 16 render batches', file=sys.stderr)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', nargs='?', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--seed', type=int, default=3)
    parser.add_argument('--query-only', action='store_true')
    args = parser.parse_args()
    if args.query_only and args.content is not None:
        parser.error('--query-only does not take a content directory')
    if not args.query_only and args.content is None:
        parser.error('the playback fixture needs a content directory')
    if args.query_only:
        write_query_fixture(RecordingOracle(args.exe), args.output)
        return
    # The playback fixture: an empty one would pass every comparison, so it needs recordings.
    recordings = args.content / 'recordings'
    numbers = [n for n in RECORDINGS if (recordings / f'carrec{n:03d}.rrr').is_file()]
    if not numbers:
        parser.error(f'no supported recordings in {recordings} (expected carrecNNN.rrr)')

    oracle = RecordingOracle(args.exe)
    rng = random.Random(args.seed)
    oracle.write(REPLAY_MODE, '<B', 0)
    lines, data = [], {}
    ids = {n: oracle.register(n) for n in numbers}
    lines.append('files %d' % oracle.read(NUM_FILES, '<i')[0])
    for number in numbers:
        path = args.content / 'recordings' / f'carrec{number:03d}.rrr'
        raw = path.read_bytes()
        data[path.name] = hashlib.sha256(raw).hexdigest()
        pointer, size = oracle.load(ids[number], raw)
        frames = bytes(oracle.uc.mem_read(pointer, size))
        lines.append('load %d %d %s %d' % (number, ids[number], str(path.resolve()), size))
        lines.append('frames ' + frames.hex())

    now = 100000
    history = [now - 33 * i for i in range(1, 5)]

    def set_time(delta):
        nonlocal now, history
        history = [now] + history[:3]
        now += delta
        oracle.write(TIME, '<I', now)
        for address, value in zip(PREVIOUS, history):
            oracle.write(address, '<I', value)

    for scenario, number in enumerate(numbers * 2):
        looped = scenario % 3 == 1
        use_ai = scenario % 5 == 4
        pointer = oracle.read(STREAMING_ARRAY + 16 * ids[number] + 4, '<I')[0]
        first = oracle.read(pointer + 0x14, '<3f')
        oracle.reset_vehicle([first[0] + rng.uniform(-30, 30), first[1] + rng.uniform(-30, 30), first[2]])
        set_time(33)
        oracle.call(START, VEHICLE, number, int(use_ai), int(looped))
        lines.append('start %d %d %d %d %s' % (scenario, number, int(use_ai), int(looped),
                                              ' '.join('%x' % v for v in oracle.slot_state(0) + oracle.vehicle_state())))
        steps = rng.randint(150, 900)
        for step in range(steps):
            action, value = 'none', 0
            roll = rng.random()
            if roll < 0.01:
                action = 'pause'
                oracle.call(PAUSE, VEHICLE)
            elif roll < 0.02:
                action = 'unpause'
                oracle.call(UNPAUSE, VEHICLE)
            elif roll < 0.025:
                action, value = 'speed', bits(rng.choice([0.5, 1.0, 1.5, 2.0, rng.uniform(0.1, 3.0)]))
                oracle.call(SPEED, VEHICLE, value)
            elif roll < 0.027 and not use_ai:
                action = 'ai'
                oracle.call(TO_AI, VEHICLE)
            delta = rng.choice([33, 33, 34, 33, 16, 50, rng.randint(0, 200)])
            set_time(delta)
            oracle.call(SERVICE)
            going = oracle.call(IS_GOING_ON, VEHICLE) & 0xFF
            lines.append('step %s %x %d %x %x %d %s' % (action, value, delta, now, history[3], going,
                                                       ' '.join('%x' % v for v in oracle.slot_state(0) +
                                                                oracle.vehicle_state())))
            if not going:
                break
        if oracle.call(IS_GOING_ON, VEHICLE) & 0xFF:
            oracle.call(STOP, VEHICLE)
        loaded = oracle.call(HAS_LOADED, number) & 0xFF
        refs = oracle.read(STREAMING_ARRAY + 16 * ids[number] + 12, '<b')[0]
        lines.append('end %d %d %d %s' % (scenario, loaded, refs, ' '.join(str(v) for v in oracle.removed)))
        oracle.removed.clear()
        if not loaded:
            path = args.content / 'recordings' / f'carrec{number:03d}.rrr'
            oracle.load(ids[number], path.read_bytes())
        print(f'scenario {scenario}: recording {number}, {step + 1} steps', file=sys.stderr)
    args.output.write_text('\n'.join(lines) + '\n', encoding='ascii')
    manifest = {'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(), 'unicorn_version': UNICORN_VERSION,
                'data_sha256': data, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'seed': args.seed,
                'method': 'Original x86 instructions, x87 PC=24; host stream, allocation and world-call stubs'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

"""Run None/Pause clones and OnEscalator's native bodies, x87 PC=24.

Generated with tools/new_oracle.py; shared runner/writer in exe_oracle.py.
Only the task-pool allocator and animation/render BlendAnimation are substituted.
StandStill, task base construction/destruction and both CGeneral angle helpers run
their original instructions. Fixture padding/vtables are not portable state.
"""
import random
from exe_oracle import ExeOracle, Fixture, bits, oracle_arguments, s32

SOURCE, CLONE, PED, CONTACT, CLUMP = [ExeOracle.DATA + offset for offset in (0x1000, 0x2000, 0x3000, 0x4000, 0x5000)]
PARENT = ExeOracle.DATA + 0x6000
TIME = 0xB7CB84
MODELS = (0x8CD674, 0x8CD678)
EDGES = [0, 1, -1, 0x7F, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, -0x80000000]


def parent(oracle, address):
    value, = oracle.read(address + 4, "<I")
    assert value in (0, PARENT)
    return int(value != 0)


def standstill(oracle, address):
    return [parent(oracle, address), *oracle.read(address + 8, "<iIi"),
            *oracle.read(address + 0x14, "<BB"), *oracle.read(address + 0x18, "<BB"),
            oracle.read(address + 0x1C, "<I")[0]]


def main():
    args = oracle_arguments(__doc__, seed=28)
    o = ExeOracle(args.exe)
    rng = random.Random(args.seed)
    allocation = True
    requested = 0

    def allocate(oracle, arg):
        assert arg(0) == requested
        return CLONE if allocation else 0

    o.service(0x61A5A0, allocate)
    o.service(0x4D4610, lambda oracle, arg: 0)  # render/animation boundary, no imported assets
    with Fixture(args.fixture) as fixture:
        for index in range(512):
            has_parent, allocation = index & 1, bool(index & 2)
            payload = rng.randbytes(64)
            o.uc.mem_write(SOURCE, payload)
            o.write(SOURCE, "<II", 0x859CFC, PARENT if has_parent else 0)
            before = bytes(o.uc.mem_read(SOURCE, 64))
            o.uc.mem_write(CLONE, rng.randbytes(64))
            requested = 8
            result = o.call(0x463570, this=SOURCE)
            presence = int(result != 0)
            cloned_parent = parent(o, CLONE) if presence else 0
            task_type = s32(o.call(0x4635C0, this=SOURCE))
            priority = EDGES[index % len(EDGES)] if index < 64 else rng.randint(-0x80000000, 0x7FFFFFFF)
            event = bool(index & 4)
            abort = o.call(0x4635D0, PED, priority, CONTACT if event else 0, this=SOURCE) & 255
            process = o.call(0x4635E0, PED, this=SOURCE) & 255
            assert bytes(o.uc.mem_read(SOURCE, 64)) == before
            fixture.emit("N", int(allocation), has_parent, priority, int(event),
                         task_type, abort, process, presence, cloned_parent, parent(o, SOURCE))
            o.call(0x4636E0, this=SOURCE)
            assert bytes(o.uc.mem_read(SOURCE + 4, 60)) == before[4:]
            fixture.emit("D", has_parent, parent(o, SOURCE))

        for index in range(512):
            allocation = bool(index & 1)
            has_parent = bool(index & 2)
            duration = EDGES[index % len(EDGES)] if index < 96 else rng.randint(-0x80000000, 0x7FFFFFFF)
            start, interval = rng.getrandbits(32), rng.randint(-0x80000000, 0x7FFFFFFF)
            started, stopped = (index >> 2) & 1, (index >> 3) & 1
            o.uc.mem_write(SOURCE, rng.randbytes(64))
            o.write(SOURCE, "<II", 0x85A278, PARENT if has_parent else 0)
            o.write(SOURCE + 8, "<IiBB", start, interval, started, stopped)
            o.write(SOURCE + 0x14, "<i", duration)
            before = bytes(o.uc.mem_read(SOURCE, 64))
            requested = 24
            o.uc.mem_write(CLONE, rng.randbytes(64))
            result = o.call(0x48E780, this=SOURCE)
            presence = int(result != 0)
            output = [parent(o, CLONE), *o.read(CLONE + 8, "<IiBB"), o.read(CLONE + 0x14, "<i")[0]] if presence else [0]*6
            assert bytes(o.uc.mem_read(SOURCE, 64)) == before
            fixture.emit("P", int(allocation), int(has_parent), duration, start, interval, started, stopped,
                         presence, *output)

        for index in range(512):
            clone = bool(index & 1)
            allocation = bool(index & 2) if clone else True
            o.uc.mem_write(SOURCE, rng.randbytes(64))
            o.write(SOURCE + 4, "<I", PARENT if index & 4 else 0)
            o.write(SOURCE + 8, "<iIiBB", rng.randint(-0x80000000, 0x7FFFFFFF),
                    rng.getrandbits(32), rng.randint(-0x80000000, 0x7FFFFFFF), index & 1, (index >> 1) & 1)
            o.write(SOURCE + 0x18, "<BB", (index >> 2) & 1, (index >> 3) & 1)
            o.write(SOURCE + 0x1C, "<I", rng.getrandbits(32))
            source_fields = standstill(o, SOURCE)
            before = bytes(o.uc.mem_read(SOURCE, 64))
            o.uc.mem_write(CLONE, rng.randbytes(64))
            requested = 32
            result = o.call(0x4B86C0 if clone else 0x4B8670, this=SOURCE)
            output_address = CLONE if clone else SOURCE
            presence = int(result != 0)
            output = standstill(o, output_address) if presence else [0]*9
            task_type = s32(o.call(0x4B8720, this=SOURCE))
            if clone:
                assert bytes(o.uc.mem_read(SOURCE, 64)) == before
            fixture.emit("E", int(clone), int(allocation), *source_fields, task_type, presence, *output)

        speeds = [0.0, -0.0, 1.0, -1.0, 0.0001, -0.0001, 1e-40, -1e-40, 3.402823466e38, -3.402823466e38]
        models = [0, 1, 100, 32767, 32768, 65535]
        for index in range(2048):
            o.zero(PED, 0x800)
            o.zero(CONTACT, 0x100)
            o.zero(SOURCE, 0x40)
            o.write(PED + 0x18, "<I", CLUMP)
            # NPC, not in a vehicle/ducked; existing StandStill's other branches are outside this issue.
            old_heading = rng.getrandbits(32)
            old_move = rng.randint(-0x80000000, 0x7FFFFFFF)
            now = [0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF][index % 5]
            start, interval = rng.getrandbits(32), rng.randint(-0x80000000, 0x7FFFFFFF)
            started, stopped = index & 1, (index >> 1) & 1
            present = (index % 7) != 0
            model_word = models[(index // 7) % len(models)]
            step, step8 = models[(index // 11) % len(models)], models[(index // 13) % len(models)]
            x, y = (speeds[index % len(speeds)], speeds[(index // len(speeds)) % len(speeds)]) if index < 256 else (
                rng.uniform(-20, 20), rng.uniform(-20, 20))
            if index < 4:
                present, model_word, step, step8 = True, 100, 100, 101
                x, y = [(0.0, 0.0), (-0.0, 0.0), (0.0, -0.0), (-0.0, -0.0)][index]
            elif index in (4, 5):
                present = True
                model_word = step = step8 = 0xFFFF if index == 4 else 0x8000
            elif index == 6:
                present, model_word, step, step8 = True, 101, 100, 101
            o.write(SOURCE, "<IIiIiBB", 0x85B8DC, 0, 0, start, interval, started, stopped)
            o.write(SOURCE + 0x18, "<BB", 1, 0)
            o.write(SOURCE + 0x1C, "<f", 8.0)
            o.write(PED + 0x534, "<i", old_move)
            o.write(PED + 0x55C, "<I", old_heading)
            o.write(PED + 0x584, "<I", CONTACT if present else 0)
            o.write(CONTACT + 0x22, "<H", model_word)
            o.write(CONTACT + 0x44, "<ff", x, y)
            for address, value in zip(MODELS, (step, step8)):
                o.write(address, "<H", value)
            o.write(TIME, "<I", now)
            result = o.call(0x62F520, PED, this=SOURCE) & 255
            fixture.emit("R", int(present), model_word, step, step8, bits(x), bits(y), old_heading, old_move,
                         now, start, interval, started, stopped, result, *standstill(o, SOURCE),
                         o.read(PED + 0x534, "<i")[0], o.read(PED + 0x55C, "<I")[0])
    print("simple idle tasks: 4096 rows, 10 issue functions; native standstill/base/angle bodies retained")


if __name__ == "__main__":
    main()

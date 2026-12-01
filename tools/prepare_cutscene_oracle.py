"""Run the reviewed gta_sa.exe 1.0 US cutscene camera in Unicorn and write a fixture for
tests/cutscene_behavior.cpp.

CCamera::LoadPathSplines (0x5B24D0) reads the player's own content/cutscene/<name>/<name>.dat
through the shared host services (CFileLoader::LoadLine, sscanf, strtok, atof); operator new
(0x82119A) is a bump allocator and operator delete (0x8214BD) a no-op. Then CCam::Process_FlyBy
(0x5B25F0, with 0x5B2090 and 0x5B2330) runs frame by frame for a CCam in scratch memory, with
TheCamera's cutscene fields and CTimer::ms_fTimeStepNonClipped set per frame. The original
instructions run unmodified with x87 PC=24. Only generated numbers are written.

Usage: python tools/prepare_cutscene_oracle.py <gta_sa.exe> <content dir> <fixture.txt>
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

CAMERA = 0xB6F028
CUTSCENE_FINISHED, STARTING_SPLINE = CAMERA + 0x1D, CAMERA + 0x33
POSITION_ALONG_SPLINE = CAMERA + 0x140
CUTSCENE_OFFSET = CAMERA + 0x884
PATH_ARRAYS = CAMERA + 0x960
TIME_STEP_NON_CLIPPED = 0xB7CB58
LOAD_PATH_SPLINES, PROCESS_FLYBY = 0x5B24D0, 0x5B25F0
INDICES = [0xBC4080, 0xBC407C, 0xBC4088, 0xBC4084]
HEAP = 0x6000000
CAM = 0x5F00000
CUTSCENES = ['intro1a', 'intro1b', 'intro2a', 'sweet1a', 'riot_1a', 'truth_1']


class CutsceneOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(HEAP, 0x1000000)
        self.uc.mem_map(CAM, 0x10000)
        self.heap = HEAP
        for address in (0x82119A, 0x8214BD):
            self.uc.hook_add(UC_HOOK_CODE, self.memory, begin=address, end=address)

    def memory(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        result = 0
        if address == 0x82119A:
            length, = self.read(sp + 4, '<I')
            result = self.heap
            self.heap += (length + 15) & ~15
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def load_path_splines(self, text):
        for i in range(4):
            self.write(PATH_ARRAYS + 4 * i, '<I', 0)
        chunks = []
        for line in text.splitlines(keepends=True):
            chunks.extend(line[i:i + 511] for i in range(0, len(line), 511))
        self.lines = iter(chunks)
        self.call(LOAD_PATH_SPLINES, 0, this=CAMERA)
        arrays = []
        for i in range(4):
            pointer, = self.read(PATH_ARRAYS + 4 * i, '<I')
            count = int(self.read(pointer, '<f')[0])
            stride = 4 if i < 2 else 10
            arrays.append(list(self.read(pointer, '<%dI' % (1 + stride * count))))
        return arrays

    def flyby(self, step):
        self.write(TIME_STEP_NON_CLIPPED, '<f', step)
        self.call(PROCESS_FLYBY, CAM + 0x8000, 0, 0, 0, this=CAM)
        r = lambda offset: self.read(CAM + offset, '<I')[0]
        return [r(0x90), r(0x19C), r(0x1A0), r(0x1A4), r(0x190), r(0x194), r(0x198), r(0x1B4), r(0x1B8), r(0x1BC),
                r(0xB4), self.read(POSITION_ALONG_SPLINE, '<I')[0], r(0x10), self.read(INDICES[0], '<I')[0]]


def synthetic_dat(rng):
    # Every spline ends at the same time, as the shipped files do: the exe's key search has
    # no bound and reads past a spline that ends before the position spline.
    end = rng.uniform(5.0, 30.0)

    def times(count):
        out, t = [0.0], 0.0
        for _ in range(count - 2):
            t += rng.choice([rng.uniform(0.0, 0.04), rng.uniform(0.1, 3.0)])
            out.append(min(t, end - 0.5))
        out.append(end)
        return out
    text = ''
    for stride in (4, 4, 10, 10):
        count = rng.randint(3, 30)
        text += f'{count},' + '\n'
        for t in times(count):
            values = [rng.uniform(-50, 50) for _ in range(3 if stride == 4 else 9)]
            if stride == 4 and rng.random() < 0.3:
                values[2] = values[0]
            if stride == 10 and rng.random() < 0.3:
                values[6:9] = values[0:3]
            text += f'{t:.6f}f,' + ','.join(f'{v:.6f}' for v in values) + ',' + '\n'
        text += ';' + '\n'
    return text


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--seed', type=int, default=1)
    args = parser.parse_args()
    oracle = CutsceneOracle(args.exe)
    rng = random.Random(args.seed)
    lines, data = [], []
    paths = [args.content / 'cutscene' / name / (name + '.dat') for name in CUTSCENES]
    # Generated splines with Bezier controls everywhere and cuts (keys 0..40 ms apart), which
    # the shipped files use rarely: they cover the scalar Bezier and the short-segment branch.
    for number in range(3):
        synthetic = args.output.with_name(f'cutscene_synthetic_{number}.dat')
        synthetic.write_text(synthetic_dat(rng), encoding='ascii')
        paths.append(synthetic)
    for path in paths:
        if not path.exists():
            continue
        name = path.stem
        data.append(path)
        arrays = oracle.load_path_splines(path.read_text(encoding='latin-1'))
        lines.append('dat ' + str(path.resolve()))
        for i, values in enumerate(arrays):
            lines.append('array %d %d %s' % (i, len(values), ' '.join('%08x' % v for v in values)))
        offset = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.uniform(0, 1100)]
        oracle.write(CUTSCENE_OFFSET, '<3f', *offset)
        lines.append('offset %08x %08x %08x' % tuple(bits(v) for v in offset))
        oracle.write(CUTSCENE_FINISHED, '<B', 0)
        oracle.write(STARTING_SPLINE, '<B', 0)
        oracle.uc.mem_write(CAM, b'\0' * 0x238)
        frames = 0
        while True:
            step = rng.choice([1.0, 1.0, 0.5, 1.6666666, rng.uniform(0.2, 3.0)])
            state = oracle.flyby(step)
            lines.append('step %08x %s' % (bits(step), ' '.join('%08x' % v for v in state)))
            frames += 1
            if struct.unpack('<f', struct.pack('<I', state[11]))[0] == 1.0 and frames > 5:
                for _ in range(3):
                    state = oracle.flyby(1.0)
                    lines.append('step %08x %s' % (bits(1.0), ' '.join('%08x' % v for v in state)))
                break
        print(f'{name}: {frames} frames', file=sys.stderr)
    args.output.write_text('\n'.join(lines) + '\n', encoding='ascii')
    manifest = {'exe_sha256': hashlib.sha256(args.exe.read_bytes()).hexdigest(), 'unicorn_version': UNICORN_VERSION,
                'data_sha256': {p.parent.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in data},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(), 'seed': args.seed,
                'method': 'Original x86 instructions, x87 PC=24; host line/CRT text and allocation services'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

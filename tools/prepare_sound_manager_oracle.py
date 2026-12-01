"""Run the sound primitives of the 1.0 US executable in Unicorn for tests/sound_manager_comparison.cpp.

Each fixture line is one call of the executable's own function on generated inputs, then '=' and
what it returned or left behind (floats as their bits):

  doppler   CAEAudioEnvironment::GetDopplerRelativeFrequency (0x4D7E40); Get_Just_Switched_Status
            answered by the case
  atten     CAEAudioEnvironment::GetDistanceAttenuation (0x4D7F20) on the image's table
  mike      CAEAudioEnvironment::GetDirectionalMikeAttenuation (0x4D7F60) with CVector::Normalise
  rel       CAEAudioEnvironment::GetPositionRelativeToCamera (0x4D80B0): TheCamera's placement,
            camera matrix and active mode as given, FindPlayerPed answered by the case
  rint      CAEAudioUtility::GetRandomNumberInRange<int> (0x4D9C10)
  rfloat    CAEAudioUtility::GetRandomNumberInRange<float> (0x4D9C50)
  rprob     CAEAudioUtility::ResolveProbability (0x4D9C80)
  log       CAEAudioUtility::AudioLog10 (0x4D9E50)
  pos       CAESound::SetPosition (0x4EF880) a few times on one sound, frame and time per call
  volume    CAESound::CalculateVolume (0x4EFA10)
  freq      CAESound::GetRelativePlaybackFrequencyWithDoppler (0x4EF400)
  slowmo    CAESound::GetSlowMoFrequencyScalingFactor (0x4EF440)
  playtime  CAESound::UpdatePlayTime (0x4EF2E0)
  vps       CAESound::NewVPSLEntry (0x4EF7A0); GetSoundHeadroom answers 0

rand() is the CRT's generator on the case's seed (recorded: the state after the call).
Only generated oracle data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, RETURN, STACK
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

DOPPLER = 0x4D7E40
ATTENUATION = 0x4D7F20
MIKE = 0x4D7F60
RELATIVE = 0x4D80B0
RANDOM_INT = 0x4D9C10
RANDOM_FLOAT = 0x4D9C50
PROBABILITY = 0x4D9C80
LOG10 = 0x4D9E50
SET_POSITION = 0x4EF880
CALCULATE_VOLUME = 0x4EFA10
FREQUENCY = 0x4EF400
SLOW_MO = 0x4EF440
UPDATE_PLAY_TIME = 0x4EF2E0
NEW_VPS_ENTRY = 0x4EF7A0

RAND = 0x821B1E
JUST_SWITCHED = 0x50AE10
SLOW_MOTION_ACTIVE = 0x561AD0
FIND_PLAYER_PED = 0x56E210
SOUND_HEADROOM = 0x4D8E30

CAMERA_MATRIX_POINTER = 0xB6F03C
CAMERA_PLACEMENT = 0xB6F02C
ACTIVE_CAM = 0xB6F081
CAM_MODE = 0xB6F1A8
CAMERA_MATRIX = 0xB6F99C
FRAME_COUNTER = 0xB7CB4C
TIME_MS = 0xB7CB84
SOUND_SIZE = 0x74
MODES = (4, 7, 8, 15, 16, 46, 9, 6, 18)


def bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(value):
    return f'{bits(value):08x}'


def hexb(raw):
    return f'{raw:08x}'


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class SoundOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.state = 0
        self.switched = 0
        self.slow_motion = 0
        self.player = 0
        self.scratch = self.alloc(bytes(16))
        self.out = self.alloc(bytes(16))
        self.vector = self.alloc(bytes(16))
        self.sound = self.alloc(bytes(SOUND_SIZE))
        self.ped = self.alloc(bytes(0x100))
        # GetSoundHeadroom (thiscall, two arguments) returns 0 through FLDZ.
        self.headroom_stub = self.alloc(bytes([0xD9, 0xEE, 0xC2, 0x08, 0x00]))
        # FSTP dword [scratch]; RET: the caller's store of a float result.
        self.store_stub = self.alloc(bytes([0xD9, 0x1D]) + struct.pack('<I', self.scratch) + b'\xC3')
        for address in (RAND, JUST_SWITCHED, SLOW_MOTION_ACTIVE, FIND_PLAYER_PED, SOUND_HEADROOM):
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        self.write(ACTIVE_CAM, '<B', 0)
        self.write(CAMERA_MATRIX_POINTER, '<I', 0)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        back, = self.read(sp, '<I')
        if address == SOUND_HEADROOM:
            uc.reg_write(UC_X86_REG_EIP, self.headroom_stub)
            return
        if address == RAND:
            self.state = (self.state * 214013 + 2531011) & 0xFFFFFFFF
            result = (self.state >> 16) & 0x7FFF
        elif address == JUST_SWITCHED:
            result = self.switched
        elif address == SLOW_MOTION_ACTIVE:
            result = self.slow_motion
        else:
            result = self.player
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, back)

    def float_result(self):
        self.write(STACK, '<I', RETURN)
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.emu_start(self.store_stub, RETURN, count=10)
        return self.read(self.scratch, '<I')[0]

    def call_float(self, address, *args, ecx=None):
        self.call(address, *args, ecx=ecx)
        return self.float_result()

    def camera(self, mode, position, right, forward, up, player):
        self.write(CAM_MODE, '<h', mode)
        self.write(CAMERA_PLACEMENT, '<3f', *position)
        self.write(CAMERA_MATRIX, '<16f', *right, 0.0, *forward, 0.0, *up, 0.0, 0.0, 0.0, 0.0, 1.0)
        if player is None:
            self.player = 0
        else:
            self.write(self.ped + 0x4, '<3f', *player)
            self.write(self.ped + 0x14, '<I', 0)
            self.player = self.ped

    def clear_sound(self):
        self.uc.mem_write(self.sound, bytes(SOUND_SIZE))


def rotation(rng):
    """An orthonormal camera matrix (right, forward, up) from random angles, as floats."""
    yaw, pitch, roll = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    forward = (cp * sy, cp * cy, sp)
    right = (cy * cr + sy * sp * sr, -sy * cr + cy * sp * sr, -cp * sr)
    up = (forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2],
          forward[0] * right[1] - forward[1] * right[0])
    return [tuple(f32(v) for v in axis) for axis in (right, forward, up)]


def vec(rng, scale):
    return tuple(f32(rng.uniform(-scale, scale)) for _ in range(3))


def listener(rng):
    mode = rng.choice(MODES)
    position = vec(rng, 3000.0)
    right, forward, up = rotation(rng)
    has_player = rng.random() < 0.75
    player = None
    if has_player:
        near = rng.choice((0.0, 0.3, 0.5, 0.75, 0.9, 1.0, 1.4, 6.0))
        offset = vec(rng, near) if near else (0.0, 0.0, 0.0)
        player = tuple(f32(p + o) for p, o in zip(position, offset))
    return mode, position, right, forward, up, player


def listener_fields(mode, position, right, forward, up, player):
    words = [str(mode), str(int(player is not None))]
    for v in (position, right, forward, up, player or (0.0, 0.0, 0.0)):
        words += [hexf(c) for c in v]
    return words


def special_floats():
    return [0.0, -0.0, 1e-30, -1e-30, 0.1, 0.25, 0.5, 0.7, 1.0, 2.0, 12.8, 99.95, 127.99999, 128.0, 128.5, 1e6,
            float('inf'), -float('inf'), float('nan')]


def prepare(args):
    oracle = SoundOracle(args.exe)
    rng = random.Random(20261201)
    lines = []
    counts = {}

    def emit(kind, inputs, outputs):
        lines.append(' '.join([kind, *inputs, '=', *outputs]))
        counts[kind] = counts.get(kind, 0) + 1

    # Doppler: equal and close distances, all time orders, both signs of the scale, the clamps.
    for _ in range(1500):
        prev = f32(rng.choice((rng.uniform(0, 200), 50.0, 0.0)))
        cur = f32(prev + rng.choice((0.0, rng.uniform(-3, 3), rng.uniform(-0.01, 0.01), rng.uniform(-40, 40))))
        pt = rng.choice((0, 1000, rng.randrange(0, 1 << 32), 0xFFFFFF00))
        ct = (pt + rng.choice((0, 1, 16, 33, 100, rng.randrange(0, 5000), -5, 0x80000005))) & 0xFFFFFFFF
        scale = f32(rng.choice((0.0, 1.0, 1.0, 0.5, -1.0, rng.uniform(-3, 3))))
        switched = int(rng.random() < 0.1)
        oracle.switched = switched
        r = oracle.call_float(DOPPLER, bits(prev), bits(cur), pt, ct, bits(scale))
        emit('doppler', [hexf(prev), hexf(cur), str(pt), str(ct), hexf(scale), str(switched)], [hexb(r)])

    # Distance attenuation on every step boundary region and random distances below 128 m.
    distances = [f32(v) for v in special_floats() if not math.isnan(v) and v >= 0]
    distances += [f32(i / 10.0) for i in range(0, 1281, 7)]
    distances += [f32(rng.uniform(0, 128)) for _ in range(800)]
    distances += [struct.unpack('<f', struct.pack('<I', bits(f32(i / 10.0)) + d))[0]
                  for i in range(1, 1280, 37) for d in (-1, 1)]
    for d in distances:
        r = oracle.call_float(ATTENUATION, bits(d))
        emit('atten', [hexf(d)], [hexb(r)])

    # Directional microphone: any direction, the zero vector and the 0.707 edges.
    vectors = [(0.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, -1.0, 0.0), (1.0, 0.0, 0.0), (0.0, 0.707, 0.707),
               (0.0, -0.707, 0.70710678), (3.0, 4.0, 0.0), (0.0, 0.0, -0.0)]
    vectors += [vec(rng, rng.choice((1.0, 10.0, 300.0))) for _ in range(800)]
    for v in vectors:
        v = tuple(f32(c) for c in v)
        oracle.write(oracle.vector, '<3f', *v)
        r = oracle.call_float(MIKE, oracle.vector)
        emit('mike', [hexf(c) for c in v], [hexb(r)])

    # Position relative to the camera in every kind of mode, with and without a player.
    for _ in range(800):
        camera = listener(rng)
        oracle.camera(*camera)
        point = tuple(f32(p + o) for p, o in zip(camera[1], vec(rng, rng.choice((2.0, 50.0, 400.0)))))
        oracle.write(oracle.vector, '<3f', *point)
        oracle.call(RELATIVE, oracle.out, oracle.vector)
        x, y, z = oracle.read(oracle.out, '<3I')
        emit('rel', listener_fields(*camera) + [hexf(c) for c in point], [hexb(x), hexb(y), hexb(z)])

    # Random numbers: ranges narrow, wide and reversed, probabilities around their edges.
    for _ in range(600):
        seed = rng.randrange(0, 1 << 32)
        low = rng.choice((0, -5, 1, -100000, 0, 7))
        high = low + rng.choice((0, 1, 2, 10, 300000, 1 << 20, 100000000, -3))
        oracle.state = seed
        r = oracle.call(RANDOM_INT, low & 0xFFFFFFFF, high & 0xFFFFFFFF)
        emit('rint', [str(seed), str(low), str(high)], [str(struct.unpack('<i', struct.pack('<I', r))[0]), str(oracle.state)])
    for _ in range(600):
        seed = rng.randrange(0, 1 << 32)
        low = f32(rng.choice((0.0, -1.0, rng.uniform(-50, 50), 0.85)))
        high = f32(rng.choice((1.0, low, rng.uniform(-50, 50), 1.15, 1e7)))
        oracle.state = seed
        r = oracle.call_float(RANDOM_FLOAT, bits(low), bits(high))
        emit('rfloat', [str(seed), hexf(low), hexf(high)], [hexb(r), str(oracle.state)])
    for _ in range(600):
        seed = rng.randrange(0, 1 << 32)
        p = f32(rng.choice((0.0, 1.0, 1.5, -0.5, 0.5, rng.random(), float('nan'))))
        oracle.state = seed
        r = oracle.call(PROBABILITY, bits(p)) & 0xFF
        emit('rprob', [str(seed), hexf(p)], [str(r), str(oracle.state)])

    # AudioLog10 around its floor and over the volume range.
    values = [f32(v) for v in special_floats()]
    values += [f32(9.99999974737875e-06), struct.unpack('<f', struct.pack('<I', bits(f32(9.99999974737875e-06)) - 1))[0]]
    values += [f32(10 ** rng.uniform(-6, 4)) for _ in range(800)]
    for v in values:
        r = oracle.call_float(LOG10, bits(v))
        emit('log', [hexf(v)], [hexb(r)])

    # SetPosition: one to four calls, frames repeating, restarting at 0 and moving on.
    for _ in range(500):
        oracle.clear_sound()
        steps = []
        frame = rng.choice((0, 1, 500))
        time = rng.randrange(0, 1 << 31)
        for _ in range(rng.randint(1, 4)):
            frame = rng.choice((frame, frame, frame + 1, frame + 2, 0))
            time += rng.choice((0, 16, 33, 50))
            camera = vec(rng, 2000.0)
            position = tuple(f32(c + o) for c, o in zip(camera, vec(rng, rng.choice((1.0, 60.0)))))
            oracle.write(FRAME_COUNTER, '<I', frame)
            oracle.write(TIME_MS, '<I', time)
            oracle.write(CAMERA_PLACEMENT, '<3f', *camera)
            oracle.call(SET_POSITION, *(bits(c) for c in position), ecx=oracle.sound)
            steps += [str(frame), str(time)] + [hexf(c) for c in camera + position]
        fields = oracle.read(oracle.sound + 0x24, '<6I')
        dists = oracle.read(oracle.sound + 0x48, '<2I')
        frames = oracle.read(oracle.sound + 0x3C, '<3I')
        emit('pos', [str(len(steps) // 8)] + steps,
             [hexb(v) for v in fields] + [hexb(v) for v in dists] + [str(v) for v in frames])

    # CalculateVolume: front-end or placed, near and far, any roll-off.
    for _ in range(1200):
        camera = listener(rng)
        oracle.camera(*camera)
        flags = rng.choice((0, 0, 1, 0x40, 0x401))
        volume = f32(rng.uniform(-40, 10))
        headroom = f32(rng.choice((0.0, rng.uniform(0, 12))))
        rolloff = f32(rng.choice((1.0, 0.5, 2.0, rng.uniform(0.1, 6))))
        point = tuple(f32(p + o) for p, o in zip(camera[1], vec(rng, rng.choice((3.0, 30.0, 90.0, 200.0)))))
        oracle.clear_sound()
        oracle.write(oracle.sound + 0x14, '<2f', volume, rolloff)
        oracle.write(oracle.sound + 0x24, '<3f', *point)
        oracle.write(oracle.sound + 0x56, '<H', flags)
        oracle.write(oracle.sound + 0x6C, '<f', headroom)
        oracle.call(CALCULATE_VOLUME, ecx=oracle.sound)
        r, = oracle.read(oracle.sound + 0x60, '<I')
        emit('volume', listener_fields(*camera) + [str(flags), hexf(volume), hexf(headroom), hexf(rolloff)]
             + [hexf(c) for c in point], [hexb(r)])

    # The pitch with doppler, and the slow-motion factor.
    for _ in range(600):
        flags = rng.choice((0, 1, 0x10, 0x11))
        speed = f32(rng.choice((1.0, rng.uniform(0.5, 2))))
        prev = f32(rng.uniform(0, 100))
        cur = f32(prev + rng.uniform(-2, 2))
        pt = rng.randrange(0, 1 << 30)
        ct = pt + rng.choice((0, 33, 16, -1)) & 0xFFFFFFFF
        doppler = f32(rng.choice((1.0, 0.0, 0.5, rng.uniform(0, 3))))
        switched = int(rng.random() < 0.1)
        oracle.switched = switched
        oracle.clear_sound()
        oracle.write(oracle.sound + 0x40, '<2I', ct, pt)
        oracle.write(oracle.sound + 0x48, '<2f', cur, prev)
        oracle.write(oracle.sound + 0x50, '<f', doppler)
        oracle.write(oracle.sound + 0x56, '<H', flags)
        oracle.write(oracle.sound + 0x64, '<f', speed)
        r = oracle.call_float(FREQUENCY, ecx=oracle.sound)
        emit('freq', [str(flags), hexf(speed), hexf(prev), hexf(cur), str(pt), str(ct), hexf(doppler), str(switched)],
             [hexb(r)])
    for flags in (0, 0x10, 1, 0x11):
        for slow in (0, 1):
            for mode in (4, 46, 16):
                oracle.slow_motion = slow
                oracle.write(CAM_MODE, '<h', mode)
                oracle.clear_sound()
                oracle.write(oracle.sound + 0x56, '<H', flags)
                r = oracle.call_float(SLOW_MO, ecx=oracle.sound)
                emit('slowmo', [str(flags), str(slow), str(mode)], [hexb(r)])

    # UpdatePlayTime: physical, stopped, running past the end with and without a loop.
    for _ in range(1500):
        physical = int(rng.random() < 0.1)
        stop = int(rng.random() < 0.1)
        # A length of 0 is left out: the executable's IDIV faults on it.
        length = rng.choice((-1, 1, 500, 1200, 30000, rng.randrange(1, 32767)))
        loop = rng.choice((-1, 0, 100, rng.randrange(0, max(1, length))))
        play = rng.choice((0, rng.randrange(0, max(1, length + 200)), -1))
        speed = f32(rng.choice((1.0, 0.5, 2.0, rng.uniform(0.2, 3), 0.99999)))
        progress = rng.choice((0, 16, 33, 100, rng.randrange(0, 2000)))
        oracle.clear_sound()
        oracle.write(oracle.sound + 0x5C, '<hh', play, physical)
        oracle.write(oracle.sound + 0x64, '<f', speed)
        oracle.write(oracle.sound + 0x68, '<h', stop)
        oracle.call(UPDATE_PLAY_TIME, length & 0xFFFF, loop & 0xFFFFFFFF, progress, ecx=oracle.sound)
        new_play, = oracle.read(oracle.sound + 0x5C, '<h')
        new_length, = oracle.read(oracle.sound + 0x70, '<h')
        emit('playtime', [str(physical), str(stop), str(play), hexf(speed), str(length), str(loop), str(progress)],
             [str(new_play), str(new_length)])

    # NewVPSLEntry: the pitch drawn when the variance lies strictly between 0 and the speed.
    for _ in range(600):
        seed = rng.randrange(0, 1 << 32)
        speed = f32(rng.choice((1.0, 0.0, 0.5, rng.uniform(0.2, 2))))
        variance = f32(rng.choice((0.0, -0.1, 0.1, speed, rng.uniform(0, 2), float('nan'))))
        oracle.state = seed
        oracle.clear_sound()
        oracle.write(oracle.sound + 0x1C, '<2f', speed, variance)
        oracle.call(NEW_VPS_ENTRY, ecx=oracle.sound)
        listener_speed, = oracle.read(oracle.sound + 0x64, '<I')
        emit('vps', [str(seed), hexf(speed), hexf(variance)], [hexb(listener_speed), str(oracle.state)])

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; the executable\'s CAEAudioEnvironment, CAEAudioUtility and '
                          'CAESound functions as they are; rand(), Get_Just_Switched_Status, '
                          'GetIsSlowMotionActive, FindPlayerPed and GetSoundHeadroom answered by the case'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

"""Run the 1.0 US CTimeCycle functions in Unicorn over generated timecycle data.

Each sequence starts with CTimeCycle::Initialise (0x5BBAC0) reading a generated timecyc.dat
through the executable's own CFileLoader::LoadLine (0x536F80); CFileMgr::ReadLine (0x5389B0)
hands it the lines and the CRT sscanf (0x8220AD) is emulated (surfaces_handling_oracle.scan).
Then CTimeCycle::AddOne (0x55FF40) adds zones and a run of operations follows on the same
state, as in the game:

    update   CTimeCycle::Update (0x561760): CalcColoursForPoint at the camera into
             m_CurrentColours
    calc     CTimeCycle::CalcColoursForPoint (0x5603D0) at another point into a local set
    farclip  CTimeCycle::FindFarClipForCoors (0x5616E0)
    start    CTimeCycle::StartExtraColour (0x55FEC0)
    stop     CTimeCycle::StopExtraColour (0x55FF20)

CTimeCycle::FindTimeCycleBox (0x55FFD0), CColourSet::CColourSet (0x55F4B0) and Interpolate
(0x55F870), CVector::Normalise (0x59C910), CShadows::CalcPedShadowValues (0x7076C0),
CTimeCycle::SetConstantParametersForPostFX (0x560210) and CPostEffects::IsVisionFXActive
(0x7034F0) run unmodified; CCullZones::PlayerNoRain (0x72DDC0) and CamNoRain (0x72DDB0) return
generated flags. The fixture is text (see write_state); floats are written as their bits.
Only generated data is written; no executable bytes or game files are stored.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

import prepare_collision_oracle as collision
import surfaces_handling_oracle
from prepare_ped_physics_oracle import EXE_HASH, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

INITIALISE = 0x5BBAC0
UPDATE = 0x561760
CALC_COLOURS = 0x5603D0
FIND_FAR_CLIP = 0x5616E0
START_EXTRA = 0x55FEC0
STOP_EXTRA = 0x55FF20
ADD_ONE = 0x55FF40

SET_DIR, OPEN_FILE, READ_LINE, CLOSE_FILE = 0x5387D0, 0x538900, 0x5389B0, 0x5389D0
SSCANF = 0x8220AD
PLAYER_NO_RAIN, CAM_NO_RAIN = 0x72DDC0, 0x72DDB0

STORE_ST0 = collision.RETURN + 0x200
RESULT = collision.RETURN + 0x300
LOCAL_SET = collision.HEAP  # the colour set 'calc' writes into
BOX_ARGUMENT = collision.HEAP + 0x100

# The 8 x 23 tables CTimeCycle::Initialise fills, [hour][weather], in the order of the colour
# set. Each line's fields go to them in this order except the three directional-light ints after
# the object ambient (read, never stored) and the post-effect alphas, which come before their
# colours in the file (checked by giving each field a distinct value).
TABLES = (
    ('ambientRed', 0xB7C3C8, 'B'), ('ambientGreen', 0xB7C310, 'B'), ('ambientBlue', 0xB7C258, 'B'),
    ('ambientRedObj', 0xB7C1A0, 'B'), ('ambientGreenObj', 0xB7C0E8, 'B'), ('ambientBlueObj', 0xB7C030, 'B'),
    ('skyTopRed', 0xB7BF78, 'B'), ('skyTopGreen', 0xB7BEC0, 'B'), ('skyTopBlue', 0xB7BE08, 'B'),
    ('skyBottomRed', 0xB7BD50, 'B'), ('skyBottomGreen', 0xB7BC98, 'B'), ('skyBottomBlue', 0xB7BBE0, 'B'),
    ('sunCoreRed', 0xB7BB28, 'B'), ('sunCoreGreen', 0xB7BA70, 'B'), ('sunCoreBlue', 0xB7B9B8, 'B'),
    ('sunCoronaRed', 0xB7B900, 'B'), ('sunCoronaGreen', 0xB7B848, 'B'), ('sunCoronaBlue', 0xB7B790, 'B'),
    ('sunSize', 0xB7B6D8, 'b'), ('spriteSize', 0xB7B620, 'b'), ('spriteBrightness', 0xB7B568, 'b'),
    ('shadowStrength', 0xB7B4B0, 'B'), ('lightShadowStrength', 0xB7B3F8, 'B'), ('poleShadowStrength', 0xB7B340, 'B'),
    ('farClip', 0xB7B1D0, 'h'), ('fogStart', 0xB7B060, 'h'), ('lightsOnGroundBrightness', 0xB7AFA8, 'B'),
    ('lowCloudsRed', 0xB7AEF0, 'B'), ('lowCloudsGreen', 0xB7AE38, 'B'), ('lowCloudsBlue', 0xB7AD80, 'B'),
    ('fluffyCloudsBottomRed', 0xB7ACC8, 'B'), ('fluffyCloudsBottomGreen', 0xB7AC10, 'B'),
    ('fluffyCloudsBottomBlue', 0xB7AB58, 'B'),
    ('waterRed', 0xB7AAA0, 'B'), ('waterGreen', 0xB7A9E8, 'B'), ('waterBlue', 0xB7A930, 'B'), ('waterAlpha', 0xB7A878, 'B'),
    ('postFx1Red', 0xB7A7C0, 'B'), ('postFx1Green', 0xB7A708, 'B'), ('postFx1Blue', 0xB7A650, 'B'),
    ('postFx1Alpha', 0xB7A598, 'B'),
    ('postFx2Red', 0xB7A4E0, 'B'), ('postFx2Green', 0xB7A428, 'B'), ('postFx2Blue', 0xB7A370, 'B'),
    ('postFx2Alpha', 0xB7A2B8, 'B'),
    ('cloudAlpha', 0xB7A200, 'B'), ('highLightMinIntensity', 0xB7A148, 'B'), ('waterFogAlpha', 0xB7A090, 'B'),
    ('directionalMult', 0xB79FD8, 'B'),
)

CURRENT_COLOURS = 0xB7C4A0
COLOUR_SET_SIZE = 0xAC
BOXES, NUM_BOXES = 0xB7C550, 0xB7C480
BOX_SIZE = 0x28
MAX_BOXES = 20

CLOCK_SECONDS, CLOCK_MINUTES, CLOCK_HOURS = 0xB70150, 0xB70152, 0xB70153
WEATHER_INTERPOLATION, WEATHER_NEW, WEATHER_OLD = 0xC8130C, 0xC8131C, 0xC81320
UNDERWATERNESS, IN_TUNNELNESS = 0xC8132C, 0xC81334
CAMERA_MATRIX, CAMERA_POSITION = 0xB6F03C, 0xB6F02C
CAMERA_FORWARD_Z = 0xB6F9B4
LIGHTS_MULT = 0x8D4B5C
TIME_STEP = 0xB7CB5C
SCRIPTS_FORCE_RAIN = 0xC812AC
CUTSCENE_RUNNING = 0xB5F851
BRIGHTNESS = 0xBA6784
POSTFX_IN_CUTSCENE, NIGHT_VISION, INFRARED_VISION = 0xC402B7, 0xC402B8, 0xC402B9

STORED_VALUE = 0xB79FD0
VECTOR_TO_SUN = 0xB7CA50
PED_SHADOW = (0xB79F90, 0xB79F50, 0xB79F10, 0xB79ED0, 0xB79E90, 0xB79E50)
FOG_REDUCTION = 0xB79E48
EXTRA_INTER, EXTRA_ON, EXTRA_HOUR, EXTRA_WEATHER = 0xB79E3C, 0xB7C484, 0xB79E44, 0xB79E40
BELOW_HORIZON_GREY = 0xB7CB10
BRIGHTNESS_ADDED = (0xB79E38, 0xB79E34, 0xB79E30)
DIRN_LIGHT_TO_SUN = 0xB7CB14


class TimeCycleOracle(collision.Oracle):
    write = surfaces_handling_oracle.Oracle.write
    cstring = surfaces_handling_oracle.Oracle.cstring
    scan = surfaces_handling_oracle.Oracle.scan

    def __init__(self, executable):
        super().__init__(executable)
        self.lines = []
        self.no_rain = (0, 0)
        # fstp dword ptr [RESULT]: the float FindFarClipForCoors leaves on the x87 stack.
        self.uc.mem_write(STORE_ST0, b'\xd9\x1d' + struct.pack('<I', RESULT) + b'\x90\x90')
        stubs = {SET_DIR: lambda uc: self.ret(uc, 0), OPEN_FILE: lambda uc: self.ret(uc, 1),
                 CLOSE_FILE: lambda uc: self.ret(uc, 0), READ_LINE: self.read_line, SSCANF: self.sscanf,
                 PLAYER_NO_RAIN: lambda uc: self.ret(uc, self.no_rain[0]),
                 CAM_NO_RAIN: lambda uc: self.ret(uc, self.no_rain[1])}
        self.stubs = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, address, size, user: self.stubs[address](uc),
                             begin=address, end=address)
        self.write(CAMERA_MATRIX, '<I', 0)

    def ret(self, uc, value):
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack('<I', uc.mem_read(sp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4)

    def read_line(self, uc):
        sp = uc.reg_read(UC_X86_REG_ESP)
        buffer, size = struct.unpack('<II', uc.mem_read(sp + 8, 8))
        if not self.lines:
            self.ret(uc, 0)
            return
        line = self.lines.pop(0)
        uc.mem_write(buffer, line.encode('ascii')[:size - 2] + b'\n\0')
        self.ret(uc, 1)

    def sscanf(self, uc):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        self.ret(uc, self.scan(self.cstring(arg(0)), self.cstring(arg(1)), lambda i: arg(i + 2)))

    def call_float(self, address, *args):
        self.call(address, *args)
        self.uc.emu_start(STORE_ST0, STORE_ST0 + 6)
        return self.read(RESULT, '<I')[0]

    def tables(self):
        out = []
        for _, address, kind in TABLES:
            out.extend(self.read(address, '<%d%s' % (8 * 23, kind)))
        return out


# --- generated input ------------------------------------------------------------------------

def table_line(rng):
    """One timecyc.dat line: 52 fields, mostly in range, with the file's edge values."""
    def byte():
        return rng.choice([rng.randrange(256)] * 6 + [0, 255, 254, 1, rng.randint(256, 600), -rng.randint(1, 40)])

    def real(low, high, places=2):
        return round(rng.choice([rng.uniform(low, high)] * 5 + [low, high, 0.0, -rng.uniform(0, 5)]), places)
    ints = [byte() for _ in range(6 + 3 + 6 + 6)]  # ambient, obj ambient, unused dir, sky, sun
    if rng.random() < 0.15:
        ints[9:12] = [0, 0, 0]  # a black sky top: extra colours then leave the sky alone
    fields = [str(v) for v in ints]
    fields += [str(real(0, 12.7, 3)), str(real(0, 12.7, 3)), str(real(0, 12.7, 3))]  # sun, sprite size/bright
    fields += [str(byte()) for _ in range(3)]
    fields += [str(rng.choice([rng.uniform(50, 1500), -1.0, 1.0, 32767.5, rng.uniform(-100, 3000)])),
               str(rng.choice([rng.uniform(-200, 800), -1.0, 0.0])), str(real(0, 25.5, 3))]
    fields += [str(byte()) for _ in range(6)]
    fields += [str(real(0, 255, rng.choice([0, 1, 3]))) for _ in range(4)]  # water
    fields += [str(real(0, 127.5, rng.choice([0, 1, 2]))) if i % 4 == 0 else str(real(0, 255, 1))
               for i in range(8)]  # post fx alpha, r, g, b twice
    fields += [str(real(0, 255, 1)), str(byte()), str(byte())]
    if rng.random() < 0.5:  # the 52nd field (dirMult), absent in the stock file
        fields.append(str(rng.choice([real(0, 2.55, 2), rng.randint(0, 300), round(rng.uniform(0, 300), 3)])))
    if rng.random() < 0.04:
        fields = fields[:rng.randint(1, len(fields) - 1)]  # short lines keep earlier values
    separator = rng.choice([' ', ' ', '  ', '\t', ', '])
    return separator.join(fields)


def timecyc_text(rng):
    lines = ['// generated timecyc.dat']
    for weather in range(23):
        lines.append(f'//////////// weather {weather}')
        for hour in range(8):
            if rng.random() < 0.05:
                lines.append('')
            if rng.random() < 0.05:
                lines.append('// comment ' + str(rng.random()))
            lines.append(table_line(rng))
    return lines


def random_box(rng):
    lo = [rng.uniform(-3500, 3000), rng.uniform(-3500, 3000), rng.uniform(-50, 300)]
    size = [rng.choice([rng.uniform(1, 800), rng.uniform(1, 80)]) for _ in range(3)]
    hi = [a + b for a, b in zip(lo, size)]
    if rng.random() < 0.05:
        lo, hi = hi, lo
    far_clip = rng.choice([0, 0, rng.randint(50, 1500), rng.randint(-200, 3000)])
    extra = rng.choice([-1, rng.randrange(16), rng.randrange(16), rng.randrange(16), rng.randint(-20, 30)])
    strength = rng.choice([100.0, rng.uniform(0, 150), 0.0])
    falloff = rng.choice([100.0, rng.uniform(1, 300), 0.0, rng.uniform(0, 1)])
    lod = rng.choice([1.0, 1.0, rng.uniform(0, 6), 4.0, 0.0, rng.uniform(-3, 0)])
    return [f32(v) for v in lo + hi] + [far_clip, extra, f32(strength), f32(falloff), f32(lod)]


def float_step(value, direction):
    """The next float32 after `value` towards +inf (direction 1) or -inf (-1)."""
    word = bits(value)
    if (word >> 31) == (direction < 0) or word & 0x7FFFFFFF == 0:
        word = word + 1 if word & 0x7FFFFFFF else (0x80000001 if direction < 0 else 1)
    else:
        word -= 1
    return struct.unpack('<f', struct.pack('<I', word))[0]


def random_inputs(rng, boxes):
    def unit():
        return f32(rng.choice([rng.random(), rng.random(), 0.0, 1.0, rng.uniform(-0.2, 1.2)]))
    if boxes and rng.random() < 0.6:
        box = rng.choice(boxes)
        camera = [f32(rng.uniform(min(box[i], box[i + 3]) - 150, max(box[i], box[i + 3]) + 150)) for i in range(3)]
    else:
        camera = [f32(rng.uniform(-4500, 4500)), f32(rng.uniform(-4500, 4500)),
                  f32(rng.choice([rng.uniform(-50, 700), 20.0, 220.0, 200.0, 500.0, rng.uniform(0, 60)]))]
    if boxes and rng.random() < 0.25:
        # On a zone's reach exactly, or one step either side: min - falloff, falloff + max, and
        # in z the falloff times the stored third (FindTimeCycleBox 0x55FFD0).
        box = rng.choice(boxes)
        axis = rng.randrange(3)
        reach = box[9] if axis < 2 else f32(box[9] * f32(1 / 3))
        edge = f32(box[axis] - reach) if rng.random() < 0.5 else f32(reach + box[axis + 3])
        camera[axis] = rng.choice([edge, float_step(edge, -1), float_step(edge, 1)])
    if rng.random() < 0.1:
        camera[0] = f32(rng.choice([3000.0, -3000.0, 4000.0, -4000.0]))
    inputs = {
        'hours': rng.randrange(24), 'minutes': rng.randrange(60), 'seconds': rng.choice([rng.randrange(60), 0, 59]),
        'old': rng.randrange(23), 'new': rng.choice([rng.randrange(23), 2, 3]),
        'interp': unit(), 'camera': camera, 'forward': f32(rng.uniform(-1, 1)),
        'lights': f32(rng.choice([1.0, 1.0, rng.uniform(0.3, 2.0)])),
        'under': f32(rng.choice([0.0, 0.0, 0.0, rng.random(), 1.0])),
        'tunnel': f32(rng.choice([0.0, 0.0, 0.0, rng.random(), 1.0])),
        'step': f32(rng.choice([1.0, rng.uniform(0.1, 3.0)])),
        'force_rain': int(rng.random() < 0.1), 'player_no_rain': int(rng.random() < 0.15),
        'cam_no_rain': int(rng.random() < 0.15), 'cutscene': int(rng.random() < 0.1),
        'brightness': rng.choice([256, 256, rng.randint(0, 384), 0, 384, 512]),
        'postfx_cutscene': int(rng.random() < 0.1), 'night': int(rng.random() < 0.1),
        'infrared': int(rng.random() < 0.1),
    }
    drift_clock(inputs)
    return inputs


# Bug 347: a cheat that holds the clock (MIDNIGHT 0x439510, DUSK) stops CClock::Update (0x52CF10)
# from moving the last tick, so the 16-bit seconds grow by 60 a game minute up to 65535 and
# CWeather::Update (0x72B866) sets InterpolationValue = (seconds / 60 + minutes) / 60 far past 1.
# Its own generator, so the cases above stay the same.
DRIFT = random.Random(0x439510)


def drift_clock(inputs):
    if DRIFT.random() >= 0.12:
        return
    inputs['hours'] = DRIFT.choice([0, 0, 21, DRIFT.randrange(24)])
    inputs['minutes'] = DRIFT.choice([0, 0, DRIFT.randrange(60)])
    inputs['seconds'] = DRIFT.choice([DRIFT.randrange(60, 65536), 65535, 3600, 21600, DRIFT.randrange(60, 7200)])
    inputs['interp'] = f32(f32(f32(inputs['seconds'] / f32(60.0)) + inputs['minutes']) / f32(60.0))


INPUT_KEYS = ('hours', 'minutes', 'seconds', 'old', 'new', 'interp', 'camera', 'forward', 'lights', 'under',
              'tunnel', 'step', 'force_rain', 'player_no_rain', 'cam_no_rain', 'cutscene', 'brightness',
              'postfx_cutscene', 'night', 'infrared')


def apply_inputs(o, i):
    o.write(CLOCK_HOURS, '<B', i['hours'])
    o.write(CLOCK_MINUTES, '<B', i['minutes'])
    o.write(CLOCK_SECONDS, '<H', i['seconds'])
    o.write(WEATHER_OLD, '<h', i['old'])
    o.write(WEATHER_NEW, '<h', i['new'])
    o.write(WEATHER_INTERPOLATION, '<f', i['interp'])
    o.write(CAMERA_POSITION, '<3f', *i['camera'])
    o.write(CAMERA_FORWARD_Z, '<f', i['forward'])
    o.write(LIGHTS_MULT, '<f', i['lights'])
    o.write(UNDERWATERNESS, '<f', i['under'])
    o.write(IN_TUNNELNESS, '<f', i['tunnel'])
    o.write(TIME_STEP, '<f', i['step'])
    o.write(SCRIPTS_FORCE_RAIN, '<B', i['force_rain'])
    o.write(CUTSCENE_RUNNING, '<B', i['cutscene'])
    o.write(BRIGHTNESS, '<i', i['brightness'])
    o.write(POSTFX_IN_CUTSCENE, '<3B', i['postfx_cutscene'], i['night'], i['infrared'])
    o.no_rain = (i['player_no_rain'], i['cam_no_rain'])


def input_text(i):
    out = []
    for key in INPUT_KEYS:
        value = i[key]
        if isinstance(value, list):
            out.extend('%08x' % bits(v) for v in value)
        elif isinstance(value, float):
            out.append('%08x' % bits(value))
        else:
            out.append(str(value))
    return ' '.join(out)


def state_text(o):
    """The state every operation may change: m_CurrentColours, the stored value's sun vector and
    ped shadow, fog reduction, the extra colour, the grey below the horizon and the brightness
    added to the ambient. Colour sets are hex bytes."""
    stored, = o.read(STORED_VALUE, '<I')
    sun = o.read(VECTOR_TO_SUN + 12 * stored, '<3I')
    shadow = [o.read(address + 4 * stored, '<I')[0] for address in PED_SHADOW]
    fields = [bytes(o.uc.mem_read(CURRENT_COLOURS, COLOUR_SET_SIZE)).hex(), str(stored)]
    fields += ['%08x' % v for v in sun + tuple(shadow)]
    fields.append(str(o.read(FOG_REDUCTION, '<i')[0]))
    fields.append('%08x' % o.read(EXTRA_INTER, '<I')[0])
    fields += [str(o.read(address, '<i')[0]) for address in (EXTRA_ON, EXTRA_HOUR, EXTRA_WEATHER)]
    fields.append(bytes(o.uc.mem_read(BELOW_HORIZON_GREY, 3)).hex())
    fields += ['%08x' % o.read(address, '<I')[0] for address in BRIGHTNESS_ADDED]
    return ' '.join(fields)


def prepare(args):
    o = TimeCycleOracle(args.exe)
    rng = random.Random(0x5603D0)
    counts = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        for sequence in range(args.sequences):
            lines = timecyc_text(rng)
            o.lines = list(lines)
            o.write(NUM_BOXES, '<i', 0)
            # Initialise's sscanf targets are locals declared once and never initialised; a field
            # no line has given yet keeps the stack's old contents. They read as zero here, as the
            # port starts them (in the game dirMult is such a field: docs/notes/point-lights.ru.md).
            o.uc.mem_write(collision.STACK - 0x2000, bytes(0x2000))
            o.call(INITIALISE)
            # The state Initialise does not set starts as the game's .bss does, at zero.
            o.write(STORED_VALUE, '<I', 0)
            o.uc.mem_write(VECTOR_TO_SUN, bytes(12 * 16))
            for address in PED_SHADOW:
                o.uc.mem_write(address, bytes(4 * 16))
            o.uc.mem_write(CURRENT_COLOURS, bytes(COLOUR_SET_SIZE))
            o.write(EXTRA_INTER, '<f', 0.0)
            o.write(EXTRA_WEATHER, '<ii', 0, 0)  # m_ExtraColourWeatherType and m_ExtraColour, zero in .bss
            o.write(BELOW_HORIZON_GREY, '<3B', 0, 0, 0)
            o.write(BRIGHTNESS_ADDED[0], '<f', 0.0)
            o.write(BRIGHTNESS_ADDED[1], '<f', 0.0)
            o.write(BRIGHTNESS_ADDED[2], '<f', 0.0)
            out.write(f'sequence {sequence} {len(lines)}\n')
            for line in lines:
                out.write('line ' + line + '\n')
            out.write('tables ' + ' '.join(map(str, o.tables())) + '\n')
            out.write('dirn %08x %08x %08x\n' % o.read(DIRN_LIGHT_TO_SUN, '<3I'))
            out.write('start_state ' + state_text(o) + '\n')
            boxes = []
            for _ in range(rng.choice([0, 1, 3, 8, MAX_BOXES])):
                box = random_box(rng)
                # AddOne(const CBox&, int16 farClip, int32 extraColour, strength, falloff, lodDistMult)
                o.write(BOX_ARGUMENT, '<6f', *box[:6])
                o.call(ADD_ONE, BOX_ARGUMENT, box[6] & 0xFFFF, box[7] & 0xFFFFFFFF,
                       bits(box[8]), bits(box[9]), bits(box[10]))
                boxes.append(box)
                raw = bytes(o.uc.mem_read(BOXES + BOX_SIZE * (len(boxes) - 1), BOX_SIZE)).hex()
                out.write('addone %s %d %d %s | %s\n' % (' '.join('%08x' % bits(v) for v in box[:6]), box[6], box[7],
                          ' '.join('%08x' % bits(v) for v in box[8:]), raw))
            for _ in range(args.operations):
                op = rng.choice(['update'] * 6 + ['calc'] * 2 + ['farclip', 'start', 'stop'])
                if op in ('start', 'stop'):
                    flag = int(rng.random() < 0.5)
                    if op == 'start':
                        colour = rng.choice([rng.randrange(16), rng.randrange(16), 7, 8, 15])
                        o.call(START_EXTRA, colour, flag)
                        out.write(f'start {colour} {flag} | {state_text(o)}\n')
                    else:
                        o.call(STOP_EXTRA, flag)
                        out.write(f'stop {flag} | {state_text(o)}\n')
                else:
                    inputs = random_inputs(rng, boxes)
                    apply_inputs(o, inputs)
                    if op == 'update':
                        o.call(UPDATE)
                        out.write(f'update {input_text(inputs)} | {state_text(o)}\n')
                    else:
                        point = inputs['camera'] if rng.random() < 0.3 else random_inputs(rng, boxes)['camera']
                        if op == 'calc':
                            o.uc.mem_write(LOCAL_SET, bytes(rng.getrandbits(8) for _ in range(COLOUR_SET_SIZE)))
                            o.call(CALC_COLOURS, *[bits(v) for v in point], LOCAL_SET)
                            result = bytes(o.uc.mem_read(LOCAL_SET, COLOUR_SET_SIZE)).hex()
                        else:
                            result = '%08x' % o.call_float(FIND_FAR_CLIP, *[bits(v) for v in point])
                        out.write('%s %s %s | %s | %s\n' % (op, ' '.join('%08x' % bits(v) for v in point),
                                  input_text(inputs), result, state_text(o)))
                counts[op] = counts.get(op, 0) + 1
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, 'cases': counts,
                'sequences': args.sequences, 'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86; original CTimeCycle functions, sscanf and two cull-zone queries emulated'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'timecycle cases {counts}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--sequences', type=int, default=60)
    parser.add_argument('--operations', type=int, default=300)
    prepare(parser.parse_args())

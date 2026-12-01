"""Run the 1.0 US coronas, 2dfx light and vehicle light code in Unicorn.

The fixture holds records for tests/coronas_comparison.cpp (docs/notes/lights.ru.md):

- seq: sequences of CCoronas::RegisterCorona (0x6FC180), UpdateCoronaCoors (0x6FC4D0) and
  CCoronas::Update (0x6FADF0, with CRegisteredCorona::Update 0x6FABF0) on a fresh corona array,
  the whole array after each call. CWorld::GetIsLineOfSightClear and CCamera::GetLookDirection
  answer from the record; CEntity::RegisterReference is skipped (an attached entity going away
  is its pointer cleared in the slots, as CEntity::ResolveReferences does).
- sun: CCoronas::DoSunAndMoon (0x6FC5A0) from generated timecycle values, the array after it.
  The first word says whether SilentPatch 1.1.33.1's SunSizeHack is applied: its FLD at
  0x6FC5A8 reads min(far clip, 1500) from a scratch float instead of CDraw::ms_fFarClipZ, and
  its FMUL at 0x6FC5AE reads 0.665 instead of 0.95 (0x858EF0).
- ren: CCoronas::Render (0x6FAEC0) on a generated array: CSprite::CalcScreenCoors, rand and
  CWorld::ProcessLineOfSight answer from the record (their inputs are recorded),
  CSprite::RenderOneXLUSprite_Rotate_Aspect (0x70D490) runs and the vertices it hands to
  RwIm2DRenderPrimitive are recorded with the depth test render state at that call, as are the
  CSprite::RenderBufferedOneXLUSprite2D calls. The first word says whether SilentPatch's
  "PS2 sun" is applied: the CALL at 0x6FB17C (depth test on before each sprite) is nopped.
- lfe: CEntity::ProcessLightsForEntity (0x6FC7A0) for a generated entity and 2dfx lights (after
  '|', its CPointLights::AddLight calls with every argument):
  the RegisterCorona and UpdateCoronaCoors calls (recorded, not run); after a second '|', its
  CShadows::StoreStaticShadow calls (the light pools on the ground, recorded, not run).
- vls: CVehicle::GetVehicleLightsStatus (0x6D55C0).
- vdl: CVehicle::DoVehicleLights (0x6E1A60) with DoHeadLightEffect and DoTailLightEffect
  run as they are: the RegisterCorona (0x6FC580) calls, bLightsOn, m_renderLights and the
  ZR-350 pop-up angle; the DoHeadLightReflection call (its flags, left and right, not run) and every
  CPointLights::AddLight (recorded, not run);
- refl: CVehicle::DoHeadLightReflection (0x6E1720) with DoHeadLightReflectionSingle / Twin, the
  CShadows::StoreCarLightShadow calls recorded (not run);
- clsh: CShadows::StoreCarLightShadow (0x70C500) run, its StoreStaticShadow and
  StoreShadowToBeRendered calls recorded.
- beam: CVehicle::DoHeadLightBeam (0x6E0E20): the vertices given to RwIm3DTransform.

Only generated oracle data is written.
"""
import argparse
import math
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_ECX

CORONAS = 0xC3E058
NUM_CORONAS = 0xC3E038
LIGHTS_MULT = 0x8D4B5C
CHANGE_IMMEDIATELY = 0xC3E034
LAST_LOOK = 0xC3EF58
SUN_BLOCKED = 0xC3E030
SUN_SCREEN = 0xC3E028
CAMERA_MATRIX_PTR = 0xB6F03C
CAMERA_POSITION = 0xB6F02C
ACTIVE_CAM = 0xB6F081
CAM_LOOK_BEHIND = 0xB6F1A3
CAM_MODE = 0xB6F1A8
TIME_STEP = 0xB7CB5C
TIME_MS = 0xB7CB84
FRAME_COUNTER = 0xB7CB4C
CLOCK_SECONDS = 0xB70150
CLOCK_MINUTES = 0xB70152
CLOCK_HOURS = 0xB70153
FOGGYNESS = 0xC81300
WET_ROADS = 0xC81308
RAIN = 0xC81324
CURRENT_COLOURS = 0xB7C4A0
VECTOR_TO_SUN = 0xB7CA50
STORED_VALUE = 0xB79FD0
FAR_CLIP = 0xC3EF9C
SUN_DISTANCE_SCALE = 0x858EF0  # 0.95, the FMUL of CCoronas::DoSunAndMoon at 0x6FC5AE
NEAR_CLIP = 0xC3EFA0
CURR_AREA = 0xB72914
SCENE_CAMERA = 0xC1703C
RW_ENGINE = 0xC97B24
MODEL_INFOS = 0xA9B0C8
LOD_MULT = 0xB6F118
FORCE_LIGHTS_OFF = 0xC1CC18
GANG_AREA = 0xC0BC5C

REGISTER_CORONA = 0x6FC180
REGISTER_CORONA_TYPE = 0x6FC580
UPDATE_CORONA_COORS = 0x6FC4D0
CORONAS_UPDATE = 0x6FADF0
CORONAS_RENDER = 0x6FAEC0
DO_SUN_AND_MOON = 0x6FC5A0
PROCESS_LIGHTS = 0x6FC7A0
GET_LIGHTS_STATUS = 0x6D55C0
DO_VEHICLE_LIGHTS = 0x6E1A60
DO_HEADLIGHT_BEAM = 0x6E0E20

GET_LOOK_DIRECTION = 0x50AE90
LOS_CLEAR = 0x56A490
PROCESS_LOS = 0x56BA00
REGISTER_REFERENCE = 0x571B70
CAN_SEE_OUTSIDE = 0x53C4A0
CALC_SCREEN_COORS = 0x70CE30
IM2D_RENDER = 0x734E90
BUFFERED_SPRITE_2D = 0x70F440
FLUSH_SPRITES = 0x70CF20
RAND = 0x821B1E
GET_2D_EFFECT = 0x4C4C70
LA_RIOTS = 0x441C10
BRIDGE_FLASHING = 0x41BC90
ADD_LIGHT = 0x7000E0
STORE_STATIC_SHADOW = 0x70BA00
FIND_PLAYER_VEHICLE = 0x56E0D0
CAM_NO_RAIN = 0x72DDB0
HEADLIGHT_REFLECTION = 0x6E1720
STORE_CAR_LIGHT_SHADOW = 0x70C500
STORE_TO_BE_RENDERED = 0x707390
HEADLIGHT_TEX, HEADLIGHT1_TEX = 0xC403F8, 0xC403FC   # gpShadowHeadLightsTex, gpShadowHeadLightsTex2
CAMERA_FRONT_2D = 0xB6F104                         # TheCamera +0xDC, +0xE0
CAMERA_OVERRIDE_FLAG = 0xB5F851
IM3D_TRANSFORM = 0x7EF450
IM3D_RENDER_INDEXED = 0x7EF550
IM3D_END = 0x7EF520



def fx(value):
    return f'{bits(f32(value)):08x}'


class CoronasOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.stub = self.alloc(b'\xc3' * 16)
        engine = self.alloc(bytes(0x100))
        self.write(engine + 0x18, '<2f', 0.0, 1.0)  # RwIm2DGetNear/FarScreenZ values
        # RwRenderStateSet (cdecl): its own stub, so that the depth test state can be followed.
        self.render_state_stub = self.alloc(b'\xc3' * 16)
        self.write(engine + 0x20, '<I', self.render_state_stub)
        self.z_test = 1
        self.write(RW_ENGINE, '<I', engine)
        self.raster = self.alloc(bytes(0x40))
        self.rwcamera = self.alloc(bytes(0x100))
        self.write(self.rwcamera + 0x60, '<I', self.raster)
        self.write(SCENE_CAMERA, '<I', self.rwcamera)
        self.tex_base = self.alloc(bytes(0x200))
        for t in range(10):  # gpCoronaTexture (0xC3E000)
            self.write(0xC3E000 + 4 * t, '<I', self.tex_base + 16 * (t + 1))
            self.write(self.tex_base + 16 * (t + 1), '<I', 0x1000 + t)
        self.write(CAMERA_MATRIX_PTR, '<I', 0)
        self.write(ACTIVE_CAM, '<B', 0)
        self.look_direction = 1
        self.los_queue = []
        self.los_calls = []
        self.screen_queue = []
        self.screen_calls = []
        self.rand_queue = []
        self.process_los_queue = []
        self.process_los_calls = []
        self.vertices = []
        self.flares = []
        self.registered = []
        self.effects = []
        self.riots = 0
        self.bridge = 0
        self.player_vehicle = 0
        self.cam_no_rain = 0
        self.can_see_outside = 1
        self.im3d = []
        self.hook(GET_LOOK_DIRECTION, 0, 0, lambda a: self.look_direction)
        self.hook(LOS_CLEAR, 9, 0, self.los_clear)
        self.hook(REGISTER_REFERENCE, 1, 4, lambda a: 0)
        self.hook(CALC_SCREEN_COORS, 6, 0, self.calc_screen)
        self.hook(IM2D_RENDER, 3, 0, self.im2d)
        self.hook(self.render_state_stub, 2, 0, self.render_state)
        self.far_scratch = self.alloc(bytes(16))
        self.hook(BUFFERED_SPRITE_2D, 7, 0, self.sprite_2d)
        self.hook(FLUSH_SPRITES, 0, 0, lambda a: 0)
        self.hook(RAND, 0, 0, lambda a: self.rand_queue.pop(0))
        self.hook(PROCESS_LOS, 12, 0, self.process_los)
        self.hook(CAN_SEE_OUTSIDE, 0, 0, lambda a: self.can_see_outside)
        self.hook(GET_2D_EFFECT, 1, 4, lambda a: self.effects[a[0]])
        self.hook(LA_RIOTS, 0, 0, lambda a: self.riots)
        self.hook(BRIDGE_FLASHING, 0, 0, lambda a: self.bridge)
        self.added_lights = []
        self.stored_shadows = []
        self.hook(ADD_LIGHT, 14, 0, lambda a: self.added_lights.append(a) or 0)
        # the position is read at the call: ProcessLightsForEntity passes a stack slot it reuses
        self.hook(STORE_STATIC_SHADOW, 17, 0,
                  lambda a: self.stored_shadows.append(('static', a, self.read(a[3], '<3I'))) or 0)
        self.hook(STORE_TO_BE_RENDERED, 16, 0, lambda a: self.stored_shadows.append(('stored', a)) or 0)
        self.car_light_shadows = []
        self.run_car_light_shadow = False
        self.hook(STORE_CAR_LIGHT_SHADOW, 12, 0, lambda a: self.car_light_shadows.append(a) or 0,
                  skip=lambda: self.run_car_light_shadow)
        self.write(HEADLIGHT_TEX, '<I', 0xAA00)
        self.write(HEADLIGHT1_TEX, '<I', 0xAA01)
        self.hook(FIND_PLAYER_VEHICLE, 2, 0, lambda a: self.player_vehicle)
        self.hook(CAM_NO_RAIN, 0, 0, lambda a: self.cam_no_rain)
        self.reflections = []
        self.run_reflection = False
        self.hook(HEADLIGHT_REFLECTION, 4, 16, lambda a: self.reflections.append(a) or 0,
                  skip=lambda: self.run_reflection)
        self.hook(IM3D_TRANSFORM, 4, 0, self.im3d_transform)
        self.hook(IM3D_RENDER_INDEXED, 3, 0, lambda a: 1)
        self.hook(IM3D_END, 0, 0, lambda a: 1)
        self.recording = False

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, nargs, cleanup, handler, skip=None):
        def run(uc, _address, _size, _data):
            if skip is not None and skip():
                return
            sp = uc.reg_read(UC_X86_REG_ESP)
            values = struct.unpack(f'<{nargs + 1}I', uc.mem_read(sp, 4 * (nargs + 1)))
            result = handler(values[1:])
            if result is not None:
                uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + cleanup)
            uc.reg_write(UC_X86_REG_EIP, values[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def vec(self, address):
        return self.read(address, '<3f')

    def los_clear(self, a):
        self.los_calls.append(self.vec(a[0]) + self.vec(a[1]))
        return self.los_queue.pop(0)

    def calc_screen(self, a):
        self.screen_calls.append(self.vec(a[0]))
        ok, x, y, z, w, h = self.screen_queue.pop(0)
        self.write(a[1], '<3f', x, y, z)
        self.write(a[2], '<f', w)
        self.write(a[3], '<f', h)
        return ok

    def im2d(self, a):
        v = self.read(a[1], '<28I')
        # vertex 0 and 2: x, y; the colour of vertex 0; the depth test state
        self.vertices.append((v[0], v[1], v[14], v[15], v[4], self.z_test))
        return 1

    def render_state(self, a):
        if a[0] == 6:  # rwRENDERSTATEZTESTENABLE
            self.z_test = 1 if a[1] else 0
        return 1

    def silent_patch_corona_z_test(self, on):
        # SilentPatchSA.cpp "PS2 SUN": Nop(0x6FB17C, 3) over CALL dword ptr [ECX + 0x20].
        self.uc.mem_write(0x6FB17C, b'\x90\x90\x90' if on else b'\xff\x51\x20')
        # Unicorn keeps translated blocks: drop them so that the patched code runs.
        self.uc.ctl_remove_cache(0x6FB17C, 0x6FB17F)

    def silent_patch_sun_size(self, far):
        # SilentPatch 1.1.33.1 SunSizeHack (read from the released SilentPatchSA.asi, bug 15): it
        # writes the FMUL's operand at 0x6FC5B0 to its own 0.665, and the FLD's at 0x6FC5AA to a
        # float its DoSunAndMoon wrapper sets to min(CDraw::ms_fFarClipZ, 1500). None restores
        # the executable's operands.
        if far is None:
            self.write(0x6FC5AA, '<I', FAR_CLIP)
            self.write(0x6FC5B0, '<I', SUN_DISTANCE_SCALE)
        else:
            self.write(self.far_scratch, '<f', min(far, 1500.0))
            self.write(self.far_scratch + 4, '<f', 0.665)
            self.write(0x6FC5AA, '<I', self.far_scratch)
            self.write(0x6FC5B0, '<I', self.far_scratch + 4)
        self.uc.ctl_remove_cache(0x6FC5A8, 0x6FC5B4)

    def sprite_2d(self, a):
        colour = self.read(a[4], '<4B')
        self.flares.append((a[0], a[1], a[2], a[3]) + colour + (a[5] & 0xFFFF, a[6] & 0xFF))
        return 0

    def process_los(self, a):
        self.process_los_calls.append(self.vec(a[0]) + self.vec(a[1]))
        return self.process_los_queue.pop(0)

    def im3d_transform(self, a):
        count = a[1]
        self.im3d.append([self.read(a[0] + i * 0x24, '<3f') + self.read(a[0] + i * 0x24 + 0x18, '<4B')
                          for i in range(count)])
        return 1

    # --- the corona array ---

    def slot_address(self, index):
        return CORONAS + index * 0x3C

    def dump(self, entities):
        lm, = self.read(LIGHTS_MULT, '<I')
        cb, = self.read(CHANGE_IMMEDIATELY, '<i')
        look, = self.read(LAST_LOOK, '<I')
        num, = self.read(NUM_CORONAS, '<I')
        words = [f'{lm:08x}', str(cb), str(look), str(num)]
        for i in range(64):
            s = self.read(self.slot_address(i), '<3I I I 6I 4B 4B 4B I')
            if s[3] == 0:
                continue
            attached = s[-1]
            handle = entities.index(attached) + 1 if attached in entities else (0 if attached == 0 else 99)
            tex = s[4]
            tex_index = -1 if tex == 0 else (tex - self.tex_base) // 16 - 1
            words.append('|')
            words += [str(i), f'{s[3]:x}', f'{s[0]:08x}', f'{s[1]:08x}', f'{s[2]:08x}', str(tex_index)]
            words += [f'{s[5]:08x}', f'{s[6]:08x}', f'{s[7]:08x}', f'{s[8]:08x}', f'{s[10]:08x}']
            words += [str(v) for v in s[11:15]]  # r g b i
            words += [str(v) for v in s[15:19]]  # faded registered flare refl
            words += [str(s[19]), str(s[20]), str(s[21]), str(handle)]  # +0x34 +0x35 +0x36, attached
        return ' '.join(words)

    def reset(self):
        self.uc.mem_write(CORONAS, bytes(64 * 0x3C))
        self.write(NUM_CORONAS, '<I', 0)
        self.write(LIGHTS_MULT, '<f', 1.0)
        self.write(CHANGE_IMMEDIATELY, '<i', 0)
        self.write(LAST_LOOK, '<I', 0)
        self.write(SUN_BLOCKED, '<B', 0)

    def camera(self, position):
        self.write(CAMERA_POSITION, '<3f', *position)

    def matrix(self, m):
        address = self.alloc(bytes(0x48))
        self.write(address, '<4f4f4f4f', *m[0], 0, *m[1], 0, *m[2], 0, *m[3], 0)
        return address

    def register(self, r, entity):
        position = self.alloc(struct.pack('<3f', *r['pos']))
        tex = 0 if r['tex'] < 0 else self.tex_base + 16 * (r['tex'] + 1)
        args = [r['id'], entity, r['r'], r['g'], r['b'], r['i'], position, bits(r['size']), bits(r['range']), tex,
                r['flare'], r['refl'], r['los'], 0, bits(r['angle']), r['neon'], bits(r['pull']), r['full'],
                bits(r['fade']), r['below'], r['white']]
        self.call(REGISTER_CORONA, *args)


def rnd_vec(rng, scale):
    return tuple(f32(rng.uniform(-scale, scale)) for _ in range(3))


def rnd_matrix(rng, position):
    import math
    a = rng.uniform(-math.pi, math.pi)
    c, s = math.cos(a), math.sin(a)
    tilt = rng.choice([0.0, 0.0, rng.uniform(-0.4, 0.4)])
    up = (f32(tilt * 0.3), f32(rng.uniform(-0.1, 0.1) * tilt), f32(math.sqrt(max(0.0, 1 - tilt * tilt * 0.1))))
    return ((f32(c), f32(s), f32(0.0)), (f32(-s), f32(c), f32(0.0)), up, position)


def corona_request(rng, ids, camera):
    pos = tuple(f32(camera[k] + rng.uniform(-160, 160) * (0.2 if rng.random() < 0.4 else 1.0)) for k in range(3))
    r = {
        'id': rng.choice(ids), 'r': rng.randrange(256), 'g': rng.randrange(256), 'b': rng.randrange(256),
        'i': rng.choice([0, 255, 255, 128, rng.randrange(256)]), 'pos': pos,
        'size': f32(rng.choice([0.5, 2.5, rng.uniform(0, 8)])),
        'range': f32(rng.choice([50.0, 100.0, 150.0, rng.uniform(10, 300)])),
        'tex': rng.choice([-1, 0, 1, 4, 9]), 'flare': rng.choice([0, 0, 1, 2]), 'refl': rng.choice([0, 1]),
        'los': rng.choice([0, 0, 1]), 'angle': f32(rng.uniform(0, 1)), 'neon': 1 if rng.random() < 0.3 else 0,
        'pull': f32(rng.choice([0.8, 1.5, 0.5, rng.uniform(0, 3)])), 'full': rng.choice([0, 0, 1]),
        'fade': f32(rng.choice([15.0, 15.0, rng.uniform(0.5, 40)])), 'below': rng.choice([0, 0, 1]),
        'white': rng.choice([0, 1]),
    }
    if rng.random() < 0.1:
        # a corona at its range: the 2D distance test's boundary
        r['pos'] = (f32(camera[0] - r['range']), camera[1], r['pos'][2])
    return r


def request_words(r):
    return ' '.join([f"{r['id']:x}", str(r['r']), str(r['g']), str(r['b']), str(r['i'])] +
                    [fx(v) for v in r['pos']] +
                    [fx(r['size']), fx(r['range']), str(r['tex']), str(r['flare']), str(r['refl']), str(r['los']),
                     fx(r['angle']), str(r['neon']), fx(r['pull']), str(r['full']), fx(r['fade']), str(r['below']),
                     str(r['white'])])


def matrix_words(m):
    return ' '.join(fx(v) for row in m for v in row)


def sequences(oracle, rng, out, count):
    lines = 0
    for _ in range(count):
        oracle.reset()
        camera = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100)))
        ids = [rng.randrange(1, 0x7FFFFFFF) for _ in range(10)] + [2]
        entities = []  # exe addresses by handle - 1
        matrices = []
        dead = set()
        look = (0, 0, 0, 1)
        out.write(f'seq {fx(camera[0])} {fx(camera[1])} {fx(camera[2])}\n')
        sun_run = rng.random() < 0.25
        for step in range(rng.randrange(20, 60)):
            op = rng.random()
            if sun_run:
                # the sun corona (id 2, line of sight) registered and on screen every frame: LightsMult
                # falls to its floor
                op = (0.0, 0.66, 0.9)[step % 3]
            if op < 0.55:
                r = corona_request(rng, ids, camera)
                if sun_run:
                    r.update({'id': 2, 'i': 255, 'los': 1, 'range': f32(999999.88), 'neon': 0})
                handle = 0
                live = [h for h in range(1, len(entities) + 1) if h not in dead]
                if rng.random() < 0.3:
                    if not live or (len(entities) < 4 and rng.random() < 0.4):
                        m = rnd_matrix(rng, tuple(f32(camera[k] + rng.uniform(-60, 60)) for k in range(3)))
                        entity = oracle.alloc(bytes(0x200))
                        oracle.write(entity + 0x14, '<I', oracle.matrix(m))
                        entities.append(entity)
                        matrices.append(m)
                        live.append(len(entities))
                    handle = rng.choice(live)
                    r['pos'] = rnd_vec(rng, 3)
                oracle.camera(camera)
                oracle.register(r, entities[handle - 1] if handle else 0)
                extra = (' ' + matrix_words(matrices[handle - 1])) if handle else ''
                out.write(f'reg {handle} {request_words(r)} {fx(camera[0])} {fx(camera[1])} {fx(camera[2])}{extra} = '
                          f'{oracle.dump(entities)}\n')
            elif op < 0.65:
                identifier = rng.choice(ids)
                pos = tuple(f32(camera[k] + rng.uniform(-120, 120)) for k in range(3))
                rng_range = f32(rng.choice([100.0, rng.uniform(10, 200)]))
                angle = f32(rng.uniform(0, 1))
                oracle.camera(camera)
                position = oracle.alloc(struct.pack('<3f', *pos))
                oracle.call(UPDATE_CORONA_COORS, identifier, position, bits(rng_range), bits(angle))
                out.write(f'upd {identifier:x} {fx(pos[0])} {fx(pos[1])} {fx(pos[2])} {fx(rng_range)} {fx(angle)} '
                          f'{fx(camera[0])} {fx(camera[1])} {fx(camera[2])} = {oracle.dump(entities)}\n')
            elif op < 0.72:
                # what Render leaves in the offScreen bits
                mask = rng.getrandbits(64) if rng.random() < 0.5 and not sun_run else 0
                for i in range(64):
                    a = oracle.slot_address(i) + 0x34
                    b, = oracle.read(a, '<B')
                    oracle.write(a, '<B', (b & ~2) | (2 if mask >> i & 1 else 0))
                out.write(f'off {mask:016x} = {oracle.dump(entities)}\n')
            else:
                step = f32(rng.choice([1.0, 1.0, 0.5, 2.0, rng.uniform(0.1, 3.0)]))
                if rng.random() < 0.3:
                    camera = tuple(f32(camera[k] + rng.uniform(-30, 30)) for k in range(3))
                if rng.random() < 0.2:
                    look = (rng.choice([0, 1]), rng.choice([0, 0, 1]), rng.choice([0, 0, 1]), rng.choice([0, 1]))
                blocked = 1 if rng.random() < 0.2 and not sun_run else 0
                gone = 0
                live = [h for h in range(1, len(entities) + 1) if h not in dead]
                if live and rng.random() < 0.15:
                    gone = rng.choice(live)
                    dead.add(gone)
                    for i in range(64):
                        a = oracle.slot_address(i) + 0x38
                        if oracle.read(a, '<I')[0] == entities[gone - 1]:
                            oracle.write(a, '<I', 0)
                queue = [1 if sun_run else rng.choice([0, 1, 1]) for _ in range(70)]
                oracle.los_queue = list(queue)
                oracle.los_calls = []
                oracle.write(TIME_STEP, '<f', step)
                oracle.camera(camera)
                cams = 0xB6F1A4
                oracle.write(cams, '<B', look[0])
                oracle.write(cams + 1, '<B', look[1])
                oracle.write(CAM_LOOK_BEHIND, '<B', look[2])
                oracle.look_direction = 0 if look[3] else 1
                oracle.write(SUN_BLOCKED, '<B', blocked)
                oracle.call(CORONAS_UPDATE)
                used = len(oracle.los_calls)
                calls = ' '.join(fx(v) for c in oracle.los_calls for v in c)
                out.write(f'tick {fx(step)} {fx(camera[0])} {fx(camera[1])} {fx(camera[2])} '
                          f'{look[0]} {look[1]} {look[2]} {look[3]} {blocked} {gone} {used} '
                          f'{" ".join(str(v) for v in queue[:used])} {calls} = {oracle.dump(entities)}\n')
            lines += 1
    return lines


def write_slot(oracle, index, s):
    tex = 0 if s['tex'] < 0 else oracle.tex_base + 16 * (s['tex'] + 1)
    data = struct.pack('<3f I I 6f 4B 4B 4B I', *s['pos'], s['id'], tex, s['size'], s['angle'], s['far'],
                       s['near'], 0.0, s['fade'], s['r'], s['g'], s['b'], s['i'], s['faded'], 1, s['flare'],
                       s['refl'], s['b34'], 0, s['b36'], 0, 0)
    oracle.uc.mem_write(oracle.slot_address(index), data)


def slot_words(index, s):
    return ' '.join([str(index), f"{s['id']:x}"] + [fx(v) for v in s['pos']] +
                    [str(s['tex']), fx(s['size']), fx(s['angle']), fx(s['far']), fx(s['near']), fx(s['fade']),
                     str(s['r']), str(s['g']), str(s['b']), str(s['i']), str(s['faded']), str(s['flare']),
                     str(s['refl']), str(s['b34']), str(s['b36'])])


def renders(oracle, rng, out, count):
    for _ in range(count):
        oracle.reset()
        for t in range(10):
            oracle.write(oracle.tex_base + 16 * (t + 1), '<I', 0x1000 + t)
        width = rng.choice([640, 1920, 2560, 801])
        height = rng.choice([448, 1080, 1440, 601])
        oracle.write(oracle.raster + 0xC, '<ii', width, height)
        oracle.write(0xC17044, '<ii', width, height)  # RsGlobal.maximumWidth/Height
        far_plane = f32(rng.choice([800.0, rng.uniform(100, 1500)]))
        oracle.write(oracle.rwcamera + 0x84, '<f', far_plane)
        fog = f32(rng.choice([0.0, 0.0, 1.0, rng.uniform(0, 1)]))
        oracle.write(FOGGYNESS, '<f', fog)
        camera = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100)))
        oracle.camera(camera)
        slots = []
        for _ in range(rng.randrange(1, 8)):
            index = rng.randrange(64)
            if index in [s[0] for s in slots]:
                continue
            s = {'id': rng.randrange(1, 1000), 'pos': tuple(f32(camera[k] + rng.uniform(-100, 100)) for k in range(3)),
                 'tex': rng.choice([-1, 0, 1, 4, 9]), 'size': f32(rng.uniform(0, 6)), 'angle': f32(rng.uniform(0, 1)),
                 'far': f32(rng.choice([100.0, 150.0, rng.uniform(5, 300), 999999.88])),
                 'near': f32(rng.choice([0.8, 1.5, 0.5, rng.uniform(0, 3)])), 'fade': 15.0,
                 'r': rng.randrange(256), 'g': rng.randrange(256), 'b': rng.randrange(256),
                 'i': rng.choice([0, 255, rng.randrange(256)]), 'faded': rng.choice([0, 255, rng.randrange(256)]),
                 'flare': rng.choice([0, 0, 1, 2]), 'refl': rng.choice([0, 1]), 'b34': rng.choice([0, 1, 2, 3]),
                 'b36': 0}
            write_slot(oracle, index, s)
            slots.append((index, s))
        slots.sort(key=lambda x: x[0])
        screen = []
        for _ in range(40):
            ok = 0 if rng.random() < 0.1 else 1
            z = f32(rng.choice([rng.uniform(0.5, 4.0), rng.uniform(2, 400), rng.uniform(0, 60)]))
            x = f32(rng.uniform(-50, width + 50))
            y = f32(rng.uniform(-50, height + 50))
            w = f32(width / z if z > 0 else 1.0)
            h = f32(height / z if z > 0 else 1.0)
            screen.append((ok, bits(x), bits(y), bits(z), bits(w), bits(h)))
        oracle.screen_queue = [(s[0],) + tuple(struct.unpack('<f', struct.pack('<I', v))[0] for v in s[1:])
                               for s in screen]
        oracle.screen_calls = []
        rands = [rng.randrange(32768) for _ in range(20)]
        oracle.rand_queue = list(rands)
        los = [1 if rng.random() < 0.2 else 0 for _ in range(200)]
        oracle.process_los_queue = list(los)
        oracle.process_los_calls = []
        oracle.vertices = []
        oracle.flares = []
        silent_patch = rng.choice([0, 1])
        oracle.silent_patch_corona_z_test(silent_patch)
        oracle.z_test = 1
        oracle.call(CORONAS_RENDER)
        oracle.silent_patch_corona_z_test(0)
        used_screen = len(oracle.screen_calls)
        used_rand = len(rands) - len(oracle.rand_queue)
        used_los = len(oracle.process_los_calls)
        words = [str(silent_patch), str(width), str(height), fx(far_plane), fx(fog), fx(camera[0]), fx(camera[1]), fx(camera[2]),
                 str(len(slots))] + [slot_words(i, s) for i, s in slots]
        words += [str(used_screen)] + [' '.join([str(s[0])] + [f'{v:08x}' for v in s[1:]]) for s in screen[:used_screen]]
        words += [str(used_rand)] + [str(v) for v in rands[:used_rand]]
        words += [str(used_los)] + [str(v) for v in los[:used_los]]
        result = [str(len(oracle.screen_calls))] + [fx(v) for c in oracle.screen_calls for v in c]
        result += [str(len(oracle.vertices))] + [' '.join(f'{v:08x}' for v in vt) for vt in oracle.vertices]
        result += [str(len(oracle.flares))] + [' '.join(f'{v:x}' for v in fl) for fl in oracle.flares]
        offscreen = [str(oracle.read(oracle.slot_address(i) + 0x34, '<B')[0] >> 1 & 1) for i, _ in slots]
        result += offscreen
        out.write('ren ' + ' '.join(words) + ' = ' + ' '.join(result) + '\n')


def suns(oracle, rng, out, count):
    for _ in range(count):
        oracle.reset()
        camera = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100)))
        oracle.camera(camera)
        sun = [f32(rng.uniform(-1, 1)) for _ in range(3)]
        if rng.random() < 0.2:
            sun[2] = f32(rng.choice([-0.1, 0.0, -0.05, 0.05]))
        stored = rng.randrange(16)
        oracle.write(STORED_VALUE, '<I', stored)
        oracle.write(VECTOR_TO_SUN + stored * 12, '<3f', *sun)
        far = f32(rng.choice([800.0, 1500.0, rng.uniform(100, 1500), rng.uniform(1500, 3000)]))
        oracle.write(FAR_CLIP, '<f', far)
        colours = [rng.randrange(256) for _ in range(6)]
        size = f32(rng.uniform(0, 5))
        oracle.write(CURRENT_COLOURS + 0x30, '<6H', *colours)
        oracle.write(CURRENT_COLOURS + 0x3C, '<f', size)
        area = rng.choice([0, 0, 0, 3])
        oracle.write(CURR_AREA, '<i', area)
        oracle.can_see_outside = rng.choice([1, 1, 1, 0])
        ok = rng.choice([0, 1])
        oracle.screen_queue = [(ok, f32(rng.uniform(0, 600)), f32(rng.uniform(0, 400)), 10.0, 1.0, 1.0)]
        oracle.screen_calls = []
        silent_patch = rng.choice([0, 1])
        oracle.silent_patch_sun_size(far if silent_patch else None)
        oracle.call(DO_SUN_AND_MOON)
        oracle.silent_patch_sun_size(None)
        screen = oracle.read(SUN_SCREEN, '<2I')
        used = len(oracle.screen_calls)
        q = oracle.screen_queue
        sq = (ok,) + (0, 0) if used == 0 else None
        out.write(f'sun {silent_patch} {fx(camera[0])} {fx(camera[1])} {fx(camera[2])} ' + ' '.join(fx(v) for v in sun) +
                  f' {fx(far)} ' + ' '.join(str(v) for v in colours) + f' {fx(size)} {area} {oracle.can_see_outside} '
                  f'{used} {ok} ' + (' '.join(fx(v) for v in oracle.screen_calls[0]) if used else '') +
                  f' = {screen[0]:08x} {screen[1]:08x} {oracle.dump([])}\n')
        oracle.screen_queue = []


# --- ProcessLightsForEntity ---

class Recorder:
    def __init__(self, oracle):
        self.oracle = oracle
        self.calls = []
        oracle.hook(REGISTER_CORONA, 21, 0, self.register)
        oracle.hook(UPDATE_CORONA_COORS, 4, 0, self.update)

    def register(self, a):
        pos = self.oracle.read(a[6], '<3I')
        self.calls.append(['R', f'{a[0]:x}', str(a[1]), str(a[2] & 0xFF), str(a[3] & 0xFF), str(a[4] & 0xFF),
                           str(a[5] & 0xFF)] + [f'{v:08x}' for v in pos] +
                          [f'{a[7]:08x}', f'{a[8]:08x}', str(self.texture(a[9])), str(a[10] & 0xFF), str(a[11] & 0xFF),
                           str(a[12] & 0xFF), str(a[13] & 0xFF), f'{a[14]:08x}', str(a[15] & 0xFF), f'{a[16]:08x}',
                           str(a[17] & 0xFF), f'{a[18]:08x}', str(a[19] & 0xFF), str(a[20] & 0xFF)])
        return 0

    def texture(self, pointer):
        return -1 if pointer == 0 else (pointer - self.oracle.tex_base) // 16 - 1

    def update(self, a):
        pos = self.oracle.read(a[1], '<3I')
        self.calls.append(['U', f'{a[0]:x}'] + [f'{v:08x}' for v in pos] + [f'{a[2]:08x}', f'{a[3]:08x}'])
        return 0


def lights(oracle, recorder, rng, out, count):
    import math
    flash_choices = list(range(14))
    for _ in range(count):
        camera = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100)))
        oracle.camera(camera)
        position = tuple(f32(camera[k] + rng.uniform(-80, 80)) for k in range(3))
        m = rnd_matrix(rng, position)
        if rng.random() < 0.1:
            m = ((m[0]), m[1], (f32(0.3), 0.0, f32(0.9)), position)
        entity = oracle.alloc(bytes(0x200))
        oracle.write(entity + 0x14, '<I', oracle.matrix(m))
        visible = 1 if rng.random() < 0.95 else 0
        damaged = 1 if rng.random() < 0.05 else 0
        kind = rng.choice([1, 1, 4, 4, 2])  # building, object, vehicle
        scorched = 1 if kind == 2 and rng.random() < 0.2 else 0
        crossing = 1 if kind == 4 and rng.random() < 0.5 else 0
        model = rng.choice([1290, 1297, 464, 3000])
        seed = rng.randrange(65536)
        flags = (visible << 7) | (damaged << 9)
        oracle.write(entity + 0x1C, '<I', flags)
        oracle.write(entity + 0x20, '<H', seed)
        oracle.write(entity + 0x22, '<h', model)
        oracle.write(entity + 0x36, '<B', kind)
        oracle.write(entity + 0x40, '<I', 0x20000000 if scorched else 0)
        oracle.write(entity + 0x140, '<I', 0x800 if crossing else 0)
        info = oracle.alloc(bytes(0x60))
        oracle.write(MODEL_INFOS + model * 4, '<I', info)
        effects = []
        oracle.effects = []
        for _ in range(rng.randrange(1, 9)):
            e = {'pos': rnd_vec(rng, 4), 'rgb': [rng.randrange(256) for _ in range(3)],
                 'far': f32(rng.choice([100.0, 50.0, rng.uniform(10, 300)])),
                 'range': f32(rng.choice([0.0, 12.0, rng.uniform(0, 20)])), 'size': f32(rng.uniform(0, 5)),
                 'flags': rng.getrandbits(13), 'flash': rng.choice(flash_choices), 'refl': rng.choice([0, 1]),
                 'flare': rng.choice([0, 0, 1, 2]),
                 'offset': [rng.randrange(-128, 128) for _ in range(3)], 'tex': rng.choice([-1, 0, 4, 9])}
            if rng.random() < 0.5:
                e['flags'] &= ~0x1E80  # mostly no blinking and no direction test
            if rng.random() < 0.1:
                e['rgb'] = [0, 0, 0]  # a black light: CPointLights' anti-light
            # the light pool: size (+0x20), colour multiplier (+0x29), z distance (+0x2A), texture (+0x34)
            e['shadow'] = f32(rng.choice([0.0, 0.0, 4.0, rng.uniform(0.5, 12.0), -2.0]))
            e['smult'] = rng.choice([0, 255, 200, rng.randrange(256)])
            e['sz'] = rng.choice([0, 0, 15, rng.randrange(256)])
            e['stex'] = rng.choice([-1, 0, 3])
            address = oracle.alloc(bytes(0x40))
            tex = 0 if e['tex'] < 0 else oracle.tex_base + 16 * (e['tex'] + 1)
            stex = 0 if e['stex'] < 0 else 0xBB00 + e['stex']
            oracle.uc.mem_write(address, struct.pack('<3f B 3x 3B x 4f H B B B B B 3b 2x I I', *e['pos'], 0,
                                                     *e['rgb'], e['far'], e['range'], e['size'], e['shadow'],
                                                     e['flags'], e['flash'], e['refl'], e['flare'], e['smult'],
                                                     e['sz'], *e['offset'], tex, stex))
            oracle.uc.mem_write(address + 0xC, bytes([0]))  # type: light
            effects.append(e)
            oracle.effects.append(address)
        if rng.random() < 0.15:
            # the camera beside the first light: checkDirection's dot product near zero
            e = effects[0]
            e['flags'] |= 0x860
            e['flash'] = 0
            oracle.uc.mem_write(oracle.effects[0] + 0x24, struct.pack('<HB', e['flags'], 0))
            p = e['pos']
            camera = tuple(f32(m[3][k] + m[0][k] * p[0] + m[1][k] * p[1] + m[2][k] * p[2] + rng.uniform(-0.01, 0.01))
                           for k in range(3))
            oracle.camera(camera)
        oracle.write(info + 0xD, '<B', len(effects))
        hours = rng.choice([rng.randrange(24), 0, 2, 5, 6, 19, 20, 21, 23])
        minutes = rng.randrange(60)
        seconds = rng.randrange(60)
        oracle.write(CLOCK_SECONDS, '<H', seconds)
        oracle.write(CLOCK_MINUTES, '<B', minutes)
        oracle.write(CLOCK_HOURS, '<B', hours)
        time_ms = rng.choice([rng.randrange(1 << 20), rng.randrange(1 << 31)])
        frame = rng.randrange(1 << 20)
        wet = f32(rng.choice([0.0, 1.0, rng.uniform(0, 1)]))
        rain = f32(rng.choice([0.0, 0.0, rng.uniform(0, 1)]))
        brightness = f32(rng.uniform(0, 20))
        oracle.write(TIME_MS, '<I', time_ms)
        oracle.write(FRAME_COUNTER, '<I', frame)
        oracle.write(WET_ROADS, '<f', wet)
        oracle.write(RAIN, '<f', rain)
        oracle.write(CURRENT_COLOURS + 0x44, '<f', brightness)
        oracle.riots = 1 if rng.random() < 0.15 else 0
        oracle.bridge = rng.choice([0, 1])
        rands = [rng.randrange(32768) for _ in range(20)]
        oracle.rand_queue = list(rands)
        recorder.calls = []
        oracle.added_lights = []
        oracle.stored_shadows = []
        oracle.call(PROCESS_LIGHTS, ecx=entity)
        used = len(rands) - len(oracle.rand_queue)
        words = [f'{entity:x}'] + [fx(v) for v in camera] + [matrix_words(m), str(visible), str(damaged), str(kind), str(scorched),
                                           str(crossing), str(model), str(seed), str(hours), str(minutes),
                                           str(seconds), str(time_ms), str(frame), fx(wet), fx(rain), fx(brightness),
                                           str(oracle.riots), str(oracle.bridge), str(len(effects))]
        for e in effects:
            words += [fx(v) for v in e['pos']] + [str(v) for v in e['rgb']] + [fx(e['far']), fx(e['range']),
                      fx(e['size']), str(e['flags']), str(e['flash']), str(e['refl']), str(e['flare'])] + \
                     [str(v) for v in e['offset']] + [str(e['tex']), fx(e['shadow']), str(e['smult']), str(e['sz']),
                      str(e['stex'])]
        words += [str(used)] + [str(v) for v in rands[:used]]
        result = [str(len(recorder.calls))] + [' '.join(c) for c in recorder.calls]
        # The point lights (CPointLights::AddLight, 0x6FD105 and 0x6FD347): every argument.
        result += ['|', str(len(oracle.added_lights))]
        for a in oracle.added_lights:
            result.append(' '.join([str(a[0] & 0xFF)] + [f'{v:08x}' for v in a[1:11]] +
                                   [str(a[11] & 0xFF), str(a[12] & 0xFF), str(a[13])]))
        # The light pools (CShadows::StoreStaticShadow, 0x6FD42C and 0x6FD47C): every argument, the
        # id as an offset from the entity, the texture as the effect's shadow texture index.
        result += ['|', str(len(oracle.stored_shadows))]
        for kind, a, position in oracle.stored_shadows:
            assert kind == 'static'
            texture = -1 if a[2] == 0 else a[2] - 0xBB00
            result.append(' '.join([f'{(a[0] - entity) & 0xFFFFFFFF:x}', str(a[1]), str(texture)] +
                                   [f'{x:08x}' for x in position] + [f'{x:08x}' for x in a[4:8]] +
                                   [str(a[8] & 0xFFFF)] + [str(x & 0xFF) for x in a[9:12]] +
                                   [f'{x:08x}' for x in a[12:15]] + [str(a[15] & 0xFF), f'{a[16]:08x}']))
        out.write('lfe ' + ' '.join(words) + ' = ' + ' '.join(result) + '\n')


# --- vehicles ---

def vehicle_setup(oracle, rng, v, camera):
    """Builds a CAutomobile-sized block with the fields the light code reads."""
    vehicle = oracle.alloc(bytes(0xA00))
    oracle.write(vehicle + 0x14, '<I', oracle.matrix(v['matrix']))
    oracle.write(vehicle + 0x20, '<H', v['seed'])
    oracle.write(vehicle + 0x22, '<h', v['model'])
    oracle.write(vehicle + 0x36, '<B', (v['status'] << 3) | 2)
    oracle.write(vehicle + 0x12C, '<f', v['brightness'])
    flags = (0x10 if v['engine'] else 0) | (0x20 if v['handbrake'] else 0) | (0x40 if v['lights'] else 0)
    oracle.write(vehicle + 0x428, '<B', flags)
    oracle.write(vehicle + 0x45C, '<H', v['alarm'])
    oracle.write(vehicle + 0x4A0, '<f', v['brake'])
    oracle.write(vehicle + 0x4A8, '<B', v['override'] << 3)
    handling = oracle.alloc(bytes(0x100))
    oracle.write(handling + 0xD0, '<I', 0x400000 if v['halogen'] else 0)
    oracle.write(vehicle + 0x384, '<I', handling)
    if v['driver']:
        ped = oracle.alloc(bytes(0x600))
        oracle.write(ped + 0x20, '<H', v['driver_seed'])
        oracle.write(ped + 0x598, '<I', v['ped_type'])
        oracle.write(vehicle + 0x460, '<I', ped)
    oracle.write(vehicle + 0x590, '<I', 0 if v['automobile'] else 5)
    oracle.write(vehicle + 0x594, '<I', 6 if v['train'] else 0)
    lights = sum((s & 3) << (2 * i) for i, s in enumerate(v['light_status']))
    oracle.write(vehicle + 0x5A0 + 0x10, '<I', lights)
    oracle.write(vehicle + 0x5A0 + 0x14, '<I', (v['bumper'] & 0xF) << 24)
    oracle.write(vehicle + 0x584, '<B', v['render'])
    oracle.write(vehicle + 0x958, '<f', v['popup'])
    info = oracle.alloc(bytes(0x80))
    struct_ = oracle.alloc(bytes(0x80))
    for i, d in enumerate(v['dummies']):
        oracle.write(struct_ + i * 0xC, '<3f', *d)
    oracle.write(info + 0x5C, '<I', struct_)
    oracle.write(MODEL_INFOS + v['model'] * 4, '<I', info)
    return vehicle


def random_vehicle(rng, camera):
    position = tuple(f32(camera[k] + rng.uniform(-30, 30)) for k in range(3))
    dummies = [rnd_vec(rng, 2.5) for _ in range(4)]
    if rng.random() < 0.5:
        dummies[2] = (0.0, 0.0, 0.0)
    if rng.random() < 0.5:
        dummies[3] = (0.0, 0.0, 0.0)
    return {
        'matrix': rnd_matrix(rng, position), 'seed': rng.randrange(65536),
        'model': rng.choice([400, 420, 439, 475, 477, 449, 537, 530, 400]), 'status': rng.choice([0, 1, 4, 4, 5]),
        'brightness': f32(rng.choice([1.0, 0.0, rng.uniform(0, 0.1), rng.uniform(0, 1)])),
        'engine': rng.choice([1, 1, 1, 0]), 'handbrake': rng.choice([0, 0, 1]), 'lights': rng.choice([0, 1]),
        'alarm': rng.choice([0, 0, 0, 0xFFFF, rng.randrange(1, 5000)]),
        'brake': f32(rng.choice([0.0, 1.0, rng.uniform(0, 1)])), 'override': rng.choice([0, 0, 1, 2]),
        'halogen': rng.choice([0, 1]), 'driver': rng.choice([0, 1, 1]), 'driver_seed': rng.randrange(65536),
        'ped_type': rng.choice([4, 7, 8, 16, 17, 6]), 'automobile': rng.choice([1, 1, 1, 0]),
        'train': 1 if rng.random() < 0.1 else 0,
        'light_status': [rng.choice([0, 0, 0, 1, 2]) for _ in range(4)], 'bumper': rng.choice([0, 0, 1, 3]),
        'render': rng.randrange(256), 'popup': f32(rng.choice([0.0, 0.698132, rng.uniform(0, 0.8)])),
        'dummies': dummies,
    }


def vehicle_words(v):
    words = [matrix_words(v['matrix'])] + [str(v[k]) for k in ('seed', 'model', 'status')] + [fx(v['brightness'])]
    words += [str(v[k]) for k in ('engine', 'handbrake', 'lights', 'alarm')] + [fx(v['brake'])]
    words += [str(v[k]) for k in ('override', 'halogen', 'driver', 'driver_seed', 'ped_type', 'automobile', 'train')]
    words += [str(s) for s in v['light_status']] + [str(v['bumper']), str(v['render']), fx(v['popup'])]
    words += [fx(c) for d in v['dummies'] for c in d]
    return ' '.join(words)


def vehicle_inputs(oracle, rng, camera):
    i = {'hours': rng.randrange(24), 'minutes': rng.randrange(60),
         'fog': f32(rng.choice([0.0, 0.0, rng.uniform(0, 1)])), 'wet': f32(rng.choice([0.0, 0.0, rng.uniform(0, 1)])),
         'norain': rng.choice([0, 1]), 'gang': rng.choice([0, 1]), 'lod': f32(rng.choice([1.0, rng.uniform(0.5, 2)])),
         'mode': rng.choice([4, 4, 16]), 'step': f32(rng.choice([1.0, rng.uniform(0.2, 3)])),
         'time': rng.randrange(1 << 24), 'forceoff': 1 if rng.random() < 0.05 else 0}
    oracle.write(CLOCK_HOURS, '<B', i['hours'])
    oracle.write(CLOCK_MINUTES, '<B', i['minutes'])
    oracle.write(FOGGYNESS, '<f', i['fog'])
    oracle.write(WET_ROADS, '<f', i['wet'])
    oracle.cam_no_rain = i['norain']
    oracle.write(GANG_AREA, '<B', i['gang'])
    oracle.write(LOD_MULT, '<f', i['lod'])
    oracle.write(CAM_MODE, '<H', i['mode'])
    oracle.write(TIME_STEP, '<f', i['step'])
    oracle.write(TIME_MS, '<I', i['time'])
    oracle.write(FORCE_LIGHTS_OFF, '<B', i['forceoff'])
    oracle.camera(camera)
    return i


def input_words(i, camera):
    return ' '.join([str(i['hours']), str(i['minutes']), fx(i['fog']), fx(i['wet']), str(i['norain']), str(i['gang']),
                     fx(i['lod']), str(i['mode']), fx(i['step']), str(i['time']), str(i['forceoff'])] +
                    [fx(c) for c in camera])


def vehicles(oracle, rng, out, count):
    calls = []

    def register(a):
        pos = oracle.read(a[6], '<3I')
        calls.append(' '.join([str(int(a[1] == oracle.current_vehicle)), str(a[2] & 0xFF), str(a[3] & 0xFF), str(a[4] & 0xFF), str(a[5] & 0xFF)] +
                              [f'{v:08x}' for v in pos] +
                              [f'{a[7]:08x}', f'{a[8]:08x}', str(a[9]), str(a[10] & 0xFF), str(a[11] & 0xFF),
                               str(a[12] & 0xFF), f'{a[14]:08x}', str(a[15] & 0xFF), f'{a[16]:08x}',
                               f'{a[18]:08x}']))
        return 0
    oracle.hook(REGISTER_CORONA_TYPE, 21, 0, register)
    for n in range(count):
        camera = (f32(rng.uniform(-2000, 2000)), f32(rng.uniform(-2000, 2000)), f32(rng.uniform(0, 100)))
        v = random_vehicle(rng, camera)
        if rng.random() < 0.15:
            # an abandoned car with its lights on near 100 m (|dx| + |dy|) from the camera
            d = rng.uniform(90, 110)
            part = rng.uniform(0, d)
            m = v['matrix']
            v['matrix'] = (m[0], m[1], m[2], (f32(camera[0] + part), f32(camera[1] - (d - part)), m[3][2]))
            v['status'] = 4
            v['lights'] = 1
        i = vehicle_inputs(oracle, rng, camera)
        if rng.random() < 0.3:
            # the evening and morning minute the seed picks
            i['hours'] = rng.choice([20, 6])
            i['minutes'] = v['seed'] & 0x3F
            oracle.write(CLOCK_HOURS, '<B', i['hours'])
            oracle.write(CLOCK_MINUTES, '<B', i['minutes'])
        vehicle = vehicle_setup(oracle, rng, v, camera)
        oracle.current_vehicle = vehicle
        player = rng.choice([0, 0, 1])
        oracle.player_vehicle = vehicle if player else 0
        if n % 3 == 0:
            status = oracle.call(GET_LIGHTS_STATUS, ecx=vehicle) & 0xFF
            out.write(f'vls {vehicle_words(v)} {input_words(i, camera)} {player} = {status}\n')
            continue
        if n % 3 == 1:
            beams = []
            for light, right in ((0, 1), (0, 0), (1, 1), (1, 0)):
                oracle.im3d = []
                oracle.call(DO_HEADLIGHT_BEAM, light, vehicle + 0, right, ecx=vehicle) if False else \
                    oracle.call(DO_HEADLIGHT_BEAM, light, oracle.read(vehicle + 0x14, '<I')[0], right, ecx=vehicle)
                if oracle.im3d:
                    beams.append('1 ' + ' '.join(f'{bits(c):08x}' for vtx in oracle.im3d[0] for c in vtx[:3]) + ' ' +
                                 ' '.join(str(vtx[6]) for vtx in oracle.im3d[0]))
                else:
                    beams.append('0')
            out.write(f'beam {vehicle_words(v)} {input_words(i, camera)} {player} = {" ".join(beams)}\n')
            continue
        flags = rng.choice([3, 3, 0, 1, 7, 0x13, 0x23, 0x33])
        speed = [f32(rng.choice([0.0, rng.uniform(-0.3, 0.3), rng.uniform(-1, 1)])) for _ in range(3)]
        if rng.random() < 0.2:
            speed = [f32(0.45), 0.0, speed[2]]   # 0.45 squared is the fog limit 0.2025 (0x871FDC)
        oracle.write(vehicle + 0x44, '<3f', *speed)
        calls.clear()
        oracle.reflections = []
        oracle.added_lights = []
        oracle.call(DO_VEHICLE_LIGHTS, oracle.read(vehicle + 0x14, '<I')[0], flags, ecx=vehicle)
        lights_on = oracle.read(vehicle + 0x428, '<B')[0] >> 6 & 1
        render = oracle.read(vehicle + 0x584, '<B')[0]
        popup, = oracle.read(vehicle + 0x958, '<I')
        reflection = ' '.join(f'{a[1]} {a[2] & 0xFF} {a[3] & 0xFF}' for a in oracle.reflections)
        added = []
        for a in oracle.added_lights:
            added.append(' '.join([str(a[0] & 0xFF)] + [f'{v:08x}' for v in a[1:11]] +
                                  [str(a[11] & 0xFF), str(a[12] & 0xFF), str(int(a[13] == vehicle))]))
        out.write(f'vdl {vehicle_words(v)} {input_words(i, camera)} {player} {flags} '
                  f'{" ".join(fx(c) for c in speed)} = {lights_on} {render} '
                  f'{popup:08x} {len(calls)} {" ".join(calls)} | {len(oracle.reflections)} {reflection} | '
                  f'{len(added)} {" ".join(added)}\n')
    reflections(oracle, rng, out, count)
    car_light_shadows(oracle, rng, out, count)


def reflections(oracle, rng, out, count):
    """DoHeadLightReflection on its own: the matrix, model, headlight dummy, bike, flags, left, right."""
    oracle.run_reflection = True
    for _ in range(count):
        camera = (0.0, 0.0, 0.0)
        position = tuple(f32(rng.uniform(-2000, 2000)) for _ in range(3))
        m = rnd_matrix(rng, position)
        if rng.random() < 0.1:
            m = (m[0], (0.0, 0.0, m[1][2]), m[2], m[3])   # a forward axis straight up or down
        model = rng.choice([400, 420, 532, 471, 522, 461, 400])
        dummy = rnd_vec(rng, 2.5)
        bike = rng.choice([0, 0, 1])
        flags = rng.choice([3, 3, 0, 1, 4, 5])
        left, right = rng.choice([0, 1]), rng.choice([0, 1])
        v = {'matrix': m, 'seed': 0, 'model': model, 'status': 0, 'brightness': 1.0, 'engine': 1, 'handbrake': 0,
             'lights': 1, 'alarm': 0, 'brake': 0.0, 'override': 0, 'halogen': 0, 'driver': 0, 'driver_seed': 0,
             'ped_type': 4, 'automobile': 1, 'train': 0, 'light_status': [0, 0, 0, 0], 'bumper': 0, 'render': 0,
             'popup': 0.0, 'dummies': [dummy, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0), (0.0, 0.0, 0.0)]}
        vehicle = vehicle_setup(oracle, rng, v, camera)
        oracle.write(vehicle + 0x594, '<I', 9 if bike else 0)
        oracle.car_light_shadows = []
        oracle.call(HEADLIGHT_REFLECTION, oracle.read(vehicle + 0x14, '<I')[0], flags, left, right, ecx=vehicle)
        stores = []
        for a in oracle.car_light_shadows:
            stores.append(' '.join([str(a[1] - vehicle), str(a[2] - 0xAA00)] + [f'{x:08x}' for x in oracle.read(a[3], '<3I')] +
                                   [f'{x:08x}' for x in a[4:8]] + [str(x & 0xFF) for x in a[8:11]] + [f'{a[11]:08x}']))
            assert a[0] == vehicle
        out.write(f'refl {matrix_words(m)} {model} {" ".join(fx(c) for c in dummy)} {bike} {flags} {left} {right} = '
                  f'{len(stores)} {" ".join(stores)}\n')
    oracle.run_reflection = False


def car_light_shadows(oracle, rng, out, count):
    """StoreCarLightShadow: which store it makes for a shadow near or far, before or behind the camera."""
    oracle.run_car_light_shadow = True
    for _ in range(count):
        camera = tuple(f32(rng.uniform(-2000, 2000)) for _ in range(3))
        oracle.camera(camera)
        heading = rng.uniform(-3.14159, 3.14159)
        front = (f32(math.cos(heading)), f32(math.sin(heading)))
        oracle.write(CAMERA_FRONT_2D, '<2f', *front)
        mode = rng.choice([4, 4, 4, 16, 1, 0x25])
        oracle.write(ACTIVE_CAM, '<B', 0)
        oracle.write(CAM_MODE, '<H', mode)
        flag = 1 if rng.random() < 0.1 else 0
        oracle.write(CAMERA_OVERRIDE_FLAG, '<B', flag)
        distance = rng.choice([rng.uniform(0, 20), rng.uniform(19, 28), rng.uniform(20, 40), 20.25, 27.0])
        angle = rng.uniform(-3.14159, 3.14159)
        position = (f32(camera[0] + distance * math.cos(angle)), f32(camera[1] + distance * math.sin(angle)),
                    f32(camera[2] + rng.uniform(-3, 3)))
        edge = rng.random() < 0.15
        if edge:
            # exactly 7 m behind the camera's plane (the "<= -7" test of 0x70C5CB)
            camera = tuple(float(int(c)) for c in camera)
            oracle.camera(camera)
            front = (1.0, 0.0)
            oracle.write(CAMERA_FRONT_2D, '<2f', *front)
            position = (camera[0] - 7.0, camera[1] + float(rng.choice([0, 1, 3])), camera[2])
        axes = [f32(rng.uniform(-4, 4)) for _ in range(4)]
        rgb = [rng.choice([0x2D, 0x2D, rng.randrange(256)]) for _ in range(3)]
        behind = f32(7.0 if edge else rng.choice([7.0, rng.uniform(0, 10)]))
        speed = [f32(rng.choice([0.0, rng.uniform(-0.5, 0.5)])) for _ in range(3)]
        step = f32(rng.choice([1.0, rng.uniform(0.2, 3.0)]))
        if rng.random() < 0.15:
            speed, step = [0.0, 0.4, 0.0], 1.0   # |v| * step is the static limit 0.4 (0x858EE8)
        oracle.write(TIME_STEP, '<f', step)
        vehicle = oracle.alloc(bytes(0x600))
        oracle.write(vehicle + 0x44, '<3f', *speed)
        player = rng.choice([0, 0, 1])
        oracle.player_vehicle = vehicle if player else 0
        texture = rng.choice([0xAA00, 0xAA01])
        where = oracle.alloc(struct.pack('<3f', *position))
        oracle.stored_shadows = []
        oracle.call(STORE_CAR_LIGHT_SHADOW, vehicle, vehicle + 0x16, texture, where, *[bits(a) for a in axes], *rgb, bits(behind))
        stores = []
        for kind, a, *_ in oracle.stored_shadows:
            if kind == 'static':
                assert a[0] == vehicle + vehicle + 0x16
                stores.append(' '.join(['static', str(a[1] & 0xFF), str(a[2] - 0xAA00)] +
                                       [f'{x:08x}' for x in oracle.read(a[3], '<3I')] + [f'{x:08x}' for x in a[4:8]] +
                                       [str(a[8] & 0xFFFF)] + [str(x & 0xFF) for x in a[9:12]] +
                                       [f'{x:08x}' for x in a[12:15]] + [str(a[15] & 0xFF), f'{a[16]:08x}']))
            else:
                stores.append(' '.join(['stored', str(a[0] & 0xFF), str(a[1] - 0xAA00)] +
                                       [f'{x:08x}' for x in oracle.read(a[2], '<3I')] + [f'{x:08x}' for x in a[3:7]] +
                                       [str(a[7] & 0xFFFF)] + [str(x & 0xFF) for x in a[8:11]] +
                                       [f'{a[11]:08x}', str(a[12] & 0xFF), f'{a[13]:08x}', str(a[14]),
                                        str(a[15] & 0xFF)]))
        out.write(f'clsh {" ".join(fx(c) for c in camera)} {" ".join(fx(c) for c in front)} {mode} {flag} '
                  f'{" ".join(fx(c) for c in position)} {" ".join(fx(c) for c in axes)} {" ".join(map(str, rgb))} '
                  f'{fx(behind)} {" ".join(fx(c) for c in speed)} {fx(step)} {player} {texture - 0xAA00} = '
                  f'{len(stores)} {" ; ".join(stores)}\n')
    oracle.run_car_light_shadow = False
    oracle.write(CAMERA_OVERRIDE_FLAG, '<B', 0)


def prepare(args):
    oracle = CoronasOracle(args.exe)
    rng = random.Random(0x434F524F)
    counts = {}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        counts['seq_ops'] = sequences(oracle, rng, out, args.sequences)
        suns(oracle, rng, out, args.records)
        renders(oracle, rng, out, args.records)
        recorder = Recorder(oracle)
        lights(oracle, recorder, rng, out, args.records)
        vehicles(oracle, rng, out, args.records * 3)
    counts.update({'sequences': args.sequences, 'records': args.records})
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; the corona, 2dfx light and vehicle light functions run as they '
                          'are with the hooks the module docstring lists'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(counts)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--sequences', type=int, default=200)
    parser.add_argument('--records', type=int, default=600)
    prepare(parser.parse_args())

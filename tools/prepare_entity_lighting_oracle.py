"""Run the 1.0 US light colours of peds, vehicles and objects in Unicorn.

The fixture holds three kinds of records for tests/entity_lighting_comparison.cpp:

- tod: SetLightsWithTimeOfDayColour (0x7354E0) on generated CTimeCycle values (object ambient,
  illumination, the vector to the sun, gfLaRiotsLightMult, CCoronas::LightsMult, the lightning
  flash): the frame colours at 0xC886C4 (object ambient) and 0xC886B4 (directional grey) and
  the at vector of the matrix the directional light's frame gets (RwFrameTransform, 0x7F0F70,
  recorded instead of run);
- col: CPhysical::GetLightingFromCol (0x5447B0), indoors and outdoors (the post effect sums);
- ent: CRenderer::SetupLightingForEntity (0x553E40) with SetLightColoursForPedsCarsAndObjects
  (0x735D90), CCarFXRenderer::SetFxEnvMapLightMult (0x5D5BA0) and
  WorldReplaceNormalLightsWithScorched (0x7357E0) run as they are, and
  CPointLights::GenerateLightsAffectingObject (0x6FFBB0) with no point lights: the entity colours
  (0xC886A4 ambient, 0xC88694 directional), gSpecIntensity (0x8D12D0), the ambient light's
  colour (RpLightSetColor, 0x751A90, run), the directional light's flags byte and the return;
- dirn: the tail of CTimeCycle::Initialise (0x5BC026..0x5BC06B, its x87 sines and cosines and
  CVector::Normalise 0x59C910) that sets m_vecDirnLightToSun (0xB7CB14), the only write of it:
  the directional light's direction at every hour (bug 296). Unicorn's FSIN/FCOS are the host's,
  not the x87 microcode; the result is checked against the float rounding margin in the note.

The stub at 0x401FC0 that SetupLightingForEntity jumps through runs from the image's own data.
Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, STACK, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW

SET_LIGHTS_WITH_TIME_OF_DAY_COLOUR = 0x7354E0
SETUP_LIGHTING_FOR_ENTITY = 0x553E40
GET_LIGHTING_FROM_COL = 0x5447B0
FRAME_TRANSFORM = 0x7F0F70
CURRENT_COLOURS = 0xB7C4A0
RIOTS_LIGHT_MULT = 0x8CD060
CORONAS_LIGHTS_MULT = 0x8D4B5C
LIGHTNING_FLASH = 0xC812CC
VECTOR_TO_SUN = 0xB7CB14
BRIGHTNESS_ADDED = 0xB79E30  # blue, green, red
AMBIENT_LIGHT = 0xC886E8
DIRECT_LIGHT = 0xC886EC
FRAME_AMBIENT_OBJ = 0xC886C4
FRAME_DIRECTIONAL = 0xC886B4
ENTITY_DIRECTIONAL = 0xC88694
ENTITY_AMBIENT = 0xC886A4
SPEC_INTENSITY = 0x8D12D0
NUM_POINT_LIGHTS = 0xC3F0D0
INITIALISE_DIRN_FROM = 0x5BC026  # after CFileMgr::CloseFile's call, before its ADD ESP, 4
INITIALISE_DIRN_TO = 0x5BC06B  # after the CVector::Normalise call


class EntityLightingOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.ambient_light = self.alloc(bytes(0x40))
        self.direct_light = self.alloc(bytes(0x40))
        self.light_frame = self.alloc(bytes(0x100))
        self.write(self.direct_light + 4, '<I', self.light_frame)
        self.write(AMBIENT_LIGHT, '<I', self.ambient_light)
        self.write(DIRECT_LIGHT, '<I', self.direct_light)
        self.write(NUM_POINT_LIGHTS, '<i', 0)
        self.entity = self.alloc(bytes(0x200))
        self.result = self.alloc(bytes(16))
        self.code = self.alloc(bytes(64))
        self.transformed = None
        # mov ecx, [result + 8]; push dword [result + 4]; call GetLightingFromCol (thiscall, ret 4);
        # fstp dword [result]; ret. Written once: Unicorn keeps translated blocks of rewritten code.
        call = GET_LIGHTING_FROM_COL - (self.code + 17)
        self.uc.mem_write(self.code, bytes.fromhex('8b0d') + struct.pack('<I', self.result + 8) +
                          bytes.fromhex('ff35') + struct.pack('<I', self.result + 4) +
                          bytes.fromhex('e8') + struct.pack('<i', call) +
                          bytes.fromhex('d91d') + struct.pack('<I', self.result) + bytes.fromhex('c3'))
        self.hook(FRAME_TRANSFORM, self.frame_transform)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def hook(self, address, handler):
        """A cdecl function replaced by handler(arguments)."""
        def run(uc, _address, _size, _data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            args = struct.unpack('<5I', uc.mem_read(sp, 20))
            result = handler(args[1:])
            if isinstance(result, int):
                uc.reg_write(UC_X86_REG_EAX, result)
            uc.reg_write(UC_X86_REG_ESP, sp + 4)
            uc.reg_write(UC_X86_REG_EIP, args[0])
        self.uc.hook_add(UC_HOOK_CODE, run, begin=address, end=address)

    def frame_transform(self, args):
        if args[0] != self.light_frame or args[2] != 0:
            raise RuntimeError('unexpected RwFrameTransform call')
        self.transformed = self.read(args[1], '<16I')
        return args[0]

    def colours(self, c):
        self.write(CURRENT_COLOURS + 0x0C, '<3f', *c['ambient_obj'])
        self.write(CURRENT_COLOURS + 0x18, '<3f', *c['before'])
        self.write(CURRENT_COLOURS + 0x78, '<3f', *c['post1'])
        self.write(CURRENT_COLOURS + 0x88, '<3f', *c['post2'])
        self.write(CURRENT_COLOURS + 0xA4, '<f', c['illumination'])
        self.write(VECTOR_TO_SUN, '<3f', *c['sun'])
        self.write(RIOTS_LIGHT_MULT, '<f', c['riots'])
        red, green, blue = c['added']
        self.write(BRIGHTNESS_ADDED, '<3f', blue, green, red)

    def time_of_day(self, c, lights_mult, flash):
        self.colours(c)
        self.write(CORONAS_LIGHTS_MULT, '<f', lights_mult)
        self.write(LIGHTNING_FLASH, '<B', flash)
        self.transformed = None
        self.call(SET_LIGHTS_WITH_TIME_OF_DAY_COLOUR)
        if self.transformed is None:
            raise RuntimeError('the directional light frame was not set')
        return (self.read(FRAME_AMBIENT_OBJ, '<3I') + self.read(FRAME_DIRECTIONAL, '<3I') +
                self.transformed[8:11])

    def lighting_from_col(self, c, brightness, interior):
        self.colours(c)
        self.write(self.entity + 0x12C, '<f', brightness)
        self.write(self.result + 4, '<II', 1 if interior else 0, self.entity)
        self.call(self.code)
        return self.read(self.result, '<I')[0]

    def dirn_light_to_sun(self):
        self.write(VECTOR_TO_SUN, '<3I', 0x7FC00000, 0x7FC00000, 0x7FC00000)
        self.write(STACK, '<I', 0)  # the CloseFile argument the tail pops
        self.uc.reg_write(UC_X86_REG_ESP, STACK)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(INITIALISE_DIRN_FROM, INITIALISE_DIRN_TO, count=1000)
        if self.uc.reg_read(UC_X86_REG_EIP) != INITIALISE_DIRN_TO:
            raise RuntimeError('the CTimeCycle::Initialise tail did not finish')
        return self.read(VECTOR_TO_SUN, '<3I')

    def setup(self, c, frame_ambient, frame_directional, brightness, scorched, before):
        self.colours(c)
        self.write(FRAME_AMBIENT_OBJ, '<3f', *frame_ambient)
        self.write(FRAME_DIRECTIONAL, '<3f', frame_directional, frame_directional, frame_directional)
        self.write(ENTITY_DIRECTIONAL, '<3f', *before)
        self.write(ENTITY_AMBIENT, '<3f', *before)
        self.write(SPEC_INTENSITY, '<f', -7.0)
        self.write(self.ambient_light + 0x18, '<4f', -1.0, -1.0, -1.0, 1.0)
        self.write(self.direct_light + 2, '<B', 1)
        self.write(self.entity + 0x40, '<I', 0x20000000 if scorched else 0)
        self.write(self.entity + 0x14, '<I', 0)
        self.write(self.entity + 0x12C, '<f', brightness)
        returned = self.call(SETUP_LIGHTING_FOR_ENTITY, self.entity) & 0xFF
        return (returned,) + self.read(ENTITY_AMBIENT, '<3I') + self.read(ENTITY_DIRECTIONAL, '<3I') + \
            self.read(SPEC_INTENSITY, '<I') + self.read(self.ambient_light + 0x18, '<3I') + \
            self.read(self.direct_light + 2, '<B')


def colour(rng):
    """Generated CTimeCycle values: typical byte-scale colours, zeros, ones and odd values."""
    def channel():
        return f32(rng.choice([0.0, 1.0, rng.randrange(256) / 255.0, rng.uniform(0, 1), rng.uniform(0, 2)]))
    def grey_or_three():
        if rng.random() < 0.3:
            v = channel()
            return (v, v, v)
        return (channel(), channel(), channel())
    def byte_sum():
        return tuple(f32(rng.choice([0.0, 255.0, float(rng.randrange(256)), rng.uniform(0, 255)])) for _ in range(3))
    sun = [f32(rng.uniform(-1, 1)) for _ in range(3)]
    if rng.random() < 0.1:
        sun = [0.0, 0.0, f32(rng.choice([1.0, -1.0]))]
    return {
        'ambient_obj': grey_or_three(),
        'before': grey_or_three(),
        'post1': byte_sum(),
        'post2': byte_sum(),
        'illumination': f32(rng.choice([0.0, 0.0, 1.0, rng.randrange(256) / 255.0, rng.uniform(0, 1)])),
        'sun': tuple(sun),
        'riots': f32(rng.choice([1.0, 1.0, 1.0, rng.uniform(0, 1), 0.5])),
        'added': tuple(f32(rng.choice([0.0, 0.0, rng.uniform(0, 0.3)])) for _ in range(3)),
    }


def colour_fields(c):
    values = list(c['ambient_obj']) + list(c['before']) + list(c['post1']) + list(c['post2']) + \
        [c['illumination']] + list(c['sun']) + [c['riots']] + list(c['added'])
    return ' '.join(f'{bits(v):08x}' for v in values)


def prepare(args):
    oracle = EntityLightingOracle(args.exe)
    rng = random.Random(0x454C4954)
    counts = {'tod': 0, 'col': 0, 'ent': 0, 'scorched': 0}
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        out.write('dirn = ' + ' '.join(f'{v:08x}' for v in oracle.dirn_light_to_sun()) + '\n')
        for _ in range(args.records):
            c = colour(rng)
            lights_mult = f32(rng.choice([1.0, 1.0, 0.0, rng.uniform(0, 1)]))
            flash = 1 if rng.random() < 0.1 else 0
            result = oracle.time_of_day(c, lights_mult, flash)
            out.write(f'tod {colour_fields(c)} {bits(lights_mult):08x} {flash} = ' +
                      ' '.join(f'{v:08x}' for v in result) + '\n')
            counts['tod'] += 1
        for _ in range(args.records):
            c = colour(rng)
            brightness = f32(rng.choice([1.0, 0.5, 0.0, rng.uniform(0, 1), 0.2666667]))
            interior = rng.random() < 0.5
            value = oracle.lighting_from_col(c, brightness, interior)
            out.write(f'col {colour_fields(c)} {bits(brightness):08x} {int(interior)} = {value:08x}\n')
            counts['col'] += 1
        for _ in range(args.records):
            c = colour(rng)
            frame_ambient = tuple(f32(rng.choice([0.0, 1.0, rng.uniform(0, 1)])) for _ in range(3))
            frame_directional = f32(rng.choice([0.0, 0.0, rng.uniform(0, 1)]))
            brightness = f32(rng.choice([1.0, 0.5, 0.0, rng.uniform(0, 1), 0.2666667]))
            scorched = rng.random() < 0.15
            before = tuple(f32(rng.uniform(0, 1)) for _ in range(3))
            result = oracle.setup(c, frame_ambient, frame_directional, brightness, scorched, before)
            out.write(f'ent {colour_fields(c)} ' + ' '.join(f'{bits(v):08x}' for v in frame_ambient) +
                      f' {bits(frame_directional):08x} {bits(brightness):08x} {int(scorched)} ' +
                      ' '.join(f'{bits(v):08x}' for v in before) + ' = ' +
                      ' '.join(f'{v:08x}' for v in result) + '\n')
            counts['ent'] += 1
            counts['scorched'] += int(scorched)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original SetLightsWithTimeOfDayColour, GetLightingFromCol and '
                          'SetupLightingForEntity with its callees; RwFrameTransform recorded; the '
                          'm_vecDirnLightToSun tail of CTimeCycle::Initialise'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f"{counts['tod']} tod, {counts['col']} col, {counts['ent']} ent ({counts['scorched']} scorched)")


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--records', type=int, default=3000)
    prepare(parser.parse_args())

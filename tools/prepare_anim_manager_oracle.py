"""Prepare the animation manager comparison fixture from the reviewed gta_sa.exe 1.0 US.

Usage: python tools/prepare_anim_manager_oracle.py <gta_sa.exe> <content dir> <fixture> [--upstream DIR]

Runs in Unicorn, unmodified: CAnimManager::ReadAnimAssociationDefinitions (0x5BC910) on the
player's data/animgrp.dat, CreateAnimAssocGroups (0x4D3CC0) over the blocks the definitions
name (clip names from content/anims/<block>.glb), AddAnimation (0x4D3AA0), BlendAnimation
(0x4D4610), the named-clip BlendAnimation (0x4D4410) on clips of "ped" and the streamed
"gangs" block, RpAnimBlendClumpGetAssociation (0x4D68B0), the association's deleting destructor
(0x4CEFA0) and RpAnimBlendClumpUpdateAnimations (0x4D34F0) on real ped clips, and the world
shift of CPed::CalculateNewVelocity (0x5E4F3D..0x5E4F91, 0x5E51A5..0x5E526E).

Services: CFileMgr and the text scanner of surfaces_handling_oracle (LoadLine, sscanf), the
allocators and skin queries of anim_oracle, operator new (bump), CRT _strcmpi, RpAnimBlendClumpInit,
RpClumpForAllAtomics and RpClumpDestroy (no-ops), and the model's CreateInstance (returns the
oracle's skinned clump). The fixture is derived data and stays in the build directory.
"""
import argparse
import json
from pathlib import Path
import random
import struct

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP
from unicorn.x86_const import UC_X86_REG_FPCW

from anim_oracle import AnimOracle, FAKE_CLUMP, f32, fbits, hexf, package_clip, read_clip, read_glb
from prepare_anim_oracle import emit_clip, skin, steps_for
from surfaces_handling_oracle import identity

SOURCES = {
    'Animation/AnimManager.cpp': 'fb7c6f573ac114ddaa5f21317c9acebb9be17eff2a07c577aa278c866445b4c8',
    'Animation/AnimManager.h': 'b1f05af65159a9d61d604d62d2856c33aea6d23c1ca52f00b1784958e52a9fef',
    'Animation/AnimBlendAssocGroup.cpp': '8697643daaae543540c527653df35f3cccc899fdb8b8a5392a976a951ffd15d0',
    'Animation/AnimBlendAssocGroup.h': 'e6c034230f95d373c5a10598bf18b7febfc3eaccdfe04494c5269b131096099a',
    'Animation/AnimBlendStaticAssociation.cpp': '6d0ad03515466b1a9c6ddefccb2e3b6106f2d7693a6a49a9d895d923a9ccba94',
    'Animation/AnimBlendStaticAssociation.h': '520fe432a1c3e5ecc8f572147b55435f7a58e6551397f6af8fabf0139b320cc4',
    'Animation/AnimAssocDefinitions.cpp': '6566e8f715c8badb419d10fb9ad67afc7f1b6f5dca297f38620f3c894b7f176f',
    'Animation/AnimAssocDescriptions.h': 'eb5b72ace92d0780e9b6a81afa6c61cb602b1026043bbeb6c025ef8f3889c0c1',
    'Animation/AnimAssocAnimations.h': '802200cf3e110b01ba841c1bd88878e3b0827a71b2a2289153476750fe59194a',
    'Animation/AnimationStyleDescriptor.h': 'a17a3312639d7434d30ffe0d9c813752e6e846d4763f3056c4a9dbb5d7013178',
    'Entity/Ped/Ped.cpp': '516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604',
}
DEFINITIONS, NUM_DEFINITIONS, NUM_ANIMATIONS, NUM_BLOCKS, GROUPS = 0x8aa5a8, 0xb4ea28, 0xb4ea2c, 0xb4ea30, 0xb4ea34
ANIMATIONS, BLOCKS, MODEL_INFOS = 0xb4ea40, 0xb5d4a0, 0xa9b0c8
FAKE_MODEL, FAKE_VTABLE, CREATE_INSTANCE = 0x4f02000, 0x4f02100, 0x4f02200
PED = 0x4f03000
# (group, animation id) pairs the scenarios play: SetRealMoveAnim's ids in the default,
# player, fat_tired and "man" groups, a partial idle and a facial clip.
PAIRS = [(0, 0), (0, 1), (0, 2), (0, 3), (0, 4), (0, 5), (0, 6), (0, 7), (0, 10), (0, 11), (0, 12), (0, 137),
         (0, 138), (0, 154), (0, 155), (54, 0), (54, 1), (54, 2), (54, 3), (54, 5), (76, 10), (118, 0), (118, 1), (118, 3),
         (118, 4), (118, 5)]
# (block, clip) the named BlendAnimation (0x4D4410) plays: TASK_PLAY_ANIM's clips of the always
# loaded "ped" block (block id 0) and of a streamed block, whole and partial.
NAMED = [('ped', 'IDLE_chat'), ('ped', 'XPRESSscratch'), ('ped', 'IDLE_stance'), ('gangs', 'prtial_gngtlkA'),
         ('gangs', 'prtial_gngtlkB'), ('gangs', 'hndshkaa'), ('gangs', 'leanIDLE')]
NAMED_FLAGS = [0x0, 0x1, 0x3, 0x10, 0x11, 0x13, 0x41, 0xc1, 0x8, 0x18, 0x2013, 0x8001]


class ManagerOracle(AnimOracle):
    def __init__(self, exe):
        super().__init__(exe)
        for address in (0x82119a, 0x8229b6, 0x4d6720, 0x749b70, 0x74a310, CREATE_INSTANCE):
            self.uc.hook_add(UC_HOOK_CODE, self.manager_host, begin=address, end=address)
        self.write(FAKE_MODEL, '<I', FAKE_VTABLE)
        self.write(FAKE_VTABLE + 0x2c, '<I', CREATE_INSTANCE)
        self.write(MODEL_INFOS + 4 * 7, '<I', FAKE_MODEL)
        self.write(NUM_DEFINITIONS, '<I', 0x76)  # CAnimManager::Initialise

    def manager_host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        result = 0
        if address == 0x82119a:
            result = self.alloc(self.read(sp + 4, '<I')[0])
        elif address == 0x8229b6:  # CRT _strcmpi, "C" locale
            a, b = (self.cstring(self.read(sp + 4 * n, '<I')[0]).lower() for n in (1, 2))
            result = 0 if a == b else (1 if a > b else 0xffffffff)
        elif address == CREATE_INSTANCE:
            result = FAKE_CLUMP
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def string(self, text):
        address = self.alloc(len(text) + 1)
        self.uc.mem_write(address, text.encode('ascii') + b'\0')
        return address

    def definition(self, index):
        base = DEFINITIONS + 0x30 * index
        group = bytes(self.uc.mem_read(base, 16)).split(b'\0')[0].decode('ascii')
        block = bytes(self.uc.mem_read(base + 16, 16)).split(b'\0')[0].decode('ascii')
        model, count, names, descriptors = self.read(base + 32, '<iiII')
        anim_names = [self.cstring(self.read(names + 4 * k, '<I')[0]) for k in range(count)]
        return group, block, model, anim_names, descriptors


def glb_clip_names(path):
    data = path.read_bytes()
    length, = struct.unpack_from('<I', data, 12)
    return [a['name'] for a in json.loads(data[20:20 + length]).get('animations', [])]


def shift_case(oracle, local, right, forward, normal):
    """0x5E4F3D..0x5E4F91 (the dots), then 0x5E51A5..0x5E526E (the shift)."""
    matrix = oracle.alloc(0x40)
    oracle.write(matrix, '<3fI3fI', *right, 0, *forward, 0)
    oracle.write(PED + 0x14, '<I', matrix)
    oracle.write(PED + 0x4d8, '<2f', *local)
    oracle.write(PED + 0x578, '<3f', *normal)
    oracle.write(PED + 0x528, '<I', 0)
    oracle.write(PED + 0x550, '<2f', 1.0, 1.0)
    stack = 0x20e0000
    uc = oracle.uc
    uc.reg_write(UC_X86_REG_ESP, stack)
    uc.reg_write(UC_X86_REG_ESI, PED)
    uc.reg_write(UC_X86_REG_EBX, 0)
    uc.reg_write(UC_X86_REG_FPCW, 0x7f)
    uc.emu_start(0x5e4f3d, 0x5e4f91)
    uc.emu_start(0x5e51a5, 0x5e526e)
    return oracle.read(PED + 0x550, '<2I')


def random_unit(rng, tilt):
    import math
    yaw = rng.uniform(-math.pi, math.pi)
    pitch = rng.uniform(-tilt, tilt)
    roll = rng.uniform(-tilt, tilt)
    cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    forward = [-sy * cp, cy * cp, sp]
    right = [cy * cr + sy * sp * sr, sy * cr - cy * sp * sr, -cp * sr]
    return [f32(v) for v in right], [f32(v) for v in forward]


def shifts(oracle, emit):
    import math
    rng = random.Random(0x53484654)
    cases = []
    for n in range(600):
        right, forward = random_unit(rng, 0.0 if n < 100 else 0.6)
        choice = rng.random()
        if choice < 0.3:
            normal = [0.0, 0.0, 1.0]
        elif choice < 0.9:
            normal = [rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6), 1.0]
            length = math.sqrt(sum(v * v for v in normal))
            normal = [v / length for v in normal]
        else:  # unnormalised: dots beyond 1 clamp the cosines to zero
            normal = [rng.uniform(-2, 2), rng.uniform(-2, 2), rng.uniform(-2, 2)]
        local = [f32(rng.uniform(-0.2, 0.2)) if rng.random() < 0.7 else 0.0, f32(rng.uniform(-0.3, 0.3))]
        if n % 50 == 7:
            local = [-0.0, -0.0]
        cases.append((local, right, forward, [f32(v) for v in normal]))
    for local, right, forward, normal in cases:
        x, y = shift_case(oracle, local, right, forward, normal)
        emit('shift', *map(hexf, local + right + forward + normal), '%08x' % x, '%08x' % y)


def setup_blocks(oracle, content, definitions, real, emit):
    """Blocks in registration order ("ped" first) with every clip; real clips built in full."""
    files = {p.stem.lower(): p for p in (content / 'anims').glob('*.glb')}
    names = ['ped']
    for block in [d[1] for d in definitions] + [b for b, _ in NAMED]:
        if block.lower() in files and block.lower() not in [n.lower() for n in names]:
            names.append(block)
    oracle.named = {}
    first = 0
    hierarchies = {}
    for index, name in enumerate(names):
        path = files[name.lower()]
        clips = glb_clip_names(path)
        if any(not c or ' ' in c or not c.isascii() for c in clips):
            raise ValueError(f'{path.name}: clip names must be ASCII words')
        emit('block', index, name, len(clips), *clips)
        document = binary = None
        for k, clip_name in enumerate(clips):
            slot = ANIMATIONS + 0x18 * (first + k)
            key = oracle.call(0x53cf30, oracle.string(clip_name))
            if (name.lower(), clip_name.upper()) in {(b, c.upper()) for b, c in NAMED}:
                oracle.named[len(oracle.named)] = (index, k, slot)
            if (name.lower(), clip_name.upper()) in real:
                if document is None:
                    document, binary = read_glb(path)
                clip = read_clip(document, binary, clip_name)
                emit_clip(len(hierarchies), clip, emit)
                emit('real', index, k)
                sequences, compressed = package_clip(clip)
                hier = oracle.hierarchy(sequences, compressed)
                oracle.uc.mem_write(slot, bytes(oracle.uc.mem_read(hier, 0x18)))
                oracle.write(slot + 0xa, '<BB', 0, 0)  # uncompressed, as UncompressAnimation leaves it
                hierarchies[slot] = len(hierarchies)
                emit('total', index, k, '%08x' % oracle.read(slot + 0x10, '<I')[0])
            else:
                oracle.write(slot, '<IIhBBifI', 0, 0, 0, 0, 0, 0, 0.0, 0)
            oracle.write(slot, '<I', key)
            oracle.write(slot + 0xc, '<i', index)
        base = BLOCKS + 0x20 * index
        oracle.uc.mem_write(base, name.encode('ascii')[:15].ljust(16, b'\0'))
        oracle.write(base + 0x10, '<BxhiiI', 1, 0, first, len(clips), 0)
        first += len(clips)
    oracle.write(NUM_BLOCKS, '<I', len(names))
    oracle.write(NUM_ANIMATIONS, '<I', first)
    return [files[name.lower()] for name in names]


def emit_groups(oracle, count, emit):
    groups, = oracle.read(GROUPS, '<I')
    for i in range(count):
        group_name, block_name, model, anim_names, _ = oracle.definition(i)
        emit('def', i, group_name, block_name, model, len(anim_names), *[n or '-' for n in anim_names])
        block, anims, num, offset, group_id = oracle.read(groups + 0x14 * i, '<IIIii')
        block_index = (block - BLOCKS) // 0x20 if block else -1
        emit('group', i, int(anims != 0), block_index, num, offset, group_id)
        first = oracle.read(block + 0x14, '<i')[0] if block else 0
        for k in range(num):
            _, _, anim_id, gid, flags, _, hier = oracle.read(anims + 0x14 * k, '<IhhhHII')
            clip = (hier - ANIMATIONS) // 0x18 - first if hier else -1
            emit('sa', k, anim_id, gid, flags, clip)


def static_of(oracle, group, anim_id):
    groups, = oracle.read(GROUPS, '<I')
    anims, num, offset = oracle.read(groups + 0x14 * group + 4, '<IIi')
    return anims + 0x14 * (anim_id - offset)


def scenario_actions(rng, count):
    out = []
    for _ in range(count):
        choice = rng.random()
        if choice < 0.30:
            group, anim = rng.choice(PAIRS)
            delta = rng.choice([4.0, 8.0, 16.0, 2.0, 1000.0, 0.5, f32(rng.uniform(0.3, 20.0))])
            out.append(('blend', group, anim, delta))
        elif choice < 0.42:
            out.append(('add',) + rng.choice(PAIRS))
        elif choice < 0.47:
            out.append(('get', rng.choice(PAIRS)[1]))
        elif choice < 0.52:
            out.append(('delete', rng.random()))
        elif choice < 0.64:
            field = rng.choice(['blend', 'delta', 'playing', 'remove', 'finish', 'speed'])
            value = rng.choice([0.0, 1.0, f32(rng.uniform(-1.0, 2.0)), -8.0, 2.0])
            out.append(('set', rng.random(), field, value))
        else:
            out.append(('step', rng.choice(steps_for(rng, 4)), rng.random() > 0.1))
    return out


def named_actions(rng, count):
    """The named BlendAnimation among group clips, field changes and steps (deletes are covered
    by the scenarios above; their random stream is kept as it was)."""
    out = []
    for _ in range(count):
        choice = rng.random()
        if choice < 0.35:
            delta = rng.choice([4.0, 8.0, 2.0, 1000.0, f32(rng.uniform(0.3, 20.0))])
            out.append(('named', rng.random(), rng.choice(NAMED_FLAGS), delta))
        elif choice < 0.50:
            group, anim = rng.choice(PAIRS)
            out.append(('blend', group, anim, rng.choice([4.0, 8.0, 1000.0])))
        elif choice < 0.58:
            out.append(('add',) + rng.choice(PAIRS))
        elif choice < 0.70:
            field = rng.choice(['blend', 'delta', 'playing', 'remove', 'finish', 'speed'])
            value = rng.choice([0.0, 1.0, f32(rng.uniform(-1.0, 2.0)), -8.0, 2.0])
            out.append(('set', rng.random(), field, value))
        else:
            out.append(('step', rng.choice(steps_for(rng, 4)), rng.random() > 0.1))
    return out


def fixed_scenarios():
    """Edges random actions do not reach: a partial fade equal to the current delta and above
    -0.05 (kept, 0x4D470A), and a clip past its total time (not restarted, 0x4D47C8)."""
    blend = f32(0.01)
    equal = f32(-f32(2.0 * blend))
    return [
        [('add', 0, 10), ('set', 0.0, 'blend', blend), ('set', 0.0, 'delta', equal), ('blend', 0, 11, 2.0),
         ('step', 0.02, True), ('blend', 0, 12, 4.0), ('step', 0.02, True)],
        [('blend', 0, 6, 4.0), ('set', 0.0, 'past', 0.25), ('blend', 0, 6, 8.0), ('step', 0.02, True),
         ('set', 0.0, 'finish', 0.0), ('blend', 0, 6, 8.0), ('step', 0.02, True)],
        [('blend', 0, 154, 4.0), ('blend', 0, 3, 4.0), ('blend', 0, 155, 2.0), ('add', 0, 154), ('step', 0.05, True),
         ('blend', 0, 0, 8.0), ('step', 0.05, True)],
        # The named BlendAnimation (0x4D44A8): a partial fade equal to the current delta, of a clip of
        # another block, is kept; a partial clip of the same streamed block is faded regardless.
        [('named', 5.5 / len(NAMED), 0x11, 4.0), ('set', 0.0, 'blend', blend), ('set', 0.0, 'delta', equal),
         ('named', 0.5 / len(NAMED), 0x11, 2.0), ('step', 0.02, True)],
        [('named', 5.5 / len(NAMED), 0x11, 4.0), ('set', 0.0, 'blend', blend), ('set', 0.0, 'delta', -8.0),
         ('named', 6.5 / len(NAMED), 0x11, 2.0), ('step', 0.02, True)],
    ]


def run_scenarios(oracle, bones, emit):
    rng = random.Random(0x414d4752)
    fixed = fixed_scenarios()
    named_rng = random.Random(0x4e414d45)
    for number in range(60 + len(fixed) + 40):
        oracle.clump(bones, 8, True)
        emit('scenario', number)
        ordinals = {}
        if number < len(fixed):
            actions = fixed[number]
        elif number < 60 + len(fixed):
            actions = scenario_actions(rng, 120)
        else:
            actions = named_actions(named_rng, 120)
        for action in actions:
            returned = None
            listed = oracle.associations()
            if action[0] == 'blend':
                _, group, anim, delta = action
                returned = oracle.call(0x4d4610, FAKE_CLUMP, group, anim, fbits(delta))
                emit('op', 'blend', group, anim, hexf(delta))
            elif action[0] == 'named':
                _, pick, flags, delta = action
                block, clip, slot = oracle.named[int(pick * len(oracle.named))]
                returned = oracle.call(0x4d4410, FAKE_CLUMP, slot, flags, fbits(delta))
                emit('op', 'named', block, clip, flags, hexf(delta))
            elif action[0] == 'add':
                _, group, anim = action
                returned = oracle.call(0x4d3aa0, FAKE_CLUMP, group, anim)
                emit('op', 'add', group, anim)
            elif action[0] == 'get':
                returned = oracle.call(0x4d68b0, FAKE_CLUMP, action[1])
                emit('op', 'get', action[1])
            elif action[0] in ('delete', 'set'):
                if not listed:
                    continue
                target = listed[int(action[1] * len(listed))]
                position = listed.index(target)
                if action[0] == 'delete':
                    oracle.call(0x4cefa0, 1, this=target)
                    emit('op', 'delete', position)
                else:
                    _, _, field, value = action
                    if field == 'blend':
                        oracle.write(target + 0x18, '<f', value)
                    elif field == 'delta':
                        oracle.write(target + 0x1c, '<f', value)
                    elif field == 'speed':
                        oracle.write(target + 0x24, '<f', value)
                    elif field == 'finish':  # m_fCurrentTime = total time: BlendAnimation restarts it
                        hier, = oracle.read(target + 0x14, '<I')
                        oracle.write(target + 0x20, '<I', oracle.read(hier + 0x10, '<I')[0])
                    elif field == 'past':  # total time + value
                        hier, = oracle.read(target + 0x14, '<I')
                        total, = oracle.read(hier + 0x10, '<f')
                        oracle.write(target + 0x20, '<f', f32(total + value))
                    else:
                        flag = 1 if field == 'playing' else 4
                        flags, = oracle.read(target + 0x2e, '<H')
                        oracle.write(target + 0x2e, '<H', flags ^ flag)
                    emit('op', 'set', position, field, hexf(value))
            else:
                _, step, on_screen = action
                oracle.update(step, on_screen)
                emit('op', 'step', hexf(step), int(on_screen))
            current = oracle.associations()
            for association in current:
                if association not in ordinals:
                    ordinals[association] = len(ordinals)
            if returned is not None:
                emit('ret', ordinals.get(returned, -1) if returned else -1)
            for association in current:
                blend, delta, time, speed, step_now = oracle.read(association + 0x18, '<5I')
                anim_id, flags = oracle.read(association + 0x2c, '<hH')
                group_id, = oracle.read(association + 0xe, '<h')
                emit('assoc', ordinals[association], anim_id, group_id, flags, '%08x' % blend, '%08x' % delta,
                     '%08x' % time, '%08x' % speed, '%08x' % step_now)
            if action[0] == 'step':
                for i in range(oracle.count):
                    emit('frame', i, *('%08x' % v for v in oracle.read(oracle.interp + 28 * i, '<7I')))
                emit('move', *('%08x' % v for v in oracle.read(oracle.movement, '<3I')))
            emit('end')


def prepare(args):
    oracle = ManagerOracle(args.exe)
    text = (args.content / 'data' / 'animgrp.dat').read_bytes().decode('latin1')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *values: output.write(' '.join(map(str, values)) + '\n')
        emit('animgrp', text.encode('latin1').hex())
        oracle.load(0x5bc910, text, 0)
        count, = oracle.read(NUM_DEFINITIONS, '<I')
        definitions = [oracle.definition(i) for i in range(count)]
        real = set()
        for group, anim in PAIRS:
            _, block, _, names, descriptors = definitions[group]
            offset, = oracle.read(descriptors, '<i')
            real.add((block.lower(), names[anim - offset].upper()))
        real.update((block, clip.upper()) for block, clip in NAMED)
        bones = skin(oracle, args.content, emit)
        oracle.clump(bones, 8, True)
        block_files = setup_blocks(oracle, args.content, definitions, real, emit)
        groups = oracle.alloc(0x14 * count)
        for i in range(count):
            oracle.write(groups + 0x14 * i, '<IIIIi', 0, 0, 0, 0, -1)
        oracle.write(GROUPS, '<I', groups)
        oracle.call(0x4d3cc0)
        emit_groups(oracle, count, emit)
        run_scenarios(oracle, bones, emit)
        shifts(oracle, emit)
    data = [args.content / 'data' / 'animgrp.dat', args.content / 'peds' / 'fam1.glb'] + block_files
    identity(args.exe, data, args.output, SOURCES, args.upstream)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--upstream', type=Path)
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()

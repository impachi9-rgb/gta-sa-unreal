"""Prepare the ped animation comparison fixture from the reviewed gta_sa.exe 1.0 US.

Usage: python tools/prepare_anim_oracle.py <gta_sa.exe> <content dir> <fixture> [--upstream DIR]

Reads content/anims/ped.glb (clips) and content/peds/fam1.glb (inverse bind matrices) from
the player's own conversion, runs CAnimBlendHierarchy::Uncompress, RwMatrixInvert and
RpAnimBlendClumpUpdateAnimations in Unicorn and writes inputs plus results. The fixture is
derived data and stays in the build directory.
"""
import argparse
import math
from pathlib import Path
import random

from anim_oracle import (AnimOracle, PED_BONES, accessor, f32, from_bits, hexf, package_clip, read_clip,
                         read_glb)
from surfaces_handling_oracle import identity

CLIPS = ['WALK_player', 'run_player', 'IDLE_stance', 'WALK_civi', 'sprint_civi', 'CAR_LjackedLHS', 'run_left']
SOURCES = {
    'Animation/AnimBlendNode.cpp': '99881cea9d205e11dc0064b708828f808d168d7276741f35266f7c9d43e232b4',
    'Animation/AnimBlendNode.h': '198c97c1a12debdb6008ec9e43e3f5b0eccf71d2c8ef8d6766bbe08664a12002',
    'Animation/AnimBlendAssociation.cpp': '1ba304eb81f40c4da0b7cb4a2c86fac6e790c90c4dbb514bd83ba6c9c1a855f8',
    'Animation/AnimBlendAssociation.h': '4a8633b0a0e90bdb100ff27fe23bddcc62cb38c638faaab5db21e92230fa5dd3',
    'Animation/AnimBlendSequence.cpp': 'c9dcc64de49a3d71aec5248c4924a0311c7c4286f031908bbee7430e7eeb110e',
    'Animation/AnimBlendSequence.h': '97e6a52ac0afefc4d92f34f2bd84db1b30e29c8fd8289a14731e9097503a6a87',
    'Animation/AnimBlendHierarchy.cpp': '7483756c760ce38da67edbf2a2f34b14b11c4e3ddb2a8c68aaa3f270759788cb',
    'Animation/AnimBlendHierarchy.h': '537176b7fde55c1a7d97c208455390da38b2a2a1ac645825a7a3827c29b81533',
    'Animation/AnimBlendClumpData.cpp': '0878c1a6d309cdd9bd98099048132d8f09764e2dcf2a5a1d98b685ac4402a1a4',
    'Animation/AnimBlendClumpData.h': '8dee29bb7fa199025c17edcc87e4daee62f0c9d0cca9cbe4b61b2ba0bf1dbe5f',
    'Animation/AnimBlendFrameData.h': '11d397bf3cc46ed6e7b0bf983ade46fd9eefcda700d3d0440d42497f0288cdb4',
    'Animation/AnimSequenceFrames.h': 'd4e1adaab0ab2317e929d8996f10537601aba80f1fc13998d2b940c99c2d38cf',
    'Plugins/RpAnimBlendPlugin/RpAnimBlend.cpp': '55f255359b0ac7fbae9b4a3104b858f1a466a8f8cfe12f82ed7d5a9da2bc3379',
    'Entity/Ped/Ped.cpp': '516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604',
}
PLAYING, LOOPED, BLEND_REMOVE, FINISH_REMOVE, PARTIAL, SYNC, EXTRACT, EXTRACT_X = (
    0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80)
DONT_ADD, IGNORE_ROOT = 0x400, 0x2000
MOVE = LOOPED | SYNC | EXTRACT


def gltf_to_rw(m):
    """RwMatrixFromGltf: rows right, up, at, pos in GTA axes."""
    return [[m[0], -m[2], m[1]], [-m[8], m[10], -m[9]], [m[4], -m[6], m[5]], [m[12], -m[14], m[13]]]


def transform_point(p, rows):
    r, u, a, pos = rows
    return [f32(f32(f32(f32(p[0] * r[i]) + f32(p[1] * u[i])) + f32(p[2] * a[i])) + pos[i]) for i in range(3)]


def skin(oracle, content, emit):
    document, binary = read_glb(content / 'peds' / 'fam1.glb')
    joints = document['skins'][0]['joints']
    matrices = accessor(document, binary, document['skins'][0]['inverseBindMatrices'])
    by_bone = {}
    for index, node_index in enumerate(joints):
        gtasa = (document['nodes'][node_index].get('extras') or {}).get('gtasa', {})
        flags = gtasa.get('inverseBindWords', [0, 0, 0, 0])[0]
        by_bone[gtasa['boneId']] = (matrices[index], flags)
    order = [bone for bone, _ in PED_BONES]
    rows = []
    for i, (bone, parent_bone) in enumerate(PED_BONES):
        matrix, flags = by_bone[bone]
        parent = order.index(parent_bone) if parent_bone >= 0 else -1
        emit('bone', bone, parent, flags, *map(hexf, matrix))
        rows.append((gltf_to_rw(matrix), flags))
    positions = [[0.0, 0.0, 0.0]]
    for i in range(1, len(PED_BONES)):
        inverse, _ = oracle.matrix_invert(*rows[i])
        parent = order.index(PED_BONES[i][1])
        positions.append(transform_point(inverse[3], rows[parent][0]))
    for i, position in enumerate(positions):
        emit('bonepos', i, *map(hexf, position))
    # RwMatrixInvert on the skin's matrices, as orthonormal, as identity and on random ones.
    rng = random.Random(0x494e5652)
    cases = [(r, flags) for r, flags in rows] + [(r, 3) for r, _ in rows] + [(rows[3][0], 0x20000)]
    for _ in range(64):
        cases.append(([[f32(rng.uniform(-2, 2)) for _ in range(3)] for _ in range(4)], rng.choice([0, 1, 2])))
    for matrix, flags in cases:
        inverse, out_flags = oracle.matrix_invert(matrix, flags)
        emit('inv', flags, *(hexf(v) for row in matrix for v in row), out_flags,
             *(hexf(v) for row in inverse for v in row))
    return [(bone, position) for (bone, _), position in zip(PED_BONES, positions)]


def emit_clip(index, clip, emit):
    emit('clip', index, clip['name'], int(clip['compressed']), len(clip['tracks']))
    for track in clip['tracks']:
        rotation, translation = track['r'], track['t']
        emit('track', track['boneId'], track['bone'].encode().hex() or '-', *map(hexf, track['rest']),
             hexf(rotation['start'] if rotation else 0.0), hexf(translation['start'] if translation else 0.0),
             int(bool(rotation and rotation['step'])), int(bool(translation and translation['step'])))
        for kind, channel, width in (('r', rotation, 4), ('t', translation, 3)):
            if not channel:
                continue
            for time, value in zip(channel['times'], channel['values']):
                emit(kind + 'k', hexf(time), *map(hexf, value[:width]))
            for i, seconds in channel['storedTimes']:
                emit(kind + 'st', i, hexf(seconds))
            for i, value in channel['storedValues']:
                emit(kind + 'sv', i, *map(hexf, value))


def emit_hierarchy(oracle, index, hier, emit):
    total, sequences = oracle.read_hierarchy(hier)
    emit('hier', index, '%08x' % total, len(sequences))
    for bone, translation, keys in sequences:
        emit('seq', bone, int(translation), len(keys))
        for key in keys:
            emit('key', *('%08x' % v for v in key))


def steps_for(rng, count):
    out = []
    for n in range(count):
        choice = rng.random()
        out.append(0.02 if choice < 0.3 else 0.0 if choice < 0.35 else f32(rng.uniform(0.001, 0.06)))
    return out


def scenarios(on_key):
    """(name, extract movement, root flags, other frame flags, actions)."""
    rng = random.Random(0x414e494d)
    out = []

    def run(count, on_screen=lambda n: True):
        return [('step', s, on_screen(n)) for n, s in enumerate(steps_for(rng, count))]
    out.append(('walk', True, 8, {}, [('add', 0, MOVE, 0.0, 1.0, 0.0, 1.0)] + run(260)))
    out.append(('run', True, 8, {}, [('add', 1, MOVE | EXTRACT_X, 0.3, 1.0, 0.0, 1.0)] + run(200)))
    out.append(('idle', True, 8, {}, [('add', 2, LOOPED, 5.0, 1.0, 0.0, 1.3)] + run(200)))
    out.append(('walk_to_run', True, 8, {}, [('add', 0, MOVE | BLEND_REMOVE, 0.4, 1.0, -2.0, 1.0),
                                              ('add', 1, MOVE, 0.0, 0.0, 2.0, 1.0)] + run(150)))
    out.append(('partial', True, 8, {}, [('add', 2, LOOPED, 0.0, 1.0, 0.0, 1.0),
                                          ('add', 3, LOOPED | PARTIAL, 0.25, 0.5, 0.3, 0.8),
                                          ('add', 4, LOOPED | PARTIAL | DONT_ADD, 0.1, 0.25, 0.0, 1.0)] + run(160)))
    out.append(('offscreen', True, 8, {}, [('add', 3, MOVE, 0.0, 1.0, 0.0, 1.0),
                                            ('add', 4, MOVE, 0.0, 0.4, 0.0, 1.0)]
                + run(220, lambda n: (n // 7) % 3 != 1)))
    out.append(('walk_3d', True, 8 | 0x10, {}, [('add', 0, MOVE | EXTRACT_X, 0.0, 1.0, 0.0, 1.0),
                                                ('add', 4, MOVE, 0.2, 0.5, -0.4, 1.0)] + run(160)))
    out.append(('finish', True, 8, {}, [('add', 2, LOOPED, 0.0, 1.0, 0.0, 1.0),
                                         ('add', 5, FINISH_REMOVE, 0.0, 1.0, 0.0, 1.0)] + run(220)))
    out.append(('ignore', True, 8, {6: 2, 10: 4, 24: 6}, [('add', 0, MOVE | IGNORE_ROOT, 0.7, 1.0, 0.0, 1.0),
                                                          ('add', 1, MOVE, 0.0, 0.6, 0.0, 1.0)] + run(120)))
    out.append(('no_ped', False, 8, {}, [('add', 1, MOVE, 0.0, 1.0, 0.0, 1.0),
                                          ('add', 2, LOOPED, 1.0, 0.5, 0.5, 1.0)] + run(120)))
    out.append(('wrap_start', True, 8, {}, [('add', 0, MOVE, 7.3, 1.0, 0.0, 2.0),
                                             ('add', 5, 0, 99.0, 0.7, 0.0, 1.0)] + run(80)))
    # A synchronised and a free-running clip loop on different frames.
    out.append(('mixed_loops', True, 8, {}, [('add', 0, MOVE, 0.0, 0.5, 0.0, 1.0),
                                              ('add', 1, LOOPED | EXTRACT | EXTRACT_X, 0.1, 0.5, 0.0, 1.1)] + run(300)))
    # run_left's root keys sit in the other hemisphere of WALK_player's.
    out.append(('opposite_2d', True, 8, {}, [('add', 0, MOVE, 0.0, 0.6, 0.0, 1.0),
                                              ('add', 6, MOVE | EXTRACT_X, 0.0, 0.4, 0.0, 1.0)] + run(100)))
    out.append(('opposite_3d', True, 8 | 0x10, {}, [('add', 0, MOVE, 0.0, 0.6, 0.0, 1.0),
                                                     ('add', 6, MOVE | EXTRACT_X, 0.0, 0.4, 0.0, 1.0)] + run(100)))
    # Start times exactly on a key, then off-screen frames that re-find keys from the time.
    out.append(('synthetic', True, 8, {}, [('add', 7, MOVE, 0.0, 0.5, 0.0, 1.0),
                                            ('add', 8, MOVE, 0.2, 0.5, 0.0, 1.0)] + run(150)))
    out.append(('on_key', True, 8, {}, [('add', 0, MOVE, on_key[0], 1.0, 0.0, 1.0),
                                         ('add', 2, LOOPED, on_key[1], 0.5, 0.0, 1.0)]
                + run(120, lambda n: n % 5 != 2)))
    return out


def synthetic(document, binary, name):
    """Clips the converted library does not hold: stored keys in the other hemisphere, a
    repeated stored time (a zero delta), and a clip kept in floats."""
    if name == 'SYN_flips':
        clip = read_clip(document, binary, 'WALK_player')
        rotation = clip['tracks'][1]['r']
        for i in (2, 5, 6):
            rotation['storedValues'].append((i, [-v for v in rotation['values'][i]]))
        rotation['storedValues'].sort()
        rotation['storedTimes'].append((4, f32(rotation['times'][3] + rotation['start'])))
    else:
        clip = read_clip(document, binary, 'run_player')
        clip['compressed'] = False
        # The pelvis turns three quarters about the vertical and starts 0.1 s into the clip,
        # so the loop interpolates from its last key to its first across more than a
        # quarter turn (CQuaternion::Slerp's far branch).
        rotation = clip['tracks'][1]['r']
        rotation['start'] = f32(0.1)
        count = len(rotation['times'])
        for k in range(count):
            angle = 1.5 * math.pi * k / (count - 1)
            rotation['values'][k] = [0.0, f32(math.sin(angle / 2)), 0.0, f32(math.cos(angle / 2))]
    clip['name'] = name
    return clip


def prepare(args):
    oracle = AnimOracle(args.exe)
    document, binary = read_glb(args.content / 'anims' / 'ped.glb')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *values: output.write(' '.join(map(str, values)) + '\n')
        bones = skin(oracle, args.content, emit)
        for bone in [b for b, _ in PED_BONES] + [-1, 9, 100, 5001]:
            emit('bonename', bone, (oracle.bone_name(bone) or '').encode().hex() or '-')
        hierarchies = []
        for index, name in enumerate(CLIPS + ['SYN_flips', 'SYN_floats']):
            clip = synthetic(document, binary, name) if name.startswith('SYN_') else read_clip(document, binary, name)
            emit_clip(index, clip, emit)
            sequences, compressed = package_clip(clip)
            hier = oracle.hierarchy(sequences, compressed)
            emit_hierarchy(oracle, index, hier, emit)
            hierarchies.append(hier)
        on_key = []
        for clip in (0, 2):
            _, sequences = oracle.read_hierarchy(hierarchies[clip])
            on_key.append(from_bits(sequences[1][2][1][4]))  # delta time of key 1 of bone 1
        for name, extract, root_flags, frame_flags, actions in scenarios(on_key):
            emit('scenario', name, int(extract), root_flags, len(frame_flags),
                 *(f'{i}:{v}' for i, v in sorted(frame_flags.items())))
            oracle.clump(bones, root_flags, extract)
            for i, flags in frame_flags.items():
                oracle.write(oracle.frames + 0x18 * i, '<B', flags)
            ordinals = {}
            for action in actions:
                if action[0] == 'add':
                    _, clip, flags, start, blend, delta, speed = action
                    association = oracle.add(hierarchies[clip], flags, start, blend)
                    oracle.write(association + 0x1c, '<f', delta)
                    oracle.write(association + 0x24, '<f', speed)
                    ordinals[association] = len(ordinals)
                    emit('add', clip, flags, hexf(start), hexf(blend), hexf(delta), hexf(speed))
                else:
                    _, step, on_screen = action
                    oracle.update(step, on_screen)
                    emit('step', hexf(step), int(on_screen))
                    for i in range(oracle.count):
                        emit('frame', i, *('%08x' % v for v in oracle.read(oracle.interp + 28 * i, '<7I')))
                    emit('move', *('%08x' % v for v in oracle.read(oracle.movement, '<3I')))
                    emit('rootflags', oracle.read(oracle.frames, '<B')[0])
                    for association in oracle.associations():
                        current, speed_now, step_now = oracle.read(association + 0x20, '<3I')
                        blend_now, delta_now = oracle.read(association + 0x18, '<2I')
                        flags_now, = oracle.read(association + 0x2e, '<H')
                        emit('assoc', ordinals[association], '%08x' % current, '%08x' % blend_now,
                             '%08x' % delta_now, flags_now, '%08x' % step_now)
                    emit('end')
    identity(args.exe, [args.content / 'anims' / 'ped.glb', args.content / 'peds' / 'fam1.glb'],
             args.output, SOURCES, args.upstream)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('content', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--upstream', type=Path)
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()

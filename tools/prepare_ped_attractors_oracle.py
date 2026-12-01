"""Run the ped attractor population of gta_sa.exe 1.0 US over generated cases (bug 290).

Three parts, each the exe's own instructions:
- 'G': CPopulation::GeneratePedsAtAttractors (0x615970) with CEntity::GetRandom2dEffect
  (0x533410), CGeneral::GetRandomNumberInRange (0x407180), the matrix transform (0x59C890) and
  CPopulation::PedMICanBeCreatedAtThisAttractor (0x6110E0) native. Substituted and logged:
  CWorld::FindObjectsInRange ('F'), CBaseModelInfo::Get2dEffect (the case's effects),
  CPedAttractorManager::HasEmptySlot ('E'), CCamera::IsSphereVisible ('V'),
  CStreaming::GetDefaultCopModel, ChooseCivilianOccupation ('O') and AddPedAtAttractor ('A').
- 'B': CPopulation::AddPedAtAttractor (0x614210) with the ped pool scan and
  CPedAttractorPedPlacer::PlacePedAtEffect (0x5EA390) native. Substituted and logged:
  HasQueueTailArrivedAtSlot ('Q'), AddPed ('D'), SetPedDecisionMakerType ('K'),
  CPedPlacement::FindZCoorForPed ('Z'); the task and event calls return at once.
- 'P': PedMICanBeCreatedAtThisAttractor (0x6110E0) over models, ped types and script names.
The CRT's __stricmp (0x8229B6) reaches the Windows locale through an import; it is answered as
in the "C" locale the game runs in (ASCII letters folded to lower case).

tests/ped_attractors_comparison.cpp replays the cases on the port and compares every event,
argument, result and the rand() state bit for bit. Fixture rows: a case line, its events, then
'R' (result and next rand state, or the placed ped).
"""
import argparse
import math
from pathlib import Path
import random
import struct

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX, UC_X86_REG_ECX
from surfaces_handling_oracle import Oracle, bits, f32, identity

SOURCES = {}

REGION = 0x4000000
ENTITIES = 0x4000000       # CEntity stand-ins, 0x200 bytes each
MATRICES = 0x4040000       # their CMatrix (0x48 bytes), 0x50 apart
EFFECTS = 0x4060000        # C2dEffect arrays per entity model, 0x400 per model
MODELS = 0x4080000         # CBaseModelInfo stand-ins, 0x40 each
MANAGER = 0x4090000
PED = 0x40a0000            # the CPed AddPed returns
PED_MATRIX = 0x40a1000
INTELLIGENCE = 0x40a2000
POOL = 0x40b0000           # CPool<CPed>: objects, flags, size
POOL_OBJECTS = 0x40c0000
POOL_FLAGS = 0x40bf000
STRINGS = 0x40f0000
CAMERA = 0xb6f028

# address: bytes the callee pops (0 for cdecl)
G_HOOKS = {0x821b1e: 0, 0x8229b6: 0, 0x564a20: 0, 0x4c4c70: 4, 0x5ee190: 0, 0x5ebb00: 8, 0x420d40: 8,
           0x407c00: 0, 0x612f90: 0, 0x614210: 0}
B_HOOKS = {0x5ee190: 0, 0x5ebba0: 8, 0x612710: 0, 0x5e47e0: 4, 0x600b50: 4, 0x673d00: 0,
           0x681af0: 0xc, 0x616920: 0, 0x4af350: 0xc, 0x4ab420: 8, 0x601bb0: 0, 0x608260: 0,
           0x4af400: 0}
SCRIPTS = ['', 'COPSIT', 'copsit', 'COPLOOK', 'BROWSE', 'DANCER', 'BARGUY', 'PEDROUL', 'PEDCARD',
           'PEDSLOT', 'STRIPW', 'STRIPM', 'Stripm', 'SEATS', 'PEDATM', 'BARGUYS', 'COPSI', 'CHAT']


def script_bytes(name):
    return (name.encode('ascii') + bytes(8))[:8]


class AttractorOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)
        self.uc.mem_map(REGION, 0x100000)
        self.seed = 1
        self.events = []
        self.case = {}
        self.mode = 'G'
        self.hooks = {}
        for address in set(G_HOOKS) | set(B_HOOKS):
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)

    def rand(self):
        self.seed = (self.seed * 214013 + 2531011) & 0xffffffff
        return (self.seed >> 16) & 32767

    def host(self, uc, address, size, user):
        table = G_HOOKS if self.mode == 'G' else B_HOOKS
        if address in (0x821b1e, 0x8229b6):
            table = G_HOOKS
        if address not in table:
            return  # native in this part
        c = self.case
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4 * n, '<I')[0]
        this = uc.reg_read(UC_X86_REG_ECX)
        result = 0
        if address == 0x821b1e:
            result = self.rand()
        elif address == 0x8229b6:
            fold = lambda b: bytes(x + 32 if 65 <= x <= 90 else x for x in b)
            a = fold(bytes(self.uc.mem_read(arg(0), 64)).split(b'\0')[0])
            b = fold(bytes(self.uc.mem_read(arg(1), 64)).split(b'\0')[0])
            result = 0 if a == b else (-1 if a < b else 1)
        elif address == 0x564a20:
            centre = self.read(arg(0), '<3I')
            self.events.append(('F', *centre, arg(1), arg(2) & 255, arg(4) & 0xffff,
                                *[arg(n) & 255 for n in range(6, 11)]))
            self.write(arg(3), '<h', len(c['entities']))
            for i in range(len(c['entities'])):
                self.write(arg(5) + 4 * i, '<I', ENTITIES + 0x200 * i)
        elif address == 0x4c4c70:
            model = (this - MODELS) // 0x40
            result = EFFECTS + 0x400 * model + 0x40 * arg(0)
        elif address == 0x5ee190:
            result = MANAGER
        elif address == 0x5ebb00:
            fx, entity = arg(0), arg(1)
            e = (entity - ENTITIES) // 0x200
            k = (fx - (EFFECTS + 0x400 * e)) // 0x40
            self.events.append(('E', e, k))
            result = c['entities'][e]['empty'][k]
        elif address == 0x420d40:
            point = self.read(arg(0), '<3I')
            self.events.append(('V', *point, arg(1)))
            result = c['visible'][c['visible_index'] % len(c['visible'])]
            c['visible_index'] += 1
        elif address == 0x407c00:
            result = c['cop_model']
        elif address == 0x612f90:
            script = bytes(self.uc.mem_read(arg(8), 8)).split(b'\0')[0].decode('ascii')
            self.events.append(('O', *[arg(n) for n in range(8)], script or '-'))
            result = c['occupations'][c['occupation_index'] % len(c['occupations'])]
            c['occupation_index'] += 1
        elif address == 0x614210:
            fx, entity = arg(1), arg(5)
            e = (entity - ENTITIES) // 0x200
            k = (fx - (EFFECTS + 0x400 * e)) // 0x40
            self.events.append(('A', arg(0), e, k, arg(2), arg(3), arg(4), arg(6)))
            result = c['adds'][c['add_index'] % len(c['adds'])]
            c['add_index'] += 1
        elif address == 0x5ebba0:
            self.events.append(('Q',))
            result = c['queue']
        elif address == 0x612710:
            self.events.append(('D', arg(0), arg(1), *self.read(arg(2), '<3I'), arg(3) & 255))
            result = PED if c['add_ok'] else 0
        elif address == 0x600b50:
            self.events.append(('K', arg(0)))
        elif address == 0x616920:
            point = self.read(arg(0), '<3I')
            self.events.append(('Z', *point))
            if c['ground_found']:
                self.write(arg(0) + 8, '<I', c['ground'])
            result = c['ground_found']
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, int(result) & 0xffffffff)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + table[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def write_effect(self, address, fx):
        self.write(address, '<3I', *fx['pos'])
        self.write(address + 0xc, '<B', fx['effect_type'])
        self.write(address + 0x10, '<9I', *fx['queue'], *fx['use'], *fx['forward'])
        self.write(address + 0x34, '<bBBB', fx['type'], fx['prob'], fx['f36'], fx['flags'])
        self.uc.mem_write(address + 0x38, script_bytes(fx['script']))

    def write_entity(self, i, e):
        address = ENTITIES + 0x200 * i
        self.uc.mem_write(address, bytes(0x200))
        matrix = MATRICES + 0x50 * i
        self.uc.mem_write(matrix, bytes(0x48))
        m = e['matrix']
        self.write(matrix, '<3I', *m[0:3])
        self.write(matrix + 0x10, '<3I', *m[3:6])
        self.write(matrix + 0x20, '<3I', *m[6:9])
        self.write(matrix + 0x30, '<3I', *m[9:12])
        self.write(address + 0x14, '<I', matrix)
        self.write(address + 0x18, '<I', 0x1000 if e['rw'] else 0)
        self.write(address + 0x22, "<h", 1000 + i)
        self.write(address + 0x2f, '<B', e['area'])
        self.write(address + 0x36, '<B', 4 if e['object'] else 1)
        self.write(address + 0x143, '<B', e['enable'])
        model = MODELS + 0x40 * i
        self.write(0xa9b0c8 + 4 * (1000 + i), "<I", model)
        self.uc.mem_write(model, bytes(0x40))
        self.write(model + 0xd, '<B', len(e['effects']))
        for k, fx in enumerate(e['effects']):
            self.write_effect(EFFECTS + 0x400 * i + 0x40 * k, fx)


def rand_matrix(rng):
    yaw = rng.uniform(-math.pi, math.pi)
    tilt = rng.choice([0.0, 0.0, 0.0, rng.uniform(-0.3, 0.3)])
    cy, sy, ct, st = math.cos(yaw), math.sin(yaw), math.cos(tilt), math.sin(tilt)
    right = [cy, sy, 0.0]
    forward = [-sy * ct, cy * ct, st]
    up = [sy * st, -cy * st, ct]
    return [f32(v) for v in right + forward + up]


def rand_effect(rng, centre_hint):
    effect_type = 3 if rng.random() < 0.85 else rng.choice([0, 1, 9])
    vec = lambda: [bits(rng.uniform(-1, 1)), bits(rng.uniform(-1, 1)), bits(rng.choice([0.0, rng.uniform(-0.2, 0.2)]))]
    return {'pos': [bits(rng.uniform(-6, 6)), bits(rng.uniform(-6, 6)), bits(rng.uniform(-1, 3))],
            'effect_type': effect_type, 'queue': vec(), 'use': vec(), 'forward': vec(),
            'type': rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 3, 5, -1, 11]),
            'prob': rng.randrange(256), 'f36': rng.randrange(4),
            'flags': rng.choice([0, 0, 0, 1, 2, 3]), 'script': rng.choice(SCRIPTS)}


def generate_g(rng):
    centre = [rng.uniform(-2900, 2900), rng.uniform(-2900, 2900), rng.uniform(0, 40)]
    entities = []
    for i in range(rng.choice([0, 1, 2, 4, 8, 12, 20])):
        angle, distance = rng.uniform(0, 6.283), rng.choice([rng.uniform(0, 70), rng.uniform(5, 30), 45.0])
        m = rand_matrix(rng)
        position = [centre[0] + distance * math.cos(angle), centre[1] + distance * math.sin(angle),
                    centre[2] + rng.uniform(-6, 6)]
        effects = [rand_effect(rng, centre) for _ in range(rng.choice([0, 1, 1, 2, 3, 5]))]
        entities.append({
            'matrix': [bits(v) for v in m] + [bits(v) for v in position],
            'rw': int(rng.random() < 0.9), 'area': rng.choice([0, 0, 0, 0, 1, 3]),
            'object': int(rng.random() < 0.4), 'enable': rng.choice([0, 0, 1, 2, 3]),
            'effects': effects,
            'empty': [int(rng.random() < 0.85) for _ in effects],
        })
    near, far = rng.choice([(42.5, 50.5), (10.0, 50.5), (30.0, 45.0), (5.0, 60.0)])
    off_near, off_far = rng.choice([(15.0, 25.0), (10.0, 50.5), (2.0, 40.0)])
    return {
        'seed': rng.getrandbits(32),
        'centre': [bits(v) for v in centre],
        'dist': [bits(near), bits(far), bits(off_near), bits(off_far)],
        'decision': rng.choice([-1, -1, -1, 7, 2]),
        'num': rng.choice([1, 1, 1, 2, 3, 0, -1]),
        'area': rng.choice([0, 0, 0, 1, 3]),
        'hour': rng.choice([0, 8, 9, 12, 19, 20, 23]),
        'police': int(rng.random() < 0.15),
        'cop_model': rng.choice([280, 281, 284, 12, 0]),
        'cop_type': rng.choice([6, 6, 4]),
        'entities': entities,
        'visible': [int(rng.random() < 0.5) for _ in range(rng.choice([1, 3, 7]))],
        'occupations': [rng.choice([-1, 0, 7, 9, 20, 105, 7, 230]) for _ in range(rng.choice([1, 3, 5]))],
        'adds': [int(rng.random() < 0.5) for _ in range(rng.choice([1, 3, 5]))],
    }


def run_g(o, c):
    o.mode = 'G'
    o.case = c
    c['visible_index'] = c['occupation_index'] = c['add_index'] = 0
    o.events = []
    o.seed = c['seed']
    for i, e in enumerate(c['entities']):
        o.write_entity(i, e)
    # The cop model's CPedModelInfo (+0x28 ped type) for PedMICanBeCreatedAtThisAttractor.
    cop_info = MODELS + 0x40 * 60
    o.uc.mem_write(cop_info, bytes(0x40))
    o.write(cop_info + 0x28, '<i', c['cop_type'])
    o.write(0xa9b0c8 + 4 * c['cop_model'], '<I', cop_info)
    o.write(0xb72914, '<I', c['area'])
    o.write(0xb70153, '<B', c['hour'])
    o.write(0xc0fcb6, '<B', c['police'])
    result = o.call(0x615970, *c['centre'], *c['dist'], c['decision'] & 0xffffffff, c['num'] & 0xffffffff)
    o.write(0xa9b0c8 + 4 * c['cop_model'], '<I', 0)
    return result, o.seed


def generate_b(rng):
    fx = rand_effect(rng, None)
    fx['effect_type'] = 3
    m = rand_matrix(rng)
    position = [rng.uniform(-2900, 2900), rng.uniform(-2900, 2900), rng.uniform(0, 40)]
    effect_world = [position[0] + rng.uniform(-5, 5), position[1] + rng.uniform(-5, 5), position[2]]
    peds = []
    for _ in range(rng.choice([0, 0, 1, 2, 3, 6])):
        r = rng.choice([0.0, 0.34, 0.35, 0.3499, 0.3501, 0.36, 1.0, 3.0, 5.0, 8.0, 12.0, 20.0, 30.0])
        a = rng.uniform(0, 6.283)
        peds.append((int(rng.random() < 0.85), [effect_world[0] + r * math.cos(a), effect_world[1] + r * math.sin(a),
                                                 effect_world[2] + rng.uniform(-3, 3)]))
    if rng.random() < 0.1:
        # A ped at the 0.35 m limit, the sums exact in floats: 0x3DFAE148 (the float nearest 0.1225)
        # or 0x3DFAE147, the exe's limit (0x86D26C) itself.
        (x, y), (dx, dy) = rng.choice([((1000.0, 2000.0), (0.048095703125, 0.3466796875)),
                                       ((100.0, 100.0), (0.00930023193359375, 0.34987640380859375))])
        effect_world = [x, y, effect_world[2]]
        peds = [(1, [x + rng.choice([-1, 1]) * dx, y + rng.choice([-1, 1]) * dy, effect_world[2]])]
    return {
        'effect': fx, 'matrix': [bits(v) for v in m] + [bits(v) for v in position],
        'at': [bits(v) for v in effect_world], 'model': rng.choice([9, 20, 105, 230]),
        'ped_type': rng.choice([4, 5, 6, 7]), 'decision': rng.choice([-1, 7, 1, 2]),
        'peds': [(used, [bits(v) for v in p]) for used, p in peds],
        'queue': int(rng.random() < 0.85), 'add_ok': int(rng.random() < 0.9),
        'ground_found': int(rng.random() < 0.8), 'ground': bits(effect_world[2] + rng.uniform(-1, 1)),
    }


def run_b(o, c):
    o.mode = 'B'
    o.case = c
    o.events = []
    o.write_entity(0, {'matrix': c['matrix'], 'rw': 1, 'area': 0, 'object': 0, 'enable': 0,
                       'effects': [c['effect']]})
    model_info = MODELS + 0x40 * 61
    o.uc.mem_write(model_info, bytes(0x40))
    o.write(model_info + 0x28, '<i', c['ped_type'])
    o.write(0xa9b0c8 + 4 * c['model'], '<I', model_info)
    # CPools::ms_pPedPool: the slots' flags (bit 7: free) and CPed + 0x14 matrix / + 4 placement.
    o.write(0xb74490, '<I', POOL)
    o.write(POOL, '<3I', POOL_OBJECTS, POOL_FLAGS, max(len(c['peds']), 1) if c['peds'] else 0)
    for i, (used, p) in enumerate(c['peds']):
        o.write(POOL_FLAGS + i, '<B', 0x01 if used else 0x80)
        ped = POOL_OBJECTS + 0x7c4 * i
        o.uc.mem_write(ped, bytes(0x20))
        if i % 2:
            o.write(ped + 0x14, '<I', MATRICES + 0x50 * 10 + 0x50 * i)
            o.write(MATRICES + 0x50 * 10 + 0x50 * i + 0x30, '<3I', *p)
        else:
            o.write(ped + 4, '<3I', *p)
    o.uc.mem_write(PED, bytes(0x800))
    o.uc.mem_write(PED_MATRIX, bytes(0x48))
    o.write(PED + 0x14, '<I', PED_MATRIX)
    o.write(PED + 0x47c, '<I', INTELLIGENCE)
    result = o.call(0x614210, c['model'], EFFECTS, *c['at'], ENTITIES, c['decision'] & 0xffffffff) & 255
    placed = o.read(PED_MATRIX + 0x30, '<3I') + o.read(PED + 0x558, '<2I')
    o.write(0xa9b0c8 + 4 * c['model'], '<I', 0)
    return result, placed


def run_p(o, model, ped_type, script):
    info = MODELS + 0x40 * 62
    o.uc.mem_write(info, bytes(0x40))
    o.write(info + 0x28, '<i', ped_type)
    o.write(0xa9b0c8 + 4 * model, '<I', info)
    o.uc.mem_write(STRINGS, script.encode('ascii') + b'\0')
    result = o.call(0x6110e0, model, STRINGS) & 255
    o.write(0xa9b0c8 + 4 * model, '<I', 0)
    return result


def fx_fields(fx):
    return [*fx['pos'], fx['effect_type'], *fx['queue'], *fx['use'], *fx['forward'], fx['type'], fx['prob'],
            fx['f36'], fx['flags'], script_bytes(fx['script']).hex()]


def prepare(args):
    o = AttractorOracle(args.exe)
    rng = random.Random(0x50415454)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str, v)) + '\n')
        for _ in range(args.cases):
            c = generate_g(rng)
            result, after = run_g(o, c)
            emit('G', c['seed'], *c['centre'], *c['dist'], c['decision'], c['num'], c['area'], c['hour'],
                 c['police'], c['cop_model'], c['cop_type'], len(c['visible']), *c['visible'],
                 len(c['occupations']), *c['occupations'], len(c['adds']), *c['adds'], len(c['entities']))
            for e in c['entities']:
                emit('e', *e['matrix'], e['rw'], e['area'], e['object'], e['enable'], len(e['effects']))
                for fx, empty in zip(e['effects'], e['empty']):
                    emit('x', *fx_fields(fx), empty)
            for event in o.events:
                emit(*event)
            emit('R', result & 0xffffffff, after)
        for _ in range(args.cases):
            c = generate_b(rng)
            result, placed = run_b(o, c)
            emit('B', *c['matrix'], *c['at'], c['model'], c['ped_type'], c['decision'], c['queue'], c['add_ok'],
                 c['ground_found'], c['ground'], len(c['peds']), *[v for used, p in c['peds'] for v in (used, *p)])
            emit('x', *fx_fields(c['effect']), 1)
            for event in o.events:
                emit(*event)
            emit('R', result, *placed)
        models = [0x0C, 0x14, 0x1B, 0x23, 0x57, 0xF4, 0x100, 0x101, 0xEF, 0xDA, 7, 9, 20, 105, 230, 280]
        for model in models:
            for ped_type in (4, 5, 6, 7):
                for script in SCRIPTS:
                    emit('P', model, ped_type, script_bytes(script).hex(), run_p(o, model, ped_type, script))
    identity(args.exe, [], args.output, SOURCES, None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=4000)
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()

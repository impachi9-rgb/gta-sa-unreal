"""Run CPopulation::AddToPopulation (0x614720) of gta_sa.exe 1.0 US over generated cases.

The function's own instructions run unmodified. The parts of the game it asks are substituted
and logged: FindNewPedType, ChooseCivilianCoupleOccupations, GeneratePedCreationCoors,
TakeWidthIntoAccountForCoors, IsSphereVisible, IsPositionClearForPed, FindGroundZFor3DCoord,
IsSkateable, AddPed, PlaceGangMembers and the brain scripts. PedCreationDistMultiplier, the
budget, the node densities, IsSunbather, CCullZones::FewerPeds and the dealer distance run
natively. tests/add_to_population_comparison.cpp gives the port the same answers and compares
the decisions, the arguments of each call and the rand() state bit for bit.

Fixture rows: 'C' the case, then the events of the exe ('N' FindNewPedType, 'P' couple,
'G' coors, 'W' TakeWidth, 'V' IsSphereVisible, 'L' IsPositionClearForPed, 'Z' ground,
'K' IsSkateable, 'A' AddPed, 'M' PlaceGangMembers), then 'R' the return value and the next rand().
"""
import argparse
import math
from pathlib import Path
import random
import struct

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX
from population_oracle import PopulationOracle, SOURCES
from surfaces_handling_oracle import bits, f32, identity

STUB = 0x3000200      # FLD dword [STUB_VALUE]; RET: a float returned in ST0
STUB_VALUE = 0x3000300
NODES = 0x4040000     # path nodes of areas 0 and 1 (0x1C bytes each)
MODELS = 0x4050000    # CPedModelInfo stand-ins (CBaseModelInfo + 0x1C, 0x28, 0x2C)
PED = 0x4060000       # the CPed AddPed returns
VEHICLE = 0x4070000   # the player's vehicle (m_vecMoveSpeed at +0x44)
MODEL_IDS = list(range(10, 22))

# cdecl: popped by the caller; thiscall / stdcall: the bytes the callee pops.
HOOKS = {0x60fbd0: 0, 0x613180: 0, 0x44e790: 0x30, 0x44da30: 0x14, 0x420d40: 8,
         0x616860: 0, 0x5696c0: 0, 0x6114c0: 0, 0x612710: 0, 0x6117d0: 0,
         0x46ff20: 0xc, 0x732b00: 0, 0x56e0d0: 0, 0x4439c0: 0}


class AddOracle(PopulationOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_write(STUB, b'\xd9\x05' + struct.pack('<I', STUB_VALUE) + b'\xc3')
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.add_host, begin=address, end=address)
        for i, area in enumerate((0, 1)):
            self.write(0x96f854 + 4*area, '<I', NODES + 0x1000*i)
        self.events = []
        self.case = {}

    def add_host(self, uc, address, size, user):
        c = self.case
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + 4*n, '<I')[0]
        result = 0
        if address == 0x60fbd0:
            self.events.append(('N', arg(2) & 255, arg(3) & 255))
            self.write(arg(0), '<i', c['type'])
            self.write(arg(1), '<i', c['model'])
            result = c['found']
        elif address == 0x613180:
            self.events.append(('P',))
            self.write(arg(0), '<i', c['couple'][0])
            self.write(arg(1), '<i', c['couple'][1])
        elif address == 0x44e790:
            self.events.append(('G', *[arg(n) for n in range(2, 6)], arg(10) & 255))
            if c['coors']:
                self.write(arg(6), '<3I', *c['position'])
                self.write(arg(7), '<HH', 0, 3)
                self.write(arg(8), '<HH', 1, 5)
                self.write(arg(9), '<I', bits(0.25))
                result = 1
        elif address == 0x44da30:
            self.events.append(('W', arg(2) & 0xffff))
        elif address == 0x420d40:
            self.events.append(('V', *self.read(arg(0), '<3I'), arg(1)))
            result = c['visible']
        elif address == 0x616860:
            self.events.append(('L', *self.read(arg(0), '<3I'), arg(1), arg(2)))
            result = c['clear']
        elif address == 0x5696c0:
            self.events.append(('Z', arg(0), arg(1), arg(2)))
            self.write(arg(3), '<B', c['ground_found'])
            self.write(STUB_VALUE, '<I', c['ground'])
            uc.reg_write(UC_X86_REG_EIP, STUB)
            return
        elif address == 0x6114c0:
            self.events.append(('K', *self.read(arg(0), '<3I')))
            result = c['skateable']
        elif address == 0x612710:
            self.events.append(('A', arg(0), arg(1), *self.read(arg(2), '<3I')))
            result = PED
        elif address == 0x6117d0:
            self.events.append(('M', arg(0), arg(1), *self.read(arg(2), '<3I'), self.rand_state()))
        elif address == 0x56e0d0:
            result = VEHICLE if c['in_vehicle'] else 0
        elif address == 0x4439c0:
            result = c['dont_create']
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, int(result))
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, ret)

    def rand_state(self):
        return self.seed

    def set_models(self, models):
        for k, (i, loaded, ped_type, stat) in enumerate(models):
            address = MODELS + 0x100*k
            self.write(0xa9b0c8 + 4*i, '<I', address)
            self.write(address + 0x1c, '<I', 0x4000 if loaded else 0)
            self.write(address + 0x28, '<ii', ped_type, stat)


def generate(rng, index):
    stats = [rng.choice([4, 11, 14, 38, 39, 40, 18]) for _ in MODEL_IDS]
    types = [rng.choice([4, 4, 5, 5, 7, 8, 12, 17, 18]) for _ in MODEL_IDS]
    models = [(i, int(rng.random() < 0.85), t, s) for i, t, s in zip(MODEL_IDS, types, stats)]
    kind = rng.randrange(12)
    if kind < 6:
        ped_type = rng.choice([4, 5])
    elif kind < 8:
        ped_type = rng.randrange(7, 17)
    elif kind < 9:
        ped_type = 6
    elif kind < 10:
        ped_type = 17
    else:
        ped_type = rng.choice([18, 19, 20])
    model = 0 if ped_type == 6 else rng.choice(MODEL_IDS)
    first, second = rng.choice(MODEL_IDS), rng.choice(MODEL_IDS + [-1])
    if rng.random() < 0.15:
        first = -1
    # The couple's second ped would need animations (CPed::GetWalkAnimSpeed): never loaded here.
    models = [(i, 0 if i == second else loaded, t, s) for i, loaded, t, s in models]
    centre = [rng.uniform(-3000, 3000), rng.uniform(-3000, 3000), rng.choice([10.0, 950.0, 951.0, 20.0])]
    ped = [centre[0] + rng.uniform(-3, 3), centre[1] + rng.uniform(-3, 3), centre[2]]
    distance = rng.choice([5.0, 30.0, 42.0, 42.5, 43.0, 47.0, 60.0, 80.0])
    angle = rng.uniform(0, 6.283)
    spot = [centre[0] + distance*math.cos(angle), centre[1] + distance*math.sin(angle),
            centre[2] + rng.uniform(-2, 2)]
    return {
        'seed': rng.getrandbits(32),
        'total': rng.choice([0, 3, 8, 14, 15, 16, 24, 25, 39]),
        'cycle': [rng.choice([0.0, 4.0, 10.0, 22.5, 30.0]) for _ in range(4)],
        'density': rng.choice([0.0, 0.5, 1.0, 1.0, 1.0, 2.0]),
        'interior': int(rng.random() < 0.1),
        'fewer': int(rng.random() < 0.3),
        'centre': [bits(v) for v in centre],
        'ped': [bits(v) for v in ped],
        'in_vehicle': int(rng.random() < 0.3),
        'speed': [bits(rng.uniform(-0.8, 0.8)), bits(rng.uniform(-0.8, 0.8))],
        'dont_create': int(rng.random() < 0.05),
        'reduced': int(rng.random() < 0.05),
        'wanted': rng.choice([0, 0, 1, 2]),
        'hour': rng.choice([3, 7, 8, 12, 19, 20, 23]),
        'found': int(rng.random() < 0.9),
        'type': ped_type, 'model': model,
        'couple': [first, second],
        'coors': int(rng.random() < 0.85),
        'position': [bits(v) for v in spot],
        'densities': [rng.choice([15, 15, 15, 12, 7, 0]), rng.choice([15, 15, 15, 9, 3])],
        'visible': int(rng.random() < 0.5),
        'clear': int(rng.random() < 0.85),
        'ground_found': int(rng.random() < 0.85),
        'ground': bits(spot[2] + rng.choice([-1.5, -0.2, 0.0, 0.3])),
        'skateable': int(rng.random() < 0.5),
        'models': models,
        'min': bits(rng.choice([10.0, 42.5, 51.0])), 'max': bits(rng.choice([50.5, 60.6, 75.75])),
        'min_off': bits(rng.choice([10.0, 15.0, 27.5])), 'max_off': bits(rng.choice([25.0, 37.5, 50.5])),
    }


def run(o, c):
    o.case = c
    o.events = []
    o.seed = c['seed']
    o.set_models(c['models'])
    o.write(0xc0ec28, '<i', c['total'])
    o.write(0xc0bc40, '<3f', *c['cycle'][:3])
    o.write(0xc0e978, '<f', c['cycle'][3])
    o.write(0x8d2530, '<f', c['density'])
    o.write(0xb72914, '<I', c['interior'])
    o.write(0xc87ab8, '<I', 0x400 if c['fewer'] else 0)
    o.write(0x4001000, '<3I', *c['centre'])
    o.write(0x4008000 + 0x14, '<I', 0)
    o.write(0x4008000 + 4, '<3I', *c['ped'])
    o.write(VEHICLE + 0x44, '<2I', *c['speed'])
    o.write(0x96917a, '<B', c['reduced'])
    o.write(0x400a000 + 0x2c, '<i', c['wanted'])
    o.write(0xb70153, '<B', c['hour'])
    o.write(NODES + 3*0x1c + 0x1a, '<B', c['densities'][0])
    o.write(NODES + 0x1000 + 5*0x1c + 0x1a, '<B', c['densities'][1])
    result = o.call(0x614720, c['min'], c['max'], c['min_off'], c['max_off']) & 255
    return result, o.rand()


def prepare(args):
    o = AddOracle(args.exe)
    rng = random.Random(0x41445450)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str, v)) + '\n')
        for index in range(args.cases):
            c = generate(rng, index)
            result, after = run(o, c)
            emit('C', c['seed'], c['total'], *[bits(v) for v in c['cycle']], bits(c['density']), c['interior'],
                 c['fewer'], *c['centre'], *c['ped'], c['in_vehicle'], *c['speed'], c['dont_create'], c['reduced'],
                 c['wanted'], c['hour'], c['found'], c['type'], c['model'], *c['couple'], c['coors'],
                 *c['position'], *c['densities'], c['visible'], c['clear'], c['ground_found'], c['ground'],
                 c['skateable'], c['min'], c['max'], c['min_off'], c['max_off'],
                 *[v for m in c['models'] for v in m])
            for event in o.events:
                emit(*event)
            emit('R', result, after)
    identity(args.exe, [], args.output, SOURCES, args.upstream)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--cases', type=int, default=6000)
    parser.add_argument('--upstream', type=Path)
    prepare(parser.parse_args())


if __name__ == '__main__':
    main()

"""Run the 1.0 US ped combat decisions in Unicorn for tests/ped_combat_comparison.cpp.

Usage: python tools/prepare_ped_combat_oracle.py <gta_sa.exe> <fixture>

What runs, unmodified, on memory laid out the way the game's objects are:

- CEventHandler::IsKillTaskAppropriate (0x4BC3E0); CWeapon::IsTypeMelee is replaced by "the
  weapon type is below 16" (the port asks the weapon table for the same thing);
- CEventHandler::ComputePersonalityResponseToDamage (0x4BF9B0) with the real
  IsKillTaskAppropriate, CPed::IsPlayer and GetRandomNumberInRange: the fixture records which
  task constructor it calls with which arguments, the CPed::Say context and the rand() count.
  DAT_00C18CEC and DAT_00C18CF0, which the game sets at start-up, are set to 60 and 1;
- CTaskSimpleFight::ChooseAttackAI (0x624A40) on the combo flags of the melee table at
  0xC170D0; FindTargetOnGround (0x61D6F0) and CPlayerPed::GetWantedLevel (0x41BE60, protected
  code in this image) answer what the case says;
- CTaskSimpleFightingControl::ProcessPed (0x62A0A0) with the real CTaskSimpleFight constructor,
  CalcMoveCommand (0x624B50), _ftol and the random ranges; the secondary task slot is a single
  pointer, GiveWeaponAtStartOfFight does nothing and ControlFight is recorded.

rand() (0x821B1E) is the CRT's generator restarted from the case's seed. Only generated oracle
data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle, bits, f32
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

CRT_RAND = 0x821B1E
TASK_NEW = 0x61A5A0
REGISTER_REFERENCE = 0x571B70
SAY = 0x5EFFE0
GET_TASK_DUCK = 0x6010A0
IS_DRIVER = 0x6D1C40
IS_TYPE_MELEE = 0x73B1C0
FIND_TARGET_ON_GROUND = 0x61D6F0
GET_WANTED_LEVEL = 0x41BE60
GIVE_WEAPON_AT_START = 0x5E8AB0
GET_TASK_SECONDARY = 0x681810
SET_TASK_SECONDARY = 0x681B60
CONTROL_FIGHT = 0x61C5E0

KILL_APPROPRIATE = 0x4BC3E0
PERSONALITY = 0x4BF9B0
CHOOSE_ATTACK_AI = 0x624A40
FIGHTING_CONTROL = 0x62A0A0

TIME_MS = 0xB7CB84
TIME_STEP = 0xB7CB5C
FLEE_SAFE_DISTANCE, FLEE_TOLERANCE = 0xC18CEC, 0xC18CF0
MELEE_TABLE = 0xC170D0
MELEE_STRIDE = 0x88

# The constructors ComputePersonalityResponseToDamage calls: what the port calls them, and the
# bytes of arguments each pops (thiscall).
CTORS = {
    0x620E30: ('kill', 0x18), 0x65C430: ('flee', 0x18), 0x65CC60: ('np927', 0x24), 0x65B930: ('np909', 0x18),
    0x68BE70: ('np1105', 8), 0x620F70: ('np1028', 4), 0x691FC0: ('duck', 0xC), 0x6346F0: ('np258', 4),
    0x4B8790: ('np261', 0), 0x4B8850: ('np262', 0), 0x492E20: ('np513', 4), 0x4B8A00: ('np729', 8),
    0x4B8920: ('np726', 4),
}
# Simple hooks: address -> bytes popped.
POPS = {REGISTER_REFERENCE: 4, SAY: 0x18, GET_TASK_DUCK: 4, IS_DRIVER: 4, IS_TYPE_MELEE: 0, FIND_TARGET_ON_GROUND: 4,
        GET_WANTED_LEVEL: 0, GIVE_WEAPON_AT_START: 0, GET_TASK_SECONDARY: 4, SET_TASK_SECONDARY: 8, CONTROL_FIGHT: 8}


def hexes(values):
    return ' '.join(f'{bits(v):08x}' for v in values)


class CombatOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.seed = 1
        self.rands = 0
        self.ctors = []
        self.said = -1
        self.duck = 0
        self.driver = 0
        self.on_ground = 0
        self.wanted = 0
        self.secondary = 0
        self.commands = []
        for address in (CRT_RAND, TASK_NEW, *POPS, *CTORS):
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
        self.write(FLEE_SAFE_DISTANCE, '<f', 60.0)
        self.write(FLEE_TOLERANCE, '<f', 1.0)

    def write(self, address, fmt, *values):
        self.uc.mem_write(address, struct.pack(fmt, *values))

    def ret(self, uc, value, pop=0):
        sp = uc.reg_read(UC_X86_REG_ESP)
        target, = struct.unpack('<I', uc.mem_read(sp, 4))
        uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
        uc.reg_write(UC_X86_REG_EIP, target)

    def arg(self, uc, index):
        sp = uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack('<I', uc.mem_read(sp + 4 + 4 * index, 4))[0]

    def hook(self, uc, address, size, _):
        this = uc.reg_read(UC_X86_REG_ECX)
        if address == CRT_RAND:
            self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
            self.rands += 1
            self.ret(uc, (self.seed >> 16) & 0x7FFF)
        elif address == TASK_NEW:
            self.ret(uc, self.alloc(bytes(max(self.arg(uc, 0), 4))))
        elif address in CTORS:
            name, pop = CTORS[address]
            args = [self.arg(uc, i) for i in range(pop // 4)]
            self.ctors.append((name, args))
            self.ret(uc, this, pop)
        elif address == SAY:
            self.said = self.arg(uc, 0)
            self.ret(uc, 0, POPS[SAY])
        elif address == GET_TASK_DUCK:
            self.ret(uc, self.duck, 4)
        elif address == IS_DRIVER:
            self.ret(uc, self.driver, 4)
        elif address == IS_TYPE_MELEE:
            weapon_type, = struct.unpack('<I', uc.mem_read(this, 4))
            self.ret(uc, 1 if weapon_type < 16 else 0)
        elif address == FIND_TARGET_ON_GROUND:
            self.ret(uc, self.on_ground, 4)
        elif address == GET_WANTED_LEVEL:
            self.ret(uc, self.wanted)
        elif address == GIVE_WEAPON_AT_START:
            self.ret(uc, 0)
        elif address == GET_TASK_SECONDARY:
            self.ret(uc, self.secondary, 4)
        elif address == SET_TASK_SECONDARY:
            self.secondary = self.arg(uc, 0)
            self.ret(uc, 0, 8)
        elif address == CONTROL_FIGHT:
            self.commands.append(self.arg(uc, 1) & 0xFFFFFFFF)
            self.ret(uc, 1, 8)

    def restart(self, seed):
        self.seed = seed
        self.rands = 0
        self.ctors = []
        self.said = -1
        self.commands = []

    def matrix(self, heading, position):
        c, s = math.cos(heading), math.sin(heading)
        return self.alloc(struct.pack('<16f', c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, *position, 0) + bytes(8))


def weapon_type(rng):
    return rng.choice([0, 0, 1, 4, 5, 8, 15, 16, 22, 24, 25, 31])


def new_ped(oracle, ped_type=4, created_by=1, weapon=0):
    ped = oracle.alloc(bytes(0x7A0))
    oracle.write(ped + 0x598, '<I', ped_type)
    oracle.write(ped + 0x484, '<B', created_by)
    oracle.write(ped + 0x718, '<b', 0)
    oracle.write(ped + 0x5A0, '<I', weapon)
    oracle.write(ped + 0x36, '<B', 3)
    return ped


def kill_cases(oracle, out, rng, count):
    mark = oracle.top
    for _ in range(count):
        oracle.top = mark
        mission = rng.random() < 0.2
        ped_weapon, source_weapon = weapon_type(rng), weapon_type(rng)
        ped = new_ped(oracle, created_by=2 if mission else 1, weapon=ped_weapon)
        source = new_ped(oracle, weapon=source_weapon)
        result = oracle.call(KILL_APPROPRIATE, ped, source) & 0xFF
        out.write(f'kill {int(mission)} {ped_weapon} {source_weapon} = {result}\n')


PERSONALITY_TASKS = [1000, 1000, 1000, 1000, 911, 911, 909, 927, 729, 726, 1105, 1028, 415, 427, 513, 258, 261, 262,
                     200, 251, 1200, 1700, 300, 0, 900]


def personality_cases(oracle, out, rng, count):
    handler = oracle.alloc(bytes(0x40))
    event = oracle.alloc(bytes(0x48))
    mark = oracle.top
    kinds = {}
    for _ in range(count):
        oracle.top = mark
        task = rng.choice(PERSONALITY_TASKS)
        mission = rng.random() < 0.15
        wanted = rng.random() < 0.3
        ped_weapon, source_weapon = weapon_type(rng), weapon_type(rng)
        source_type = rng.choice([0, 1, 4, 5, 6, 6, 7, 17])
        in_vehicle = rng.random() < 0.25
        has_vehicle = rng.random() < (0.9 if in_vehicle else 0.2)
        driver = rng.random() < 0.5
        duck = rng.random() < 0.3
        seed = rng.randrange(1 << 31)
        ped = new_ped(oracle, created_by=2 if mission else 1, weapon=ped_weapon)
        intelligence = oracle.alloc(bytes(0x300))
        oracle.write(ped + 0x47C, '<I', intelligence)
        oracle.write(ped + 0x46C, '<I', 0x100 if in_vehicle else 0)
        oracle.write(ped + 0x478, '<I', 0x800 if wanted else 0)
        oracle.write(ped + 0x58C, '<I', oracle.alloc(bytes(0x600)) if has_vehicle else 0)
        source = new_ped(oracle, ped_type=source_type, weapon=source_weapon)
        oracle.write(handler, '<I', ped)
        oracle.write(handler + 0x24, '<I', 0)
        oracle.write(event + 0xE, '<h', task)
        oracle.duck = oracle.alloc(bytes(0x28)) if duck else 0
        oracle.driver = int(driver)
        oracle.restart(seed)
        oracle.call(PERSONALITY, event, source, ecx=handler)
        response, = oracle.read(handler + 0x24, '<I')
        if not oracle.ctors:
            result = 'none'
        else:
            name, args = oracle.ctors[-1]
            if name == 'kill':
                result = f'kill {args[0] == source:d} {" ".join(str(a) for a in args[1:])}'
            elif name == 'flee':
                result = f'flee {args[0] == source:d} {args[1] & 0xFF} {args[2]:08x} {args[3]} {args[4]} {args[5]:08x}'
            elif name == 'duck':
                result = 'np 415' if oracle.rands else 'np 427'
            else:
                result = 'np ' + name[2:]
            if response == 0:
                result += ' unset'
        key = ' '.join(result.split()[:2]) if result.startswith('np') else result.split()[0]
        kinds[key] = kinds.get(key, 0) + 1
        out.write(f'personality {task} {int(mission)} {int(wanted)} {ped_weapon} {source_weapon} {source_type} '
                  f'{int(in_vehicle)} {int(has_vehicle)} {int(driver)} {int(duck)} {seed} = {result} '
                  f'{oracle.said} {oracle.rands}\n')
    return kinds


def choose_cases(oracle, out, rng, count):
    task = oracle.alloc(bytes(0x28))
    target = new_ped(oracle)
    ped = new_ped(oracle)
    mark = oracle.top
    results = [0, 0, 0, 0]
    for _ in range(count):
        oracle.top = mark
        combo = rng.randrange(4, 17)
        flags = rng.choice([rng.randrange(256), 0x47, 0x43, 0x07, 0x02, 0x04, 0x01])
        allowed = rng.choice([0xFF, rng.randrange(256)])
        has_target = rng.random() < 0.85
        target_type = rng.choice([3, 3, 3, 2])
        player_data = rng.random() < 0.6
        wanted = rng.choice([0, 0, 1, 3])
        health = f32(rng.choice([20.0, 100.0, rng.uniform(0, 40)]))
        on_ground = int(rng.random() < 0.3)
        seed = rng.randrange(1 << 31)
        oracle.write(MELEE_TABLE + (combo - 4) * MELEE_STRIDE + 0x84, '<B', flags)
        oracle.write(task + 0x24, '<b', combo)
        oracle.write(task + 0x18, '<I', target if has_target else 0)
        oracle.write(target + 0x36, '<B', target_type)
        oracle.write(target + 0x480, '<I', 1 if player_data else 0)
        oracle.write(target + 0x540, '<f', health)
        oracle.write(ped + 0x72E, '<B', allowed)
        oracle.on_ground = on_ground
        oracle.wanted = wanted
        oracle.restart(seed)
        move = oracle.call(CHOOSE_ATTACK_AI, ped, ecx=task) & 0xFFFF
        results[move] += 1
        spares = int(has_target and target_type == 3 and player_data and wanted > 0 and health > 20.0)
        out.write(f'choose {combo} {flags} {allowed} {spares} {on_ground} {seed} = {move} {oracle.rands}\n')
    return results


def control_cases(oracle, out, rng, count):
    task = oracle.alloc(bytes(0x24))
    stats = oracle.alloc(bytes(0x40))
    intelligence = oracle.alloc(bytes(0x300))
    mark = oracle.top
    commands = {}
    ranges = [f32(rng.uniform(0.8, 2.5)) for _ in range(13)]
    for index, value in enumerate(ranges):
        oracle.write(MELEE_TABLE + index * MELEE_STRIDE + 4, '<f', value)
    for _ in range(count):
        oracle.top = mark
        ped_type = rng.choice([4, 4, 5, 6, 7])
        mission = rng.random() < 0.15
        weapon = rng.choice([0, 0, 0, 1, 5])
        ped = new_ped(oracle, ped_type=ped_type, created_by=2 if mission else 1, weapon=weapon)
        oracle.write(ped + 0x47C, '<I', intelligence)
        oracle.write(ped + 0x59C, '<I', stats)
        rate = rng.choice([40, 40, 40, rng.randrange(256)])
        flags = rng.choice([0, rng.randrange(65536), rng.randrange(200)])
        style = rng.choice([4, 4, 5, 6, 7, 15, 16])
        oracle.write(ped + 0x719, '<B', rate)
        oracle.write(stats + 0x30, '<H', flags)
        oracle.write(ped + 0x72D, '<B', style)
        heading = f32(rng.uniform(-math.pi, math.pi))
        position = tuple(f32(rng.uniform(-50, 50)) for _ in range(3))
        oracle.write(ped + 0x14, '<I', oracle.matrix(heading, position))
        oracle.write(ped + 0x558, '<f', heading)
        target_type = rng.choice([3, 3, 3, 3, 4])
        target = new_ped(oracle)
        oracle.write(target + 0x36, '<B', target_type)
        aim = heading + rng.choice([0.0, rng.uniform(-0.3, 0.3), rng.uniform(-math.pi, math.pi)])
        reach = ranges[max(rng.choice([0, 0, 1, 4, 8, 12]) - 4, 0)]
        distance = rng.choice([rng.uniform(0.2, 3.0), rng.uniform(0, 1.0), rng.uniform(0.5, 8),
                               reach + rng.choice([0.1, -0.1]) + rng.uniform(-2e-6, 2e-6), 0.8 + rng.uniform(-2e-6, 2e-6)])
        target_position = (f32(position[0] - math.sin(aim) * distance), f32(position[1] + math.cos(aim) * distance),
                           f32(position[2] + rng.uniform(-0.5, 0.5)))
        oracle.write(target + 0x14, '<I', oracle.matrix(0.0, target_position))
        now = rng.randrange(1000, 1 << 30)
        step = f32(rng.choice([1.0, rng.uniform(0.2, 3.0)]))
        oracle.write(TIME_MS, '<I', now)
        oracle.write(TIME_STEP, '<f', step)
        had_fight = rng.random() < 0.8
        combo = rng.choice([-1, 0, 1, 2, 3, 4, 4, 5, 6, 8, 12, 16])
        attack = rng.choice([0, now - rng.randrange(1, 500), now + rng.randrange(1, 3000), now])
        block = rng.choice([0, 0, rng.randrange(1, 60), rng.randrange(1, 2000)])
        oracle.write(task + 0x8, '<B', 0)
        oracle.write(task + 0xC, '<I', target)
        oracle.write(task + 0x10, '<f', 0.0)
        oracle.write(task + 0x14, '<f', 8.0)
        oracle.write(task + 0x18, '<f', 1.0)
        oracle.write(task + 0x1C, '<I', attack & 0xFFFFFFFF)
        oracle.write(task + 0x20, '<I', block)
        oracle.secondary = 0
        if had_fight:
            fight = oracle.alloc(bytes(0x28))
            oracle.call(0x61C470, target, 0, 60000, ecx=fight)
            oracle.write(fight + 0x24, '<b', combo)
            oracle.secondary = fight
        seed = rng.randrange(1 << 31)
        oracle.restart(seed)
        oracle.call(FIGHTING_CONTROL, ped, ecx=task)
        fight = oracle.secondary
        combo_used, = oracle.read(fight + 0x24, '<b')
        range_out, = oracle.read(task + 0x14, '<f')
        attack_out, block_out = oracle.read(task + 0x1C, '<II')
        command = oracle.commands[-1] if oracle.commands else 0xFF
        commands[command] = commands.get(command, 0) + 1
        out.write(f'control {int(had_fight)} {combo_used} {bits(ranges[max(combo_used - 4, 0)]):08x} {rate} {flags} '
                  f'{int(mission)} {int(ped_type == 6)} {style} {weapon} {now} {bits(step):08x} {attack & 0xFFFFFFFF} '
                  f'{block} {hexes(position)} {bits(heading):08x} {target_type} {hexes(target_position)} {seed} = '
                  f'{command} {attack_out} {block_out} {bits(range_out):08x} {oracle.rands}\n')
    return commands


def prepare(args):
    if hashlib.sha256(args.exe.read_bytes()).hexdigest() != EXE_HASH:
        raise ValueError('Executable bytes differ from the reviewed 1.0 US image')
    oracle = CombatOracle(args.exe)
    rng = random.Random(0x434F4D42)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as out:
        kill_cases(oracle, out, rng, 2000)
        kinds = personality_cases(oracle, out, rng, args.personality)
        moves = choose_cases(oracle, out, rng, args.choose)
        commands = control_cases(oracle, out, rng, args.control)
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION,
                'personality_cases': args.personality, 'personality_results': kinds,
                'choose_cases': args.choose, 'choose_moves': moves,
                'control_cases': args.control, 'control_commands': {str(k): v for k, v in sorted(commands.items())},
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original routines on laid-out objects, rand() restarted per case'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(f'personality {kinds}; moves {moves}; commands {dict(sorted(commands.items()))}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--personality', type=int, default=6000)
    parser.add_argument('--choose', type=int, default=6000)
    parser.add_argument('--control', type=int, default=20000)
    prepare(parser.parse_args())

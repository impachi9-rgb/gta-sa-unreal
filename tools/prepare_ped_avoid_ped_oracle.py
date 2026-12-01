"""Peds avoiding peds: x86 oracle (tests/ped_avoid_ped_comparison.cpp, docs/notes/ped-avoidance.ru.md).

Runs the executable's own code over generated crowds: CColSphere::IntersectPoint (0x410040),
IntersectSphere (0x410090), IntersectEdge (0x4100E0), CPedGeometryAnalyser::ComputeRouteRoundSphere
(0x5F1890), the ped check of CEventScanner::ScanForEvents (0x606580),
CPedIntelligence::ProcessStaticCounter (0x605650) and CTaskComplexAvoidOtherPedWhileWandering's
ComputeAvoidSphere (0x672080), CreateFirstSubTask (0x674610) and ControlSubTask (0x6721B0).

Substituted (each answers from the case's fake ped records or records its arguments):
CTaskManager::GetSimplestActiveTask, CTask::IsGoToTask, CPedIntelligence::GetMoveStateFromGoToTask,
CPed::IsAlive, CPedGroups::AreInSameGroup, CEventPotentialWalkIntoPed's constructor and destructor,
CEventGroup::Add, operator new, CTaskSimpleGoToPoint's constructor and UpdatePoint,
CTaskSimpleStandStill's constructor, CGeneral::GetRandomNumberInRange and SetUpIK (the look-at).
Everything else is the original instructions, x87 PC=24.
"""
import argparse
import math
import random
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

PEDS = 0x3040000            # 17 fake peds, 0x1000 apart: 0 is the scanning ped
PED_SIZE = 0x1000
MATRIX = 0x800
INTEL = 0x900               # CPedIntelligence: +4 task manager, +0x130 scanner, +0x274 counters
GOTO = 0xC00                # the ped's simplest active task: +8 move state, +0xC target
ALIVE = 0xD00
SAME_GROUP = 0xD01
HAS_TASK = 0xD02
IS_GOTO = 0xD03
MOVE_STATE = 0xD10          # GetMoveStateFromGoToTask's answer
TASK = 0x3060000            # the avoid task (0x60 bytes)
SUBTASK = 0x3060200
SUBTASK_VTABLE = 0x3060300
TYPE_STUB = 0x3060400       # MOV EAX, type; RET
SCRATCH = 0x3061000
NEW = 0x3062000             # operator new's block
TIME = 0xB7CB84


class AvoidPedOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)     # FS:[0], the SEH chain
        self.events = []
        self.updates = []
        self.go_to = []
        self.stand = []
        self.random_value = 0
        stubs = {
            0x6819D0: self.simplest_task, 0x61A360: self.is_go_to, 0x601D70: self.move_state,
            0x5E0170: self.is_alive, 0x5F7F40: self.same_group, 0x4AE6E0: self.event,
            0x4AB420: lambda sp: (0, 8), 0x4AE7A0: lambda sp: (0, 0), 0x61A5A0: lambda sp: (NEW, None),
            0x667CD0: self.go_to_point, 0x645700: self.update_point, 0x62F310: self.stand_still,
            0x407180: lambda sp: (self.random_value, None), 0x66A850: lambda sp: (0, 4),
        }
        self.stubs = stubs
        for address in stubs:
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

    # A substituted function: (result, bytes the callee pops; None for cdecl).
    def stub(self, uc, address, size, data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        result, pop = self.stubs[address](sp)
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + (pop or 0))
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def arg(self, sp, i):
        return self.read(sp + 4 + 4 * i, '<I')[0]

    def ped_of(self, address, offset):
        return address - offset

    def simplest_task(self, sp):
        ped = self.uc.reg_read(UC_X86_REG_ECX) - 4 - INTEL
        return (ped + GOTO if self.read(ped + HAS_TASK, '<B')[0] else 0), 0

    def is_go_to(self, sp):
        task = self.arg(sp, 0)
        return self.read(task - GOTO + IS_GOTO, '<B')[0], None

    def move_state(self, sp):
        ped = self.uc.reg_read(UC_X86_REG_ECX) - INTEL
        return self.read(ped + MOVE_STATE, '<i')[0], 0

    def is_alive(self, sp):
        return self.read(self.uc.reg_read(UC_X86_REG_ECX) + ALIVE, '<B')[0], 0

    def same_group(self, sp):
        other = self.arg(sp, 1)
        return (self.read(other + SAME_GROUP, '<B')[0] if other else 0), None

    def event(self, sp):
        other, target, move = self.arg(sp, 0), self.arg(sp, 1), self.arg(sp, 2)
        self.events.append(((other - PEDS) // PED_SIZE, *self.read(target, '<3I'), move))
        return self.uc.reg_read(UC_X86_REG_ECX), 12

    def go_to_point(self, sp):
        self.go_to.append((self.arg(sp, 0), *self.read(self.arg(sp, 1), '<3I'), self.arg(sp, 2)))
        return self.uc.reg_read(UC_X86_REG_ECX), 20

    def update_point(self, sp):
        self.updates.append((*self.read(self.arg(sp, 0), '<3I'), self.arg(sp, 1)))
        return 0, 12

    def stand_still(self, sp):
        self.stand.append(self.arg(sp, 0))
        return self.uc.reg_read(UC_X86_REG_ECX), 16

    def set_ped(self, i, p):
        base = PEDS + PED_SIZE * i
        self.uc.mem_write(base, bytes(PED_SIZE))
        self.write(base + 0x14, '<I', base + MATRIX)
        self.write(base + 0x1C, '<I', 1 if p['collides'] else 0)
        self.write(base + 0x44, '<3f', *p['speed'])
        self.write(base + 0x47C, '<I', base + INTEL)
        self.write(base + INTEL, '<I', base)    # CPedIntelligence::m_pPed
        f = p['forward']
        self.write(base + MATRIX, '<16f', f[1], -f[0], 0, 0, *f, 0, 0, 0, 1, 0, *p['position'], 0)
        self.write(base + GOTO + 8, '<i', p['goto_move'])
        self.write(base + GOTO + 0xC, '<3f', *p['target'])
        self.write(base + ALIVE, '<BBBB', int(p['alive']), int(p['group']), int(p['has_task']), int(p['is_goto']))
        self.write(base + MOVE_STATE, '<i', p['move'])
        self.write(base + 0xDC, '<I', base if p['damage'] else 0)
        self.write(base + INTEL + 0x274, '<iI3f', p['another'], p['counter'], *p['last'])

    def set_scanner(self, slots):
        # slots: ped indices 1..16 or 0 for an empty slot, in the scanning ped's scanner.
        for k, s in enumerate(slots):
            self.write(PEDS + INTEL + 0x130 + 4 * k, '<I', PEDS + PED_SIZE * s if s else 0)


def unit_xy(rng):
    a = rng.uniform(-math.pi, math.pi)
    return [f32(math.cos(a)), f32(math.sin(a)), 0.0]


def make_ped(rng, centre, spread, me=False):
    if rng.randrange(6) == 0 and not me:
        # Straight ahead of the scanning ped, on its way.
        position = [f32(centre[0] + rng.uniform(-0.5, 0.5)), f32(centre[1] + rng.uniform(0.3, 3.0)),
                    f32(centre[2] + rng.uniform(-0.2, 0.2))]
    else:
        position = [f32(centre[0] + rng.uniform(-spread, spread)), f32(centre[1] + rng.uniform(-spread, spread)),
                    f32(centre[2] + rng.choice([0.0, 0.0, rng.uniform(-0.5, 0.5), rng.uniform(-4, 4)]))]
    forward = [0.0, 1.0, 0.0] if rng.randrange(3) == 0 else unit_xy(rng)
    walk = rng.choice([0.0, 0.025, 0.03, 0.06, rng.uniform(0, 0.12)])
    speed = [f32(forward[0] * walk + rng.uniform(-0.005, 0.005)), f32(forward[1] * walk), f32(rng.uniform(-0.01, 0.01))]
    target = [f32(position[0] + rng.uniform(-3, 3)), f32(position[1] + rng.uniform(2, 12)), position[2]]
    if rng.randrange(4) == 0:
        target = [f32(position[0] + rng.uniform(-10, 10)), f32(position[1] + rng.uniform(-10, 10)),
                  f32(position[2] + rng.uniform(-1, 1))]
    return {
        'position': position, 'forward': forward, 'speed': speed, 'target': target,
        'collides': rng.randrange(12) != 0, 'alive': rng.randrange(12) != 0, 'group': rng.randrange(8) == 0,
        'has_task': rng.randrange(10) != 0, 'is_goto': rng.randrange(5) != 0,
        'move': rng.choice([4, 4, 4, 6, 1, 7]), 'goto_move': rng.choice([4, 4, 6, 7, 1, 0]),
        'damage': rng.randrange(4) == 0, 'another': rng.choice([0, 3, 29, 30, 31, 40]),
        'counter': rng.choice([0, 1, 4, 5, 9, 0xFFFFFFFE, 0xFFFFFFFF]),
        'last': [f32(position[k] + rng.choice([0.0, 0.1, 0.2, 0.3, 1.0]) * rng.choice([-1, 1])) for k in range(3)],
    }


def ped_fields(p):
    return [*map(bits, p['position'] + p['forward'] + p['speed'] + p['target']), int(p['collides']), int(p['alive']),
            int(p['group']), int(p['has_task']), int(p['is_goto']), p['move'], p['goto_move'], int(p['damage']),
            p['another'], p['counter'], *map(bits, p['last'])]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    a = parser.parse_args()
    o = AvoidPedOracle(a.exe)
    rng = random.Random(247)
    # CTaskSimpleGoToPoint's type (900) or CTaskSimpleStandStill's (203) for ControlSubTask.
    o.write(SUBTASK, '<I', SUBTASK_VTABLE)
    for k, subtype in enumerate((900, 203)):
        o.uc.mem_write(TYPE_STUB + 0x10 * k, bytes([0xB8]) + subtype.to_bytes(4, 'little') + bytes([0xC3]))
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        # The sphere primitives.
        for _ in range(4000):
            c = [f32(rng.uniform(-5, 5)) for _ in range(3)]
            r = f32(rng.choice([0.7, 1.05, rng.uniform(0, 4), 0.0]))
            s = [f32(rng.uniform(-8, 8)) for _ in range(3)]
            e = [f32(rng.uniform(-8, 8)) for _ in range(3)]
            if rng.randrange(5) == 0:
                e = list(s)
            if rng.randrange(5) == 0:
                s = [f32(c[k] + rng.uniform(-r, r) * 0.5) for k in range(3)]
            c2 = [f32(rng.uniform(-5, 5)) for _ in range(3)]
            r2 = f32(rng.uniform(0, 3))
            o.write(SCRATCH, '<4f', *c, r)
            o.write(SCRATCH + 0x20, '<4f', *c2, r2)
            o.write(SCRATCH + 0x40, '<6f', *s, *e)
            o.write(SCRATCH + 0x60, '<6I', *([0x7FC00001] * 6))
            hit = o.call(0x4100E0, SCRATCH + 0x40, SCRATCH + 0x4C, SCRATCH + 0x60, SCRATCH + 0x6C, this=SCRATCH) & 0xFF
            inside = o.call(0x410040, SCRATCH + 0x40, this=SCRATCH) & 0xFF
            touch = o.call(0x410090, SCRATCH + 0x20, this=SCRATCH) & 0xFF
            out.write('E ' + ' '.join(map(str, [*map(bits, c + [r] + s + e + c2 + [r2]), hit, inside, touch,
                                                *o.read(SCRATCH + 0x60, '<6I')])) + '\n')
        # CPedGeometryAnalyser::ComputeRouteRoundSphere.
        for _ in range(4000):
            ped = make_ped(rng, [0.0, 0.0, 0.0], 3, True)
            o.set_ped(0, ped)
            c = [f32(rng.uniform(-2, 2)), f32(rng.uniform(-1, 4)), ped['position'][2]]
            r = f32(rng.choice([1.05, rng.uniform(1.05, 4)]))
            start = [f32(ped['position'][0] + rng.choice([0, rng.uniform(-1, 1)])), ped['position'][1], ped['position'][2]]
            target = ped['target'] if rng.randrange(2) else [f32(c[0] + rng.uniform(-r, r)), f32(c[1] + rng.uniform(-r, r)),
                                                              c[2]]
            o.write(SCRATCH, '<4f', *c, r)
            o.write(SCRATCH + 0x20, '<6f', *start, *target)
            o.write(SCRATCH + 0x40, '<6f', 11, 12, 13, 14, 15, 16)
            ok = o.call(0x5F1890, PEDS, SCRATCH, SCRATCH + 0x20, SCRATCH + 0x2C, SCRATCH + 0x40, SCRATCH + 0x4C) & 0xFF
            out.write('G ' + ' '.join(map(str, [*map(bits, ped['position'] + c + [r] + start + target), ok,
                                                *o.read(SCRATCH + 0x40, '<6I')])) + '\n')
        # Crowds: the scanner, the static counter, the avoid sphere and the task.
        for case in range(6000):
            me = make_ped(rng, [0.0, 0.0, 0.0], 0, True)
            me['position'] = [0.0, 0.0, 0.0]
            me['forward'] = [0.0, 1.0, 0.0] if rng.randrange(2) else unit_xy(rng)
            spread = rng.choice([1.5, 2.5, 4.0])
            peds = [me] + [make_ped(rng, [0.0, 1.5, 0.0], spread) for _ in range(16)]
            if rng.randrange(3) == 0:
                # A ped walking the same way just ahead.
                peds[1]['position'] = [f32(rng.uniform(-0.3, 0.3)), f32(rng.uniform(0.5, 2.5)), 0.0]
                peds[1]['forward'] = list(me['forward'])
                peds[1]['is_goto'] = peds[1]['has_task'] = True
            for i, p in enumerate(peds):
                o.set_ped(i, p)
            count = rng.choice([1, 2, 4, 8, 16, 16])
            slots = list(range(1, 17))
            rng.shuffle(slots)
            slots = [s if k < count else 0 for k, s in enumerate(slots)]
            if rng.randrange(4) == 0:
                slots[rng.randrange(16)] = 0
            o.set_scanner(slots)
            closest = int(rng.randrange(20) != 0)
            o.events.clear()
            o.call(0x606580, PEDS, closest)
            event = o.events[0] if o.events else (-1, 0, 0, 0, 0)
            # ProcessStaticCounter on the scanning ped.
            o.call(0x605650, this=PEDS + INTEL)
            counters = o.read(PEDS + INTEL + 0x274, '<iI3I')
            o.set_ped(0, me)   # the counters back as they were for the task
            o.set_scanner(slots)
            # The task, avoiding a ped of the scanner (or of the crowd outside it).
            avoided = rng.choice([s for s in slots if s] or [1])
            now = rng.choice([1000, 5000, 20000])
            o.uc.mem_write(TASK, bytes(0x60))
            o.write(TASK + 0x8, '<I', SUBTASK)
            o.write(TASK + 0xC, '<I', PEDS + PED_SIZE * avoided)
            goal = me['target']
            o.write(TASK + 0x1C, '<3f', *goal)
            o.write(TASK + 0x28, '<3f', *goal)
            o.write(TASK + 0x58, '<i', rng.choice([4, 6]))
            o.write(TIME, '<I', now)
            o.write(SCRATCH, '<4I', 0, 0, 0, 0)
            o.call(0x672080, PEDS, SCRATCH, this=TASK)
            sphere = o.read(SCRATCH, '<4I')
            o.go_to.clear()
            first = o.call(0x674610, PEDS, this=TASK)
            state = o.read(TASK + 0x10, '<12I')
            timer = o.read(TASK + 0x4C, '<IIB')
            flags = o.read(PEDS + 0x478, '<I')[0]
            go = o.go_to[0] if o.go_to else (0, 0, 0, 0, 0)
            out.write('N ' + ' '.join(map(str, [*[x for p in peds for x in ped_fields(p)], *slots, closest, *event,
                                                *counters, avoided, now, *sphere, int(first != 0), *state, *timer,
                                                flags, *go])) + '\n')
            # ControlSubTask a few steps on.
            for step in range(3):
                later = now + rng.choice([0, 100, 199, 200, 201, 1999, 2000, 2500])
                subtype = 203 if rng.randrange(8) == 0 else 900
                # Two fixed stubs: code rewritten in place may stay in Unicorn's translation cache.
                o.write(SUBTASK_VTABLE + 0x10, '<I', TYPE_STUB + (0x10 if subtype == 203 else 0))
                o.write(TIME, '<I', later)
                counter = rng.choice([0, 30, 31])
                o.write(PEDS + INTEL + 0x274, '<i', counter)
                if rng.randrange(3) == 0:
                    # The avoided ped moved on.
                    q = peds[avoided]
                    q['position'] = [f32(q['position'][0] + rng.uniform(-1.5, 1.5)), f32(q['position'][1] + rng.uniform(-1.5, 1.5)),
                                     f32(q['position'][2] + rng.choice([0.0, 0.0, 3.5]))]
                    o.write(PEDS + PED_SIZE * avoided + MATRIX + 0x30, '<3f', *q['position'])
                if rng.randrange(8) == 0:
                    o.write(TASK + 0xC, '<I', 0)
                o.random_value = rng.randrange(2001)
                o.updates.clear()
                o.stand.clear()
                before = o.read(TASK + 0x40, '<IIB')
                result = o.call(0x6721B0, PEDS, this=TASK)
                kind = 0 if result == 0 else (1 if result == SUBTASK else 2)
                update = o.updates[0] if o.updates else (0, 0, 0, 0)
                stand = o.stand[0] if o.stand else 0
                out.write('C ' + ' '.join(map(str, [later, subtype, counter, *map(bits, peds[avoided]['position']),
                                                    int(o.read(TASK + 0xC, '<I')[0] != 0), o.random_value, *before,
                                                    kind, int(bool(o.updates)), *update, stand,
                                                    *o.read(TASK + 0x10, '<12I'), *o.read(TASK + 0x40, '<IIB'),
                                                    o.read(PEDS + 0x478, '<I')[0]])) + '\n')
                if result == 0:
                    break
                o.write(TASK + 0xC, '<I', PEDS + PED_SIZE * avoided)
    # No upstream code is adapted; gta-reversed served as a name map only.
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()

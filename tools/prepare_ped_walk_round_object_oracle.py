"""Walk-round-object x86 oracle (tests/ped_walk_round_object_comparison.cpp,
docs/notes/ped-avoidance.ru.md, bug 247).

Runs the executable's own code over generated objects, cars, peds and path nodes:
CTaskComplexWalkRoundObject's ComputeRouteRoundObject (0x6551D0), CreateFirstSubTask (0x657380),
ControlSubTask (0x6575F0) and CreateNextSubTask (0x657220); the object scanner (0x606890);
CEventPotentialWalkIntoObject::AffectsPed (0x4B4950); the object case of
CCollisionEventScanner::ScanForCollisionEvents (0x604500); CEventVehicleCollision::AffectsPed
(0x4B2EE0); CEventHandler::ComputeVehicleCollisionResponse (0x4BD6A0),
ComputeObjectCollisionResponse (0x4B92B0) and ComputeObjectCollisionPassiveResponse (0x4BBB90);
CTaskComplexWander::ScanForBlockedNode (0x66F4C0, 0x671EF0).

Substituted, each recording what it was asked: CWorld::ProcessLineOfSight (from the avoidance
oracle), operator new (0x61A5A0), the task constructors, the task manager's active and simplest task
(0x681720, 0x6819D0), CTask::IsGoToTask (0x61A360), CPed::IsPlayer / IsAlive, the event group,
the entity scanners, CEntity::GetIsStatic (0x4633E0, SecuROM-wrapped), the damage the scanner does
with a heavy object (0x73A530), the scanner's player-only tail (0x5A7950),
CPathFind::TakeWidthIntoAccountForWandering (0x4509A0) and the scanners' closest ped and vehicle.
Everything else is the original instructions, x87 PC=24.
"""
import argparse
import math
import random
import struct
from pathlib import Path

from prepare_ped_avoidance_oracle import (AvoidanceOracle, COL_MODEL, ENTITY, PED, ROUTE, SCRATCH, TASK,
                                         entity_line, make_entity, near)
from surfaces_handling_oracle import bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

CODE = 0x3070000          # the fake subtasks' methods
SUBTASK = 0x3071000       # a fake subtask: vtable at +0
VTABLE = 0x3071100        # its vtable; +0x100 the vtable of objects from operator new
SUBTASK_TYPE = 0x3071800  # its GetTaskType answer
SUBTASK_ABORT = 0x3071804 # its MakeAbortable answer
INTEL = 0x3072000         # CPedIntelligence
EVENT = 0x3073000
GOTO = 0x3074000          # the simplest active task (a go-to)
SCANNER = 0x3076000       # CObjectPotentialCollisionScanner / CCollisionEventScanner
HANDLER = 0x3077000       # CEventHandler
HEAP = 0x3078000          # operator new
BLOCKER_A = 0x3079000     # wander blockers (ped, vehicle)
BLOCKER_B = 0x307A000
BLOCK_MODELS = 0x307B000
NEW_TASK = 0x7777
TIME = 0xB7CB84
STATIC_COUNTER = 0x274


def f(value):
    return f32(value)


class WalkRoundObjectOracle(AvoidanceOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)     # FS:[0], the SEH chain (a zero FS base)
        # 0x9659A8: the guard of CCollision::TestLineOfSight's static CMatrix (0x417730); its
        # SecuROM-wrapped initialiser would run the anti-debug code (prepare_world_lines_oracle.py).
        guard, = self.read(0x9659A8, '<I')
        self.write(0x9659A8, '<I', guard | 1)
        self.record = []
        self.answers = {}
        self.heap = HEAP
        self.stub(0x61A5A0, self.new)                                    # operator new, cdecl
        self.stub(0x667E20, lambda sp, ecx: self.ctor('heading', sp, 'fff', ecx), pop=0xC)
        self.stub(0x671510, lambda sp, ecx: self.ctor('route', sp, 'II', ecx), pop=0x20)
        self.stub(0x668120, self.go_and_stand, pop=0x18)
        self.stub(0x655290, lambda sp, ecx: self.ctor('subtask', sp, 'I', ecx, NEW_TASK), pop=8)
        self.stub(0x6541B0, lambda sp, ecx: self.ctor('walkroundcar', sp, 'iIIii', ecx), pop=0x14)
        self.stub(0x6539A0, lambda sp, ecx: self.ctor('hitped', sp, 'If', ecx), pop=8)
        self.stub(0x67A030, lambda sp, ecx: self.ctor('jump', sp, 'I', ecx), pop=4)
        self.stub(0x6532D0, lambda sp, ecx: self.ctor('evasive', sp, 'II', ecx), pop=8)
        self.stub(0x655020, lambda sp, ecx: self.ctor('walkroundobject', sp, 'iII', ecx), pop=0xC)
        self.stub(0x653B40, lambda sp, ecx: self.read(sp + 4, '<I')[0])  # its out vector
        self.stub(0x681720, lambda sp, ecx: self.answers.get('active', 0))
        self.stub(0x6819D0, lambda sp, ecx: self.answers.get('simplest', 0))
        self.stub(0x61A360, lambda sp, ecx: self.answers.get('gotask', 1))
        self.stub(0x5DF8F0, lambda sp, ecx: self.answers.get('player', 0))
        self.stub(0x5E0170, lambda sp, ecx: self.answers.get('alive', 1))
        self.stub(0x5F1B00, lambda sp, ecx: self.answers.get('canjump', 0))
        self.stub(0x5F7E80, lambda sp, ecx: self.answers.get('group', 0))
        self.stub(0x602350, lambda sp, ecx: self.answers.get('door', 0))
        self.stub(0x4633E0, lambda sp, ecx: self.answers.get('static', 0))
        self.stub(0x606010, lambda sp, ecx: ecx)
        self.stub(0x5FFF30, self.objects_in_range, pop=4)
        self.stub(0x5FF9D0, lambda sp, ecx: 0)
        self.stub(0x4AE5D0, lambda sp, ecx: self.ctor('walkinto', sp, 'Ii', ecx), pop=8)
        self.stub(0x4ACCF0, lambda sp, ecx: self.ctor('objcollision', sp, 'IfIIIi', ecx), pop=0x18)
        self.stub(0x4AB420, lambda sp, ecx: 0, pop=8)
        self.stub(0x4AE670, lambda sp, ecx: 0)
        self.stub(0x4ACDD0, lambda sp, ecx: 0)
        self.stub(0x5DEF60, lambda sp, ecx: 0, pop=4)
        self.stub(0x821B40, lambda sp, ecx: 0)
        self.stub(0x73A530, lambda sp, ecx: self.mark('heavy'))
        self.stub(0x4509A0, self.node_point, pop=0xC)                     # thiscall on ThePaths
        # The scanner's tail for the player (0x605165, after the events): left out.
        self.stub(0x5A7950, lambda sp, ecx: 0)
        # A fake subtask: GetTaskType at +0x10, MakeAbortable at +0x18. They read their answers from
        # memory: Unicorn keeps translated code, so code rewritten between calls would not take.
        self.uc.mem_write(CODE, b'\xa1' + struct.pack('<I', SUBTASK_TYPE) + b'\xc3')       # mov eax, [type]; ret
        self.uc.mem_write(CODE + 0x10, b'\xa0' + struct.pack('<I', SUBTASK_ABORT) + b'\xc2\x0c\x00')  # mov al, [abort]
        self.set_subtask(0)
        self.write(VTABLE + 0x10, '<I', CODE)
        self.write(VTABLE + 0x18, '<I', CODE + 0x10)
        self.write(SUBTASK, '<I', VTABLE)
        # Objects from operator new answer GetTaskType with 0 (the response's 0x1F9 test, 0x4BDB2E).
        self.uc.mem_write(CODE + 0x20, b'\x31\xc0\xc3')                             # xor eax, eax; ret
        self.write(VTABLE + 0x100, '<16I', *([CODE + 0x20] * 16))

    def stub(self, address, fn, pop=0):
        def hook(uc, addr, size, data):
            sp = uc.reg_read(UC_X86_REG_ESP)
            value = fn(sp, uc.reg_read(UC_X86_REG_ECX))
            if value is not None:
                uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)
            uc.reg_write(UC_X86_REG_ESP, sp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])
        self.uc.hook_add(UC_HOOK_CODE, hook, begin=address, end=address)

    def new(self, sp, ecx):
        size = self.read(sp + 4, '<I')[0]
        address = self.heap
        self.heap += (size + 0xF) & ~0xF
        self.uc.mem_write(address, bytes(size))
        if size >= 4:
            self.write(address, '<I', VTABLE + 0x100)
        return address

    def ctor(self, name, sp, fmt, ecx, result=None):
        values = self.read(sp + 4, '<' + fmt)
        self.record.append((name, values))
        return ecx if result is None else result

    def go_and_stand(self, sp, ecx):
        move, point, radius, distance = self.read(sp + 4, '<iIff')
        self.record.append(('gostand', (move, *self.read(point, '<3f'), radius, distance)))
        return ecx

    def mark(self, name):
        self.record.append((name, ()))
        return 0

    def objects_in_range(self, sp, ecx):
        self.write(ecx + 0x4C, '<I', self.answers.get('object', 0))
        return 0

    def node_point(self, sp, ecx):
        out = self.read(sp + 4, '<I')[0]
        self.write(out, '<3f', *self.answers['node'])
        return out

    def set_subtask(self, task_type, abortable=1):
        self.write(SUBTASK_TYPE, '<II', task_type, abortable)

    def reset(self):
        self.record = []
        self.answers = {}
        self.heap = HEAP
        self.calls.clear()

    def set_ped_full(self, position, forward):
        self.set_ped(position, forward)
        self.write(PED + 0x47C, '<I', INTEL)
        self.uc.mem_write(INTEL, bytes(0x300))


def record_text(record):
    out = [len(record)]
    for name, values in record:
        out.append(name)
        out.append(len(values))
        for v in values:
            out.append(bits(v) if isinstance(v, float) else v & 0xFFFFFFFF)
    return ' '.join(map(str, out))


def calls_text(o):
    return ' '.join(map(str, [len(o.calls), *[x for c in o.calls for x in c]]))


def object_entity(rng):
    e = make_entity(rng, rng.choice(['small', 'small', 'tall']))
    e['object'] = True
    e['centre'] = [f(rng.uniform(-0.5, 0.5)), f(rng.uniform(-0.5, 0.5)), f(rng.uniform(-0.5, 1.0))]
    return e


def put_entity(o, e):
    o.set_entity(e)
    o.write(COL_MODEL + 0x18, '<3f', *e['centre'])


def line_E(e):
    return entity_line(e).rstrip('\n') + ' ' + ' '.join(map(str, map(bits, e['centre']))) + '\n'


def across(rng, e, ped, spread=2.0):
    q = e['position']
    return [f(2 * q[0] - ped[0] + rng.uniform(-spread, spread)), f(2 * q[1] - ped[1] + rng.uniform(-spread, spread)),
            f(ped[2] + rng.uniform(-0.3, 0.3))]


def unit2(rng):
    a = rng.uniform(-math.pi, math.pi)
    return [f(-math.sin(a)), f(math.cos(a)), 0.0]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    o = WalkRoundObjectOracle(a.exe)
    rng = random.Random(0x0B1EC7)
    o.rng = random.Random(0x6551D0)
    # The line answers' four blockers, as the avoidance oracle has them (the test knows them too).
    blockers = [{'type': 3, 'move': 4, 'forward': [0.6, 0.8, 0.0], 'bound': 1.0},
                {'type': 3, 'move': 1, 'forward': [-0.8, 0.6, 0.0], 'bound': 1.0},
                {'type': 2, 'move': 0, 'forward': [0.0, 1.0, 0.0], 'bound': 3.5},
                {'type': 4, 'move': 0, 'forward': [1.0, 0.0, 0.0], 'bound': 0.7}]
    o.set_blockers([{**b, 'forward': list(map(f32, b['forward'])), 'bound': f32(b['bound'])} for b in blockers])
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii', newline='\n') as out:
        for entity_case in range(1200):
            e = object_entity(rng)
            if rng.randrange(3) == 0:
                e = make_entity(rng, 'car')
                e['centre'] = [0.0, 0.0, 0.0]
            put_entity(o, e)
            out.write(line_E(e))
            # ComputeRouteRoundObject.
            for _ in range(2):
                o.reset()
                ped = near(rng, e, 7)
                target = across(rng, e, ped) if rng.randrange(3) else near(rng, e, 7)
                o.hit_chance = rng.choice([0.0, 0.3, 0.7])
                o.set_ped_full(ped, unit2(rng))
                o.uc.mem_write(TASK, bytes(0x60))
                o.write(TASK + 0xC, '<i', 4)
                o.write(TASK + 0x10, '<3f', *target)
                o.write(TASK + 0x1C, '<II', ENTITY, ROUTE)
                o.uc.mem_write(ROUTE, bytes(0x70))
                result = o.floating(0x6551D0, PED, this=TASK)
                count = o.read(ROUTE, '<i')[0]
                route = o.read(ROUTE + 4, '<24I')
                out.write('O ' + ' '.join(map(str, [*map(bits, ped + target), result, count, *route[:3 * count]])) +
                          ' ' + calls_text(o) + '\n')
            # CreateFirstSubTask.
            for _ in range(2):
                o.reset()
                ped = near(rng, e, 9)
                fwd = unit2(rng)
                target = across(rng, e, ped)
                move = rng.choice([4, 4, 6, 7, 1])
                o.hit_chance = rng.choice([0.0, 0.0, 0.4])
                gone = rng.randrange(12) == 0
                now = rng.randrange(0, 2 ** 31)
                o.write(TIME, '<I', now)
                o.set_ped_full(ped, fwd)
                o.uc.mem_write(TASK, bytes(0x60))
                o.write(TASK + 0xC, '<i', move)
                o.write(TASK + 0x10, '<3f', *target)
                o.write(TASK + 0x1C, '<II', 0 if gone else ENTITY, ROUTE)
                o.uc.mem_write(ROUTE, bytes(0x70))
                o.write(ROUTE, '<i', 3)
                result = o.call(0x657380, PED, this=TASK)
                count = o.read(ROUTE, '<i')[0]
                route = o.read(ROUTE + 4, '<24I')
                timer = o.read(TASK + 0x24, '<IIBB')
                saved = o.read(TASK + 0x30, '<9I')
                out.write('F ' + ' '.join(map(str, [*map(bits, ped + fwd + target), move, int(gone), now,
                                                    result, *timer, *saved, count, *route[:3 * count]])) +
                          ' ' + record_text(o.record) + ' ' + calls_text(o) + '\n')
            # ControlSubTask after a route was made.
            for _ in range(3):
                o.reset()
                sub = rng.choice([0x389, 0x389, 0x386, 0xCB, 0x387])
                abortable = rng.choice([1, 1, 0])
                gone = rng.randrange(15) == 0
                start = rng.randrange(0, 2 ** 30)
                interval = rng.choice([4000, 8000])
                started, reset = rng.choice([(1, 0), (1, 0), (1, 1), (0, 0)])
                now = start + rng.choice([0, 100, interval - 1, interval, interval + 1, rng.randrange(0, 20000)])
                counter = rng.choice([0, 5, 30, 31, 100, -3])
                m = e['position']
                shift = rng.choice([0.0, 0.0, 0.1, 0.25, 0.2499, 0.2501, 1.0])
                saved_pos = [f(m[0] + shift * rng.choice([-1, 1])), f(m[1]), f(m[2])]
                turn = rng.choice([0.0, 0.0, 0.3, 0.45, 0.46, 1.0])
                saved_fwd = [f(e['forward'][0] + turn * rng.uniform(-1, 1)), e['forward'][1], e['forward'][2]]
                saved_right = [e['right'][0], f(e['right'][1] + turn * rng.uniform(-1, 1)), e['right'][2]]
                o.write(TIME, '<I', now & 0xFFFFFFFF)
                o.set_ped_full(e['position'], [0.0, 1.0, 0.0])
                o.write(INTEL + STATIC_COUNTER, '<i', counter)
                o.set_subtask(sub, abortable)
                o.uc.mem_write(TASK, bytes(0x60))
                o.write(TASK + 8, '<I', SUBTASK)
                o.write(TASK + 0xC, '<i', 4)
                o.write(TASK + 0x1C, '<II', 0 if gone else ENTITY, ROUTE)
                o.write(TASK + 0x24, '<IIBB', start, interval, started, reset)
                o.write(TASK + 0x30, '<9f', *saved_pos, *saved_fwd, *saved_right)
                result = o.call(0x6575F0, PED, this=TASK)
                timer = o.read(TASK + 0x24, '<IIBB')
                outcome = 0 if result == SUBTASK else (1 if result == NEW_TASK else 2)
                out.write('K ' + ' '.join(map(str, [sub, abortable, int(gone), start, interval, started, reset,
                                                    now & 0xFFFFFFFF, counter & 0xFFFFFFFF,
                                                    *map(bits, saved_pos + saved_fwd + saved_right),
                                                    outcome, *timer])) + ' ' + record_text(o.record) + '\n')
            # CreateNextSubTask.
            for _ in range(2):
                o.reset()
                sub = rng.choice([0x386, 0x386, 0x387, 0x389, 0xCB])
                gone = rng.randrange(15) == 0
                ped = near(rng, e, 6)
                target = across(rng, e, ped) if rng.randrange(2) else near(rng, e, 6)
                points = [near(rng, e, 5) for _ in range(rng.choice([0, 0, 1, 3]))]
                o.set_ped_full(ped, [0.0, 1.0, 0.0])
                o.set_subtask(sub)
                o.uc.mem_write(TASK, bytes(0x60))
                o.write(TASK + 8, '<I', SUBTASK)
                o.write(TASK + 0xC, '<i', rng.choice([4, 6]))
                o.write(TASK + 0x10, '<3f', *target)
                o.write(TASK + 0x1C, '<II', 0 if gone else ENTITY, ROUTE)
                o.uc.mem_write(ROUTE, bytes(0x70))
                o.write(ROUTE, '<i', len(points))
                for i, q in enumerate(points):
                    o.write(ROUTE + 4 + 12 * i, '<3f', *q)
                result = o.call(0x657220, PED, this=TASK)
                count = o.read(ROUTE, '<i')[0]
                route = o.read(ROUTE + 4, '<24I')
                names = [n for n, _ in o.record]
                outcome = 0 if result == 0 else (1 if 'route' in names else (2 if 'gostand' in names else 3))
                out.write('N ' + ' '.join(map(str, [sub, int(gone), *map(bits, ped + target), len(points),
                                                    *[bits(c) for q in points for c in q], outcome, count,
                                                    *route[:3 * count]])) + ' ' + record_text(o.record) + '\n')
            # The object scanner (its timer firing) and CEventPotentialWalkIntoObject::AffectsPed.
            for _ in range(3):
                o.reset()
                ped = near(rng, e, 9)
                ped[2] = f(e['position'][2] + rng.uniform(-3, 3))
                target = across(rng, e, ped) if rng.randrange(3) else near(rng, e, 9)
                flags = rng.choice([0, 0, 0, 1, 0x400, 0x401, 0x100])
                uses = rng.choice([1, 1, 1, 0])
                move = rng.choice([4, 4, 6, 1])
                o.set_ped_full(ped, unit2(rng))
                o.write(ENTITY + 0x140, '<I', flags)
                o.write(ENTITY + 0x1C, '<I', uses)
                o.uc.mem_write(GOTO, bytes(0x40))
                o.write(GOTO + 8, '<i', move)
                o.write(GOTO + 0xC, '<3f', *target)
                o.answers = {'simplest': GOTO, 'object': ENTITY}
                now = rng.randrange(10000, 2 ** 30)
                o.write(TIME, '<I', now)
                o.write(SCANNER, '<IIBB', now - 600, 500, 1, 0)
                o.call(0x606890, PED, this=SCANNER)
                raised = [v for n, v in o.record if n == 'walkinto']
                out.write('S ' + ' '.join(map(str, [*map(bits, ped + target), flags, uses, move, len(raised),
                                                    *(raised[0][1:] if raised else [])])) + '\n')
            o.write(ENTITY + 0x140, '<I', 0)
            o.write(ENTITY + 0x1C, '<I', 1)
            for _ in range(2):
                o.reset()
                player, alive = rng.choice([(0, 1), (0, 1), (0, 1), (1, 1), (0, 0)])
                move = rng.choice([4, 4, 1, 6])
                pattached = rng.randrange(10) == 0
                oattached = rng.randrange(10) == 0
                phys = rng.choice([0, 0, 0x20, 0x40])
                valid = rng.randrange(12) != 0
                kind = rng.choice([0, 0, 1, 2, 3, 4])   # no active task, other, 0x3AB, 0x1FE, the other object
                o.set_ped_full(e['position'], [0.0, 1.0, 0.0])
                o.write(PED + 0xFC, '<I', 0x3060123 if pattached else 0)
                o.write(ENTITY + 0xFC, '<I', PED if oattached else 0)
                o.write(ENTITY + 0x40, '<I', phys)
                o.uc.mem_write(EVENT, bytes(0x40))
                o.write(EVENT + 0x14, '<Ii', ENTITY if valid else 0, move)
                task_type = {1: 0x384, 2: 0x3AB, 3: 0x1FE, 4: 0x1FE}.get(kind, 0)
                o.set_subtask(task_type)
                o.uc.mem_write(SUBTASK + 4, bytes(0x40))
                o.write(SUBTASK + 0xC, '<I', ENTITY if kind == 2 else 0x55)
                o.write(SUBTASK + 0x1C, '<I', ENTITY if kind == 3 else 0x55)
                o.answers = {'player': player, 'alive': alive, 'active': SUBTASK if kind else 0}
                affects = o.call(0x4B4950, PED, this=EVENT) & 0xFF
                out.write('A ' + ' '.join(map(str, [player, alive, move, int(pattached), int(oattached), phys,
                                                    int(valid), kind, affects])) + '\n')
            o.write(ENTITY + 0xFC, '<I', 0)
            o.write(ENTITY + 0x40, '<I', 0)
            o.write(PED + 0xFC, '<I', 0)
            # The object case of the collision event scanner.
            for _ in range(2):
                o.reset()
                intensity = f(rng.choice([rng.uniform(0, 3), rng.uniform(0, 300), 1.0, 2.0, 0.5]))
                normal = [f(rng.uniform(-1, 1)), f(rng.uniform(-1, 1)), f(rng.uniform(-1, 1))]
                shift = [f(rng.uniform(-0.2, 0.2)), f(rng.uniform(-0.2, 0.2))]
                mass = f(rng.choice([70.0, 100.0, rng.uniform(40, 120)]))
                standing = rng.choice([0, 1, 1])
                player = rng.choice([0, 0, 1])
                static = rng.choice([0, 0, 1])
                contact = rng.randrange(8) == 0
                move = rng.choice([4, 4, 1, 6])
                o.set_ped_full(e['position'], [0.0, 1.0, 0.0])
                o.write(ENTITY + 0x36, '<B', 4)
                o.write(ENTITY + 0xFC, '<I', 0)
                o.write(PED + 0xD8, '<fI', intensity, ENTITY)
                o.write(PED + 0xE0, '<3f', *normal)
                o.write(PED + 0x550, '<2f', *shift)
                o.write(PED + 0x8C, '<f', mass)
                o.write(PED + 0x46C, '<I', standing)
                o.write(PED + 0x480, '<I', INTEL + 0x200 if player else 0)
                o.write(PED + 0x584, '<I', ENTITY if contact else 0)
                o.uc.mem_write(GOTO, bytes(0x40))
                o.write(GOTO + 8, '<i', move)
                o.answers = {'simplest': GOTO, 'static': static}
                o.uc.mem_write(SCANNER, bytes(0x40))
                o.call(0x604500, PED, INTEL + 0x68, this=SCANNER)
                names = [n for n, _ in o.record]
                light = [v for n, v in o.record if n == 'objcollision']
                out.write('T ' + ' '.join(map(str, [bits(intensity), *map(bits, normal + shift), bits(mass), standing,
                                                    player, static, int(contact), move, int(bool(light)),
                                                    int('heavy' in names),
                                                    *([bits(light[0][1]), light[0][5]] if light else [])])) + '\n')
            o.write(ENTITY + 0x36, '<B', 4 if e['object'] else 2)
            o.write(PED + 0x46C, '<I', 0)
            o.write(PED + 0x480, '<I', 0)
            o.write(PED + 0x584, '<I', 0)
            # CEventVehicleCollision::AffectsPed and ComputeVehicleCollisionResponse (cars only).
            if not e['object']:
                for _ in range(3):
                    o.reset()
                    ped = near(rng, e, 6)
                    fwd = unit2(rng)
                    normal = [f(rng.uniform(-1, 1)), f(rng.uniform(-1, 1)), 0.0]
                    target = across(rng, e, ped) if rng.randrange(2) else near(rng, e, 6)
                    evade = rng.choice([0, 0, 0, 1, 2])
                    alive = rng.choice([1, 1, 1, 0])
                    valid = rng.randrange(12) != 0
                    inveh = rng.randrange(10) == 0
                    vtype = rng.choice([0, 0, 9, 5, 4])
                    goto = rng.choice([1, 1, 0])
                    kind = rng.choice([0, 0, 1, 2, 3, 4])  # none, other, 0x1FC this, 0x1FC other, 0x1F9 this
                    o.set_ped_full(ped, fwd)
                    o.write(PED + 0x46C, '<I', 0x100 if inveh else 0)    # bInVehicle: bit 8
                    o.write(ENTITY + 0x590, '<I', vtype)
                    o.write(ENTITY + 0x4C4, '<II', 0, 0)
                    o.uc.mem_write(EVENT, bytes(0x40))
                    o.write(EVENT + 0xE, '<h', evade)
                    o.write(EVENT + 0x14, '<I', ENTITY if valid else 0)
                    o.write(EVENT + 0x18, '<3f', *normal)
                    o.uc.mem_write(GOTO, bytes(0x40))
                    o.write(GOTO + 8, '<i', 4)
                    o.write(GOTO + 0xC, '<3f', *target)
                    task_type = {1: 0x384, 2: 0x1FC, 3: 0x1FC, 4: 0x1F9}.get(kind, 0)
                    o.set_subtask(task_type)
                    o.uc.mem_write(SUBTASK + 4, bytes(0x40))
                    o.write(SUBTASK + 0xC, '<I', ENTITY if kind == 4 else 0x55)
                    o.write(SUBTASK + 0x1C, '<I', ENTITY if kind == 2 else 0x55)
                    o.answers = {'alive': alive, 'simplest': GOTO, 'gotask': goto, 'active': SUBTASK if kind else 0}
                    affects = o.call(0x4B2EE0, PED, this=EVENT) & 0xFF
                    out.write('V ' + ' '.join(map(str, [*map(bits, ped + fwd + normal + target), evade, alive, int(valid),
                                                        int(inveh), vtype, goto, kind, affects])) + '\n')
                o.write(PED + 0x46C, '<I', 0)
                for _ in range(3):
                    o.reset()
                    speed = rng.choice([0.0, 0.0005, 0.001, 0.0011, 0.03, 0.05, 0.0501, 0.2])
                    a_ = rng.uniform(-math.pi, math.pi)
                    move_speed = [f(speed * math.cos(a_)), f(speed * math.sin(a_)), f(rng.choice([0.0, speed * 0.1]))]
                    evade = rng.choice([0, 0, 0, 1])
                    move = rng.choice([4, 4, 6, 1, 7])
                    direction = rng.choice([0, 0, 1, -1])
                    intensity = f(rng.uniform(0, 50))
                    goto = rng.choice([1, 1, 0])
                    standing_on = rng.randrange(6) == 0
                    heading = [f(rng.uniform(-3, 3))]
                    heading.append(f(heading[0] + rng.choice([0.0, 0.005, 0.0099, 0.01, 0.5])))
                    canjump, group, door = rng.choice([0, 1]), rng.choice([0, 0, 1]), rng.choice([0, 1])
                    ignored = rng.randrange(4) == 0
                    o.set_ped_full(e['position'], [0.0, 1.0, 0.0])
                    o.write(ENTITY + 0x44, '<3f', *move_speed)
                    o.write(PED + 0x128, '<I', ENTITY if ignored else 0)
                    o.write(PED + 0x470, '<I', 0x08000000)
                    o.write(PED + 0x568, '<I', ENTITY if standing_on else 0)
                    o.write(PED + 0x558, '<2f', *heading)
                    o.uc.mem_write(EVENT, bytes(0x40))
                    o.write(EVENT + 0xE, '<h', evade)
                    o.write(EVENT + 0x10, '<fI', intensity, ENTITY)
                    o.write(EVENT + 0x30, '<bb', move, direction)
                    o.uc.mem_write(GOTO, bytes(0x40))
                    o.write(GOTO + 0xC, '<3f', 1.0, 2.0, 3.0)
                    o.uc.mem_write(HANDLER, bytes(0x40))
                    o.write(HANDLER, '<I', PED)
                    o.answers = {'gotask': goto, 'canjump': canjump, 'group': group, 'door': door}
                    o.call(0x4BD6A0, EVENT, 0, GOTO, this=HANDLER)
                    pushed = (o.read(PED + 0x470, '<I')[0] >> 27) & 1
                    o.write(ENTITY + 0x44, '<3f', 0.0, 0.0, 0.0)
                    out.write('R ' + ' '.join(map(str, [*map(bits, move_speed), evade, move, direction, bits(intensity),
                                                        goto, int(standing_on), *map(bits, heading), canjump, group,
                                                        door, int(ignored), pushed])) + ' ' + record_text(o.record) +
                              '\n')
            o.write(PED + 0x568, '<I', 0)
            o.write(PED + 0x128, '<I', 0)
            o.write(PED + 0x470, '<I', 0)
        # CEventHandler::ComputeObjectCollisionResponse and ...PassiveResponse.
        for _ in range(400):
            o.reset()
            passive = rng.randrange(2)
            move = rng.choice([4, 4, 1, 6])
            valid = rng.randrange(8) != 0
            inveh = rng.randrange(6) == 0
            goto = rng.choice([1, 1, 0])
            simplest = rng.choice([GOTO, GOTO, 0])
            o.set_ped_full([0.0, 0.0, 0.0], [0.0, 1.0, 0.0])
            o.write(PED + 0x46C, '<I', 0x100 if inveh else 0)
            o.uc.mem_write(EVENT, bytes(0x40))
            o.write(EVENT + 0x14, '<I', ENTITY if valid else 0)
            if passive:
                o.write(EVENT + 0x18, '<i', move)
            else:
                o.write(EVENT + 0xE, '<h', move)
            o.uc.mem_write(GOTO, bytes(0x40))
            o.write(GOTO + 0xC, '<3f', 1.0, 2.0, 3.0)
            o.uc.mem_write(HANDLER, bytes(0x40))
            o.write(HANDLER, '<I', PED)
            o.answers = {'gotask': goto}
            o.call(0x4BBB90 if passive else 0x4B92B0, EVENT, 0, simplest, this=HANDLER)
            task = o.read(HANDLER + 0x24, '<I')[0]
            out.write('Q ' + ' '.join(map(str, [passive, move, int(valid), int(inveh), goto, int(simplest != 0),
                                                int(task != 0)])) + '\n')
        o.write(PED + 0x46C, '<I', 0)
        # CTaskComplexWander::ScanForBlockedNode (0x671EF0 with 0x66F4C0).
        for _ in range(3000):
            o.reset()
            ped = [f(rng.uniform(-100, 100)), f(rng.uniform(-100, 100)), f(rng.uniform(0, 20))]
            node = [f(ped[0] + rng.uniform(-4, 4)), f(ped[1] + rng.uniform(-4, 4)), f(ped[2] + rng.uniform(-2, 1))]
            blockers = []
            for base, model in ((BLOCKER_A, 410), (BLOCKER_B, 411)):
                present = rng.randrange(4) != 0
                pos = [f(node[0] + rng.uniform(-3, 3)), f(node[1] + rng.uniform(-3, 3)), f(node[2] + rng.uniform(-2, 2))]
                radius = f(rng.uniform(0.2, 4))
                o.uc.mem_write(base, bytes(0x100))
                o.write(base + 0x14, '<I', base + 0x80)
                o.write(base + 0x80 + 0x30, '<3f', *pos)
                o.write(base + 0x22, '<h', model)
                mi = BLOCK_MODELS + 0x100 * (model - 410)
                o.write(0xA9B0C8 + 4 * model, '<I', mi)
                o.write(mi + 0x14, '<I', mi + 0x40)
                o.write(mi + 0x40 + 0x24, '<f', radius)
                blockers.append((present, pos, radius))
            o.set_ped_full(ped, [0.0, 1.0, 0.0])
            o.write(INTEL + 0x124 + 0x4C, '<I', BLOCKER_A if blockers[0][0] else 0)
            o.write(INTEL + 0xD4 + 0x4C, '<I', BLOCKER_B if blockers[1][0] else 0)
            node[2] = f(node[2] - 1.0)    # TakeWidthIntoAccountForWandering's answer; the task adds 1
            o.answers = {'node': node}
            o.write(SCRATCH, '<I', 0)
            blocked = o.call(0x671EF0, PED, SCRATCH, this=TASK) & 0xFF
            out.write('B ' + ' '.join(map(str, [*map(bits, ped + node),
                                                *[x for b in blockers for x in (int(b[0]), *map(bits, b[1]), bits(b[2]))],
                                                blocked])) + '\n')
    # No upstream code is adapted; gta-reversed served as a name map only.
    identity(a.exe, [], a.output, {}, None)


if __name__ == '__main__':
    main()

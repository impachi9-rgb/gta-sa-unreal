"""Player group x86 oracle (docs/notes/player-group.ru.md).

The executable's own instructions over generated cases, with its callees answered by the oracle:

- offset: CTaskComplexGangFollower::CalculateOffsetPosition (0x65ED40) after the formation
  tables' start-up (0x694850); CVector::FromMultiply3x3 runs as it is.
- attack: CPlayerPed::FindPedToAttack (0x60C5F0) over a ped pool; CWorld::FindPlayerCoors,
  CPed::IsPlayer, CPed::IsAlive and CPedGroupMembership::IsMember are answered, CCollision::
  DistToLine runs as it is.
- behaviour: CPlayerPed::ProcessGroupBehaviour (0x60D350) over sequences of steps; the keys,
  FindPlayerVehicle, DisbandPlayerGroup, TellGroupToStartFollowingPlayer and
  MakeThisPedJoinOurGroup are answered and recorded; the cheat flags (0x96917C..E) are read by
  FUN_00609380 itself. The pool is empty, so the Grove peds' acquaintance loop runs no ped.
- join: CPlayerPed::MakeThisPedJoinOurGroup (0x60C840) up to its decision: emulation stops at
  the join path (0x60C9E0) or after the refusal line (0x60CBFC); CStats::FindMaxNumberOfGroupMembers
  and GetStatValue run on the written stats.

Each line: a tag, the inputs, then the results as integers or float bits.
"""
import argparse
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, bits, f32, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_FPCW,
                              UC_X86_REG_FS, UC_X86_REG_GDTR, UC_X86_REG_SS)

BASE = 0x4000000
TASK = BASE
LEADER = BASE + 0x1000
LEADER_MATRIX = BASE + 0x2000
OUT = BASE + 0x3000
POOL = BASE + 0x4000
POOL_FLAGS = BASE + 0x4100
PLAYER = BASE + 0x10000
PLAYER_DATA = BASE + 0x11000
PAD = BASE + 0x12000
TARGET = BASE + 0x13000
PEDS = BASE + 0x20000
PED_SIZE = 0x7C4
RETURN = 0x3000000
TEB = BASE + 0xF0000


class PlayerGroupOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x100000)
        # A thread block for the SEH frames of the prologues (FS:[0]): a GDT with flat code and
        # data and an FS segment at TEB (as prepare_ped_objects_oracle.py sets SS).
        def descriptor(base, limit, access, flags):
            return struct.pack('<HHBBBB', limit & 0xFFFF, base & 0xFFFF, (base >> 16) & 0xFF, access,
                               flags | ((limit >> 16) & 0xF), base >> 24)
        gdt = BASE + 0xE0000
        self.uc.mem_write(gdt, bytes(8) + descriptor(0, 0xFFFFF, 0x9B, 0xC0) + descriptor(0, 0xFFFFF, 0x93, 0xC0) +
                          descriptor(TEB, 0xFFF, 0x93, 0x40))
        self.uc.reg_write(UC_X86_REG_GDTR, (0, gdt, 32 - 1, 0))
        self.uc.reg_write(UC_X86_REG_SS, 0x10)
        self.uc.reg_write(UC_X86_REG_FS, 0x18)
        self.stubs = {}
        self.calls = []
        self.answers = {}
        self.stop_at = {}
        self.stopped = None
        self.passthrough = set()  # stubbed functions that run as they are in this section

        def add(address, pop, handler):
            self.stubs[address] = (pop, handler)
            self.uc.hook_add(UC_HOOK_CODE, self.stub, begin=address, end=address)

        # FindPedToAttack.
        add(0x56E010, 0, self.find_player_coors)                       # CWorld::FindPlayerCoors (cdecl)
        add(0x5DF8F0, 0, lambda a, ecx: self.answers['player'].get(ecx, 0))  # CPed::IsPlayer
        add(0x5E0170, 0, lambda a, ecx: self.answers['alive'].get(ecx, 1))   # CPed::IsAlive
        add(0x5F6A10, 1, lambda a, ecx: self.answers['member'].get(a(0), 0))  # IsMember(ped)
        # ProcessGroupBehaviour.
        add(0x56E0D0, 0, lambda a, ecx: self.answers['vehicle'])        # CWorld::FindPlayerVehicle (cdecl)
        add(0x541190, 0, lambda a, ecx: self.answers['forward'])       # CPad::GetGroupControlForward
        add(0x5411B0, 0, lambda a, ecx: self.answers['back'])          # CPad::GetGroupControlBack
        add(0x60A0A0, 0, lambda a, ecx: self.record('disband'))
        add(0x60A1D0, 3, lambda a, ecx: self.record('tell', a(0) & 0xFF, a(1) & 0xFF, a(2) & 0xFF))
        add(0x60C840, 1, lambda a, ecx: self.record('join', a(0)))
        # MakeThisPedJoinOurGroup.
        add(0x5EFFE0, 6, lambda a, ecx: self.record('say', 'p' if ecx == PLAYER else 'q', a(0), a(1)))
        add(0x681740, 1, lambda a, ecx: self.answers['task'] if a(0) == 1000 else 0)  # FindActiveTaskByType
        add(0x4E3ED0, 0, lambda a, ecx: 0)                                # SetCJMood (cdecl)
        add(0x5F6AA0, 0, lambda a, ecx: self.answers['followers'])       # CountMembersExcludingLeader
        for address, name in [(0x60C9E0, 'joined'), (0x60CBFC, 'refused')]:
            self.stop_at[address] = name
            self.uc.hook_add(UC_HOOK_CODE, self.stop, begin=address, end=address)

    def record(self, *call):
        self.calls.append(call)
        return 0

    def find_player_coors(self, a, ecx):
        self.write(a(0), '<3f', *self.answers['coors'])
        return a(0)

    def stub(self, uc, address, size, data):
        if address in self.passthrough:
            return
        pop, handler = self.stubs[address]
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, '<I')[0]
        result = handler(arg, uc.reg_read(UC_X86_REG_ECX))
        ret = self.read(sp, '<I')[0]
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 4 * pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def stop(self, uc, address, size, data):
        self.stopped = self.stop_at[address]
        uc.emu_stop()

    def run(self, address, *args, this=0):
        self.stopped = None
        self.write(0x20F0000, '<' + 'I' * (len(args) + 1), RETURN, *args)
        self.uc.reg_write(UC_X86_REG_ESP, 0x20F0000)
        self.uc.reg_write(UC_X86_REG_ECX, this)
        self.uc.reg_write(UC_X86_REG_FPCW, 0x7F)
        self.uc.emu_start(address, RETURN, count=5000000)
        eip = self.uc.reg_read(UC_X86_REG_EIP)
        if self.stopped is None and eip != RETURN:
            raise RuntimeError(f'{address:x} stopped at {eip:x}')


def offset_cases(o, rng, out):
    o.call(0x694850, this=0xC196E8)
    table = o.read(0xC196E8, '<33f')
    out.write('table ' + ' '.join(str(bits(v)) for v in table) + '\n')
    for case in range(3000):
        slot = rng.randrange(8)
        move_state = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 4, 6, 7, 1])
        flags = rng.randrange(256)
        snapshot = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        if rng.random() < 0.5:
            # Near the 3 m edge of the snapshot.
            d = rng.choice([0.0, 1.0, 2.999, 3.0, f32(3.0000002), 3.001, 4.0, rng.uniform(0, 6)])
            angle = rng.uniform(0, 6.283)
            import math
            position = [f32(snapshot[0] + d * math.cos(angle)), f32(snapshot[1] + d * math.sin(angle)),
                        snapshot[2]]
        else:
            position = [f32(rng.uniform(-50, 50)) for _ in range(3)]
        offset = [f32(rng.uniform(-3, 3)) for _ in range(3)]
        heading = rng.uniform(-3.2, 3.2)
        import math
        c, s = f32(math.cos(heading)), f32(math.sin(heading))
        matrix = [c, s, 0.0, -s, c, 0.0, 0.0, 0.0, 1.0]
        if rng.random() < 0.2:
            matrix = [f32(rng.uniform(-1, 1)) for _ in range(9)]
        o.uc.mem_write(TASK, bytes(0x50))
        o.uc.mem_write(LEADER, bytes(0x600))
        o.write(TASK + 0x10, '<I', LEADER)
        o.write(TASK + 0x14, '<3f', *snapshot)
        o.write(TASK + 0x20, '<3f', *offset)
        o.write(TASK + 0x3C, '<BB', slot, flags)
        o.write(LEADER + 0x534, '<i', move_state)
        o.write(LEADER + 0x14, '<I', LEADER_MATRIX)
        o.write(LEADER_MATRIX, '<3f', *matrix[0:3])
        o.write(LEADER_MATRIX + 0x10, '<3f', *matrix[3:6])
        o.write(LEADER_MATRIX + 0x20, '<3f', *matrix[6:9])
        o.write(LEADER_MATRIX + 0x30, '<3f', *position)
        o.call(0x65ED40, OUT, this=TASK)
        result = o.read(OUT, '<3I') + o.read(TASK + 0x14, '<3I') + o.read(TASK + 0x20, '<3I') + \
            (o.read(TASK + 0x3D, '<B')[0],)
        fields = [slot, move_state, flags, *map(bits, snapshot), *map(bits, position), *map(bits, offset),
                  *map(bits, matrix), *result]
        out.write('offset ' + ' '.join(map(str, fields)) + '\n')


def attack_cases(o, rng, out):
    o.write(0xB74490, '<I', POOL)
    o.write(PLAYER + 0x480, '<I', PLAYER_DATA)
    o.write(PLAYER_DATA + 0x38, '<i', 0)
    for case in range(3000):
        count = rng.randrange(0, 14)
        coors = [f32(rng.uniform(-100, 100)), f32(rng.uniform(-100, 100)), f32(rng.uniform(0, 30))]
        import math
        a = rng.uniform(-3.2, 3.2)
        front = [f32(math.cos(a)), f32(math.sin(a))]
        if rng.random() < 0.1:
            front = [f32(rng.uniform(-1, 1)), f32(rng.uniform(-1, 1))]
        o.answers = {'coors': coors, 'player': {}, 'alive': {}, 'member': {}}
        o.write(POOL, '<III', PEDS, POOL_FLAGS, count)
        peds = []
        for i in range(count):
            ped = PEDS + i * PED_SIZE
            free = int(rng.random() < 0.1)
            ped_type = rng.choice([0, 4, 5, 6, 7, 8, 8, 9, 10, 12, 16, 17, 18, 19])
            spread = rng.choice([5, 20, 40, 120])
            position = [f32(coors[0] + rng.uniform(-spread, spread)), f32(coors[1] + rng.uniform(-spread, spread)),
                        f32(rng.uniform(0, 30))]
            if rng.random() < 0.15 and peds:
                position = list(peds[-1][2])  # ties: same place as the previous slot
            player = int(rng.random() < 0.08)
            alive = int(rng.random() > 0.1)
            member = int(rng.random() < 0.12)
            use_matrix = rng.randrange(2)
            o.uc.mem_write(ped, bytes(PED_SIZE))
            o.write(POOL_FLAGS + i, '<B', 0x80 if free else 1)
            o.write(ped + 0x598, '<i', ped_type)
            if use_matrix:
                o.write(ped + 0x14, '<I', LEADER_MATRIX + 0x100 + i * 0x40)
                o.write(LEADER_MATRIX + 0x100 + i * 0x40 + 0x30, '<3f', *position)
            else:
                o.write(ped + 0x4, '<3f', *position)
            o.answers['player'][ped] = player
            o.answers['alive'][ped] = alive
            o.answers['member'][ped] = member
            peds.append((free, ped_type, position, player, alive, member))
        o.write(0xB6F9AC, '<2f', *front)
        found = o.call(0x60C5F0, this=PLAYER)
        index = -1 if found == 0 else (found - PEDS) // PED_SIZE
        fields = [count, *map(bits, coors), *map(bits, front)]
        for free, ped_type, position, player, alive, member in peds:
            fields += [free, ped_type, *map(bits, position), player, alive, member]
        out.write('attack ' + ' '.join(map(str, fields + [index])) + '\n')


def behaviour_cases(o, rng, out):
    o.write(0xB74490, '<I', POOL)
    o.write(POOL, '<III', PEDS, POOL_FLAGS, 0)
    o.write(PLAYER + 0x480, '<I', PLAYER_DATA)
    for sequence in range(400):
        o.uc.mem_write(PLAYER_DATA, bytes(0x100))
        flags = rng.choice([0, 0, 0, 0x100])
        o.write(PLAYER_DATA + 0x34, '<I', flags)
        # Every other sequence holds a key down at a fixed step, as the hold-to-disband needs.
        hold = sequence % 2 == 1
        steps = rng.randrange(30, 140) if hold else rng.randrange(5, 90)
        held = rng.choice(['forward', 'back', 'both'])
        fixed = rng.choice([1.0, 1.5, f32(1.6667), 2.0, 0.5, f32(1 / 3), 1.2])
        out.write(f'sequence {steps} {flags}\n')
        for step in range(steps):
            vehicle = int(rng.random() < (0.02 if hold else 0.1))
            forward = int(rng.random() < 0.6)
            back = int(rng.random() < 0.5)
            time_step = rng.choice([1.0, 1.0, 0.5, f32(1 / 3), 2.0, f32(rng.uniform(0.01, 3.0)),
                                    f32(1.2), 1.5, f32(0.99999994), f32(1.0000001)])
            if hold:
                down = step < steps - 3
                forward = int(down and held != 'back')
                back = int(down and held != 'forward')
                time_step = fixed
            mouse = rng.randrange(2)
            target_kind = rng.choice([0, 0, 1, 2, 3])  # none, targeted object, mouse target, both
            ped_type = rng.choice([8, 8, 7, 4, 0, 13])
            entity_type = rng.choice([3, 3, 3, 2, 4])
            cheats = [int(rng.random() < 0.15) for _ in range(3)]
            o.write(0x96917C, '<3B', *cheats)
            o.write(0xB6EC2E, '<B', mouse)
            o.write(0xB7CB58, '<f', time_step)
            o.write(0xB7CB4C, '<I', rng.choice([0, 1, 5, 7, 31, 33]))
            o.uc.mem_write(TARGET, bytes(0x600))
            o.write(TARGET + 0x36, '<B', entity_type)
            o.write(TARGET + 0x598, '<i', ped_type)
            o.write(PLAYER + 0x71C, '<I', TARGET if target_kind in (1, 3) else 0)
            o.write(PLAYER + 0x79C, '<I', TARGET if target_kind in (2, 3) else 0)
            o.answers = {'vehicle': vehicle, 'forward': forward, 'back': back}
            o.calls = []
            o.call(0x60D350, PAD, this=PLAYER)
            fwd, bck = o.read(PLAYER_DATA + 0x8A, '<H')[0], o.read(PLAYER_DATA + 0x88, '<H')[0]
            calls = []
            for call in o.calls:
                if call[0] == 'disband':
                    calls.append('d')
                elif call[0] == 'tell':
                    calls.append(f't{call[1]}{call[2]}{call[3]}')
                elif call[0] == 'join':
                    calls.append('j')
            fields = [vehicle, forward, back, bits(time_step), mouse, target_kind, ped_type, entity_type, *cheats,
                      fwd, bck, ','.join(calls) or '-']
            out.write('step ' + ' '.join(map(str, fields)) + '\n')


def join_cases(o, rng, out):
    o.passthrough = {0x60C840}
    o.write(PLAYER + 0x480, '<I', PLAYER_DATA)
    for case in range(3000):
        drugged = int(rng.random() < 0.1)
        task = int(rng.random() < 0.1)
        ped_type = rng.choice([8, 8, 8, 7, 4, 0])
        cheats = [int(rng.random() < 0.2) for _ in range(3)]
        member = int(rng.random() < 0.1)
        respect = rng.choice([0.0, 9.999999, 10.0, 59.0, 60.0, 159.0, 160.0, 329.0, 330.0, 539.0, 540.0, 799.0,
                              800.0, 1000.0, f32(rng.uniform(0, 1000))])
        script_limit = rng.choice([0, 1, 2, 3, 5, 7, 8, 99, 255])
        city = rng.choice([0, 0, 1, 2, 3])
        followers = rng.randrange(0, 8)
        o.uc.mem_write(PLAYER_DATA, bytes(0x100))
        o.uc.mem_write(TARGET, bytes(0x600))
        o.write(TARGET + 0x478, '<I', 0x400 if drugged else 0)
        o.write(TARGET + 0x47C, '<I', TARGET + 0x500)
        o.write(TARGET + 0x598, '<i', ped_type)
        o.write(PLAYER_DATA + 0x43, '<B', script_limit)
        o.write(0x96917C, '<3B', *cheats)
        o.write(0xB79480, '<f', respect)
        o.write(0xB78E20 + 0xB5 * 4, '<i', city)
        o.answers = {'task': task, 'followers': followers, 'member': {TARGET: member}}
        o.calls = []
        o.run(0x60C840, TARGET, this=PLAYER)
        says = ','.join(f'{c[1]}{c[2]:x}' for c in o.calls if c[0] == 'say') or '-'
        fields = [drugged, task, ped_type, *cheats, member, bits(respect), script_limit, city, followers,
                  o.stopped or 'none', says]
        out.write('join ' + ' '.join(map(str, fields)) + '\n')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('exe', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--upstream', type=Path)
    a = p.parse_args()
    o = PlayerGroupOracle(a.exe)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w', encoding='ascii') as out:
        offset_cases(o, random.Random(0x65ED40), out)
        attack_cases(o, random.Random(0x60C5F0), out)
        behaviour_cases(o, random.Random(0x60D350), out)
        join_cases(o, random.Random(0x60C840), out)
    identity(a.exe, [], a.output, {}, a.upstream)


if __name__ == '__main__':
    main()

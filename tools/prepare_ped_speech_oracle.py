"""Ped speech x86 oracle (tests/ped_speech_comparison.cpp, docs/notes/ped-appear.ru.md).

Runs the executable's own CAEPedSpeechAudioEntity::GetSoundAndBankIDs (0x4E5920) with its phrase
memory (0xB61418), CanWePlayGlobalSpeechContext (0x4E5F10), GetVoice (0x4E3CD0),
GetAudioPedType (0x4E3C60) and CPedModelInfo::IncrementVoice (0x4C7300); also
CAEVehicleAudioEntity::GetVehicleTypeForAudio (0x4F4F00) and the speech of
CTaskSimpleCarSlowDragPedOut::ProcessPed (0x64E0EA..0x64E141 with 0x6497A0, 0x6497F0 and
IsPedFemaleForAudio 0x4E4150).

Substituted: rand (0x821B1E) by the MSVC CRT generator the port uses (CrtRandom), seeded per
case; CPed::Say (0x5EFFE0) records its ped, context and delay and returns -1 for the calls a
case's fail mask names. Everything else is the original instructions, x87 PC=24.

Fixture lines:
  N type name -> voice            (GetVoice)          T name -> type   (GetAudioPedType)
  I min max voice -> voice        (IncrementVoice)
  S type voice female context seed memseed -> result specific sound bank mem0 mem1 seed_after
  P context now global pain next status0..4 -> result next_after
  V typeForName -> result         (GetVehicleTypeForAudio)
  D vtype female seed failmask -> count (jacker context delay)... seed_after
"""
import argparse
import random
import struct
from pathlib import Path

from surfaces_handling_oracle import Oracle, identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDI, UC_X86_REG_EIP,
                               UC_X86_REG_ESI, UC_X86_REG_ESP)

ENT = 0x3060000
MODEL = 0x3061000
NAME = 0x3062000
OUT = 0x3063000
MEMORY = 0xB61418
NEXT_SLOT = 0xB61414
SLOTS = 0xB61C38
NEXT_PLAY = 0xB61670
TIME = 0xB7CB84
VICTIM = 0x3064000
JACKER = 0x3065000
TASK = 0x3066000
VEHICLE = 0x3067000
AUDIO = 0x3068000
# A tVehicleAudioSettings type for names of each GetVehicleTypeForAudio result (car, bike, other).
TYPE_FOR_NAME = {0: 0, 1: 25, 2: 3}
# GetSoundAndBankIDs' bank tables per audio ped type (gen, emg, -, gang, gfd) and counts.
BANKS = {0: (0x8AF700, 0xD1), 1: (0x8BA470, 0x2E), 3: (0x8BE5B8, 0x34), 4: (0x8C4288, 0x12)}
VOICE_NAMES = [(0x8AE6A8, 0x8AF6FC), (0x8BA0D8, 0x8BA470), (0x8BBD40, 0x8BBED0), (0x8BE1A8, 0x8BE5B8),
               (0x8C4120, 0x8C4288)]


def memory_entries(seed, bank):
    # The phrase memory each 'S' case starts from; tests/ped_speech_comparison.cpp builds the same.
    x = seed & 0xFFFFFFFF
    entries = []
    for _ in range(150):
        x = (x * 1103515245 + 12345) & 0xFFFFFFFF
        a = x >> 16
        x = (x * 1103515245 + 12345) & 0xFFFFFFFF
        b = x >> 16
        sound = a % 48
        entries.append((sound, bank if b % 3 else b % 700))
    return entries


class SpeechOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.seed = 1
        self.uc.hook_add(UC_HOOK_CODE, self.rand, begin=0x821B1E, end=0x821B1E)
        self.uc.hook_add(UC_HOOK_CODE, self.say, begin=0x5EFFE0, end=0x5EFFE0)
        self.said = []
        self.fail_mask = 0

    def say(self, uc, address, size, data):
        # CPed::Say(context, delay, probability, overrideSilence, forceAudible, frontEnd): thiscall,
        # the callee pops its six arguments.
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, context, delay = self.read(sp, '<3I')
        ped = uc.reg_read(UC_X86_REG_ECX)
        self.said.append((1 if ped == JACKER else 0 if ped == VICTIM else -1, context & 0xFFFF, delay))
        failed = (self.fail_mask >> (len(self.said) - 1)) & 1
        uc.reg_write(UC_X86_REG_EAX, 0xFFFF if failed else 0)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 24)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def rand(self, uc, address, size, data):
        self.seed = (self.seed * 214013 + 2531011) & 0xFFFFFFFF
        sp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EAX, (self.seed >> 16) & 0x7FFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def text(self, address):
        raw = bytes(self.uc.mem_read(address, 64))
        return raw[:raw.index(0)].decode('ascii')

    def voice(self, name, ped_type):
        self.uc.mem_write(NAME, name.encode('ascii') + b'\0')
        result = self.call(0x4E3CD0, NAME, ped_type) & 0xFFFF
        return result - 0x10000 if result >= 0x8000 else result

    def ped_type(self, name):
        self.uc.mem_write(NAME, name.encode('ascii') + b'\0')
        result = self.call(0x4E3C60, NAME) & 0xFFFF
        return result - 0x10000 if result >= 0x8000 else result

    def increment(self, low, high, voice):
        self.write(MODEL + 0x3E, '<3h', low, high, voice)
        self.call(0x4C7300, this=MODEL)
        return self.read(MODEL + 0x42, '<h')[0]

    def sound(self, ped_type, voice, female, context, seed, memseed, bank):
        self.uc.mem_write(ENT, bytes(0x100))
        self.write(ENT + 0x92, '<3h', ped_type, voice, female)
        for i, (s, b) in enumerate(memory_entries(memseed, bank)):
            self.write(MEMORY + 4 * i, '<2h', s, b)
        self.write(OUT, '<h', -7)
        self.seed = seed
        result = self.call(0x4E5920, context, OUT, this=ENT) & 0xFFFF
        result = result - 0x10000 if result >= 0x8000 else result
        specific = self.read(OUT, '<h')[0]
        sound, bank_out = self.read(ENT + 0xA4, '<2h')
        mem = self.read(MEMORY, '<4h')
        return result, specific, sound, bank_out, mem[0], mem[1], self.seed

    def can_play(self, context, now, global_time, pain_time, next_slot, statuses):
        self.uc.mem_write(ENT, bytes(0x100))
        self.write(0xB613FC, '<2B', 0, 0)
        for i, status in enumerate(statuses):
            self.write(SLOTS + 0x1C * i, '<h', status)
        self.write(NEXT_SLOT, '<h', next_slot)
        self.write(TIME, '<I', now)
        if 0 <= context < 0x168:
            self.write(NEXT_PLAY + 4 * context, '<I', global_time)
        if 0x154 <= context <= 0x166:
            self.write(ENT + 0xB4 + 4 * (context - 0x154), '<I', pain_time)
        result = self.call(0x4E5F10, context & 0xFFFFFFFF, this=ENT) & 0xFFFF
        result = result - 0x10000 if result >= 0x8000 else result
        return result, self.read(NEXT_SLOT, '<h')[0]


    def vehicle_type(self, type_for_name):
        self.uc.mem_write(AUDIO, bytes(0x100))
        self.write(AUDIO + 0x4, '<I', VEHICLE)
        self.write(AUDIO + 0x9C, '<b', type_for_name)
        self.write(AUDIO + 0xA4, '<B', 1)
        result = self.call(0x4F4F00, this=AUDIO) & 0xFFFF
        return result - 0x10000 if result >= 0x8000 else result

    def slow_drag(self, vehicle_type, female, seed, fail_mask):
        for block in (VICTIM, JACKER, TASK, VEHICLE):
            self.uc.mem_write(block, bytes(0x1000))
        self.write(VEHICLE + 0x138 + 0x4, '<I', VEHICLE)
        self.write(VEHICLE + 0x138 + 0x9C, '<b', TYPE_FOR_NAME[vehicle_type])
        self.write(VEHICLE + 0x138 + 0xA4, '<B', 1)
        self.write(VICTIM + 0x294, '<I', 0x85F310)  # CAEPedSpeechAudioEntity's vtable
        self.write(VICTIM + 0x294 + 0x90, '<B', 1)
        self.write(VICTIM + 0x294 + 0x96, '<B', female)
        self.write(TASK + 0x10, '<I', VEHICLE)
        self.seed = seed
        self.said = []
        self.fail_mask = fail_mask
        self.uc.reg_write(UC_X86_REG_ESP, 0x20f0000)
        self.uc.reg_write(UC_X86_REG_EDI, VICTIM)
        self.uc.reg_write(UC_X86_REG_EBX, JACKER)
        self.uc.reg_write(UC_X86_REG_ESI, TASK)
        self.uc.emu_start(0x64E0EA, 0x64E141, count=100000)
        if self.uc.reg_read(UC_X86_REG_EIP) != 0x64E141:
            raise RuntimeError('the slow drag speech did not reach 0x64E141')
        return [len(self.said)] + [v for call in self.said for v in call] + [self.seed]


def prepare(args):
    o = SpeechOracle(args.exe)
    rng = random.Random(0x53504B48)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str, v)) + '\n')
        for ped_type, (start, end) in enumerate(VOICE_NAMES):
            names = [o.text(a) for a in range(start, end, 20)]
            for name in names + ['VOICE_GEN_NOBODY', 'voice_gen_male01', names[0] + 'X']:
                for t in (ped_type, (ped_type + 1) % 5):
                    emit('N', t, name, o.voice(name, t))
        for name in ['PED_TYPE_GEN', 'PED_TYPE_EMG', 'PED_TYPE_PLAYER', 'PED_TYPE_GANG', 'PED_TYPE_GFD',
                     'PED_TYPE_SPC', 'PED_TYPE_COP', 'ped_type_gen']:
            emit('T', name, o.ped_type(name))
        for _ in range(500):
            low, high = rng.randrange(-2, 30), rng.randrange(-2, 30)
            voice = rng.randrange(-2, 32)
            emit('I', low, high, voice, o.increment(low, high, voice))
        contexts = list(range(-2, 362))
        for _ in range(8000):
            # Only what a ped can hold: a voice GetVoice found in its type's names (the exe does not
            # bound it and reads past the tables otherwise); special peds (5) take
            # GetVoiceAndTypeForSpecialPed, not ported; the player's own voice follows CJ's mood.
            ped_type = rng.choice([0, 0, 0, 1, 3, 4, 2])
            count = BANKS.get(ped_type, (0, 1))[1]
            voice = rng.randrange(count)
            female = rng.randrange(2)
            context = rng.choice(contexts) if rng.randrange(3) else rng.choice(
                [28, 45, 15, 22, 21, 0x158, 0x159, 0x15B, 0x15A, 0x15F])
            if ped_type == 2:
                context = rng.randrange(0x154, 0x167)
            if ped_type in BANKS and 0 <= voice < count:
                bank = struct.unpack('<h', o.image.read(BANKS[ped_type][0] + 2 * voice, 2))[0]
            else:
                bank = rng.choice([144, 145, 146])
            seed, memseed = rng.getrandbits(32), rng.getrandbits(32)
            emit('S', ped_type, voice, female, context, seed, memseed, bank,
                 *o.sound(ped_type, voice, female, context & 0xFFFF, seed, memseed, bank))
        # Long ranges (20 sounds or more) with a memory that holds most of them: the 20 tries and
        # the oldest-remembered fallback.
        table = o.image.read(0x8AF8A8, 0x68 * 0xD1 * 2)
        lookup = o.image.read(0x8C6A68, 16 * 400)
        to_global = {}
        for i in range(400):
            entry = struct.unpack('<8h', lookup[16 * i:16 * i + 16])
            if entry[0] == -1:
                break
            if entry[1] >= 0:
                to_global.setdefault(entry[1], entry[0])
        long_ranges = [(to_global[c], v) for c in range(0x68) for v in range(0xD1)
                       if c in to_global and table[(c * 0xD1 + v) * 2] != 0xFF
                       and table[(c * 0xD1 + v) * 2 + 1] - table[(c * 0xD1 + v) * 2] >= 19]
        for _ in range(600):
            context, voice = rng.choice(long_ranges)
            bank = struct.unpack('<h', o.image.read(BANKS[0][0] + 2 * voice, 2))[0]
            seed, memseed = rng.getrandbits(32), rng.getrandbits(32)
            female = rng.randrange(2)
            emit('S', 0, voice, female, context, seed, memseed, bank,
                 *o.sound(0, voice, female, context, seed, memseed, bank))
        for _ in range(3000):
            context = rng.choice(contexts + [28, 45, 0x158, 0x159, 0x166, 0x167, 0x168])
            now = rng.randrange(0, 1 << 31)
            global_time = now + rng.choice([-1, 0, 1, 5000, -5000])
            pain_time = now + rng.choice([-1, 0, 1, 5000, -5000])
            statuses = [rng.choice([0, 0, 0, 1, 2, 3, 4, 5]) for _ in range(5)]
            next_slot = rng.randrange(5)
            emit('P', context, now, global_time & 0xFFFFFFFF, pain_time & 0xFFFFFFFF, next_slot, *statuses,
                 *o.can_play(context, now, global_time & 0xFFFFFFFF, pain_time & 0xFFFFFFFF, next_slot, statuses))
        for type_for_name in range(-128, 128):
            emit('V', type_for_name, o.vehicle_type(type_for_name))
        for _ in range(600):
            vehicle_type, female = rng.randrange(3), rng.randrange(2)
            seed, fail_mask = rng.getrandbits(32), rng.randrange(4)
            emit('D', vehicle_type, female, seed, fail_mask, *o.slow_drag(vehicle_type, female, seed, fail_mask))
    identity(args.exe, [], args.output, {}, None)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

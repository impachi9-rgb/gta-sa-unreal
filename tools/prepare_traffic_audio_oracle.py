"""Run the traffic vehicles' engine and horn decisions of the 1.0 US executable in Unicorn for
tests/traffic_audio_comparison.cpp.

Functions run as they are, with what they call recorded instead of run:
  slots  CAEVehicleAudioEntity::RequestBankSlot (0x4F4D10), DemandBankSlot (0x4F4E60) and
         StoppedUsingBankSlot (0x4F4DF0) over sequences of requests from a random table of the ten
         dummy engine slots (0xB6B9A0) and its round-robin start (0xB6B998). Recorded: the bank
         loads (L:bank,slot; CancelSoundsInBankSlot is checked to come with each), every result
         (O:) and the table after the sequence (T:).
  dummy  CAEVehicleAudioEntity::ProcessDummyVehicleEngine (0x501480) with
         ProcessDummyStateTransition (0x4FCA10), the volume and frequency functions
         (0x4F51F0..0x4F54F0), StartVehicleEngineSound (0x4F7F20), UpdateVehicleEngineSound,
         GetPiecewiseLinear and AudioLog10 as they are, step after step of a generated drive.
         Recorded per step: bank slot requests (Q:bank -> the scripted answer), bank queries
         (A:bank,slot), the start-engine event (E:67), each new sound (S:slot,sfx,volume,rolloff,
         speed,doppler,flags; RequestNewSound sometimes gives none), each stopped engine sound
         (X:type), the gear flag (G), then the engine sounds held (V:type,speed,volume) and the
         state (F:state,fadeIn,fadeOut,slot).
  player CAEVehicleAudioEntity::ProcessPlayerVehicleEngine (0x4FBB10) with what it calls
         (GetVolForPlayerEngineSound 0x4F5D00, GetFreqForPlayerEngineSound 0x4F8070, GetFreqForIdle,
         RequestNewPlayerCarEngineSound 0x4F7A50, CancelVehicleEngineSound 0x4F55C0,
         JustFinishedAccelerationLoop 0x4F5E50, IsAccInhibited*, UpdateVehicleEngineSound) as they
         are, step after step of a generated drive of a car or a bike. GetAccelAndBrake (0x4F5080)
         is replaced by the scripted pedals, CCullZones::DoExtraAirResistanceForPlayer (0x72DDD0)
         by a scripted answer (W:answer). Before each step the held acceleration loop's position
         moves on, as UpdateParameters (0x4FB6C0) does. Recorded per step as for dummy (the new
         sound also with its play position), then the engine sounds 1..5 held and the entity's
         engine fields (P:state,gear,cruise,+0xD0,+0xD4,+0x148,+0x14A,+0x14C,+0x14E,+0x150,+0x154).
  horn   CAEVehicleAudioEntity::GetHornState (0x4F61E0): sounds stopped, alarm, status, horn
         counter and pattern, the scripted random number (R:min,max,value).
  carhorn CAutomobile::PlayCarHorn (0x6A3770) with a scripted rand() (D:value) and CPed::Say
         recorded (Y:context).
  light  CAutomobile::HasCarStoppedBecauseOfLight (0x44D520 -> 0x156E9C0) on generated path
         areas (0x96F854 nodes, 0x96FA94 links, 0x96FDF4 navigation links, 0x96F974 navigation
         nodes); and PlayHornIfNecessary (0x6A3820) on the same, through the vehicle's vtable
         slot 0xD8 to PlayCarHorn.

Floats are written as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

REQUEST_BANK_SLOT = 0x4F4D10
DEMAND_BANK_SLOT = 0x4F4E60
STOPPED_USING_BANK_SLOT = 0x4F4DF0
PROCESS_DUMMY_ENGINE = 0x501480
GET_HORN_STATE = 0x4F61E0
PLAY_CAR_HORN = 0x6A3770
PLAY_HORN_IF_NECESSARY = 0x6A3820
HAS_CAR_STOPPED_BECAUSE_OF_LIGHT = 0x44D520

CANCEL_SOUNDS_IN_BANK_SLOT = 0x4EFC60
LOAD_SOUND_BANK = 0x4D88A0
IS_SOUND_BANK_LOADED = 0x4D88C0
ADD_AUDIO_EVENT = 0x4F6420
SOUND_INITIALISE = 0x4EFE50
REQUEST_NEW_SOUND = 0x4EFB10
SOUND_STOP = 0x4EF1C0
SOUND_DESTRUCTOR = 0x4EF660
RANDOM_INT = 0x4D9C10
CRT_RAND = 0x821B1E
PED_SAY = 0x5EFFE0
PROCESS_PLAYER_ENGINE = 0x4FBB10
GET_ACCEL_AND_BRAKE = 0x4F5080
EXTRA_AIR_RESISTANCE = 0x72DDD0
TIMER_MS = 0xB7CB84
STATIC_INITIALISERS = (0x84CE30, 0x84CE50, 0x84CE70, 0x84CE90)
# The spans the player's engine reads (0xB6BA30..0xB6BA68).
PLAYER_STATIC_INITIALISERS = (0x84CEB0, 0x84CED0, 0x84CEF0, 0x84CF10, 0x84CF20, 0x84CF40, 0x84CF60, 0x84CF80,
                              0x84CFA0, 0x84CFC0, 0x84CFE0, 0x84CFF0, 0x84D010, 0x84D030, 0x84D050)

DUMMY_SLOTS = 0xB6B9A0
NEXT_DUMMY_SLOT = 0xB6B998
PATH_NODES = 0x96F854
PATH_NAVI_NODES = 0x96F974
PATH_LINKS = 0x96FA94
PATH_NAVI_LINKS = 0x96FDF4

# The pseudo-calls a hooked call is replaced by, and the bytes of arguments each removes.
HOOKS = {REQUEST_BANK_SLOT: 0, CANCEL_SOUNDS_IN_BANK_SLOT: 8, LOAD_SOUND_BANK: 8, IS_SOUND_BANK_LOADED: 8,
         ADD_AUDIO_EVENT: 8, SOUND_INITIALISE: 56, REQUEST_NEW_SOUND: 4, SOUND_STOP: 0, SOUND_DESTRUCTOR: 0,
         RANDOM_INT: 0, CRT_RAND: 0, PED_SAY: 24, GET_ACCEL_AND_BRAKE: 4, EXTRA_AIR_RESISTANCE: 0}
VEHICLE_POSITION = (2488.5, -1666.25, 13.375)


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(bits):
    return f'{bits:08x}'


class TrafficAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        for initialiser in STATIC_INITIALISERS + PLAYER_STATIC_INITIALISERS:
            self.call(initialiser)
        self.player_mode = False
        self.entity = self.alloc(bytes(0x300))
        self.matrix = self.alloc(bytes(0x30) + struct.pack('<3f', *VEHICLE_POSITION) + bytes(0x10))
        self.vehicle = self.alloc(bytes(0x14) + struct.pack('<I', self.matrix) + bytes(0x900))
        self.transmission = self.alloc(bytes(0x100))
        self.params = self.alloc(bytes(0x80))
        self.vtable = self.alloc(bytes(0x100))
        self.driver = self.alloc(bytes(0x800))
        self.uc.mem_write(self.vtable + 0xD8, struct.pack('<I', PLAY_CAR_HORN))
        self.sounds = [self.alloc(bytes(0x80)) for _ in range(4096)]
        self.next_sound = 0
        self.mode = None
        self.calls = []
        self.hooked = set()
        self.state = {}

    def hook_calls(self, addresses):
        for address in addresses:
            if address not in self.hooked:
                self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)
                self.hooked.add(address)

    def engine_sound_type(self, sound):
        for kind in range(12):
            held, = self.read(self.entity + 0xE8 + kind * 8, '<I')
            if held == sound:
                return kind
        return -1

    def hook(self, uc, address, size, _):
        if self.mode is None or address not in self.mode:
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<14I')
        result = 0
        if address == REQUEST_BANK_SLOT:
            bank = args[0] & 0xFFFF
            self.calls.append(f'Q:{struct.unpack("<h", struct.pack("<H", bank))[0]}')
            result = self.state['request'] & 0xFFFF
        elif address == CANCEL_SOUNDS_IN_BANK_SLOT:
            self.pending_cancel = args[0] & 0xFFFF
        elif address == LOAD_SOUND_BANK:
            if self.pending_cancel != args[1] & 0xFFFF:
                raise RuntimeError('a bank was loaded without its slot cancelled')
            self.pending_cancel = None
            self.calls.append(f'L:{args[0] & 0xFFFF},{args[1] & 0xFFFF}')
        elif address == IS_SOUND_BANK_LOADED:
            self.calls.append(f'A:{args[0] & 0xFFFF},{args[1] & 0xFFFF}')
            if self.player_mode:
                result = int(self.state['player_loaded' if args[1] & 0xFFFF == 40 else 'dummy_loaded'])
            else:
                result = int(self.state['loaded'])
        elif address == ADD_AUDIO_EVENT:
            self.calls.append(f'E:{args[0]:x}')
        elif address == SOUND_INITIALISE:
            self.pending = (ecx, args)
            if self.player_mode:
                # The part of CAESound::Initialise the recorded play position depends on.
                self.uc.mem_write(ecx + 0x5C, b'\0\0')
        elif address == REQUEST_NEW_SOUND:
            sound, init = self.pending
            if args[0] != sound:
                raise RuntimeError('a sound was requested that was not initialised')
            slot, sfx, entity = init[0], init[1], init[2]
            if entity != self.entity:
                raise RuntimeError('the sound belongs to another entity')
            if init[3:6] != tuple(f32(v) for v in VEHICLE_POSITION):
                raise RuntimeError('the sound is not at the vehicle')
            volume, rolloff, speed = self.read(sound + 0x14, '<3I')
            flags, = self.read(sound + 0x56, '<H')
            doppler = init[9]
            fields = [str(struct.unpack('<h', struct.pack('<H', slot & 0xFFFF))[0]), str(sfx & 0xFFFF), hexf(volume),
                      hexf(rolloff), hexf(speed), hexf(doppler), str(flags)]
            if self.player_mode:
                fields.append(str(self.read(sound + 0x5C, '<h')[0]))
            self.calls.append('S:' + ','.join(fields))
            if self.state['fail']:
                result = 0
            else:
                # CAESoundManager::RequestNewSound copies the caller's sound into one of its own.
                result = self.sounds[self.next_sound]
                self.next_sound += 1
                self.uc.mem_write(result, bytes(self.uc.mem_read(sound, 0x80)))
                if self.player_mode:
                    self.uc.mem_write(result + 0x70, struct.pack('<h', self.state['length']))
        elif address == SOUND_STOP:
            self.calls.append(f'X:{self.engine_sound_type(ecx)}')
        elif address == SOUND_DESTRUCTOR:
            pass
        elif address == RANDOM_INT:
            low, high = struct.unpack('<2i', struct.pack('<2I', args[0], args[1]))
            result = self.state['random']
            self.calls.append(f'R:{low},{high},{result}')
        elif address == CRT_RAND:
            result = self.state['rand']
            self.calls.append(f'D:{result}')
        elif address == GET_ACCEL_AND_BRAKE:
            self.uc.mem_write(args[0] + 0x20, struct.pack('<2h', self.state['accel'], self.state['brake']))
        elif address == EXTRA_AIR_RESISTANCE:
            result = int(self.state['air'])
            self.calls.append(f'W:{result}')
        elif address == PED_SAY:
            if ecx != self.driver:
                raise RuntimeError('someone else speaks')
            self.calls.append(f'Y:{args[0] & 0xFFFF:x}')
        uc.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    # --- slots ---------------------------------------------------------------------------------

    def slots(self, table, nxt, ops):
        self.mode = {CANCEL_SOUNDS_IN_BANK_SLOT, LOAD_SOUND_BANK}
        self.hook_calls(self.mode)
        self.pending_cancel = None
        self.uc.mem_write(DUMMY_SLOTS, b''.join(struct.pack('<2h', b, r) for b, r in table))
        self.uc.mem_write(NEXT_DUMMY_SLOT, struct.pack('<h', nxt))
        self.calls = []
        for op, value in ops:
            if op == 'S':
                self.call(STOPPED_USING_BANK_SLOT, value & 0xFFFF)
                self.calls.append('O:-')
            else:
                result = self.call(REQUEST_BANK_SLOT if op == 'R' else DEMAND_BANK_SLOT, value & 0xFFFF)
                self.calls.append(f'O:{struct.unpack("<h", struct.pack("<H", result & 0xFFFF))[0]}')
        after = self.read(DUMMY_SLOTS, '<20h')
        nxt_after, = self.read(NEXT_DUMMY_SLOT, '<h')
        self.calls.append('T:' + ','.join(map(str, after)) + f',{nxt_after}')
        self.mode = None
        return self.calls

    # --- dummy engine --------------------------------------------------------------------------

    def dummy_start(self, model, bank, slot, state, fade_in, fade_out, offset, general):
        e = self.entity
        self.next_sound = 0
        self.uc.mem_write(e, bytes(0x300))
        self.uc.mem_write(e + 0x4, struct.pack('<I', self.vehicle))
        self.uc.mem_write(e + 0xA0, struct.pack('<I', offset))
        self.uc.mem_write(e + 0xA9, struct.pack('<B', state))
        self.uc.mem_write(e + 0xD8, struct.pack('<I', general))
        self.uc.mem_write(e + 0xDC, struct.pack('<h', bank))
        self.uc.mem_write(e + 0xE0, struct.pack('<h', slot))
        self.uc.mem_write(e + 0x23C, struct.pack('<2I', fade_in, fade_out))
        self.uc.mem_write(self.vehicle + 0x22, struct.pack('<h', model))

    def dummy_step(self, step):
        self.mode = {REQUEST_BANK_SLOT, IS_SOUND_BANK_LOADED, ADD_AUDIO_EVENT, SOUND_INITIALISE, REQUEST_NEW_SOUND,
                     SOUND_STOP, SOUND_DESTRUCTOR}
        self.hook_calls(self.mode)
        v = self.vehicle
        self.uc.mem_write(v + 0x36, struct.pack('<B', step['status'] << 3))
        flags = 0x10 if step['engine'] else 0
        self.uc.mem_write(v + 0x428, struct.pack('<B', flags))
        self.uc.mem_write(v + 0x42B, struct.pack('<B', 0x40 if step['drowning'] else 0))
        self.uc.mem_write(v + 0x4C8, struct.pack('<I', self.driver if step['towing'] else 0))
        self.uc.mem_write(self.transmission + 0x58, struct.pack('<I', step['max']))
        self.uc.mem_write(self.params + 0x10, struct.pack('<2I', v, self.transmission if step['gearbox'] else 0))
        self.uc.mem_write(self.params + 0x1C, struct.pack('<I', step['speed']))
        self.uc.mem_write(DUMMY_SLOTS, b''.join(struct.pack('<2h', b, 1) for b in step['table']))
        self.state = step
        self.calls = []
        self.call(PROCESS_DUMMY_ENGINE, self.params, ecx=self.entity)
        gear, = self.read(v + 0x42B, '<B')
        if gear & 0x20:
            self.calls.append('G')
        for kind in (1, 2):
            sound, = self.read(self.entity + 0xE8 + kind * 8, '<I')
            if sound:
                volume, speed = self.read(sound + 0x14, '<I4xI')
                self.calls.append(f'V:{kind},{hexf(speed)},{hexf(volume)}')
        state, = self.read(self.entity + 0xA9, '<B')
        fade_in, fade_out = self.read(self.entity + 0x23C, '<2I')
        slot, = self.read(self.entity + 0xE0, '<h')
        self.calls.append(f'F:{state},{hexf(fade_in)},{hexf(fade_out)},{slot}')
        self.mode = None
        return self.calls

    # --- the player's engine -------------------------------------------------------------------

    def player_start(self, case):
        e = self.entity
        self.next_sound = 0
        if not hasattr(self, 'car'):
            self.car = self.alloc(bytes(0x1000))
        car = self.car
        self.uc.mem_write(car, bytes(0x1000))
        self.uc.mem_write(car + 0x14, struct.pack('<I', self.matrix))
        self.uc.mem_write(car + 0x22, struct.pack('<h', case['model']))
        self.uc.mem_write(e, bytes(0x300))
        self.uc.mem_write(e + 0x4, struct.pack('<I', car))
        self.uc.mem_write(e + 0x80, struct.pack('<b', case['sound_type']))
        self.uc.mem_write(e + 0xA0, struct.pack('<I', case['offset']))
        self.uc.mem_write(e + 0xA9, struct.pack('<BB', case['state'], case['gear']))
        self.uc.mem_write(e + 0xAC, struct.pack('<I', case['cruise']))
        self.uc.mem_write(e + 0xB0, struct.pack('<B', case['single']))
        self.uc.mem_write(e + 0xD0, struct.pack('<2I', case['until_acc'], case['until_crz']))
        self.uc.mem_write(e + 0xD8, struct.pack('<I', case['general']))
        self.uc.mem_write(e + 0xDC, struct.pack('<3h', case['dummy_bank'], case['player_bank'], case['slot']))
        self.uc.mem_write(e + 0x148, struct.pack('<4hIh', -1, -1, case['frames'], case['percent'], case['stopped_time'],
                                                 case['stopped_position']))
        self.uc.mem_write(e + 0x244, struct.pack('<B3xI', case['nitro'], case['nitro_level']))
        gears = b''.join(struct.pack('<3I', *g) for g in case['gears'])
        self.uc.mem_write(self.transmission, bytes(0x100))
        self.uc.mem_write(self.transmission, gears)
        self.uc.mem_write(self.transmission + 0x4A, struct.pack('<B', case['gear_count']))
        self.uc.mem_write(self.transmission + 0x58, struct.pack('<I', case['max']))

    def player_step(self, step, case):
        self.mode = {IS_SOUND_BANK_LOADED, ADD_AUDIO_EVENT, SOUND_INITIALISE, REQUEST_NEW_SOUND, SOUND_STOP,
                     SOUND_DESTRUCTOR, GET_ACCEL_AND_BRAKE, EXTRA_AIR_RESISTANCE}
        self.hook_calls(self.mode)
        self.player_mode = True
        car, e = self.car, self.entity
        flags = (0x10 if step['engine'] else 0) | (0x20 if step['handbrake'] else 0)
        self.uc.mem_write(car + 0x428, struct.pack('<B', flags))
        self.uc.mem_write(car + 0x42B, struct.pack('<B', 0x40 if step['drowning'] else 0))
        self.uc.mem_write(car + 0x4C8, struct.pack('<I', self.driver if step['towing'] else 0))
        self.uc.mem_write(car + 0x4C, struct.pack('<I', step['move_z']))
        self.uc.mem_write(car + 0x4B4, struct.pack('<B', step['gear']))
        self.uc.mem_write(car + 0x4BC, struct.pack('<I', step['spin']))
        if case['vehicle_type'] == 9:
            self.uc.mem_write(car + 0x805, struct.pack('<B', step['wheels']))
            self.uc.mem_write(car + 0x7B8, struct.pack('<I', step['previous']))
            self.uc.mem_write(car + 0x648, struct.pack('<I', step['lean']))
            self.uc.mem_write(car + 0x614, struct.pack('<B', 0x20 if step['boost'] else 0))
        else:
            self.uc.mem_write(car + 0x961, struct.pack('<B', step['wheels']))
            self.uc.mem_write(car + 0x8B0, struct.pack('<I', step['previous']))
        self.uc.mem_write(self.params, bytes(0x80))
        self.uc.mem_write(self.params + 0x4, struct.pack('<I', case['vehicle_type']))
        self.uc.mem_write(self.params + 0x10, struct.pack('<2I', car, self.transmission))
        self.uc.mem_write(self.params + 0x1C, struct.pack('<I', step['speed']))
        self.uc.mem_write(TIMER_MS, struct.pack('<I', step['time']))
        held, = self.read(e + 0x108, '<I')
        if held:
            position, = self.read(e + 0x148, '<h')
            self.uc.mem_write(e + 0x148, struct.pack('<2h', step['position'], position))
        self.state = step
        self.calls = []
        self.call(PROCESS_PLAYER_ENGINE, self.params, ecx=e)
        gear_flag, = self.read(car + 0x42B, '<B')
        if gear_flag & 0x20:
            self.calls.append('G')
        for kind in range(1, 6):
            sound, = self.read(e + 0xE8 + kind * 8, '<I')
            if sound:
                volume, speed = self.read(sound + 0x14, '<I4xI')
                self.calls.append(f'V:{kind},{hexf(speed)},{hexf(volume)}')
        state, gear = self.read(e + 0xA9, '<BB')
        cruise, = self.read(e + 0xAC, '<I')
        until_acc, until_crz = self.read(e + 0xD0, '<2I')
        now, before, frames, percent, stopped_time, stopped_position = self.read(e + 0x148, '<4hIh')
        self.calls.append(f'P:{state},{gear},{hexf(cruise)},{until_acc},{until_crz},{now},{before},{frames},'
                          f'{percent},{stopped_time},{stopped_position}')
        self.mode = None
        self.player_mode = False
        return self.calls

    # --- horns ---------------------------------------------------------------------------------

    def horn(self, stopped, alarm, status, counter, pattern, value):
        self.mode = {RANDOM_INT}
        self.hook_calls(self.mode)
        v = self.vehicle
        self.uc.mem_write(self.entity + 0xA8, struct.pack('<B', stopped))
        self.uc.mem_write(self.params + 0x10, struct.pack('<I', v))
        self.uc.mem_write(v + 0x45C, struct.pack('<h', alarm))
        self.uc.mem_write(v + 0x36, struct.pack('<B', status << 3))
        self.uc.mem_write(v + 0x514, struct.pack('<IB', counter, pattern))
        out = self.alloc(bytes(4))
        self.uc.mem_write(out, b'\x55')
        self.state = {'random': value}
        self.calls = []
        self.call(GET_HORN_STATE, out, self.params, ecx=self.entity)
        on, = self.read(out, '<B')
        counter_after, pattern_after = self.read(v + 0x514, '<IB')
        self.calls.append(f'H:{on},{counter_after},{pattern_after}')
        self.mode = None
        return self.calls

    def vehicle_horn(self, alarm, status, counter, timer, driver, flags):
        v = self.vehicle
        self.uc.mem_write(v, struct.pack('<I', self.vtable))
        self.uc.mem_write(v + 0x45C, struct.pack('<h', alarm))
        self.uc.mem_write(v + 0x36, struct.pack('<B', status << 3))
        self.uc.mem_write(v + 0x514, struct.pack('<IBB', counter, 0, timer))
        self.uc.mem_write(v + 0x460, struct.pack('<I', self.driver if driver else 0))
        self.uc.mem_write(v + 0x3DB, struct.pack('<B', flags))

    def horn_after(self):
        counter, timer = self.read(self.vehicle + 0x514, '<I1xB')
        self.calls.append(f'C:{counter},{timer}')

    def carhorn(self, alarm, status, counter, timer, driver, flags, rand):
        self.mode = {CRT_RAND, PED_SAY}
        self.hook_calls(self.mode)
        self.vehicle_horn(alarm, status, counter, timer, driver, flags)
        self.state = {'rand': rand}
        self.calls = []
        self.call(PLAY_CAR_HORN, ecx=self.vehicle)
        self.horn_after()
        self.mode = None
        return self.calls

    # --- traffic lights ------------------------------------------------------------------------

    def write_graph(self, graph):
        for table in (PATH_NODES, PATH_NAVI_NODES, PATH_LINKS, PATH_NAVI_LINKS):
            self.uc.mem_write(table, bytes(4 * 64))
        for index, area in graph.items():
            nodes = b''
            for base, count in area['nodes']:
                nodes += bytes(0x10) + struct.pack('<h', base) + bytes(6) + struct.pack('<I', count) + bytes(0)
            links = b''.join(struct.pack('<2H', a, n) for a, n in area['links'])
            navi_links = b''.join(struct.pack('<H', n) for n in area['navi_links'])
            navi = b''.join(bytes(12) + struct.pack('<H', f) for f in area['navi'])
            self.uc.mem_write(PATH_NODES + 4 * index, struct.pack('<I', self.alloc(nodes or b'\0')))
            self.uc.mem_write(PATH_LINKS + 4 * index, struct.pack('<I', self.alloc(links or b'\0')))
            self.uc.mem_write(PATH_NAVI_LINKS + 4 * index, struct.pack('<I', self.alloc(navi_links or b'\0')))
            self.uc.mem_write(PATH_NAVI_NODES + 4 * index, struct.pack('<I', self.alloc(navi or b'\0')))

    def light(self, graph, status, current, nxt, previous):
        self.write_graph(graph)
        v = self.vehicle
        self.uc.mem_write(v + 0x36, struct.pack('<B', status << 3))
        self.uc.mem_write(v + 0x390, struct.pack('<6H', *current, *nxt, *previous))
        stopped = self.call(HAS_CAR_STOPPED_BECAUSE_OF_LIGHT, ecx=v) & 0xFF
        return [f'B:{stopped}']

    def honk(self, graph, status, current, nxt, previous, counter, timer, driver, flags, rand):
        self.mode = {CRT_RAND, PED_SAY}
        self.hook_calls(self.mode)
        self.write_graph(graph)
        self.vehicle_horn(0, status, counter, timer, driver, flags)
        self.uc.mem_write(self.vehicle + 0x390, struct.pack('<6H', *current, *nxt, *previous))
        self.state = {'rand': rand}
        self.calls = []
        self.call(PLAY_HORN_IF_NECESSARY, ecx=self.vehicle)
        self.horn_after()
        self.mode = None
        return self.calls


# --- generated cases ------------------------------------------------------------------------------

def slot_cases(rng):
    banks = [-1, 3, 17, 40, 98, 99, 120, 129, 137, 200, 255, 300]
    for case in range(300):
        table = []
        for _ in range(10):
            bank = rng.choice(banks)
            refs = rng.choice([-2, -1, 0, 0, 0, 1, 1, 2, 3, 7]) if case % 3 else rng.choice([1, 2, 3])
            table.append((bank, refs))
        nxt = rng.randrange(10)
        ops = []
        for _ in range(rng.randrange(1, 14)):
            kind = rng.choice('RRRDDS')
            value = rng.choice(banks) if kind != 'S' else rng.choice([-1, 0, 6, 7, 8, 11, 16, 17, 30])
            ops.append((kind, value))
        yield table, nxt, ops


def dummy_cases(rng):
    models = [400, 401, 457, 410, 411, 541, 404, 562]
    special = [float('inf'), 1.0e-30, 0.0, -0.0]
    for case in range(260):
        model = rng.choice(models)
        bank = rng.choice([98, 7, 129, 61])
        state = rng.choice([0, 0, 0, 1, 2, 10, 4, 6, 12])
        fade_in = f32(rng.choice([1.0, 0.0, 0.35, 0.6000001, 0.95]))
        fade_out = f32(rng.choice([1.0, 0.0, 0.5, 0.64999998, 0.7]))
        offset = f32(rng.choice([0.0, -1.5, 2.0, -3.25, 0.1]))
        general = f32(rng.choice([-1.5, 0.0, -4.0, -2.5]))
        slot = rng.choice([-1, 7, 9, 16, 20])
        steps = []
        speed = rng.uniform(-0.2, 0.6)
        max_velocity = rng.choice([0.5, 0.8, 1.2, 0.36, 2.0])
        engine = case % 7 != 0
        towing = case % 11 == 0
        drowning = case % 13 == 0
        for step_index in range(70):
            # A drive: accelerations, cruising, braking to a stop, now and then off and on.
            r = rng.random()
            if r < 0.15:
                speed = rng.uniform(-0.3, 1.5)
            elif r < 0.6:
                speed += rng.uniform(-0.08, 0.08)
            elif r < 0.7:
                speed *= 0.5
            if rng.random() < 0.03:
                engine = not engine
            if rng.random() < 0.02:
                drowning = not drowning
            loaded = rng.random() > (0.4 if step_index < 5 else 0.04)
            table = [rng.choice([bank, bank, 5, -1]) for _ in range(10)]
            value = speed
            if rng.random() < 0.01:
                value = rng.choice(special)
            steps.append({'engine': engine, 'speed': f32(value), 'max': f32(max_velocity),
                          'gearbox': rng.random() > 0.03, 'status': rng.choice([2, 2, 3, 3, 3, 4]) if case % 5 else 4,
                          'drowning': drowning, 'towing': towing, 'loaded': loaded, 'table': table,
                          'request': rng.choice([7, 8, 12, 16, -1, 9]), 'fail': rng.random() < 0.05})
        yield model, bank, slot, state, fade_in, fade_out, offset, general, steps


PLAYER_CASE_FIELDS = ('model', 'sound_type', 'vehicle_type', 'single', 'state', 'gear', 'cruise', 'until_acc',
                      'until_crz', 'general', 'offset', 'dummy_bank', 'player_bank', 'slot', 'frames', 'percent',
                      'stopped_time', 'stopped_position', 'nitro', 'nitro_level', 'gear_count', 'max')
PLAYER_STEP_FIELDS = ('engine', 'handbrake', 'drowning', 'towing', 'speed', 'previous', 'move_z', 'gear', 'spin',
                      'wheels', 'lean', 'boost', 'accel', 'brake', 'time', 'position', 'dummy_loaded',
                      'player_loaded', 'air', 'fail', 'length')


def player_cases(rng):
    models = [411, 411, 415, 541, 448, 457, 462, 522, 461, 400, 583]
    single_models = {448, 457, 462, 485, 530, 539, 571, 572, 574, 583}
    for case_index in range(300):
        model = rng.choice(models)
        bike = rng.random() < 0.3
        vehicle_type = 9 if bike else 0
        if rng.random() < 0.03:
            vehicle_type = rng.choice([1, 5, 6])
        gear_count = rng.choice([5, 5, 5, 4, 3, 1, 2]) if rng.random() > 0.02 else 0
        top = rng.choice([0.5, 0.8, 1.2, 0.36])
        gears = [(f32(-top * 0.3), f32(0.0), f32(-1.0))]
        for g in range(1, 6):
            low = top * (g - 1) / max(gear_count, 1)
            high = top * g / max(gear_count, 1)
            gears.append((f32(high), f32(high * 0.95), f32(low * 0.9)))
        if rng.random() < 0.05:
            gears[1] = (gears[1][0], f32(0.0), gears[1][2])  # first gear change-up 0: the pitch divides by 0
        case = {
            'model': model, 'sound_type': 1 if bike else 0, 'vehicle_type': vehicle_type,
            'single': int(model in single_models),
            'state': rng.choice([0, 0, 6, 3, 4, 5, 5]) if rng.random() > 0.05 else rng.choice([1, 2, 7]),
            'gear': rng.choice([0, 0, 1, 2, 4, 5]), 'cruise': f32(rng.choice([0.0, 0.0, 12.0, 149.5, 0.75, 148.75, 147.5])),
            'until_acc': rng.choice([0, 0, 5000, 100000]), 'until_crz': rng.choice([0, 5000, 100000]),
            'general': f32(rng.choice([-1.5, 0.0, -4.0])), 'offset': f32(rng.choice([0.0, -1.5, 2.0, 0.1])),
            'dummy_bank': rng.choice([37, 61]), 'player_bank': rng.choice([38, 70]),
            'slot': rng.choice([7, 9, 16, 16, -1]) if case_index % 9 else -1,
            'frames': rng.choice([0, 3, 10, 11, 30]), 'percent': rng.choice([0, 25, 75, 100]),
            'stopped_time': rng.choice([0, 4000, 9900, 10100]), 'stopped_position': rng.choice([0, 500, -1]),
            'nitro': int(rng.random() < 0.15), 'nitro_level': f32(rng.choice([-1.0, 0.0, 0.5, 1.0, 1.5])),
            'gear_count': gear_count, 'max': f32(top), 'gears': gears,
        }
        steps = []
        speed, time, position = rng.uniform(-0.05, 0.3), 10000, 0
        accel, brake = 0, 0
        engine = case_index % 11 != 0
        drowning = case_index % 17 == 0
        towing = case_index % 13 == 0
        length = rng.choice([1500, 2000, 900, 0])
        for step_index in range(70):
            previous = speed
            r = rng.random()
            if r < 0.15:
                accel = rng.choice([0, 0, 90, 150, 151, 200, 255, 255, 255, 255])
            if rng.random() < 0.08:
                brake = rng.choice([0, 0, 0, 0, 40, 255])
            if accel > 150 and brake == 0:
                # Climbing hills: now and then the speed holds or drops under full throttle.
                speed += rng.uniform(-0.01, 0.02) if rng.random() < 0.6 else rng.uniform(-0.004, 0.0005)
            else:
                speed += rng.uniform(-0.03, 0.005)
            if rng.random() < 0.05:
                speed = rng.uniform(-0.2, 1.4)
            if rng.random() < 0.03:
                engine = not engine
            if rng.random() < 0.02:
                drowning = not drowning
            gear = 0 if speed < 0 else min(gear_count, 1 + int(speed / max(top / max(gear_count, 1), 0.01)))
            if rng.random() < 0.05:
                gear = rng.randrange(0, 6)
            move_z = speed * rng.choice([0.0, 0.0, 0.1, 0.25, 0.5, -0.1, -0.3])
            value = speed
            if rng.random() < 0.02:
                value = rng.choice([0.0, -0.0, float('inf'), 1e-30])
            if rng.random() < 0.08:
                previous = speed + rng.uniform(-0.1, 0.1)
            time += rng.choice([33, 33, 33, 33, 34, 1500, 600])
            if rng.random() < 0.01:
                time -= 5000
            position = (position + rng.choice([100, 120, 300, 0])) % (length + 400 if length > 0 else 400)
            if rng.random() < 0.05:
                position = -1
            steps.append({
                'engine': int(engine), 'handbrake': int(rng.random() < 0.02), 'drowning': int(drowning),
                'towing': int(towing), 'speed': f32(value), 'previous': f32(previous), 'move_z': f32(move_z),
                'gear': gear, 'spin': f32(rng.choice([0.0] * 6 + [rng.uniform(0.0, 5.0), rng.uniform(5.0, 12.0), 5.0, 7.5])),
                'wheels': rng.choice([2] * 8 + [1, 0]), 'lean': f32(rng.uniform(-1.2, 1.2)), 'boost': int(rng.random() < 0.2),
                'accel': accel, 'brake': brake, 'time': time & 0xFFFFFFFF, 'position': position,
                'dummy_loaded': int(rng.random() > (0.3 if step_index < 3 else 0.03)),
                'player_loaded': int(rng.random() > (0.3 if step_index < 3 else 0.03)),
                'air': int(rng.random() < 0.1), 'fail': int(rng.random() < 0.04), 'length': length,
            })
        yield case, steps


def graph_case(rng):
    graph = {}
    areas = rng.sample(range(64), 3)
    for index in areas:
        if rng.random() < 0.15:
            continue
        nodes_count = rng.randrange(1, 6)
        links, navi_links, nodes = [], [], []
        for _ in range(nodes_count):
            count = rng.randrange(0, 5)
            nodes.append((len(links), count | (rng.randrange(16) << 4) | (rng.randrange(1 << 20) << 8)))
            for _ in range(count):
                links.append((rng.choice(areas), rng.randrange(6)))
                navi_links.append((rng.choice(areas) << 10) | rng.randrange(4))
        navi = [rng.choice([0, 0, 1, 2, 3, 4, 8, 0xFFFC, 0x101]) for _ in range(4)]
        graph[index] = {'nodes': nodes, 'links': links, 'navi_links': navi_links, 'navi': navi}

    def node():
        area = rng.choice(areas)
        if area in graph:
            return area, rng.randrange(len(graph[area]['nodes']))
        return area, rng.randrange(6)

    current, nxt = node(), node()
    previous = node() if rng.random() > 0.1 else (0xFFFF, 0xFFFF)
    # Make the asked-for links exist now and then.
    for a, b in ((current, nxt), (previous, current)):
        if a[0] in graph and a[1] < len(graph[a[0]]['nodes']) and rng.random() < 0.6:
            base, flags = graph[a[0]]['nodes'][a[1]]
            if flags & 15:
                graph[a[0]]['links'][base + rng.randrange(flags & 15)] = b
    # Nodes of unloaded areas are never dereferenced past the area test, except the current
    # node's own, which the executable reads only when both areas are loaded.
    return graph, current, nxt, previous


def describe_graph(graph):
    parts = [str(len(graph))]
    for index, area in sorted(graph.items()):
        parts.append(f'a{index}')
        parts.append(';'.join(f'{b},{c}' for b, c in area['nodes']) or '-')
        parts.append(';'.join(f'{a},{n}' for a, n in area['links']) or '-')
        parts.append(';'.join(map(str, area['navi_links'])) or '-')
        parts.append(';'.join(map(str, area['navi'])) or '-')
    return parts


def prepare(args):
    oracle = TrafficAudioOracle(args.exe)
    rng = random.Random(0x5A_7AFF1C)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    lines = []

    def emit(kind, fields, calls):
        lines.append(' '.join([kind] + list(map(str, fields)) + ['|'] + calls))
        counts[kind] = counts.get(kind, 0) + 1

    for table, nxt, ops in slot_cases(rng):
        calls = oracle.slots(table, nxt, ops)
        emit('slots', [nxt, ','.join(f'{b},{r}' for b, r in table), ','.join(f'{k}{v}' for k, v in ops)], calls)

    for model, bank, slot, state, fade_in, fade_out, offset, general, steps in dummy_cases(rng):
        oracle.dummy_start(model, bank, slot, state, fade_in, fade_out, offset, general)
        emit('dummy', [model, bank, slot, state, hexf(fade_in), hexf(fade_out), hexf(offset), hexf(general)], [])
        for step in steps:
            calls = oracle.dummy_step(step)
            emit('step', [int(step['engine']), hexf(step['speed']), hexf(step['max']), int(step['gearbox']),
                          step['status'], int(step['drowning']), int(step['towing']), int(step['loaded']),
                          ','.join(map(str, step['table'])), step['request'], int(step['fail'])], calls)

    for stopped in (0, 1):
        for alarm in (0, -1, 1, 300):
            for status in (0, 2, 3, 4, 5):
                for counter in (0, 1, 2, 17, 43, 44, 45, 46, 1000, 0xFFFFFFFF):
                    for pattern in (0, 3, 7):
                        value = (counter * 3 + pattern + status) % 8
                        emit('horn', [stopped, alarm, status, counter, pattern, value],
                             oracle.horn(stopped, alarm, status, counter, pattern, value))

    for alarm in (0, -1, 2):
        for status in (2, 3, 5):
            for counter in (0, 1, 45):
                for timer in (0, 1, 200):
                    for driver in (0, 1):
                        for flags in (0, 1, 2, 3, 0xFC):
                            for rand in (0, 1, 2, 3, 4, 5, 6, 7, 0x6A, 0x7F, 0x80, 0x1234, 0x7FFF):
                                emit('carhorn', [alarm, status, counter, timer, driver, flags, rand],
                                     oracle.carhorn(alarm, status, counter, timer, driver, flags, rand))

    for _ in range(1500):
        graph, current, nxt, previous = graph_case(rng)
        status = rng.choice([2, 3, 3, 2, 0, 4, 5])
        fields = [status, *current, *nxt, *previous] + describe_graph(graph)
        both_loaded = current[0] in graph and nxt[0] in graph
        if both_loaded and current[1] >= len(graph[current[0]]['nodes']):
            continue
        if both_loaded and previous[0] in graph and previous[1] >= len(graph[previous[0]]['nodes']):
            continue
        emit('light', fields, oracle.light(graph, status, current, nxt, previous))
        counter, timer = rng.choice([0, 0, 0, 3]), rng.choice([0, 0, 2])
        driver, flags, rand = rng.randrange(2), rng.choice([0, 1, 2, 3]), rng.randrange(0x8000)
        emit('honk', fields + [counter, timer, driver, flags, rand],
             oracle.honk(graph, status, current, nxt, previous, counter, timer, driver, flags, rand))

    # The player's engine has its own generator, so the cases above stay as they were.
    player_rng = random.Random(0x5A_7A11E5)
    for case, steps in player_cases(player_rng):
        oracle.player_start(case)
        gears = ','.join(hexf(v) for gear in case['gears'] for v in gear)
        float_fields = ('cruise', 'general', 'offset', 'nitro_level', 'max')
        emit('player', [hexf(case[k]) if k in float_fields else case[k] for k in PLAYER_CASE_FIELDS] + [gears], [])
        for step in steps:
            calls = oracle.player_step(step, case)
            emit('pstep', [hexf(step[k]) if k in ('speed', 'previous', 'move_z', 'spin', 'lean') else step[k]
                           for k in PLAYER_STEP_FIELDS], calls)

    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEVehicleAudioEntity RequestBankSlot (0x4F4D10), '
                          'DemandBankSlot (0x4F4E60), StoppedUsingBankSlot (0x4F4DF0), ProcessDummyVehicleEngine '
                          '(0x501480) and what it calls, GetHornState (0x4F61E0), CAutomobile::PlayCarHorn '
                          '(0x6A3770), HasCarStoppedBecauseOfLight (0x44D520) and PlayHornIfNecessary (0x6A3820); '
                          'bank, sound, event, random and speech calls recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

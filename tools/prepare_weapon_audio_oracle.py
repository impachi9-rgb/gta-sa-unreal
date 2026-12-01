"""Run CAEWeaponAudioEntity::WeaponReload of the 1.0 US executable in Unicorn for
tests/weapon_audio_comparison.cpp.

WeaponReload (0x503690) runs as it is for every weapon type 0..46, both reload events (0x92,
0x93) and two events that are not reload events, with and without a ped, with the weapon bank
loaded or not and the loading tune on or off. What it calls is recorded instead of run:
CAEAudioHardware::IsSoundBankLoaded and LoadSoundBank (their bank and slot), CAudioEngine::
IsLoadingTuneActive, the fourteen arguments of CAESound::Initialise, the entity given to
CAESound::RegisterWithPhysicalEntity and CAESoundManager::RequestNewSound. The event volume
table (0xBD00F8) holds a different signed byte per event and changes between passes, so the
row the volume is read from shows in the result.

A fixture line is
    type event ped loaded tune seed | asked load played [slot sound volume rolloff speed doppler
    delay flags variance playtime registered position_ok]
with floats as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

WEAPON_RELOAD = 0x503690
IS_SOUND_BANK_LOADED = 0x4D88C0
LOAD_SOUND_BANK = 0x4D88A0
IS_LOADING_TUNE_ACTIVE = 0x506D90
SOUND_INITIALISE = 0x4EFE50
REGISTER_WITH_PHYSICAL = 0x4EF820
REQUEST_NEW_SOUND = 0x4EFB10
EVENT_VOLUMES = 0xBD00F8
HARDWARE = 0xB5F8B8
SOUND_MANAGER = 0xB62CB0
# Bytes of arguments each hooked function removes from the stack.
HOOKS = {IS_SOUND_BANK_LOADED: 8, LOAD_SOUND_BANK: 8, IS_LOADING_TUNE_ACTIVE: 0, SOUND_INITIALISE: 56,
         REGISTER_WITH_PHYSICAL: 4, REQUEST_NEW_SOUND: 4}
EVENTS = (0x92, 0x93, 0x91, 0x9C)
SEEDS = (0, 1, 2)
POSITION = (12.5, -340.25, 7.125)


def event_volume(seed, event):
    """A signed byte that differs between neighbouring events and between seeds."""
    return (event * 37 + seed * 101 + 11) % 61 - 40


class WeaponAudioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.entity = self.alloc(bytes(0x100))
        self.volumes = self.alloc(bytes(0x200))
        self.uc.mem_write(EVENT_VOLUMES, struct.pack('<I', self.volumes))
        # A ped placed by its matrix (+0x14, position at +0x30) and one placed without it (+0x4).
        self.matrix = self.alloc(bytes(0x30) + struct.pack('<3f', *POSITION) + bytes(0x10))
        self.ped_matrix = self.alloc(bytes(0x14) + struct.pack('<I', self.matrix) + bytes(0x100))
        self.ped_simple = self.alloc(bytes(4) + struct.pack('<3f', *POSITION) + bytes(0x100))
        self.loaded = self.tune = False
        self.calls = []
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    def hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        args = self.read(sp + 4, '<14I')
        result = 0
        if address == IS_SOUND_BANK_LOADED:
            self.calls.append(('asked', ecx, args[0], args[1]))
            result = int(self.loaded)
        elif address == IS_LOADING_TUNE_ACTIVE:
            self.calls.append(('tune',))
            result = int(self.tune)
        elif address == LOAD_SOUND_BANK:
            self.calls.append(('load', ecx, args[0], args[1]))
        elif address == SOUND_INITIALISE:
            self.calls.append(('init', ecx, args))
        elif address == REGISTER_WITH_PHYSICAL:
            self.calls.append(('register', ecx, args[0]))
        else:
            self.calls.append(('request', ecx, args[0]))
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    def reload(self, weapon, event, ped, loaded, tune, seed):
        self.uc.mem_write(self.volumes, bytes(event_volume(seed, e) & 0xFF for e in range(0x200)))
        self.loaded, self.tune = loaded, tune
        self.calls = []
        pointer = (0, self.ped_matrix, self.ped_simple)[ped]
        self.call(WEAPON_RELOAD, weapon, pointer, event, ecx=self.entity)
        names = [call[0] for call in self.calls]
        asked = load = 0
        for call in self.calls:
            if call[0] in ('asked', 'load'):
                if call[1:] != (HARDWARE, 0x8F, 5):
                    raise RuntimeError(f'unexpected bank call {call}')
                asked |= call[0] == 'asked'
                load |= call[0] == 'load'
        fields = [weapon, event, ped, int(loaded), int(tune), seed, '|', int(asked), int(load)]
        if 'init' not in names:
            if 'register' in names or 'request' in names:
                raise RuntimeError('a sound was requested without being initialised')
            return fields + [0]
        if names[-3:] != ['init', 'register', 'request'] or names.count('init') != 1:
            raise RuntimeError(f'unexpected call order {names}')
        (_, sound, args), (_, registered_sound, registered), (_, manager, requested) = self.calls[-3:]
        if not (sound == registered_sound == requested == self.entity + 8 and manager == SOUND_MANAGER
                and args[2] == self.entity):
            raise RuntimeError('the sound is not the entity\'s own m_tempSound')
        position_ok = int(struct.pack('<3I', *args[3:6]) == struct.pack('<3f', *POSITION))
        return fields + [1, args[0], args[1], f'{args[6]:08x}', f'{args[7]:08x}', f'{args[8]:08x}', f'{args[9]:08x}',
                         args[10], args[11], f'{args[12]:08x}', args[13], int(registered == pointer), position_ok]


def prepare(args):
    oracle = WeaponAudioOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    counts = {'cases': 0, 'played': 0, 'loads': 0}
    with args.output.open('w', encoding='utf-8', newline='\n') as out:
        for weapon in range(0, 47):
            for event in EVENTS:
                for ped in (0, 1, 2):
                    for loaded in (False, True):
                        for tune in (False, True):
                            for seed in SEEDS:
                                fields = oracle.reload(weapon, event, ped, loaded, tune, seed)
                                out.write(' '.join(map(str, fields)) + '\n')
                                counts['cases'] += 1
                                counts['played'] += fields[9]
                                counts['loads'] += fields[8]
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEWeaponAudioEntity::WeaponReload (0x503690); '
                          'IsSoundBankLoaded, LoadSoundBank, IsLoadingTuneActive, CAESound::Initialise, '
                          'RegisterWithPhysicalEntity and RequestNewSound recorded instead of run'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

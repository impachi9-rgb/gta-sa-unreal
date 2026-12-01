"""Run CAEWeaponAudioEntity::WeaponFire for the firearms in Unicorn for tests/gun_audio_comparison.cpp.

WeaponFire (0x504F80) runs as it is with PlayGunSounds (0x503CE0) and what that calls of the
audio environment (GetPositionRelativeToCamera, GetDistanceAttenuation), the random helpers and
rand() on the case's seed. Recorded instead of run: CAESound::Initialise (its fourteen arguments),
RegisterWithPhysicalEntity and RequestNewSound (the sound's m_nEvent as the caller left it);
IsSoundBankLoaded answers yes. The camera and the shooter are placed by the case, the shot's
EventVol.dat row is the case's volume.

A fixture line is
    weapon event row seed plane camera... shooter_xyz = plane_after state count [sound fields]...
with floats as their bits. Only generated oracle data is written.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import struct

from prepare_collision_oracle import EXE_HASH
from prepare_sound_manager_oracle import SoundOracle, f32, hexb, hexf, listener, listener_fields, vec
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

WEAPON_FIRE = 0x504F80
IS_SOUND_BANK_LOADED = 0x4D88C0
SOUND_INITIALISE = 0x4EFE50
REGISTER_WITH_PHYSICAL = 0x4EF820
REQUEST_NEW_SOUND = 0x4EFB10
EVENT_VOLUMES = 0xBD00F8
TIME_MS = 0xB7CB84
HOOKS = {IS_SOUND_BANK_LOADED: 8, SOUND_INITIALISE: 0x38, REGISTER_WITH_PHYSICAL: 4, REQUEST_NEW_SOUND: 4}
GUNS = (22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 40)
NOT_GUNS = (0, 21, 35, 36, 39)
EVENTS = (145, 149, 150, 152)


class GunOracle(SoundOracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.entity = self.alloc(bytes(0x100))
        self.volumes = self.alloc(bytes(0x200))
        self.shooter = self.alloc(bytes(0x100))
        self.write(EVENT_VOLUMES, '<I', self.volumes)
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.gun_hook, begin=address, end=address)
        self.sounds = []

    def gun_hook(self, uc, address, size, _):
        sp = uc.reg_read(UC_X86_REG_ESP)
        back, = self.read(sp, '<I')
        ecx = uc.reg_read(UC_X86_REG_ECX)
        result = 0
        if address == IS_SOUND_BANK_LOADED:
            result = 1
        elif address == SOUND_INITIALISE:
            a = self.read(sp + 4, '<14I')
            # bank slot, sound, entity, x, y, z, volume, rolloff, speed, doppler, delay, flags, variance, playtime
            self.sounds.append({'args': (a[0] & 0xFFFF, struct.unpack('<h', struct.pack('<H', a[1] & 0xFFFF))[0],
                                         hexb(a[3]), hexb(a[4]), hexb(a[5]), hexb(a[6]), hexb(a[7]), hexb(a[8]),
                                         hexb(a[9]), a[10] & 0xFF, a[11] & 0xFFFF, hexb(a[12]),
                                         struct.unpack('<h', struct.pack('<H', a[13] & 0xFFFF))[0]),
                                'own': int(a[2] == self.entity), 'registered': 0})
            self.write(ecx + 0xC, '<i', -1)  # Initialise sets m_nEvent to -1
        elif address == REGISTER_WITH_PHYSICAL:
            given, = self.read(sp + 4, '<I')
            self.sounds[-1]['registered'] = int(given == self.shooter)
        else:
            sound, = self.read(sp + 4, '<I')
            self.sounds[-1]['event'] = self.read(sound + 0xC, '<i')[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, back)

    def fire(self, weapon, event, row, seed, plane, camera, at):
        self.camera(*camera)
        self.uc.mem_write(self.entity, bytes(0x100))
        self.write(self.entity + 0x7E, '<b', plane)
        self.write(self.entity + 0x98, '<I', 0)
        self.write(TIME_MS, '<I', 100000)
        self.write(self.volumes + event, '<b', row)
        self.write(self.shooter + 0x4, '<3f', *at)
        self.write(self.shooter + 0x14, '<I', 0)
        self.state = seed
        self.sounds = []
        self.call(WEAPON_FIRE, weapon, self.shooter, event, ecx=self.entity)
        plane_after, = self.read(self.entity + 0x7E, '<b')
        words = [str(plane_after), str(self.state), str(len(self.sounds))]
        for s in self.sounds:
            words += [str(v) for v in s['args']] + [str(s['own']), str(s['registered']), str(s.get('event', 'none'))]
        return words


def prepare(args):
    oracle = GunOracle(args.exe)
    rng = random.Random(20261202)
    lines = []
    counts = {'cases': 0, 'sounds': 0}
    for weapon in GUNS + NOT_GUNS:
        for event in EVENTS:
            for _ in range(14 if weapon in GUNS else 1):
                camera = listener(rng)
                distance = rng.choice((0.5, 2.0, 4.0, 4.9, 5.0, 6.0, 9.0, 11.5, 12.5, 14.0, 20.0, 60.0, 200.0,
                                       rng.uniform(0, 30)))
                direction = vec(rng, 1.0)
                norm = math.sqrt(sum(c * c for c in direction)) or 1.0
                at = tuple(f32(p + d / norm * distance) for p, d in zip(camera[1], direction))
                # Rows above 20 dB reach the tail's 0 dB ceiling when close.
                row = rng.choice((rng.randint(-40, 10), rng.randint(10, 60)))
                seed = rng.randrange(0, 1 << 32)
                plane = rng.randint(0, 1)
                words = oracle.fire(weapon, event, row, seed, plane, camera, at)
                lines.append(' '.join([str(weapon), str(event), str(row), str(seed), str(plane)]
                                      + listener_fields(*camera) + [hexf(c) for c in at] + ['='] + words))
                counts['cases'] += 1
                counts['sounds'] += int(words[2])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; original CAEWeaponAudioEntity::WeaponFire (0x504F80) and '
                          'PlayGunSounds (0x503CE0); IsSoundBankLoaded answered, CAESound::Initialise, '
                          'RegisterWithPhysicalEntity and RequestNewSound recorded instead of run'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())

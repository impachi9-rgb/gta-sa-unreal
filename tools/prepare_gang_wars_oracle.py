"""Run CGangWars of gta_sa.exe 1.0 US in Unicorn over generated frames.

The zones are the user's map.zon and info.zon with generated gang densities. CGangWars, the
zone code, CCarCtrl's sequence, CStats' get/set and the CRT's ftol run as the executable has
them (protected entry points included). Only the world effects are host services: they return
scripted values and are written to the fixture in call order, with the state after each call
of a CGangWars function.
"""
import argparse
from pathlib import Path
import random
import struct
import zlib

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP

from zones_pedstats_oracle import ZonesPedOracle, bits, identity

NAV, INFO, NAV_COUNT, INFO_COUNT = 0xba3798, 0xba1df0, 0xba3794, 0xba1de8
HOSTED = {
    0x464d50: 'mission', 0x441390: 'coop', 0x56e0d0: 'vehicle', 0x821b1e: 'rand',
    0x444810: 'wave', 0x4453d0: 'defend', 0x445b30: 'overcome', 0x445c30: 'release',
    0x445e20: 'cars', 0x4444b0: 'streets', 0x444530: 'tell', 0x444040: 'cheer',
    0x6a0050: 'text', 0x69f0b0: 'message', 0x69dd50: 'brief', 0x588be0: 'help',
    0x55c180: 'inc', 0x559fa0: 'dec', 0x583820: 'blip', 0x583d70: 'sprite',
    0x583d20: 'display', 0x587ce0: 'clear', 0x40aa10: 'stream', 0x559760: 'statmsg',
}


class GangWarsOracle(ZonesPedOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.log = []
        self.seed = 1
        self.frame = {}
        for address in HOSTED:
            self.uc.hook_add(UC_HOOK_CODE, self.world, begin=address, end=address)

    def host(self, uc, address, size, user):
        if address == 0x443f80:
            # CanPlayerStartAGangWarHere runs: skip the zones oracle's eligibility service.
            uc.reg_write(UC_X86_REG_EIP, 0x15699c0)
            return
        super().host(uc, address, size, user)

    def world(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp+4+4*i, '<I')[0]
        kind, f, result, pop = HOSTED[address], self.frame, 0, 0
        if kind == 'mission':
            result = f['mission']
        elif kind == 'coop':
            result = f['coop']
        elif kind == 'vehicle':
            result = 0
            if f['vehicle']:
                self.write(0x30f0000+0x594, '<I', f['vehicle']-1)
                result = 0x30f0000
        elif kind == 'rand':
            self.seed = (self.seed*214013+2531011) & 0xffffffff
            result = (self.seed >> 16) & 32767
        elif kind == 'wave':
            self.log.append(f'wave {arg(0)} {arg(1)}')
            result = f['wave']
        elif kind == 'defend':
            self.log.append('defend')
            result = f['defend']
        elif kind == 'overcome':
            self.log.append('overcome')
            result = f['overcome']
        elif kind == 'release':
            self.log.append(f'release {arg(0)&255} {arg(1)&255}')
            result = f['released']
        elif kind in ('cars', 'streets'):
            self.log.append(kind)
        elif kind == 'tell':
            self.log.append(f'tell {arg(0)&255}')
        elif kind == 'cheer':
            zone, = self.read(0x96ab88, '<I')
            self.log.append(f'cheer {(zone-NAV)//32 if zone else -1}')
        elif kind == 'text':
            result, pop = arg(0), 4  # thiscall CText::Get(key): the key stands for the text
        elif kind in ('message', 'brief', 'help'):
            self.log.append(f'{kind} {self.cstring(arg(0))}')
        elif kind in ('inc', 'dec'):
            self.log.append(f'{kind} {arg(0)&0xffff} {arg(1)}')
        elif kind == 'blip':
            self.log.append(f'blip {arg(1)} {arg(2)} {arg(3)} {arg(4)}')
            result = f['blip']
        elif kind == 'sprite':
            self.log.append(f'sprite {arg(0)} {arg(1)}')
        elif kind == 'display':
            self.log.append(f'display {arg(0)} {arg(1)}')
        elif kind == 'clear':
            self.log.append(f'clear {arg(0)}')
        elif kind == 'stream':
            self.log.append('stream')
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp+4+pop)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def state(self):
        r = lambda a, fmt='<I': self.read(a, fmt)[0]
        zone, info = r(0x96ab88), r(0x96ab8c)
        infos = r(INFO_COUNT, '<H')
        values = [r(0x96ab64, '<i'), r(0x96ab4c, '<i'), r(0x96ab5c), r(0x96ab60), r(0x96ab54),
                  r(0x96ab48), r(0x96ab44, '<i'), r(0x96ab58, '<i'), r(0x96ab84, '<i'),
                  r(0x96ab50, '<i'), r(0x96ab80), r(0x96ab9c),
                  (zone-NAV)//32 if zone else -1, (info-INFO)//17 if info else -1,
                  r(0x96ab90, '<B'), r(0x96ab91, '<B'), r(0x96ab92, '<B'), r(0x96ab93, '<B'),
                  r(0x96ab94, '<i'), *self.read(0x96ab68, '<6i'), r(0x96ab98, '<i'), r(0x96aba0, '<B'),
                  *self.read(0x96abbc, '<3I'), *self.read(0x96abc8, '<3I'), *self.read(0x96ab38, '<3i'),
                  *self.read(0x96ab2c, '<3i'), r(0x8a5f40, '<i'),
                  r(0xb78e20+4*0xec, '<i'), r(0xb78e20+4*0xed, '<i'), self.seed,
                  zlib.crc32(bytes(self.uc.mem_read(INFO, 17*infos)))]
        return values


def nav_zone(o, index):
    return o.read(NAV+32*index+16, '<6h') + o.read(NAV+32*index+28, '<h')


def prepare(args):
    o = GangWarsOracle(args.exe)
    o.call(0x572670)
    files = [args.data/'map.zon', args.data/'info.zon']
    for path in files:
        o.load_scene(path.read_text())
    o.call(0x5720d0)
    navs, infos = o.read(NAV_COUNT, '<H')[0], o.read(INFO_COUNT, '<H')[0]
    centres = []
    for i in range(navs):
        x1, y1, z1, x2, y2, z2, info = nav_zone(o, i)
        centres.append(((x1+x2)*.5, (y1+y2)*.5, (z1+z2)*.5))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    rng = random.Random(0x47574152)
    with args.output.open('w', encoding='ascii', newline='\n') as output:
        emit = lambda *v: output.write(' '.join(map(str, v))+'\n')

        def after(tag, *inputs):
            emit(tag, *inputs)
            for line in o.log:
                emit('L', line)
            o.log.clear()
            emit('S', *o.state())

        clock = 100000
        for run in range(args.runs):
            # A fresh game: densities as the scripts set them, some zones Ballas or Vagos only.
            o.call(0x443920)
            for i in range(infos):
                densities = [0]*10
                roll = rng.random()
                if roll < .35:
                    densities[1] = rng.randrange(0, 60)
                    densities[0] = rng.randrange(0, 40) if rng.random() < .5 else 0
                    densities[2] = rng.randrange(0, 40) if rng.random() < .5 else 0
                elif roll < .5:
                    densities[rng.choice([0, 2])] = rng.randrange(1, 60)
                if rng.random() < .05:
                    densities[rng.randrange(3, 10)] = rng.randrange(1, 40)
                o.write(INFO+17*i, '<10B', *densities)
                emit('W', i, *densities)
            for name, address, value in [('training', 0x96ab91, 0), ('trigger', 0x96ab93, rng.randrange(2))]:
                o.write(address, '<B', value)
            o.write(0x8a5f40, '<i', rng.choice([-1, rng.randrange(infos)]))
            o.write(0xb78e20+4*0xb5, '<i', rng.choice([-1, 0, 1]))
            o.write(0xb78e20+4*0xec, '<i', 0)
            o.write(0xb78e20+4*0xed, '<i', rng.randrange(4))
            emit('R', run, o.read(0x96ab93, '<B')[0], o.read(0x8a5f40, '<i')[0],
                 o.read(0xb78e20+4*0xb5, '<i')[0], o.read(0xb78e20+4*0xed, '<i')[0])
            seed = o.seed = rng.getrandbits(32)
            o.frame = {'mission': 0, 'coop': 0, 'vehicle': 0, 'wave': 0, 'defend': 0, 'overcome': 0,
                       'released': 0, 'blip': 0}
            o.call(0x446570, 1)
            after('A', 1, seed)
            home = rng.randrange(navs)
            for step in range(args.steps):
                # Script calls between frames.
                if rng.random() < .25:
                    for _ in range(rng.randrange(1, 4)):
                        ped = rng.choice([7, 7, 9, 8, 10, 7])
                        o.frame['mission'] = int(rng.random() < .1)
                        seed = o.seed = rng.getrandbits(32)
                        o.call(0x443950, ped)
                        after('K', ped, o.frame['mission'], seed)
                roll = rng.random()
                if roll < .01:
                    seed = o.seed = rng.getrandbits(32)
                    active = rng.randrange(2)
                    o.call(0x446570, active)
                    after('A', active, seed)
                elif roll < .02 and o.read(0x96ab94, '<i')[0] < 6:
                    zone = rng.randrange(navs)
                    o.call(0x444010, zone)
                    after('Z', zone)
                elif roll < .03:
                    o.call(0x443ff0)
                    after('C')
                elif roll < .035:
                    seed = o.seed = rng.getrandbits(32)
                    o.call(0x4464c0, 1)
                    after('E', seed)
                elif roll < .07:
                    # Provocation about StartOffensiveGangWar's threshold of 2.1.
                    value = struct.unpack('<f', struct.pack('<f', rng.choice([2.0, 2.0995, 2.1, 2.1001, 2.2])))[0]
                    o.write(0x96ab5c, '<f', value)
                    after('P', bits(value))
                elif roll < .075:
                    training = rng.randrange(2)
                    o.write(0x96ab91, '<B', training)
                    after('T', training)
                # The frame.
                state, state2 = o.read(0x96ab64, '<i')[0], o.read(0x96ab4c, '<i')[0]
                where = rng.random()
                if state2 and where < .5:
                    poa = o.read(0x96abc8, '<3f')
                    radius = rng.choice([10., 69., 71., 140., 160.])
                    p = (poa[0]+rng.uniform(-radius, radius), poa[1]+rng.uniform(-radius, radius), poa[2])
                elif state and where < .7:
                    zone, = o.read(0x96ab88, '<I')
                    x1, y1, z1, x2, y2, z2, _ = nav_zone(o, (zone-NAV)//32)
                    margin = rng.choice([0., 49., 51., 300.])
                    p = (rng.uniform(x1-margin, x2+margin), rng.uniform(y1-margin, y2+margin), 20.)
                elif where < .85:
                    c = centres[home]
                    p = (c[0]+rng.uniform(-30, 30), c[1]+rng.uniform(-30, 30), 20.)
                else:
                    home = rng.randrange(navs)
                    c = centres[home]
                    p = (c[0], c[1], rng.choice([20., 20., 960.]))
                o.player = p
                step_time = rng.choice([0., 1., 1., 1.6667, 50., 3000., 20000.])
                previous = clock
                clock = (clock + max(1, int(step_time*20))) & 0xffffffff
                frame = rng.choice([0x38, rng.randrange(1 << 32)]) if step else 0x38
                f = {'mission': int(rng.random() < .05), 'coop': int(rng.random() < .02),
                     'vehicle': rng.choice([0]*8+[1, 4, 5]), 'wave': int(rng.random() < .6),
                     'defend': int(rng.random() < .5), 'overcome': int(rng.random() < .3),
                     'released': rng.randrange(6), 'blip': rng.randrange(1, 1000)}
                o.frame = f
                cutscene, area = int(rng.random() < .02), rng.choice([0]*12+[3])
                region = rng.choice([0, 1, 1, 2, 3])
                o.write(0xb7cb84, '<I', clock)
                o.write(0xb7cb78, '<I', previous)
                o.write(0xb7cb5c, '<f', step_time)
                o.write(0xb7cb4c, '<I', frame)
                o.write(0xb5f852, '<B', cutscene)
                o.write(0xb72914, '<i', area)
                o.write(0xc81314, '<h', region)
                seed = o.seed = rng.getrandbits(32)
                o.call(0x446610)
                after('U', *map(bits, p), clock, previous, bits(step_time), frame, cutscene, area, region,
                      *(f[k] for k in ['mission', 'coop', 'vehicle', 'wave', 'defend', 'overcome', 'released', 'blip']),
                      seed)
    identity(args.exe, files, args.output, {}, None)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('data', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--upstream', type=Path)
    parser.add_argument('--runs', type=int, default=40)
    parser.add_argument('--steps', type=int, default=400)
    prepare(parser.parse_args())

"""Host inputs for population x86 comparisons; gameplay instructions stay unmodified."""
from pathlib import Path
import re
import struct
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP, UC_X86_REG_EAX
from surfaces_handling_oracle import Oracle, bits, identity


def signed(value):
    return value if value < 0x80000000 else value - 0x100000000


class PopulationOracle(Oracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.uc.mem_map(0, 0x1000)
        self.write(0, '<I', 0xffffffff)
        self.uc.mem_map(0x4000000, 0x100000)
        self.models = {}
        self.seed = 1
        self.riots = self.gang_war = self.taxi = self.frenzy = False
        self.zone_streaming = True
        self.attractor_allowed = True
        self.swat = self.fbi = self.army = False
        for address in [0x821b1e, 0x538730, 0x5389b0, 0x4c5940, 0x56e250,
                        0x572400, 0x441c10, 0x464d50, 0x43d1f0, 0x56e210,
                        0x407410, 0x443ac0, 0x6110e0, 0x56e230,
                        0x561f40, 0x561f60, 0x561f80, 0x46a810, 0x46a890,
                        0x407f80]:
            self.uc.hook_add(UC_HOOK_CODE, self.host, begin=address, end=address)
        self.write(0xc0bc68, '<I', 0)
        self.write(0xba1de8, '<H', 1)
        self.write(0x4008000+0x46c, '<I', 0x100)
        self.write(0x4008000+0x58c, '<I', 0x4009000)
        self.write(0x4009000+0x22, '<H', 420)
        self.uc.mem_write(0xc091f0, b'\xff'+bytes(15))
        for i in range(10):
            self.write(0xc091f0+16*i, '<B', 255)
        self.suppressed, self.blocked, self.phased = set(), set(), set()

    def rand(self):
        self.seed = (self.seed*214013+2531011) & 0xffffffff
        return (self.seed >> 16) & 32767

    def set_model(self, values):
        # id name type stat animation race refs frequency class usage loaded drive attractor
        i, name, ped, stat, anim, race, refs, freq, cls, used, loaded, drive, attr = values
        address = 0x4010000+128*i
        self.models[name.upper()] = (i, address)
        self.write(0xa9b0c8+4*i, '<I', address)
        self.write(address+8, '<h', refs)
        self.write(address+0x24, '<iii', anim, ped, stat)
        self.write(address+0x31, '<B', 0x10 if drive else 0)
        self.write(address+0x3a, '<B', race)
        self.write(address+0x4d, '<b', cls)
        self.write(address+0x50, '<b', used)
        self.write(address+0x52, '<h', freq)
        self.write(0x8e4cd0+20*i, '<B', loaded)

    def group_load(self, address, text):
        self.raw_lines = iter(text.splitlines(keepends=True))
        self.call(address)

    def host(self, uc, address, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp+4+4*n, '<I')[0]
        result = 0
        if address == 0x821b1e:
            result = self.rand()
        elif address == 0x5389b0:
            line = next(self.raw_lines, None)
            if line is not None:
                uc.mem_write(arg(1), line.encode('ascii')+b'\0')
                result = 1
        elif address == 0x4c5940:
            found = self.models.get(self.cstring(arg(0)).upper())
            if found:
                self.write(arg(1), '<I', found[0])
                result = found[1]
        elif address == 0x56e250:
            result = 0x4001000
        elif address == 0x572400:
            if arg(1):
                self.write(arg(1), '<I', 0x4002000)
            result = 0xba1df0
        elif address == 0x441c10:
            result = self.riots
        elif address == 0x464d50:
            result = self.taxi
        elif address == 0x43d1f0:
            result = self.frenzy
        elif address == 0x56e210:
            result = 0x4008000
        elif address == 0x407410:
            result = self.zone_streaming
        elif address == 0x443ac0:
            result = self.gang_war
        elif address == 0x6110e0:
            result = self.attractor_allowed
        elif address == 0x56e230:
            result = 0x400a000
        elif address in (0x561f40, 0x561f60, 0x561f80):
            result = {0x561f40: self.swat, 0x561f60: self.fbi, 0x561f80: self.army}[address]
        elif address == 0x46a810:
            result = arg(0) in self.suppressed
        elif address == 0x46a890:
            result = arg(0) in self.blocked
        elif address == 0x407f80:
            result = arg(0) in self.phased
        ret, = self.read(sp, '<I')
        uc.reg_write(UC_X86_REG_EAX, int(result))
        uc.reg_write(UC_X86_REG_ESP, sp+4)
        uc.reg_write(UC_X86_REG_EIP, ret)


def registry(data):
    names = set()
    for file in ('pedgrp.dat', 'cargrp.dat'):
        for line in (data/file).read_text().splitlines():
            names.update(re.findall(r'[^\s,]+', line.split('#')[0]))
    reserved = {7, 280, 281, 282, 283, 284, 285, 286, 287, 427, 432, 433, 490,
                523, 596, 597, 598, 599}
    ids = (i for i in range(100, 1900) if i not in reserved)
    rows = [[next(ids), n, 4, 14, 0, 1, 0, 5, 0, 0, 1, 1, 1] for n in sorted(names)]
    rows += [[i, 'oracle'+str(i), 4, 14, 0, 1, 0, 5, 0, 0, 1, 1, 1] for i in sorted(reserved)]
    return rows


def setup_groups(o, data, emit):
    rows = registry(data)
    for row in rows:
        o.set_model(row)
        emit('M', *row)
    o.group_load(0x5bcfe0, (data/'pedgrp.dat').read_text())
    o.group_load(0x5bd1a0, (data/'cargrp.dat').read_text())
    return rows


def snapshot_groups(o, emit):
    for tag, count, capacity, counts, groups in [('P',57,21,0xc0ecc0,0xc0f358),
                                               ('C',34,23,0xc0ec78,0xc0ed38)]:
        for i in range(count):
            emit(tag, i, *o.read(counts+2*i, '<H'), *o.read(groups+2*capacity*i, '<'+'H'*capacity))


STATE_FLOATS = [0xc0bc30,0xc0bc34,0xc0bc38,0xc0bc3c,0xc0bc40,0xc0bc44,0xc0bc48,
                0xc0e978,0xc0bc4c,0xc0bc50,0xc0bc54,0xc0bc58,0xc0bc60,0x8cd060]


def info(o, densities, dealer, flags, races):
    o.write(0xba1df0, '<17B', *densities, dealer, 0, 0, 0, 0, flags, races)


def update(o, values):
    seed, hour, day, z, rain, dn, riots, wars, taxi, frenzy, now, previous = values
    o.seed = seed
    o.riots, o.taxi, o.frenzy = riots, taxi, frenzy
    o.write(0xb70153, '<B', hour)
    o.write(0xb7014e, '<B', day)
    o.write(0x4001000, '<3I', 0, 0, z)
    o.write(0xc81324, '<I', rain)
    o.write(0x8d12c0, '<I', dn)
    o.write(0x96ab90, '<B', wars)
    o.write(0xb7cb84, '<I', now)
    o.write(0xb7cb78, '<I', previous)
    o.call(0x610bf0)


def state(o):
    return [o.read(a, '<I')[0] for a in STATE_FLOATS] + [o.read(a, '<I')[0]
        for a in (0xc0bc74,0xc0bc70,0xc0bc6c)] + [o.read(0xc0bc5c, '<B')[0],
          o.read(0xba1dfa, '<B')[0]]


SOURCES = {
    "PopCycle.cpp": "7b5bc336e600d2157147bfd1247ec21776bc319134a8ddf5712832933f6baf6b",
    "PopCycle.h": "5fd882e072af687a9c5690c3a803c0debb07ab63eeeb3aecab1e7a78a1aa9cf0",
    "Population.cpp": "3b139d2c23810d3356dee85626f0700b1ce431b24729e9ec0d91e1b9cd133383",
    "Population.h": "49a7b66162734ff4480da6f02bfa09b2c7b34034a4b27382258bf301e482a711",
    "CarCtrl.cpp": "1a0aef54451e4fbd48a21500d1a8c89e8d2fae89492a01d6ff3dcf358e3886dc",
    "CarCtrl.h": "86b87ecba1290da82af8ed81d34e3528925e25fade3ffd961483e679f3391d6b",
    "Gangs.cpp": "07f9b56a3ba8ce00bd3cd1c4e5b022677703093d8013ce7a89777918f969d9e2",
    "Gangs.h": "5f939febb249c65e131294bc6dbedf007a21d524906e338a0dd57a2ddb004f04",
    "LoadedCarGroup.cpp": "c802c72108016673059d3b23b505dd58b4068e2828c913ea17c6366f5e1bc30b",
    "LoadedCarGroup.h": "24e071d5e5f393f5bb2db30354e7f508086a5208dedfcb70c209721a0bb04369",
    "Streaming.cpp": "1046cb54fff2a5d863a12951b2d16b04c619a388b703a90213e3752d78b391f0",
    "Models/PedModelInfo.h": "067ba71d45675beeaecbb8c6c9b449cdd13b421f1fff4c38bf8bee1eed42afde",
    "Models/VehicleModelInfo.h": "f2a69806c67e6041a22aabbc1da1fc631172ab8781a01e81a8a64daea392be9f",
    "Enums/ePedStats.h": "23c920410baa435805e913cde2447b67320ed9a9ad981e43b30b2df4e85fb1d0",
    "Enums/ePedRace.h": "df2352e4c6157b34161399ebccd21d921aefd6027c84f1fed071b0224c385cd9",
    "Enums/ePedType.h": "0660ac410e926ed66ff4cc5cb1abdeeb65057f465eab6efa2db27f66d1980947",
    "Enums/eModelID.h": "6f5398454b1f5507f0086e9bed7462f24837af58077379df5536cd00a0ad38b5",
    "ZoneInfo.h": "a862e582eb7c5cc77091244adb9da1b028db8d7b9ce63a65f3088fba48eb13b4"
}

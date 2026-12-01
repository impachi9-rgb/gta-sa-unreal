"""CStats 1.0 US: unmodified instructions, including loaders, reactions and save/load.
File/CRT text services, HUD, audio listening times, pad and player lookup are boundaries.
The fixture contains derived state only and belongs in the ignored build directory.
"""

import argparse
import random
import struct
from pathlib import Path
from prepare_weapon_info_oracle import LoaderOracle
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EIP

BASE = 0x6000000
PAD, PED, PDATA, VEHICLE, MATRIX = (
    BASE,
    BASE + 0x1000,
    BASE + 0x2000,
    BASE + 0x3000,
    BASE + 0x4000,
)
HOOKS = {
    0x53FB70: 0,
    0x588B50: 0,
    0x6A0050: 4,
    0x588BE0: 0,
    0x588D40: 0,
    0x507020: 0,
    0x441390: 0,
    0x56E210: 0,
    0x5D1270: 0,
    0x5D1300: 0,
    0x49CDA0: 0,
    0x56E0D0: 0,
    0x5EFFE0: 24,  # CPed::Say (thiscall, six arguments), from WorkOutEnergyFromHunger
    0x53F920: 12,  # CPad::StartShake (thiscall, three arguments)
}
FUNCS = {
    "init": 0x55C0C0,
    "get": 0x558E40,
    "set": 0x55A070,
    "inc": 0x55C180,
    "dec": 0x559FA0,
    "modify": 0x55D090,
    "check": 0x559760,
    "display": 0x55B980,
    "run": 0x55C6F0,
    "sprint": 0x55C660,
    "swim": 0x55C990,
    "cycle": 0x55C780,
    "drive": 0x55CAC0,
    "fly": 0x55CC00,
    "bike": 0x55CD60,
    "weapon": 0x55CEB0,
    "fight": 0x55CFA0,
    "respawn": 0x55CFC0,
    "health": 0x55D030,
    "fat": 0x55C470,
    "modifier": 0x559AF0,
    "rating": 0x559080,
    "group": 0x559A50,
    "mins": 0x559540,
    "secs": 0x559560,
    "save": 0x5D3B40,
    "load": 0x5D3BF0,
    "percentage": 0x5591E0,
    "respect": 0x55BC50,
    "sex": 0x55BF20,
    "hunger": 0x56E610,  # CPlayerInfo::WorkOutEnergyFromHunger, this = CWorld::Players[0]
}
PLAYER = 0xB7CD98


def bits(v):
    return struct.unpack("<I", struct.pack("<f", v))[0]


def hexf(v):
    return "%08x" % bits(v)


class StatsOracle(LoaderOracle):
    def __init__(self, exe, content):
        super().__init__(exe)
        self.uc.mem_map(BASE, 0x10000)
        self.content = content
        self.events = []
        self.saved = bytearray()
        self.loading = b""
        self.loadpos = 0
        self.help = False
        self.coop = False
        self.taggedPercentage = 0
        self.helpFlags = False
        for at in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.service, begin=at, end=at)
        self.write(0xB7CD98, "<I", PED)
        self.write(PED + 0x480, "<I", PDATA)
        self.write(0xB7CEE7, "<B", 100)
        self.write(PED + 0x540, "<f", 100.0)
        self.write(PED + 0x598, "<i", 0)
        self.write(VEHICLE + 0x14, "<I", MATRIX)

    def service(self, uc, at, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda i: self.read(sp + 4 + 4 * i, "<I")[0]
        if at == 0x538900:
            name = self.cstring(arg(0)).replace("\\", "/").split("/")[-1].lower()
            if name in ("statdisp.dat", "ar_stats.dat"):
                self.feed((self.content / "data" / name).read_bytes())
        if at not in HOOKS:
            return super().service(uc, at, size, user)
        result = 0
        if at == 0x53FB70:
            result = PAD
        elif at == 0x588B50:
            result = int(self.help)
        elif at == 0x441390:
            result = int(self.coop)
        elif at == 0x56E210:
            result = PED
        elif at == 0x49CDA0:
            result = self.taggedPercentage
        elif at == 0x507020:
            result = (
                0xB78E58  # scene's audio service supplies this exact listening list
            )
        elif at == 0x6A0050:
            result = arg(0)
        elif at == 0x588BE0:
            text = "text:" + self.cstring(arg(0))
            if self.helpFlags:
                text += ":%d:%d:%d" % (arg(1) & 255, arg(2) & 255, arg(3) & 255)
            self.events.append(text)
        elif at == 0x5EFFE0:
            self.events.append("say:%d" % (arg(0) & 65535))
        elif at == 0x53F920:
            self.events.append("shake:%d:%d:%d" % (arg(0) & 65535, arg(1) & 255, arg(2) & 255))
        elif at == 0x588D40:
            self.events.append(
                "bar:%d:%d:%08x:%08x" % (arg(0) & 255, arg(1) & 65535, arg(2), arg(3))
            )
        elif at == 0x5D1270:
            self.saved.extend(uc.mem_read(arg(0), arg(1)))
            result = 1
        elif at == 0x5D1300:
            count = arg(1)
            uc.mem_write(arg(0), self.loading[self.loadpos : self.loadpos + count])
            self.loadpos += count
            result = 1
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, "<I")[0])
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[at])

    def snapshot(self):
        data = bytearray()
        for a, n in (
            (0xB79380, 328),
            (0xB79000, 892),
            (0xB78E90, 128),
            (0xB78A00, 8),
            (0xB78E58, 56),
            (0xB78CC8, 400),
        ):
            data.extend(self.uc.mem_read(a, n))
        data.extend(self.uc.mem_read(0xB794D8, 64))
        data.extend(self.uc.mem_read(0xB78200, 2048))
        data.extend(self.uc.mem_read(0xB78F10, 236))
        for a, n in (
            (0xB794D0, 4),
            (0xB794D4, 1),
            (0xB79534, 1),
            (PED + 0x540, 4),
            (0xB7CEDC, 2),
            (0xB7CEE7, 1),
        ):
            data.extend(self.uc.mem_read(a, n))
        data.extend(self.uc.mem_read(0x8CDEC8, 4))
        data.extend(self.uc.mem_read(0x8CDEC4, 4))
        return data.hex()


def main():
    p = argparse.ArgumentParser()
    p.add_argument("exe", type=Path)
    p.add_argument("fixture", type=Path)
    p.add_argument(
        "--saved-block",
        type=Path,
        help="1940-byte block extracted from a COPY of a native saved game",
    )
    args = p.parse_args()
    content = args.exe.parent / "content"
    o = StatsOracle(args.exe, content)
    rng = random.Random(0x55C0C0)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open("w", encoding="ascii", newline="\n") as f:
        emit = lambda *v: f.write(" ".join(map(str, v)) + "\n")
        emit("ar", (content / "data/ar_stats.dat").read_bytes().hex())
        emit("disp", (content / "data/statdisp.dat").read_bytes().hex())
        operations = 0

        def step(name, *a):
            nonlocal operations
            operations += 1
            o.events = []
            result = 0
            extra = None
            native = list(a)
            if name in ("get", "modifier", "percentage"):
                result = o.floating(FUNCS[name], *a)
            elif name in ("mins", "secs", "rating", "group"):
                result = o.call(FUNCS[name], *a)
            elif name in ("set", "inc", "dec", "modify"):
                o.call(FUNCS[name], a[0], bits(a[1]))
            elif name == "env":
                disabled, wide, replay, help_, menu, shown, coop = a
                o.write(PAD + 0x117, "<B", disabled)
                o.write(0xB6F065, "<B", wide)
                o.write(0xB5F852, "<B", replay)
                o.write(0xBA82E3, "<B", menu)
                o.write(0x8CDE56, "<B", shown)
                o.help = bool(help_)
                o.coop = bool(coop)
            elif name == "player":
                money, cheated, health, maxHealth, hunger = a
                o.write(0xB7CE50, "<i", money)
                o.write(0x96918C, "<B", cheated)
                o.write(PED + 0x540, "<f", health)
                o.write(0xB7CEE7, "<B", maxHealth)
                o.write(0xB7CEDC, "<h", hunger)
            elif name == "respect":
                reset, cheat, gang, kills = a
                o.taggedPercentage = kills
                o.write(0x96917F, "<B", cheat)
                o.write(0x96AB9C, "<f", gang)
                o.call(FUNCS[name], reset)
            elif name == "sex":
                o.write(0x969180, "<B", a[0])
                o.call(FUNCS[name])
            elif name == "message":
                id_, condition, value = a
                o.write(0xB794D0, "<I", 1)
                o.uc.mem_write(
                    0xB78200,
                    struct.pack("<HBBf8s", id_, 0, condition, value, b"ORATEST"),
                )
            elif name == "clock":
                o.write(0xB7CB5C, "<f", a[0])
            elif name == "counter":
                o.write(0xB794D8 + 4 * a[0], "<I", a[1])
            elif name == "display":
                o.call(FUNCS[name], a[0], a[1], bits(a[2]))
            elif name == "vehicle":
                x, y, z, gas, up, kind, wheels, ground = a
                o.write(VEHICLE + 0x44, "<3f", x, y, z)
                o.write(VEHICLE + 0x49C, "<f", gas)
                o.write(MATRIX + 0x28, "<f", up)
                o.write(VEHICLE + 0x590, "<i", kind)
                o.write(VEHICLE + 0x804, "<B", wheels)
                o.write(VEHICLE + 0x960, "<B", ground)
            elif name in ("drive", "fly", "bike"):
                o.call(FUNCS[name], VEHICLE)
            elif name == "cycle":
                o.call(FUNCS[name], a[0], VEHICLE)
            elif name == "hunger":
                never, disabled, menu, wide, cutscene, coop, remote, ped, attached, hour = a
                kept = [(at, kind, o.read(at, kind)[0]) for at, kind in (
                    (0x969174, "<B"), (PAD + 0x10E, "<h"), (0xBA82E3, "<B"), (0xB6F065, "<B"),
                    (0xB5F851, "<B"), (PLAYER + 0xB0, "<I"), (PLAYER, "<I"), (PED + 0xFC, "<I"))]
                o.write(0x969174, "<B", never)
                o.write(PAD + 0x10E, "<h", disabled)
                o.write(0xBA82E3, "<B", menu)
                o.write(0xB6F065, "<B", wide)
                o.write(0xB5F851, "<B", cutscene)
                o.write(PLAYER + 0xB0, "<I", VEHICLE if remote else 0)
                o.write(PLAYER, "<I", PED if ped else 0)
                o.write(PED + 0xFC, "<I", VEHICLE if attached else 0)
                o.write(0xB70153, "<B", hour)
                o.coop = bool(coop)
                o.helpFlags = True
                o.call(FUNCS[name], this=PLAYER)
                o.helpFlags = False
                o.coop = False
                for at, kind, value in kept:
                    o.write(at, kind, value)
                extra = ["hunger", o.read(0xB9B8F4, "<B")[0] & 1, *[o.read(at, "<B")[0] for at in (0xB9B8F2, 0xB9B8F1, 0xB9B8F0)]]
            elif name == "save":
                o.saved = bytearray()
                o.call(FUNCS[name])
                emit("saved", o.saved.hex())
            elif name == "external":
                o.saved = bytearray.fromhex(a[0])
            elif name == "load":
                o.loading = bytes(o.saved)
                o.loadpos = 0
                o.call(FUNCS[name])
            else:
                o.call(FUNCS[name], *a)
            emit("op", name, *[hexf(v) if isinstance(v, float) else v for v in a])
            emit("state", o.snapshot())
            emit("result", "%08x" % result)
            emit("events", "|".join(o.events) or "-")
            if extra:
                emit(*extra)

        step("init")
        step("clock", 1.0)
        for id_ in list(range(82)) + list(range(120, 343)):
            step("get", id_)
        for _ in range(650):
            id_ = rng.choice(list(range(82)) + list(range(120, 343)))
            v = rng.choice(
                [
                    0.0,
                    -1.0,
                    0.8,
                    1.9,
                    999.0,
                    1001.0,
                    32768.0,
                    65537.0,
                    rng.uniform(-300, 300),
                ]
            )
            step(rng.choice(["set", "inc", "dec", "modify"]), id_, v)
        for t in (
            -2147483648,
            -121,
            -61,
            -60,
            -59,
            -1,
            0,
            59,
            60,
            61,
            119,
            120,
            121,
            2147483647,
        ):
            step("mins", t & 0xFFFFFFFF)
            step("secs", t & 0xFFFFFFFF)
        step("init")
        for _ in range(100):
            step("set", 21, rng.uniform(0, 1000))
            step("set", 23, rng.uniform(0, 1000))
            step("set", 22, rng.uniform(0, 1000))
            step("set", 225, rng.uniform(0, 1000))
            step("set", 229, rng.uniform(0, 1000))
            step("set", 230, rng.uniform(0, 1000))
            for m in range(17):
                step("modifier", m)
        for i in range(7):
            flags = [0, 0, 0, 0, 0, 1, 0]
            if i < 5:
                flags[i] = 1
            elif i == 5:
                flags[5] = 0
            else:
                flags[6] = 1
            step("env", *flags)
            step("set", 69, 0.0)
            step("set", 69, 100.0)
            step("display", 1, 69, 25.0)
            step("display", 1, 69, 25.0)
        step("env", 0, 0, 0, 0, 0, 1, 0)
        step("init")
        step("clock", 1.6666666269302368)
        for action, counter, threshold in [
            ("run", 10, 36),
            ("sprint", 0, 35),
            ("swim", 3, 34),
            ("fat", 9, 42),
            ("fight", 9, 42),
        ]:
            step(
                "counter",
                counter,
                int(o.read(0xB78F10 + threshold * 4, "<f")[0] * 1000) + 2,
            )
            for i in range(6):
                step(
                    action,
                    *((1, 1) if action == "swim" else (10,) if action == "fat" else ())
                )
        for type_ in range(22, 33):
            for i in range(90):
                step("weapon", type_)
        for case in range(60):
            step(
                "vehicle",
                rng.choice([0.1, 0.3, 1.0, 2.0]),
                0.1,
                0.0,
                rng.choice([0.0, 1.0]),
                rng.choice([-1.0, 0.0, 1.0]),
                rng.choice([0, 1]),
                rng.randrange(5),
                rng.randrange(2),
            )
            for action, counter, threshold in [
                ("drive", 5, 37),
                ("fly", 6, 38),
                ("bike", 8, 40),
                ("cycle", 2, 39),
            ]:
                if case % 4 == 0:
                    step(
                        "counter",
                        counter,
                        int(o.read(0xB78F10 + threshold * 4, "<f")[0] * 1000) + 2,
                    )
                step(action, *((case % 2,) if action == "cycle" else ()))
        step("init")
        step("respect", 1, 0, 0.0, 0)
        for _ in range(90):
            step(
                "player",
                rng.randrange(-20000, 20000000),
                rng.randrange(2),
                rng.uniform(20, 200),
                200,
                rng.randrange(37),
            )
            for id_ in (
                0,
                1,
                23,
                64,
                65,
                66,
                68,
                80,
                124,
                126,
                128,
                133,
                135,
                137,
                151,
                152,
                153,
                158,
                159,
                177,
                224,
                228,
            ):
                step("set", id_, rng.uniform(0, 1000))
            step("rating")
            step("group")
            step("percentage")
            step("respect", 0, rng.randrange(2), rng.random(), rng.randrange(100))
            step("sex", rng.randrange(2))
        # FindMaxNumberOfGroupMembers (0x559A50) at its respect thresholds: one float below, the
        # threshold, one float above, and the values a NaN, a zero and a negative take.
        def neighbour(value, step_bits):
            return struct.unpack("<f", struct.pack("<I", struct.unpack("<I", struct.pack("<f", value))[0] + step_bits))[0]
        for threshold in (10.0, 60.0, 160.0, 330.0, 540.0, 800.0):
            for value in (neighbour(threshold, -1), threshold, neighbour(threshold, 1)):
                step("set", 64, value)
                step("group")
        for value in (float("nan"), 0.0, -0.0, -1.0, 1e30):
            step("set", 64, value)
            step("group")
        for threshold in (0.0, 1.0, 40.0, 60.0, 330.0, 1000.0):
            for condition in (0, 1):
                for delta in (-0.01, 0.0, 0.01):
                    step("message", 69, condition, threshold)
                    step("set", 69, threshold + delta)
        step("env", 0, 0, 0, 0, 0, 1, 0)
        step("message", 69, 1, 2000.0)
        for id_ in [
            21,
            22,
            23,
            24,
            25,
            64,
            *range(69, 80),
            81,
            160,
            164,
            165,
            210,
            223,
            225,
            229,
            230,
            233,
            *range(252, 258),
            139,
        ]:
            step("set", id_, 100.0)
            for difference in (0.0, 1.0, 1.001, 25.0, 1000.0):
                step("display", 1, id_, difference)
                step("display", 0, id_, difference)
        step("init")
        for counter, index, action in [(14, 58, "health"), (12, 57, "respawn")]:
            for delta in (-1, 0, 1):
                step(
                    "counter",
                    counter,
                    int(o.read(0xB78F10 + index * 4, "<f")[0]) + delta,
                )
                step(action, *((1,) if action == "health" else ()))
        # CPlayerInfo::WorkOutEnergyFromHunger: hours without food, NOTEAT, fat, muscle, health.
        step("init")
        step("env", 0, 0, 0, 0, 0, 1, 0)
        hour = 7
        step("player", 0, 0, 100.0, 100, 0)
        step("hunger", 0, 0, 0, 0, 0, 0, 0, 1, 0, hour)
        for case in range(900):
            r = rng.random()
            if r < 0.04:
                step("player", 0, 0, rng.uniform(1, 200), 100,
                     rng.choice([0, 0, 1, 40, 47, 48, 49, 60, 230, 231, 255, 256, 32766, 32767]))
            elif r < 0.10:
                step("set", rng.choice([21, 23]), rng.choice([0.0, -0.0, 10.0, 24.0, 25.0, 26.0, 50.0, 1000.0, -5.0]))
            elif r < 0.12:
                step("env", *rng.choice([(0, 0, 0, 0, 0, 1, 0), (0, 0, 0, 1, 0, 1, 0), (0, 0, 0, 0, 0, 0, 0)]))
            blockers = [0] * 9
            blockers[7] = 1
            if rng.random() < 0.12:
                which = rng.randrange(9)
                blockers[which] = 0 if which == 7 else 1
            if rng.random() < 0.8:
                hour = (hour + 1) % 24
            step("hunger", *blockers, hour)
        for _ in range(10):
            step("save")
            step("init")
            step("load")
        if args.saved_block:
            block = args.saved_block.read_bytes()
            if len(block) != 1940:
                raise ValueError("CStats block must be 1940 bytes")
            step("external", block.hex())
            step("load")
            for id_ in list(range(82)) + list(range(120, 343)):
                step("get", id_)
            step("save")
        emit("complete", operations)
    identity(
        args.exe,
        [content / "data/ar_stats.dat", content / "data/statdisp.dat"],
        args.fixture,
        {},
        None,
    )
    print("stats oracle:", operations, "operations ->", args.fixture)


if __name__ == "__main__":
    main()

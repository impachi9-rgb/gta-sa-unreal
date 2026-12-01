"""Player fight task oracle. Task/animation instructions execute unchanged; host services
are explicit hooks. Synthetic combo records/clips exercise timings independently of assets.
See docs/notes/melee.ru.md for boundaries. Fixture stays in the build tree.
"""

import argparse
import random
import struct
from pathlib import Path
import prepare_use_gun_oracle as gun
from prepare_use_gun_oracle import (
    GunOracle,
    PED,
    MATRIX,
    PDATA,
    INTEL,
    TASK,
    TARGET,
    TMATRIX,
    PAD,
    VEC,
    WEAPON_INFO,
    TIME_STEP,
    BASE,
)
from anim_oracle import FAKE_CLUMP, hexf, fbits, f32
from surfaces_handling_oracle import identity
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_ECX, UC_X86_REG_EAX, UC_X86_REG_EIP

INTEL = BASE + 0x8000

EXTERNAL = {
    0x559AF0: 0,
    0x540670: 0,
    0x56D270: 0,
    0x4E2BB0: 28,
    0x4E69F0: 4,
    0x4087E0: 8,
    0x600F30: 0,
    0x73A530: 0,
    0x5E05B0: 16,
    0x4ABA50: 0,
    0x4AB420: 8,
    0x821B1E: 0,
    0x49EB00: 16,
    0x5DEA00: 0,
    0x56E210: 0,
    0x564A20: 0,
    0x4C7170: 4,
    0x71CF50: 0,
    0x535300: 0,
    0x49F670: 12,
    0x532010: 0,
    0x600F080: 24,
    0x49F040: 40,
    0x821D1E: 0,
    0x542B50: 28,
    0x5A0D90: 20,
    0x542800: 0,
    0x600F090: 4,
}


class FightOracle(GunOracle):
    def __init__(self, exe):
        self.native_stats = False
        self.native_bones = False
        super().__init__(exe)
        for a in EXTERNAL:
            self.uc.hook_add(UC_HOOK_CODE, self.fight_host, begin=a, end=a)
        # Stats returns 1.0 in ST0; the function itself is a world/stat service.
        self.uc.mem_write(BASE + 0xF000, b"\xd9\x05" + struct.pack("<I", BASE + 0xF010) + b"\xc3")
        self.write(BASE + 0xF010, "<f", 1.0)

    def stub(self, uc, a, size, user):
        if a in (0x61C470, 0x61C530, 0x6240B0, 0x59C890):
            return
        if a == 0x5E4280:
            sp = uc.reg_read(UC_X86_REG_ESP)
            out = self.read(sp + 4, "<I")[0]
            self.write(out, "<3f", 0.0, 0.75, 0.0)
            ret = self.read(sp, "<I")[0]
            uc.reg_write(UC_X86_REG_EAX, out)
            uc.reg_write(UC_X86_REG_ESP, sp + 16)
            uc.reg_write(UC_X86_REG_EIP, ret)
            return
        return super().stub(uc, a, size, user)

    def fight_host(self, uc, a, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        arg = lambda n: self.read(sp + 4 + n * 4, "<I")[0]
        if a == 0x4C7170 and self.native_bones:
            return
        if a == 0x559AF0 and self.native_stats:
            return
        if a == 0x559AF0:
            uc.reg_write(UC_X86_REG_EIP, BASE + 0xF000)
            return
        result = 1 if a == 0x56D270 else 0
        if a == 0x73A530:
            result = 1
            self.calls.append("damage:%d:%d:%d:%d" % (arg(2), arg(3), arg(4), arg(5)))
        elif a == 0x5E05B0:
            result = uc.reg_read(UC_X86_REG_ECX)
            self.calls.append("external:6161840")
        elif a == 0x4ABA50:
            result = BASE + 0xF100
        elif a == 0x49EB00:
            self.calls.append("external:4844288")
        elif a == 0x56E210:
            result = PED
        elif a == 0x564A20:
            self.write(arg(3), "<H", 0)
        elif a == 0x4C7170:
            result = BASE + 0xD100
        elif a == 0x535300:
            result = BASE + 0xD100
        elif a in (0x49F670, 0x532010):
            self.calls.append("external:%d" % a)
        elif a == 0x600F080:
            self.calls.append("car:%d:%08x:%d" % (arg(5), arg(0), arg(1)))
        elif a == 0x71CF50:
            self.calls.append("external:7458640")
        if a == 0x542B50:
            self.calls.append("force:%s:%s" % (self.hexvec(sp + 4), self.hexvec(sp + 16)))
        elif a == 0x5A0D90:
            self.calls.append("object:%d:%08x" % (arg(4), arg(0)))
        elif a == 0x542800:
            self.calls.append("external:%d" % a)
        elif a == 0x600F090:
            self.write(BASE + 0xA01C, "<I", 0)
        if a == 0x4E2BB0:
            self.calls.append(
                "audio:%d:%08x:%08x:%d:%d:%d"
                % (
                    arg(0),
                    arg(1),
                    arg(2),
                    gun.signed(arg(6), 32),
                    -1 if not arg(3) else 1,
                    gun.signed(arg(4) if arg(0) != 0x3C else arg(5), 32),
                )
            )
        elif a == 0x4E69F0:
            self.calls.append("audio:%d:00000000:3f800000:0:-1:0" % arg(0))
        elif a == 0x4087E0:
            self.calls.append("request:%d" % (arg(0) - 25575))
        ret = self.read(sp, "<I")[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + EXTERNAL[a])
        uc.reg_write(UC_X86_REG_EIP, ret)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("exe", type=Path)
    p.add_argument("fixture", type=Path)
    args = p.parse_args()
    gun.WEAPON_GROUPS[:] = list(range(33, 46))
    gun.CALLBACKS[0x61DAE0] = "fight"
    o = FightOracle(args.exe)
    rng = random.Random(0x629920)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open("w", encoding="ascii", newline="\n") as f:
        emit = lambda *v: f.write(" ".join(map(str, v)) + "\n")
        o.setup_blocks(rng, emit)
        import math

        o.native_bones = True
        for pose in range(24):
            emit("bones", pose)
            for i, bone in enumerate(gun.BONE_IDS):
                angle = rng.uniform(-3.14, 3.14)
                c = f32(math.cos(angle))
                s = f32(math.sin(angle))
                matrix = [
                    (c, s, 0.0),
                    (-s, c, 0.0),
                    (0.0, 0.0, 1.0),
                    tuple(f32(rng.uniform(-4, 4)) for _ in range(3)),
                ]
                for k, row in enumerate(matrix):
                    o.write(gun.MATS + 64 * i + 16 * k, "<3f", *row)
                emit("bone", bone, *[hexf(v) for row in matrix for v in row])
            o.write(BASE + 0xD034, "<I", BASE + 0xD100)
            o.write(BASE + 0xD12C, "<I", BASE + 0xD200)
            o.write(BASE + 0xD200, "<H", 12)
            o.write(BASE + 0xD208, "<I", BASE + 0xD300)
            for i in range(12):
                _, bone, piece, x, y, z, r = o.read(0x8A6308 + 28 * i, "<3i4f")
                o.write(BASE + 0xD300 + 20 * i, "<4f4B", 0.0, 0.0, 0.0, r, 62, piece, 0, 0)
            o.call(0x4C7170, FAKE_CLUMP, this=BASE + 0xD000)
            emit("bound", *[hexf(v) for v in o.read(BASE + 0xD100, "<10f")])
            for i in range(12):
                values = o.read(BASE + 0xD300 + 20 * i, "<4f4B")
                emit("sphere", i, *[hexf(v) for v in values[:4]], *values[4:])
        o.native_bones = False
        # Read ST0 through a caller that stores its result, preserving native single precision.
        thunk = BASE + 0xF200
        value = BASE + 0xF240
        o.uc.mem_write(
            thunk,
            b"\xff\x74\x24\x04\xe8"
            + struct.pack("<i", 0x559AF0 - (thunk + 9))
            + b"\xd9\x1d"
            + struct.pack("<I", value)
            + b"\x83\xc4\x04\xc2\x04\x00",
        )
        o.native_stats = True
        for i in range(128):
            fat = f32(rng.uniform(0, 1500))
            muscle = f32(rng.uniform(0, 1500))
            o.write(0xB793D4, "<f", fat)
            o.write(0xB793DC, "<f", muscle)
            result = []
            for modifier in (3, 4):
                o.call(thunk, modifier)
                result.append(hexf(o.read(value, "<f")[0]))
            emit("stats", hexf(fat), hexf(muscle), *result)
        o.native_stats = False
        from fight_audio_oracle import AudioOracle

        audio = AudioOracle(args.exe)
        for weapon in list(range(16)) + [45]:
            for event in range(60, 69):
                for selector in (range(61, 69) if event == 60 else [0, 1]):
                    for maximum in (False, True):
                        sounds, ranges = audio.plan(weapon, event, bool(selector), maximum, swing=selector)
                        emit(
                            "soundplan",
                            weapon,
                            event,
                            selector,
                            int(maximum),
                            len(sounds),
                            len(ranges),
                            *["%d,%d,%08x,%08x,%08x" % (s[0], s[1], s[6], s[8], s[12]) for s in sounds]
                        )
        for j in range(13):
            group = 33 + j
            fire = [0.25, 0.3, 0.35, 0.2, 0.3]
            chain = [0.4, 0.5, 0.6, 0.35, 0.5]
            radius = [0.3] * 5
            data = struct.pack(
                "<i19f10B2x10iH2x",
                group,
                1.5,
                *fire,
                *chain,
                *radius,
                0.0,
                0.2,
                0.5,
                *([0] * 5),
                *([10, 15, 20, 25, 30]),
                *([65] * 5),
                *([66] * 5),
                0x60F
            )
            assert len(data) == 136
            o.uc.mem_write(0xC170D0 + j * 136, data)
            emit("combo", j, *["%02x" % b for b in data])
        # Scenes 7 and 8 (bug 256): the task created by the enter button while targeting
        # (MeleeAttackJustDown 4 -> command 12, 0x685E8F) with nothing in reach, then the
        # enter and fire buttons as the stance's next commands.
        scenes = [(4, 11, True), (4, 11, True), (5, 11, True), (7, 11, True), (9, 11, True), (8, 11, True),
                  (12, 11, True), (4, 12, False), (6, 12, False)]
        scenes[0] = (4, 11, False)
        for scene, (combo, first, hasTarget) in enumerate(scenes):
            o.new_clump()
            o.uc.mem_write(BASE, bytes(0x5000))
            o.uc.mem_write(BASE + 0xD000, bytes(0x800))
            o.write(PED + 0x14, "<I", MATRIX)
            o.write(PED + 0x18, "<I", FAKE_CLUMP)
            o.write(PED + 0x36, "<B", 3)
            for i, row in enumerate([(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, 0.0)]):
                o.write(MATRIX + 16 * i, "<3f", *row)
            o.write(PED + 0x47C, "<II", INTEL, PDATA)
            o.write(PED + 0x534, "<II", 1, 1)
            o.write(PED + 0x598, "<I", 0)
            o.write(PED + 0x72D, "<BB", combo, 255)
            weapon = 4 if combo == 9 else 9 if combo == 12 else 5 if combo == 8 else 0
            o.write(PED + 0x5A0, "<I", weapon)
            o.write(PED + 0x718, "<b", 0)
            o.write(WEAPON_INFO + weapon * 0x70 + 0x6E, "<B", combo)
            o.write(TIME_STEP, "<f", 1.0)
            o.env = {"pad": 1, "skill": 1, "targetBone": [0.0, 0.75, 0.0], "hand": [0.0, 0.0, 0.0]}
            o.uc.mem_write(INTEL, bytes(0x600))
            o.write(TARGET + 0x14, "<I", TMATRIX)
            o.write(TARGET + 0x36, "<B", 3)
            o.write(TARGET + 0x598, "<I", 4)
            o.write(TARGET + 0x540, "<f", 100.0)
            o.write(TARGET + 0x47C, "<I", INTEL + 0x400)
            for i, row in enumerate([(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.75, 0.0)]):
                o.write(TMATRIX + 16 * i, "<3f", *row)
            o.write(BASE + 0xA000, "<I", BASE + 0xE000)
            o.write(BASE + 0xE0E0, "<I", BASE + 0xF080)
            o.write(BASE + 0xA384, "<I", BASE + 0xE200)
            o.write(BASE + 0xE204, "<f", 2000.0)
            o.write(BASE + 0xA4C0, "<f", 1000.0)
            o.write(BASE + 0xA014, "<I", BASE + 0xB000)
            for i, row in enumerate([(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, 0.0)]):
                o.write(BASE + 0xB000 + 16 * i, "<3f", *row)
            o.write(BASE + 0xD100, "<6f", -2.0, -2.0, -2.0, 2.0, 2.0, 2.0)
            o.write(BASE + 0xA036, "<B", 2)
            o.write(VEC, "<6f", 0.0, 0.75, 0.0, 0.0, 0.0, 1.0)
            o.write(0xC177D0, "<21f", *([0.0, 0.75, 0.0] * 7))
            o.write(0xA9B0C8, "<I", BASE + 0xD000)
            o.write(BASE + 0xD014, "<I", BASE + 0xD100)
            o.write(BASE + 0xD100 + 0x24, "<f", 1.5)
            o.write(BASE + 0xD100 + 0x2C, "<I", BASE + 0xD200)
            o.write(BASE + 0xD200, "<H", 1)
            o.write(BASE + 0xD208, "<I", BASE + 0xD300)
            o.write(BASE + 0xD300, "<4f4B", 0.0, 0.75, 0.0, 0.2, 62, 3, 0, 255)
            o.write(TARGET + 0x1C, "<I", 1)
            o.write(INTEL + 0x130, "<I", TARGET if hasTarget else 0)
            o.call(0x61C470, 0, first, 2000, this=TASK)
            emit("scene", scene, combo, weapon, first, int(hasTarget))

            def step(name, *a):
                o.calls = []
                result = 0
                if name == "process":
                    result = o.call(0x629920, PED, this=TASK) & 255
                elif name == "control":
                    result = o.call(0x61C5E0, 0, a[0], this=TASK) & 255
                elif name == "update":
                    o.update(f32(0.02), True)
                elif name == "strikecar":
                    o.write(INTEL + 0x130, "<I", 0)
                    o.write(INTEL + 0xE0, "<I", BASE + 0xA000)
                    o.call(0x6240B0, PED, VEC, this=TASK)
                    o.write(INTEL + 0x130, "<I", TARGET if hasTarget else 0)
                    o.write(INTEL + 0xE0, "<I", 0)
                elif name == "object":
                    o.write(BASE + 0xA160, "<I", BASE + 0xE400)
                    o.write(BASE + 0xE418, "<f", 1.0)
                    o.write(BASE + 0xA040, "<I", a[0])
                    o.write(BASE + 0xA01C, "<I", 4)
                    o.write(BASE + 0xE010, "<I", BASE + 0xF090)
                    o.call(0x61D400, PED, BASE + 0xA000, VEC, VEC + 12, 3, 62, this=TASK)
                elif name == "car":
                    o.call(0x61D0B0, PED, BASE + 0xA000, VEC, VEC + 12, 3, 60, this=TASK)
                elif name == "strike":
                    o.call(0x6240B0, PED, VEC, this=TASK)
                elif name == "hitfront":
                    o.write(TASK + 0x24, "<bb", a[1], a[0])
                    o.write(TARGET + 0x558, "<f", 3.1415927410125732)
                    result = int(bool(o.call(0x61CBA0, PED, TARGET, VEC, VEC + 12, 3, this=TASK)))
                    o.write(TARGET + 0x558, "<f", 0.0)
                elif name == "hit":
                    result = int(bool(o.call(0x61CBA0, PED, TARGET, VEC, VEC + 12, 3, this=TASK)))
                elif name == "start":
                    o.write(TASK + 0x26, "<b", a[0])
                    o.call(0x623B10, PED, a[1], this=TASK)
                elif name == "abort":
                    result = o.call(0x6239F0, PED, a[0], 0, this=TASK) & 255
                emit("op", name, *a)
                listed, lines = o.associations_out()
                anim, idle = o.read(TASK + 0x1C, "<II")
                emit(
                    "state",
                    *o.read(TASK + 8, "<3BxiHHbb"),
                    *o.read(TASK + 0x24, "<4b"),
                    listed.index(anim) if anim in listed else -1,
                    listed.index(idle) if idle in listed else -1,
                    result
                )
                emit("ped", *o.read(PED + 0x534, "<II"), *[hexf(v) for v in o.read(PDATA + 0xC, "<3f")])
                for line in lines:
                    emit(line)
                emit("calls", "|".join(o.calls) or "-")
                emit("end")

            step("process")
            step("hit")
            step("strike")
            if combo != 12:
                step("car")
                step("strikecar")
            for frame in range(130):
                step("update")
                if first == 12:
                    command = {23: 12, 48: 12, 75: 11, 100: 12}.get(frame, 0)
                else:
                    command = 11 if hasTarget and frame in (23, 48, 75, 100) else 0
                step("control", command)
                step("process")
            for cmd in (0, 15, 16, 17, 18):
                step("start", cmd, 0)
            step("abort", 2)
            for move in range(5):
                step("hitfront", move, combo)
            for flags in (0, 4):
                step("object", flags)
            for cmd in (127, 128, 255, 0):
                step("control", cmd)
            o.call(0x61C530, this=TASK)
        emit("complete", len(scenes))
    identity(args.exe, [], args.fixture, {}, None)
    print("fight oracle ->", args.fixture)


if __name__ == "__main__":
    main()

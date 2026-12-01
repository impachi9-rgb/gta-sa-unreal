"""CTaskSimpleDuck 1.0 US executable comparison. Task instructions and animations run
unchanged; task-manager/pad/IK/weapon/world services supply explicit scene inputs.
"""

import argparse
import random
import struct
from pathlib import Path
import prepare_use_gun_oracle as gun
from prepare_use_gun_oracle import (
    GunOracle,
    BASE,
    PED,
    MATRIX,
    PDATA,
    INTEL,
    TASK,
    PAD,
    DUCK,
    TIME_STEP,
    WEAPON_INFO,
)
from anim_oracle import FAKE_CLUMP, hexf, fbits, f32, read_glb, read_clip, package_clip
from surfaces_handling_oracle import identity
from prepare_weapon_info_oracle import LoaderOracle
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_ECX,
    UC_X86_REG_ESP,
    UC_X86_REG_EIP,
)

EXTERNAL = {
    0x6819D0: 0,
    0x681810: 4,
    0x600F70: 0,
    0x821B1E: 0,
    0x61A5A0: 0,
    0x681B60: 8,
    0x442020: 0,
    0x441E10: 0,
}
PAD = (
    BASE + 0x8000
)  # full CPad must not overlap the duck task (the gun fixture stubs pad queries)


class DuckOracle(GunOracle):
    def __init__(self, exe):
        super().__init__(exe)
        self.gun_present = False
        self.duck_address = DUCK
        for a in EXTERNAL:
            self.uc.hook_add(UC_HOOK_CODE, self.duck_host, begin=a, end=a)

    def stub(self, uc, a, size, user):
        if a in (0x61C3D0, 0x61C420, 0x6924B0):
            return
        if a in (0x6010A0, 0x609560):
            sp = uc.reg_read(UC_X86_REG_ESP)
            uc.reg_write(UC_X86_REG_EAX, self.duck_address if a == 0x6010A0 else PAD)
            uc.reg_write(UC_X86_REG_EIP, self.read(sp, "<I")[0])
            uc.reg_write(UC_X86_REG_ESP, sp + (8 if a == 0x6010A0 else 4))
            return
        return super().stub(uc, a, size, user)

    def duck_host(self, uc, a, size, user):
        sp = uc.reg_read(UC_X86_REG_ESP)
        result = 0
        if a == 0x681810:
            result = (
                self.duck_address
                if self.read(sp + 4, "<I")[0] == 1
                else TASK if self.gun_present else 0
            )
        elif a == 0x600F70:
            result = TASK if self.gun_present else 0
        elif a == 0x61A5A0:
            result = DUCK + 0x80 if self.duck_address == DUCK else DUCK
        elif a == 0x681B60:
            old = self.duck_address
            self.duck_address = self.read(sp + 4, "<I")[0]
            if old:
                # Execute the old task's destructor, then return to the setter.
                code = gun.SCRATCH + 0x100
                uc.mem_write(
                    code,
                    b"\xb9"
                    + struct.pack("<I", old)
                    + b"\xe8"
                    + struct.pack("<i", 0x692030 - (code + 10))
                    + b"\xc2\x08\x00",
                )
                uc.reg_write(UC_X86_REG_EIP, code)
                return
        elif a == 0x441E10:
            result = 1
        ret = self.read(sp, "<I")[0]
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + EXTERNAL[a])
        uc.reg_write(UC_X86_REG_EIP, ret)


def collision_geometry(o, emit):
    # Run CTempColModels::Initialise, then CEntity::GetColModel for a ped with
    # bIsDucking clear/set. The physical three-sphere model does NOT shrink.
    o.call(0x5BA8C0)
    model = 0x968DF0
    mi = o.alloc(0x40)
    o.write(mi + 0x14, "<I", model)
    o.write(0xA9B0C8 + 7 * 4, "<I", mi)
    o.write(PED + 0x22, "<h", 7)
    o.write(PED + 0x36, "<B", 3)
    for duck in (0, 1):
        o.write(PED + 0x46C, "<I", duck * 0x4000000)
        cm = o.call(0x535300, this=PED)
        if cm != model:
            raise ValueError("unexpected physical ped collision model")
        cd = o.read(cm + 0x2C, "<I")[0]
        sp = o.read(cd + 8, "<I")[0]
        values = [*o.read(cm, "<10I")]
        for i in range(3):
            values.extend(o.read(sp + i * 20, "<4I"))
        emit("geometry", duck, *["%08x" % v for v in values])


def combined(o, emit):
    """Native setters + PlayerControlDucked + UseGun in secondary slot order.
    No duck query or ClearAnim is substituted. CWeapon::Fire is the recorded boundary.
    """
    info = getattr(o, "desert_eagle", None) or {
        "fire": 1,
        "flags": 0x7001,
        "group": 12,
        "offset": [0.41, 0.03, 0.12],
        "moveSpeed": 1.0,
        "loops": [f32(v / 30) for v in (7, 36, 8, 6, 30, 7, 40)],
    }
    for case, presses in enumerate(
        (
            (),
            (0,),
            (16, 18),
            (16, 18, 36, 38, 56, 58, 76, 78, 96, 98),
            (0,),
            (0, 100),
            (),
            (0,),
            (10, 12),
            (16,),
            (10,),
            # "+C" as a player does it at 30 Hz: C for two frames from the frame after
            # each shot (None: the presses follow the shots). 11: fire held; 12: fire
            # tapped for two frames every six; 13: the same taps without C. 14: case 11
            # at 240 Hz, about the frame rate of the user's reference game.
            None,
            None,
            (),
            None,
        )
    ):
        hz = {14: 240}.get(case, 30 if case in (6, 7, 8, 10, 11, 12, 13) else 50)
        frames = 1600 if case == 14 else 200
        step = f32(50 / hz)
        firing = case not in (4, 5)
        fire_on = (lambda f: f % 6 < 2) if case in (12, 13) else (lambda f: firing)
        hold = 2 if case != 14 else 16  # C held for 1/15 s
        reactive = presses is None
        presses = set() if reactive else set(presses)
        last_shot = None
        o.new_clump()
        o.gun_present = True
        o.duck_address = 0
        o.uc.mem_write(PAD, bytes(0x140))
        s = gun.make_scene(random.Random(14))
        s.update(
            weapons=[(24, info)],
            skill=0,
            pedType=0,
            playerData=True,
            animGroup=54,
            lookDirection=0.0,
            lookPitch=0.0,
            moveBlend=0.0,
            counter=0.0,
            matrix=[(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, 0.0)],
        )
        o.setup_ped(s)
        o.call(0x4D3AA0, FAKE_CLUMP, 54, 3)
        o.write(INTEL, "<I", PED)
        o.write(PED + 0x540, "<f", 100.0)
        ia = o.write_info(24, 0, info)
        o.write_info(24, 1, info)
        o.env = {
            "ducking": 0,
            "flags2": 0x400,
            "slot": 0,
            "weaponState": 0,
            "rotation": 0.0,
            "chosen": 0,
            "freeAim": 1,
            "camMode": 4,
            "timeStep": step,
            "looking": 0,
            "arm": [0, 0],
            "facing": 1,
            "pad": 1,
            "walkUpDown": 0,
            "walkLeftRight": 0,
            "skill": 0,
            "fireState": 1,
            "hand": [0.0, 0.0, 1.0],
            "targetBone": [0.0, 10.0, 1.0],
        }
        o.apply_env(o.env)
        o.call(gun.CTOR, 0, 0, 0, 0, 2 if firing else 1, 1, 0, this=TASK)
        emit(
            "gunscene",
            case,
            info["flags"],
            info["group"],
            *[hexf(v) for v in info["offset"]],
            hexf(info["moveSpeed"]),
            *[hexf(v) for v in info["loops"]],
            hexf(step),
            int(firing)
        )
        shots = []
        for frame in range(frames):
            now = 1000 + frame * 1000 // hz
            o.write(gun.TIME_MS, "<I", now)
            o.calls = []
            o.update(f32(step * f32(0.02)), True)
            if reactive and last_shot is not None and 1 <= frame - last_shot < 1 + hold:
                presses.add(frame)
            o.write(PAD + 0x24, "<h", 255 if frame in presses else 0)
            o.write(PAD + 0x54, "<h", 255 if frame - 1 in presses else 0)
            x, y = (0, 0)
            if case == 4:
                x, y = (128, 0) if 20 <= frame < 70 else (0, -90)
            if case == 5:
                x, y = (0, -90) if frame < 70 else (40, 90)
            target = case != 5
            o.env["walkLeftRight"] = x
            o.env["walkUpDown"] = y
            o.write(PAD + 0xC, "<h", 255 if target else 0)  # target in PC mode 0
            o.write(PED + 0x534, "<I", 1)
            if o.read(PED + 0x46C, "<I")[0] & 0x4000000:
                o.call(0x687F30, PED, this=gun.SCRATCH)
            elif frame in presses:
                o.call(0x601230, 0, this=INTEL)
            # ProcessPlayerWeapon: Fire then Aim; ControlGun keeps the higher command.
            if fire_on(frame):
                o.call(gun.CONTROL, PED, 0, 2, this=TASK)
            o.call(gun.CONTROL, PED, 0, 1, this=TASK)
            done = o.call(gun.PROCESS, PED, this=TASK) & 255
            if done:
                raise ValueError("unexpected gun end")
            if o.duck_address and o.call(0x694390, PED, this=o.duck_address) & 255:
                o.call(0x692030, this=o.duck_address)
                o.duck_address = 0
            o.call(gun.SET_POSITION, PED, this=TASK)
            if any(c.startswith("fire:") for c in o.calls):
                shots.append(now)
                last_shot = frame
            emit("frame", now, int(frame in presses), x, y, int(target), int(fire_on(frame)))
            listed, lines = o.associations_out()
            if o.duck_address:
                d = o.duck_address
                da, ma = o.read(d + 0x10, "<II")
                emit(
                    "ds",
                    *o.read(d + 8, "<IHh"),
                    *o.read(d + 0x18, "<4B"),
                    *["%08x" % v for v in o.read(d + 0x1C, "<2I")],
                    *o.read(d + 0x24, "<BB"),
                    listed.index(da) if da in listed else -1,
                    listed.index(ma) if ma in listed else -1,
                    0
                )
            else:
                emit("noduck")
            st, pd = o.state({ia: 0}, listed)
            emit(st, 0)
            emit(pd.replace("pd ", "gp ", 1))
            for line in lines:
                emit(line)
            emit("calls", "|".join(o.calls) or "-")
            emit("end")
        emit("shots", *shots)
        print(
            "coupled",
            case,
            "shots",
            shots,
            "intervals",
            [b - a for a, b in zip(shots, shots[1:])],
        )
        o.call(gun.DTOR, this=TASK)
        if o.duck_address:
            o.call(0x692030, this=o.duck_address)


def query_cases(o, emit):
    for mode in (-1, 0, 1, 2, 3, 4):
        for disabled in (0, 1):
            for duck_disabled in (0, 1):
                for held, old in ((0, 0), (255, 0), (255, 255), (0, 255)):
                    o.uc.mem_write(PAD, bytes(0x140))
                    o.write(PAD + 0x10A, "<h", mode)
                    o.write(PAD + 0x10E, "<h", disabled)
                    o.write(PAD + 0x11A, "<B", duck_disabled)
                    o.write(PAD + 0x24, "<h", held)
                    o.write(PAD + 0x54, "<h", old)
                    emit(
                        "padquery",
                        mode,
                        disabled,
                        duck_disabled,
                        held,
                        old,
                        o.call(0x540700, this=PAD) & 255,
                        o.call(0x540720, this=PAD) & 255,
                    )
    for player in (0, 4):
        for state in (-1, 1, 4, 5, 6, 7, 8):
            for fire, flags, type_ in (
                (0, 0, 0),
                (5, 0, 44),
                (1, 0, 41),
                (1, 0x2000, 24),
                (1, 0, 24),
            ):
                o.write(PED + 0x598, "<i", player)
                o.write(PED + 0x534, "<i", state)
                o.write(PED + 0x718, "<b", 0)
                o.write(PED + 0x5A0, "<i", type_)
                o.env["skill"] = 1
                o.write_info(
                    type_,
                    1,
                    {
                        "fire": fire,
                        "flags": flags,
                        "group": 0,
                        "offset": (0, 0, 0),
                        "moveSpeed": 1,
                        "loops": (0,) * 7,
                    },
                )
                emit(
                    "canquery",
                    player,
                    state,
                    fire,
                    flags,
                    type_,
                    o.call(0x692610, PED) & 255,
                )


def main():
    p = argparse.ArgumentParser()
    p.add_argument("exe", type=Path)
    p.add_argument("fixture", type=Path)
    args = p.parse_args()
    gun.CALLBACKS[0x692550] = "duck"
    o = DuckOracle(args.exe)
    sources = []
    weapon = args.exe.parent / "content" / "data" / "weapon.dat"
    melee = weapon.with_name("melee.dat")
    if weapon.exists() and melee.exists():
        loader = LoaderOracle(args.exe)
        loader.run(weapon.read_bytes(), melee.read_bytes())
        data = loader.uc.mem_read(WEAPON_INFO + 0x70 * (24 + 0x19), 0x70)
        o.desert_eagle = {
            "fire": struct.unpack_from("<I", data)[0],
            "flags": struct.unpack_from("<I", data, 0x18)[0],
            "group": struct.unpack_from("<i", data, 0x1C)[0],
            "offset": struct.unpack_from("<3f", data, 0x24),
            "moveSpeed": struct.unpack_from("<f", data, 0x3C)[0],
            "loops": struct.unpack_from("<7f", data, 0x40),
        }
        sources.extend([weapon, melee])
        print("weapon profile: native weapon.dat loader, poor Desert Eagle")
    else:
        print(
            "weapon profile: explicit synthetic Desert Eagle (content/data unavailable)"
        )
    # Only durations are needed by these task comparisons. Get them through the exe's
    # hierarchy builder from the user's clips; all poses remain two identity keys.
    o.clip_times = {}
    for block in ("ped", "python"):
        path = args.exe.parent / "content" / "anims" / (block + ".glb")
        if path.exists():
            sources.append(path)
            doc, binary = read_glb(path)
            for anim in doc["animations"]:
                seq, compressed = package_clip(read_clip(doc, binary, anim["name"]))
                hier = o.hierarchy(seq, compressed)
                o.clip_times[block, anim["name"]] = o.read(hier + 0x10, "<f")[0]
    print(
        "clip durations:",
        len(o.clip_times),
        "from content; remaining clips use seeded synthetic durations",
    )
    rng = random.Random(0x694390)
    args.fixture.parent.mkdir(parents=True, exist_ok=True)
    with args.fixture.open("w", encoding="ascii", newline="\n") as f:
        emit = lambda *v: f.write(" ".join(map(str, v)) + "\n")
        o.setup_blocks(rng, emit)
        collision_geometry(o, emit)
        for scene in range(9):
            o.new_clump()
            o.uc.mem_write(BASE, bytes(0x5000))
            o.gun_present = False
            o.write(PED + 0x14, "<I", MATRIX)
            o.write(PED + 0x18, "<I", FAKE_CLUMP)
            o.write(PED + 0x47C, "<II", INTEL, PDATA)
            for i, row in enumerate(
                [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, 0.0)]
            ):
                o.write(MATRIX + 16 * i, "<3f", *row)
            o.write(PED + 0x540, "<f", 100.0)
            o.write(PED + 0x598, "<I", 0)
            o.write(PED + 0x534, "<II", 1, 1)
            o.write(TIME_STEP, "<f", 1.0)
            o.write(gun.TIME_MS, "<I", 1000)
            o.env = {"pad": 1, "skill": 1, "duckTask": 1}
            control = [2, 2, 2, 2, 0, 1, 3, 4, 2][scene]
            duration = 0 if scene < 4 else 400
            whizz = 200 if scene == 5 else -1
            o.call(0x691FC0, control, duration, whizz & 0xFFFFFFFF, this=DUCK)
            emit("scene", scene, control, duration, whizz)

            def step(name, *a):
                o.calls = []
                result = 0
                if name == "process":
                    result = o.call(0x694390, PED, this=DUCK) & 255
                elif name == "update":
                    o.update(f32(0.02), True)
                elif name == "move":
                    o.call(0x6923F0, a[0], a[1], this=DUCK)
                elif name == "stop":
                    o.call(0x6924B0, this=DUCK)
                elif name == "timer":
                    o.call(0x692530, a[0], this=DUCK)
                elif name == "count":
                    o.call(0x6924C0, *a, this=DUCK)
                elif name == "type":
                    result = o.call(0x6924F0, a[0], this=DUCK) & 255
                elif name == "restart":
                    o.call(0x692390, PED, this=DUCK)
                elif name == "abort":
                    result = o.call(0x692100, PED, a[0], 0, this=DUCK) & 255
                elif name == "event":
                    event, vt, code = BASE + 0x9000, BASE + 0x9040, BASE + 0x9080
                    o.write(event, "<I", vt)
                    o.write(event + 0xE, "<h", a[1])
                    o.write(vt + 4, "<I", code)
                    o.write(vt + 0x28, "<I", code + 16)
                    o.uc.mem_write(code, b"\xb8" + struct.pack("<I", a[0]) + b"\xc3")
                    o.uc.mem_write(
                        code + 16, b"\xb8" + struct.pack("<I", a[2]) + b"\xc3"
                    )
                    result = o.call(0x692100, PED, 1, event, this=DUCK) & 255
                elif name == "field":
                    at = {
                        "x": DUCK + 0x1C,
                        "y": DUCK + 0x20,
                        "health": PED + 0x540,
                        "blend": o.read(DUCK + 0x10, "<I")[0] + 0x18,
                    }
                    o.write(at[a[0]], "<I", a[1])
                elif name == "setmove":
                    o.call(0x6939F0, PED, this=DUCK)
                elif name == "clock":
                    o.write(gun.TIME_MS, "<I", a[0])
                elif name == "destroy":
                    o.call(0x692030, this=DUCK)
                emit("op", name, *a)
                listed, lines = o.associations_out()
                da, ma = o.read(DUCK + 0x10, "<II")
                values = o.read(DUCK + 8, "<IHh")
                flags = o.read(DUCK + 0x18, "<4B")
                xy = o.read(DUCK + 0x1C, "<2I")
                ct, cd = o.read(DUCK + 0x24, "<BB")
                emit(
                    "ds",
                    *values,
                    *flags,
                    *["%08x" % v for v in xy],
                    ct,
                    cd,
                    listed.index(da) if da in listed else -1,
                    listed.index(ma) if ma in listed else -1,
                    result
                )
                emit("pd", o.read(PED + 0x46C, "<I")[0], *o.read(PED + 0x534, "<II"))
                emit(
                    "queries", o.call(0x61C3D0, this=DUCK), o.call(0x61C420, this=DUCK)
                )
                for line in lines:
                    emit(line)
                emit("calls", "|".join(o.calls) or "-")
                emit("end")

            step("process")
            for frame in range(100):
                step("clock", 1000 + 20 * frame)
                step("update")
                if scene not in (3,):
                    x = (
                        1.0
                        if scene == 2 and frame in range(20, 24)
                        else -1.0 if scene == 8 and frame in range(20, 24) else 0.0
                    )
                    y = (
                        -0.8
                        if scene == 1 and frame < 50
                        else 0.4 if scene == 1 else 0.0
                    )
                    step("move", fbits(x), fbits(y))
                if frame == 60 and scene < 3:
                    step("abort", 0)
                if frame == 22 and scene == 2:
                    step("abort", 1)  # a roll refuses even urgent abort
                if frame == 20 and scene == 0:
                    step("field", "blend", 0x7FC00000)
                    step("field", "blend", fbits(1.0))
                    step("field", "health", 0x7FC00000)
                    step("process")
                    step("field", "health", fbits(100.0))
                step("process")
            if scene == 0:
                step("field", "x", 0x7FC00000)
                step("setmove")
            if scene == 5:
                step("event", 49, 0x137, 1)
                step("event", 49, 0x137, 0)
                step("event", 48, 0x137, 1)
            step("abort", 1)
            step("restart")
            step("timer", 200)
            step("count", 1, 1)
            step("count", 7, 1)
            step("count", 255, 0)
            step("type", 4)
            step("timer", 999)
            step("type", 2)
            step("abort", 2)
            o.call(0x692030, this=DUCK)
        combined(o, emit)
        query_cases(o, emit)
        emit("complete", 24)
    identity(args.exe, sources, args.fixture, {}, None)
    print("duck oracle ->", args.fixture)


if __name__ == "__main__":
    main()

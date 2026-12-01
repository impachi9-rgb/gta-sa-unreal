#!/usr/bin/env python3
"""Checks tools/trace_compare.py on crafted traces in the port's format: an identical pair
passes, and each deliberate difference is reported at its step with the exit code 1."""
import math
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FIELDS = (
    "step frame time_ms step_ms time_step"
    " pad_lx pad_ly pad_rx pad_ry pad_l1 pad_l2 pad_r1 pad_r2 pad_up pad_down pad_left pad_right"
    " pad_start pad_select pad_square pad_triangle pad_cross pad_circle pad_l3 pad_r3"
    " pad_chat pad_walk pad_mouselook pad_radioskip"
    " mouse_x mouse_y"
    " ped ped_x ped_y ped_z ped_heading ped_vx ped_vy ped_vz ped_move_state ped_in_vehicle"
    " veh_model veh_x veh_y veh_z veh_rx veh_ry veh_rz veh_fx veh_fy veh_fz veh_ux veh_uy veh_uz"
    " veh_vx veh_vy veh_vz veh_wx veh_wy veh_wz"
    " cam_mode cam_x cam_y cam_z cam_fx cam_fy cam_fz cam_fov"
    " view_x view_y view_z view_fx view_fy view_fz"
).split()
INTEGERS = {"step", "frame", "time_ms", "step_ms", "ped", "ped_move_state", "ped_in_vehicle", "veh_model", "cam_mode"}


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def record(step):
    """A ped walking north for 60 steps, then driving model 411."""
    driving = step >= 60
    values = {field: 0 for field in FIELDS}
    values.update(step=step, frame=1000 + step, time_ms=50000 + step * 33 + step // 3, step_ms=33 + (step % 3 == 2),
                  time_step=f32(50.0 / 30.0), pad_ly=-128, mouse_x=f32(step % 5 - 2.0), ped=1,
                  ped_x=f32(2488.5), ped_y=f32(-1666.0 + step * 0.0931), ped_z=f32(13.34),
                  ped_heading=f32(math.pi - 0.001 * step), ped_vy=f32(0.0558), ped_move_state=4 if not driving else 1,
                  ped_in_vehicle=int(driving), veh_model=411 if driving else -1,
                  cam_mode=18 if driving else 4, cam_x=f32(2488.5), cam_y=f32(-1670.0 + step * 0.0931), cam_z=f32(14.9),
                  cam_fy=f32(0.98), cam_fz=f32(-0.199), cam_fov=f32(70.0),
                  view_x=f32(2488.5), view_y=f32(-1670.0 + step * 0.0931), view_z=f32(14.9), view_fy=f32(0.98), view_fz=f32(-0.199))
    if driving:
        values.update(veh_x=f32(2488.5), veh_y=f32(-1660.0 + (step - 60) * 0.4), veh_z=f32(13.1), veh_rx=1.0, veh_fy=1.0,
                      veh_uz=1.0, veh_vy=f32(0.4), veh_wz=f32(1.0e-7))
    return values


def write(path, records, source="port 30 Hz"):
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(f"# sa-trace 1\n# source {source}\n# fields {' '.join(FIELDS)}\n")
        for values in records:
            file.write(" ".join(str(values[f]) if f in INTEGERS or f.startswith("pad_") else f"{values[f]:.9g}"
                                for f in FIELDS) + "\n")


def run(*arguments):
    result = subprocess.run([sys.executable, os.path.join(HERE, "trace_compare.py"), *arguments],
                            capture_output=True, text=True)
    return result.returncode, result.stdout + result.stderr


def main():
    failures = []

    def expect(name, outcome, code, *needles):
        got, text = outcome
        bad = got != code or any(needle not in text for needle in needles)
        print(f"{'FAIL' if bad else 'ok  '} {name}")
        if bad:
            failures.append(name)
            print(f"  exit code {got}, expected {code}; expected in the output: {needles}\n{text}")

    with tempfile.TemporaryDirectory() as folder:
        def path(name):
            return os.path.join(folder, name)

        base = [record(step) for step in range(120)]
        write(path("a.txt"), base)
        write(path("same.txt"), base, "original")
        expect("identical traces", run(path("a.txt"), path("same.txt")), 0, "no field differs")

        # The absolute clocks are not compared by default, and are when asked.
        shifted = [dict(values, time_ms=values["time_ms"] + 7000, frame=values["frame"] + 9) for values in base]
        write(path("shifted.txt"), shifted)
        expect("another clock origin", run(path("a.txt"), path("shifted.txt")), 0, "no field differs")
        expect("clock origin compared on request", run(path("a.txt"), path("shifted.txt"), "--ignore", ""), 1, "time_ms", "frame")

        # One float off by 1.2e-4 from step 40 on and by 0.5 from step 100 on.
        drift = [dict(values) for values in base]
        for values in drift[40:]:
            values["ped_y"] = f32(values["ped_y"] + 1.2e-4) if values["step"] < 100 else f32(values["ped_y"] + 0.5)
        write(path("drift.txt"), drift)
        code, text = run(path("a.txt"), path("drift.txt"))
        row = next((line.split() for line in text.splitlines() if line.startswith("ped_y")), [])
        expect("a float drifts", (code, text), 1, "1 of ")
        expect("first step and largest step of the drift", (0 if row[2:3] == ["40"] and row[6:7] == ["100"] else 1, text), 0)
        expect("drift inside a tolerance", run(path("a.txt"), path("drift.txt"), "--tolerance", "1"), 0, "no field differs")
        code, text = run(path("a.txt"), path("drift.txt"), "--field-tolerance", "ped_*=0.01")
        row = next((line.split() for line in text.splitlines() if line.startswith("ped_y")), [])
        expect("drift beyond a field tolerance starts later", (0 if code == 1 and row[2:3] == ["100"] else 1, text), 0)
        expect("the field ignored", run(path("a.txt"), path("drift.txt"), "--ignore", "frame,time_ms,ped_y"), 0)

        # The smallest float difference there is.
        ulp = [dict(values) for values in base]
        ulp[77]["cam_fov"] = f32(70.0 - 7.62939453125e-06)
        write(path("ulp.txt"), ulp)
        expect("one unit in the last place", run(path("a.txt"), path("ulp.txt")), 1, "cam_fov", "77")

        # An integer field: the pad, the move state, the vehicle model.
        pad = [dict(values) for values in base]
        pad[5]["pad_cross"] = 255
        pad[61]["veh_model"] = 415
        write(path("pad.txt"), pad)
        expect("integer fields", run(path("a.txt"), path("pad.txt")), 1, "pad_cross", "veh_model", "2 of ")
        expect("integer fields are exact under a float tolerance", run(path("a.txt"), path("pad.txt"), "--tolerance", "1000"), 1, "pad_cross")

        # A heading that wraps is the same angle; a NaN on one side is a difference.
        wrap = [dict(values) for values in base]
        wrap[0]["ped_heading"] = f32(wrap[0]["ped_heading"] - 2.0 * math.pi)
        write(path("wrap.txt"), wrap)
        expect("heading wrapped by a turn", run(path("a.txt"), path("wrap.txt"), "--tolerance", "1e-5"), 0)
        nan = [dict(values) for values in base]
        nan[3]["veh_wz"] = math.nan
        write(path("nan.txt"), nan)
        expect("a NaN on one side", run(path("a.txt"), path("nan.txt"), "--tolerance", "1e9"), 1, "veh_wz", "inf")
        expect("a NaN on both sides", run(path("nan.txt"), path("nan.txt")), 0)

        # Traces of different lengths, and the same steps under an offset.
        write(path("short.txt"), base[:100])
        expect("a shorter trace", run(path("a.txt"), path("short.txt")), 1, "steps only in", "100..119")
        late = [dict(values, step=values["step"] + 10) for values in base]
        write(path("late.txt"), late)
        expect("steps numbered from 10", run(path("a.txt"), path("late.txt"), "--offset", "10"), 0, "120 compared")
        # A replay of a part (-SaTraceFrom/-SaTraceTo) against the whole original.
        expect("a range of steps", run(path("a.txt"), path("short.txt"), "--steps", "20..99"), 0, "80 compared")

        with open(path("broken.txt"), "w") as file:
            file.write("# sa-trace 1\n# fields step frame\n0 1 2\n")
        expect("a malformed trace", run(path("a.txt"), path("broken.txt")), 2, "3 values for 2 fields")

    print(f"{len(failures)} failed" if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

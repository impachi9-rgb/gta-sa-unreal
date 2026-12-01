"""Breaks sa::ProcessVehicleCollisionPasses on purpose, one way at a time, and reports which of the
vehicle tests notice (docs/notes/car-ram.ru.md). Restores the file after each mutation.

Usage: python tools/mutate_joint_passes.py [build dir, default build/headless]
"""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "Source/SaGameCore/Private/VehiclePhysicsControl.cpp"
BUILD = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/headless"
TARGETS = ["car_car_behavior", "vehicle_physics_behavior"]
TESTS = "car_car|vehicle_physics"

MUTATIONS = {
    "torque flag stays off": ("    setTorque(true);\n", "    setTorque(false);\n"),
    "one extra collision round instead of four": ("    for (int i = 0; i < 4; ++i) {\n        collisionRound();",
                                                  "    for (int i = 0; i < 1; ++i) {\n        collisionRound();"),
    "second shift flag stays off": ("    setShift(true);\n", "    setShift(false);\n"),
    "each car runs all its passes alone": (
        "void ProcessVehicleCollisionPasses(std::span<const VehiclePassEntry> cars) {\n",
        "void ProcessVehicleCollisionPasses(std::span<const VehiclePassEntry> cars) {\n"
        "    if (cars.size() > 1) {\n        for (const VehiclePassEntry& e : cars) {\n"
        "            ProcessVehicleCollisionPasses(std::span<const VehiclePassEntry>(&e, 1));\n        }\n"
        "        return;\n    }\n"),
    "torque flag set on the first world only": (
        "    const auto setTorque = [&cars](bool value) {\n        for (const VehiclePassEntry& e : cars) {\n"
        "            e.world->noMoreCollisionTorque = value;\n        }\n    };",
        "    const auto setTorque = [&cars](bool value) {\n        if (!cars.empty()) {\n"
        "            cars.front().world->noMoreCollisionTorque = value;\n        }\n    };"),
}


def run(args):
    return subprocess.run(args, cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace")


def main() -> int:
    original = SOURCE.read_bytes()
    caught = 0
    try:
        for name, (old, new) in MUTATIONS.items():
            text = original.decode("utf-8")
            if old not in text:
                print(f"{name}: pattern not found")
                return 2
            SOURCE.write_bytes(text.replace(old, new, 1).encode("utf-8"))
            build = run(["cmake", "--build", str(BUILD), "--config", "Release", "--target", *TARGETS])
            if build.returncode != 0:
                print(f"{name}: build failed")
                return 2
            test = run(["ctest", "--test-dir", str(BUILD), "-C", "Release", "-R", TESTS])
            failed = [line.strip() for line in test.stdout.splitlines() if "Failed" in line and "Test" in line]
            print(f"{name}: {'caught by ' + '; '.join(failed) if failed else 'NOT caught'}")
            caught += bool(failed)
    finally:
        SOURCE.write_bytes(original)
        run(["cmake", "--build", str(BUILD), "--config", "Release", "--target", *TARGETS])
    print(f"{caught} of {len(MUTATIONS)} mutations caught")
    return 0


if __name__ == "__main__":
    sys.exit(main())

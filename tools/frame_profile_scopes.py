#!/usr/bin/env python3
"""Per-event costs of the SaUnreal scopes in CSV profiles (docs/notes/frame-time.ru.md).

    python tools/frame_profile_scopes.py build/frame-profile/before-fly/profile.csv build/frame-profile/after-fly/profile.csv

For each profile: the frames in which a traffic car or an ambient ped was created and the
median, 90th percentile and maximum of each scope in those frames, and the median excess of a
frame with a game step over a frame without. These numbers are inside one run, so they compare
across runs even when the machine's load moved every frame time.
"""
import statistics
import sys

from frame_profile_report import number, read_profile

SCOPES = ("TrafficCreate", "TrafficCarSpawn", "CarModelCopy", "CarPhysicsSetup", "CarVisualSetup", "CarBuildMeshes",
          "CarMeshComponent", "CarSharedMeshBuild", "TrafficCrew", "SpawnAmbientPed")


def summary(path: str) -> None:
    header, data = read_profile(path)
    column = {name: index for index, name in enumerate(header)}

    def values(rows, name):
        index = column.get(name)
        return [number(row[index]) if index is not None and index < len(row) else 0.0 for row in rows]

    print(path)
    for event in ("SaUnreal/TrafficCarsCreated", "SaUnreal/AmbientPedsSpawned"):
        rows = [row for row in data if event in column and number(row[column[event]]) > 0]
        print(f"  {len(rows)} frames with {event.split('/')[1]}")
        for scope in SCOPES:
            name = "SaUnreal/GameThread/" + scope
            if name not in column or not rows:
                continue
            v = sorted(values(rows, name))
            if v[-1] <= 0:
                continue
            print(f"    {scope:20} median {statistics.median(v):6.2f}  p90 {v[int(len(v) * 0.9)]:6.2f}  max {v[-1]:6.2f} ms")
        if rows:
            frame = sorted(values(rows, "FrameTime"))
            end = sorted(values(rows, "Exclusive/GameThread/EndOfFrameUpdates"))
            print(f"    {'frame time':20} median {statistics.median(frame):6.2f}  p90 {frame[int(len(frame) * 0.9)]:6.2f}  max {frame[-1]:6.2f} ms")
            print(f"    {'EndOfFrameUpdates':20} median {statistics.median(end):6.2f}  p90 {end[int(len(end) * 0.9)]:6.2f}  max {end[-1]:6.2f} ms")
    if "SaUnreal/StepsThisFrame" in column:
        steps = values(data, "SaUnreal/StepsThisFrame")
        frame = values(data, "FrameTime")
        game = values(data, "GameThreadTime")
        with_step = [g for g, s in zip(game, steps) if s > 0]
        without = [g for g, s in zip(game, steps) if s == 0]
        print(f"  game thread: median {statistics.median(with_step):.2f} ms with a step, {statistics.median(without):.2f} without; "
              f"frame time median {statistics.median(frame):.2f}")


for argument in sys.argv[1:]:
    summary(argument)

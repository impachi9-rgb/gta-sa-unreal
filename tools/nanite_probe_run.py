"""Runs inside the editor's -game session of tools/nanite_probe.ps1 (-ExecCmds="py ..."): steps the
player's view through the SaProbeView_<name> cameras of a probe level (tools/ue_nanite_probe.py),
records each with the CSV profiler (Saved/Profiling/CSV, one file per view, the view's name in
the file name) and quits. Frame counts: -SaProbeWarmup= frames before each recording (240: shaders,
streaming and Nanite's cluster streaming settle), -SaProbeFrames= recorded frames (300).
"""
import sys

import unreal


def argument(name, default):
    for item in sys.argv[1:] + unreal.SystemLibrary.get_command_line().split():
        if item.startswith(f"-{name}="):
            return item.split("=", 1)[1]
    return default


WARMUP = int(argument("SaProbeWarmup", "240"))
FRAMES = int(argument("SaProbeFrames", "300"))
LABEL = argument("SaProbeLabel", "probe")


class Runner:
    def __init__(self):
        # A -game session runs UGameEngine: no editor subsystems. The probe level is the one world
        # whose name starts with NaniteProbe.
        worlds = [w for w in unreal.ObjectIterator(unreal.World) if w.get_name().startswith("NaniteProbe")]
        if not worlds:
            raise RuntimeError("Nanite probe run: no NaniteProbe level loaded")
        self.world = worlds[0]
        cameras = unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.CameraActor)
        self.views = sorted((c for c in cameras if c.get_actor_label().startswith("SaProbeView_")), key=lambda c: c.get_actor_label())
        self.index = -1
        self.frame = 0
        self.recording = False
        unreal.log(f"Nanite probe run ({LABEL}): {len(self.views)} views, {WARMUP} + {FRAMES} frames each.")
        self.handle = unreal.register_slate_post_tick_callback(self.tick)
        self.next_view()

    def command(self, text):
        unreal.SystemLibrary.execute_console_command(self.world, text)

    def next_view(self):
        self.index += 1
        self.frame = 0
        if self.index >= len(self.views):
            unreal.unregister_slate_post_tick_callback(self.handle)
            unreal.log(f"Nanite probe run ({LABEL}): done.")
            self.command("quit")
            return
        view = self.views[self.index]
        controller = unreal.GameplayStatics.get_player_controller(self.world, 0)
        controller.set_view_target_with_blend(view, 0.0)
        unreal.log(f"Nanite probe run ({LABEL}): view {view.get_actor_label()}.")

    def tick(self, delta):
        if self.index >= len(self.views):
            return
        self.frame += 1
        name = self.views[self.index].get_actor_label().replace("SaProbeView_", "")
        if not self.recording and self.frame == WARMUP:
            self.command("csvprofile start")
            self.recording = True
        elif self.recording and self.frame == WARMUP + FRAMES:
            self.command("csvprofile stop")
            self.command("rhi.DumpMemory")
            self.recording = False
            unreal.log(f"Nanite probe run ({LABEL}): recorded {name}.")
            # The CSV profiler names its file by time; the log line above tells the files apart.
            self.next_view()


RUNNER = Runner()

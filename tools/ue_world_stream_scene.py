"""Create /Game/Maps/WorldStream: the empty level the streamed world is built in (roadmap P7).

It holds only the sky, the SA display settings with the GTA origin (0, 0, 0) and a player
start; the game mode streams every building from the player's content at run time.
"""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ue_world_scene import spawn, spawn_display_settings, spawn_sky


def main():
    level = "/Game/Maps/WorldStream"
    if unreal.EditorAssetLibrary.does_asset_exist(level):
        raise RuntimeError("Inspect the existing WorldStream level before replacing it")
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    spawn_sky()
    spawn_display_settings([0.0, 0.0, 0.0])
    # Grove Street, 60 m up, looking west.
    location = unreal.Vector(249500, 168500, 6000)
    spawn(unreal.PlayerStart, location, unreal.Rotator(0, -10, 180))
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, level):
        raise RuntimeError("Could not save WorldStream")
    unreal.log("World stream level saved")


main()

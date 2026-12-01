"""Draws the world's static meshes as they were imported, not as Nanite fallback meshes.

The glTF import leaves Nanite enabled on every static mesh. The project runs without Nanite
(r.Nanite.ProjectEnabled=False), so Unreal draws each mesh's fallback, which it simplifies on its
own (fallback relative error 1): laeJeffers04 kept 340 of its 426 triangles and lost the steps of
its alley, and neighbouring ground models no longer met along their edges. Turning Nanite off on
the asset makes the render mesh the imported one. Run through the editor's Python commandlet; it
is idempotent:

    UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=tools/ue_world_disable_nanite.py -unattended -nosplash -nullrhi
"""
import unreal

ROOTS = ["/Game/WorldProbe", "/Game/CoordinateProbe", "/Game/ResourceProbe"]


def disable_nanite(mesh):
    """Returns True when the mesh had Nanite enabled and was rebuilt without it."""
    if not isinstance(mesh, unreal.StaticMesh):
        return False
    settings = mesh.get_editor_property("nanite_settings")
    if not settings.get_editor_property("enabled"):
        return False
    settings.set_editor_property("enabled", False)
    mesh.set_editor_property("nanite_settings", settings)
    return True


def main():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.search_all_assets(True)
    search = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", "StaticMesh")],
                             package_paths=ROOTS, recursive_paths=True)
    found = registry.get_assets(search)
    changed = 0
    for index, data in enumerate(found):
        mesh = data.get_asset()
        if disable_nanite(mesh):
            unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
            changed += 1
        if index % 500 == 499:
            unreal.log(f"World Nanite: {index + 1} of {len(found)} meshes, {changed} changed.")
            unreal.SystemLibrary.collect_garbage()
    unreal.log(f"World Nanite: {len(found)} meshes, {changed} rebuilt without Nanite.")


if __name__ == "__main__":
    main()

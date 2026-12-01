#pragma once

#include "CoreMinimal.h"

#include "UiDraw.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSaHd, Log, All);

// The user's HD replacements (docs/notes/hd-assets.ru.md): tools/hd_overrides.py converts the
// texture dictionaries of their mod folders with the content converter into a folder laid out
// like the content (ui/..., weapons/<model>/<texture>.png, data/fonts.dat). A file there is
// read instead of the content's file of the same relative path. -SaHdRoot=<folder> names it;
// -SaNoHd ignores it (the converted content alone).
namespace SaHdOverrides
{
    // The override folder, or empty when there is none or -SaNoHd is given. Logged once.
    const FString& Root();
    // Root()/Relative when that file exists, else empty.
    FString File(const FString& Relative);
    // The PNG in Root()/Folder whose name (without .png) ends with Suffix, compared without
    // case (a weapon dictionary's "<model>icon", "<model>CROSSHAIR"), else empty.
    FString FindPng(const FString& Folder, const FString& Suffix);

    // Deviation by default (sa-aspect-ratio-fixes, the user's own plugin): the radar, its blips,
    // the gun crosshair and the sniper scope / camera viewfinder drawn at one scale on both axes,
    // so they are round on any screen. -SaOvalHud keeps the executable's 640-unit horizontal
    // stretch (ovals on a wide screen).
    sa::ui::RoundHud RoundHud();
}

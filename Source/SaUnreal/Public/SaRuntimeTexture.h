#pragma once

#include "CoreMinimal.h"
#include "Engine/TextureDefines.h"

#include "TextureMips.h"

#include <vector>

class UTexture2D;

// Textures the host makes at run time from the converted content (vehicles, the player's
// clothes, weapons, pickups, script objects, breakable objects, markers, water): one path that
// gives each a full mip chain built on the CPU (the core's sa::texmips, docs/notes/texture-mips.ru.md)
// and the World LOD group's sampler (anisotropic, linear between levels), as the imported world
// textures have (ADR 0031). A deviation from the converted data, not from the executable: the
// game samples what each TXD stores, most often one level, and such a level minified at a
// distance shimmers. -SaRuntimeMips=off makes every one of them a single level with its own
// filter again. HUD sprites, fonts and data textures do not come through here.

struct FSaRuntimeTextureOptions
{
    // The caller, for the log and the counts of sa.RuntimeTextureMips: "Vehicle", "Clothes", ...
    const TCHAR* Source = TEXT("?");
    bool bSrgb = true;
    TextureAddress AddressX = TA_Wrap;
    TextureAddress AddressY = TA_Wrap;
    // The filter of a single-level texture (-SaRuntimeMips=off, or bMips false): the one the
    // caller used before; with a chain the sampler is the World group's.
    TextureFilter SingleLevelFilter = TF_Bilinear;
    // 0: plain averages. Above 0: the alpha test's reference (0..255) of the material the texture
    // is drawn with; each level keeps level 0's coverage at it (ADR 0036).
    uint8 AlphaReference = 0;
    // False for a texture that must stay one level whatever the switch says.
    bool bMips = true;
};

// False with -SaRuntimeMips=off. Logs the mode once per run.
bool SaRuntimeTextureMips();

// A transient B8G8R8A8 texture of Width x Height from Bgra (Width * Height * 4 bytes), with its
// chain when SaRuntimeTextureMips() and Options.bMips, its resource created. Null for a bad size.
UTexture2D* SaMakeRuntimeTexture(const uint8* Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options);
UTexture2D* SaMakeRuntimeTexture(const TArray<uint8>& Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options);
// The same with levels 1.. built beforehand on another thread (sa::texmips::BuildChain of Bgra
// with Options.bSrgb and Options.AlphaReference); an empty Chain builds it here (bug 345).
UTexture2D* SaMakeRuntimeTexture(const TArray<uint8>& Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options,
    const std::vector<sa::texmips::Level>& Chain);

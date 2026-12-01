#pragma once

#include "CoreMinimal.h"

class UTexture2D;

// Bug 184 (docs/notes/texture-deband.ru.md): the 8-bit steps of the small soft textures drawn over
// a large part of the screen (the sky's clouds, the particles' smoke, dust and fog, the moving fog,
// the ped blob shadows) are smoothed when they are loaded (the core's sa::texdeband::Deband) and
// kept in half floats, as the coronas' textures of bug 156. A deviation of the presentation; the
// executable samples the 8-bit texels as they are. -SaExeTextureSteps loads them unsmoothed.

// False with -SaExeTextureSteps. Logs the mode once per run.
bool SaDebandTextures();

// BGRA bytes (as IImageWrapper's GetRaw gives them) to colours: with bSrgb, the colour codes are
// decoded from sRGB to linear light (the texture was sampled as an sRGB texture), otherwise they are
// taken as code / 255 (a texture sampled as raw bytes); alpha is code / 255. Smoothed unless
// -SaExeTextureSteps; bWrap reads across the edges as a tiled texture does.
void SaDecodeDebanded(const TArray<uint8>& Bgra, int32 Width, int32 Height, bool bSrgb, bool bWrap, TArray<FLinearColor>& Out);

// A transient half-float texture (PF_FloatRGBA, SRGB off, bilinear, no mips, never streamed) of the
// colours above.
UTexture2D* SaMakeHalfFloatTexture(const TArray<FLinearColor>& Texels, int32 Width, int32 Height, bool bWrap);

// Both: the usual way to load a PNG's bytes.
UTexture2D* SaMakeDebandedTexture(const TArray<uint8>& Bgra, int32 Width, int32 Height, bool bSrgb, bool bWrap);

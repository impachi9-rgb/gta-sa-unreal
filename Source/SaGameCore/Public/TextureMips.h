#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <span>
#include <vector>

// Mip chains built on the CPU for the textures the host makes at run time from the converted
// content (vehicles, the player's clothes, weapons, pickups, script objects, breakable objects,
// markers, water): docs/adr/0031-world-texture-mips.ru.md, docs/notes/texture-mips.ru.md.
//
// Not a port of the executable. The game samples these textures with whatever levels their TXD
// stores, most often one (tools/txd_mip_report.py); a single level minified at a distance is
// what shimmers under SMAA and FXAA. This is the same deviation as the imported world textures'
// Unreal chains (ADR 0031, alpha coverage ADR 0036), and the host turns it off with
// -SaRuntimeMips=off.
namespace sa::texmips {

struct Level {
    std::int32_t width{};
    std::int32_t height{};
    std::vector<std::uint8_t> bgra; // width * height * 4 bytes, B G R A
};

// Levels of a full chain down to 1x1, level 0 included: 1 + floor(log2(max(width, height))).
// 0 for an empty size.
SA_CORE_API std::int32_t FullChainLevels(std::int32_t width, std::int32_t height);

// One level down: max(1, size / 2) in each axis. Each texel is the box average of the source
// texels its footprint covers (2x2 for even sizes; an odd size spreads its last row or column
// over the last texel, so no source texel is dropped). The colour is weighted by alpha
// (premultiplied; a footprint without alpha keeps its plain mean), with srgb in linear light and
// encoded back; alpha is averaged as stored. The same filter as sa-modding-hub's "Rebuild mips".
SA_CORE_API Level Downsample(std::span<const std::uint8_t> bgra, std::int32_t width, std::int32_t height, bool srgb);

// The share of texels whose alpha passes an alpha test at `reference` (alpha >= reference).
SA_CORE_API float AlphaCoverage(std::span<const std::uint8_t> bgra, std::uint8_t reference);

// Scales the alpha of a level so that its coverage at `reference` comes as close as a search over
// the scale (0..8) can bring it to `target` (Unreal's bDoScaleMipsForAlphaCoverage, sa-modding-hub's
// PreserveAlphaCoverage): a thin opaque line in a clear texture keeps passing the test
// further down the chain instead of fading under it (ADR 0036).
SA_CORE_API void ScaleAlphaForCoverage(std::vector<std::uint8_t>& bgra, std::uint8_t reference, float target);

// Levels 1.. of a full chain of a B8G8R8A8 level 0 (level 0 itself is not copied). Each level is
// downsampled from the previous unscaled one. alphaReference 0: plain averages; above 0: each
// level keeps level 0's alpha coverage at that reference. Returns nothing for a bad size.
SA_CORE_API std::vector<Level> BuildChain(std::span<const std::uint8_t> bgra, std::int32_t width, std::int32_t height,
                                          bool srgb, std::uint8_t alphaReference);

}

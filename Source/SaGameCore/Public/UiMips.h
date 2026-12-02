#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <vector>

namespace sa::ui {

// Deviation for the user's HD interface textures only (bug 308, ADR 0172). The executable draws
// the interface with rwFILTERLINEAR and no mip maps; its own radar blips (16 x 16) and radar
// tiles (128 x 128) are magnified on screen, so that is enough. HD replacements are 4 times
// larger (64 x 64 blips, 512 x 512 tiles) and end up 1.5 to 4 times minified on the radar:
// bilinear sampling then skips texels, and a sprite moving by a fraction of a pixel changes
// shape from frame to frame (the blip "jitters" although its position is smooth). A mip chain
// sampled trilinearly removes that. The levels below are box-filtered 2 x 2 in linear light,
// colour weighted by alpha (no dark fringes around transparent texels).
struct MipLevel {
    std::int32_t width{};
    std::int32_t height{};
    std::vector<std::uint8_t> bgra; // 8-bit sRGB colour, linear alpha, rows top to bottom
};

// Levels 1.. of a BGRA8 sRGB image down to 1 x 1 (level 0, the image itself, is not included).
SA_CORE_API std::vector<MipLevel> BuildMipChain(const std::uint8_t* bgra, std::int32_t width, std::int32_t height);

} // namespace sa::ui

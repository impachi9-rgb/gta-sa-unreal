#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <span>

namespace sa {

struct ScanPoint {
    float x{}, y{};
};

// CWorldScan::ScanWorld (0x72CAE0): the integer cells covered by the convex hull of up to
// eight points (duplicates removed), visited row by row from the lowest y. The executable
// also visits and clears CWorldScan's extra-rectangle list (0xC815A8); that list belongs to
// the map renderer and is empty here, so callers that need it must visit it themselves.
SA_CORE_API void ScanWorld(std::span<const ScanPoint> points,
    const std::function<void(std::int32_t x, std::int32_t y)>& visit);

}

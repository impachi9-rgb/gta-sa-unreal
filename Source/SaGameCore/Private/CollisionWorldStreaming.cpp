#include "CollisionWorld.h"

#include <algorithm>

namespace sa {

void CollisionWorld::RemoveBuilding(std::int32_t index) {
    // CEntity::Remove (0x534AE0): the rectangle CEntity::Add used (AddBuilding's clamping),
    // each covered sector list loses the entity.
    const auto rect = GetBoundRect(buildings_[static_cast<std::size_t>(index)]);
    float left = rect.left, right = rect.right, bottom = rect.bottom, top = rect.top;
    if (left < -3000.0f) left = -3000.0f;
    if (!(right < 3000.0f)) right = 2999.0f;
    if (bottom < -3000.0f) bottom = -3000.0f;
    if (top > 3000.0f) top = 2999.0f;
    const auto clamp = [](std::int32_t sector) { return sector < 0 ? 0 : sector >= kSectors ? kSectors - 1 : sector; };
    for (std::int32_t y = SectorY(bottom); y <= SectorY(top); ++y) {
        for (std::int32_t x = SectorX(left); x <= SectorX(right); ++x) {
            auto& list = sectors_[static_cast<std::size_t>(clamp(y) * kSectors + clamp(x))];
            list.erase(std::remove(list.begin(), list.end(), index), list.end());
        }
    }
}

}

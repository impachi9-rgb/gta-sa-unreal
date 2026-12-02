#pragma once

#include "TimeCycle.h"
#include <functional>
#include <optional>

namespace sa {

struct EntitySeekPose {
    // Position already resolved from the entity's matrix or simple transform.
    Vector3 position;
    // Matrix forward when present; otherwise the simple transform's heading.
    std::optional<Vector3> matrixForward;
    float heading{};
};
// Host implementation of 0x5F5D80, with the seeking ped/world captured by the
// caller. Required for fixed, offset and radius calculators: no identity fallback.
using AdjustEntitySeekPosition = std::function<Vector3(Vector3)>;

SA_CORE_API Vector3 FixedEntitySeekPosition(Vector3 fixed, const AdjustEntitySeekPosition& adjust);
SA_CORE_API Vector3 StandardEntitySeekPosition(const EntitySeekPose& target);
SA_CORE_API Vector3 OffsetEntitySeekPosition(const EntitySeekPose& target, Vector3 offset,
    const AdjustEntitySeekPosition& adjust);
SA_CORE_API Vector3 RadiusEntitySeekPosition(const EntitySeekPose& target, float radius, float angleOffset,
    const AdjustEntitySeekPosition& adjust);

}

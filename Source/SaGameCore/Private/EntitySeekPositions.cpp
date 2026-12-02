#include "EntitySeekPositions.h"
#include "PlayerControl.h"
#include <cmath>

namespace sa {
// CEntitySeekPosCalculatorFixedPos::ComputeEntitySeekPos, 0x694830.
Vector3 FixedEntitySeekPosition(Vector3 fixed, const AdjustEntitySeekPosition& adjust) {
    return adjust(fixed);
}

// CEntitySeekPosCalculatorStandard::ComputeEntitySeekPos, 0x46AF20.
Vector3 StandardEntitySeekPosition(const EntitySeekPose& target) { return target.position; }

// CEntitySeekPosCalculatorXYOffset::ComputeEntitySeekPos, 0x6946A0.
Vector3 OffsetEntitySeekPosition(const EntitySeekPose& target, Vector3 offset,
    const AdjustEntitySeekPosition& adjust) {
    return adjust({target.position.x + offset.x, offset.y + target.position.y,
                   offset.z + target.position.z});
}

// CEntitySeekPosCalculatorRadiusAngleOffset::ComputeEntitySeekPos, 0x6946F0.
Vector3 RadiusEntitySeekPosition(const EntitySeekPose& target, float radius, float angleOffset,
    const AdjustEntitySeekPosition& adjust) {
    float forwardX, forwardY;
    if (target.matrixForward) {
        forwardX = target.matrixForward->x;
        forwardY = target.matrixForward->y;
    } else {
        forwardX = static_cast<float>(-std::sin(static_cast<double>(target.heading)));
        forwardY = static_cast<float>(std::cos(static_cast<double>(target.heading)));
    }
    const float heading = LimitRadianAngle(GetRadianAngleBetweenPoints(forwardX, forwardY, 0.f, 0.f));
    const float angle = LimitRadianAngle(heading + angleOffset);
    // FSIN remains unrounded until FMUL; FCOS is stored to float first.
    const float x = static_cast<float>(-std::sin(static_cast<double>(angle)) * static_cast<double>(radius));
    const float cosine = static_cast<float>(std::cos(static_cast<double>(angle)));
    const float y = radius * cosine;
    const float z = radius * 0.f;
    return adjust({target.position.x + x, y + target.position.y, z + target.position.z});
}
}

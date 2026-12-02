#pragma once

// CCurves: the path a car on rails (STATUS_SIMPLE) takes from the lane point of one link to
// the lane point of the next, from the gta_sa.exe 1.0 US disassembly in its operation order
// (gta-reversed as the map of names). docs/notes/traffic-collide.ru.md.

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// CCollision::DistToMathematicalLine2D (0x412A30).
SA_CORE_API float DistToMathematicalLine2D(float lineX, float lineY, float dirX, float dirY, float pointX, float pointY);

class SA_CORE_API Curves {
public:
    // 0x43C600: the original debug hook consists only of RET.
    static void TestCurves();
    // CCurves::DistForLineToCrossOtherLine (0x43C610): how far along the first line it meets
    // the second, -1 for parallel lines.
    static float DistForLineToCrossOtherLine(float baseX, float baseY, float dirX, float dirY, float otherBaseX,
                                             float otherBaseY, float otherDirX, float otherDirY);
    // CCurves::CalcSpeedVariationInBend (0x43C660).
    static float CalcSpeedVariationInBend(const Vector3& start, const Vector3& end, float startDirX, float startDirY,
                                          float endDirX, float endDirY);
    // CCurves::CalcSpeedScaleFactor (0x43C710): the length of the curve as it is driven.
    static float CalcSpeedScaleFactor(const Vector3& start, const Vector3& end, float startDirX, float startDirY,
                                      float endDirX, float endDirY);
    // CCurves::CalcCorrectedDist (0x43C880).
    static float CalcCorrectedDist(float current, float total, float speedVariation, float& interpolation);
    // CCurves::CalcCurvePoint (0x43C900): the point and the speed (m/s) at `time` (0..1) of a
    // curve driven in `traversalTimeInMs`.
    static void CalcCurvePoint(const Vector3& start, const Vector3& end, const Vector3& startDir, const Vector3& endDir,
                               float time, std::int32_t traversalTimeInMs, Vector3& position, Vector3& speed);
};

}

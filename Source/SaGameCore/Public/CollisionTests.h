#pragma once

#include "Collision.h"

namespace sa {

// CCollision::TestLineSphere (0x417470): does the segment reach the sphere?
SA_CORE_API bool TestLineSphere(const LineSegment& line, const ColSphere& sphere);
// CCollision::TestLineTriangle (0x413AC0): ProcessLineTriangle without the nearest-hit test.
SA_CORE_API bool TestLineTriangle(const LineSegment& line, const std::vector<ColVertex>& vertices,
                                  const ColTriangle& triangle, const ColTrianglePlane& plane);
// CCollision::TestLineOfSight (0x417730, a jump to 0x1564C40): any hit of a world line
// against a placed model. Like ProcessLineOfSight it skips see-through (and shoot-through)
// surfaces when asked; gta-reversed afbc26d7 inverts that test.
SA_CORE_API bool TestLineOfSight(const LineSegment& line, const Matrix& transform, ColModel& model,
                                 bool seeThroughCheck = false, bool shootThroughCheck = false,
                                 const SurfaceFilters* surfaces = nullptr);

}

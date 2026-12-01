#include "CollisionTests.h"

#include <cmath>

namespace sa {

// 0x417470: a quadratic in t with the original's term order.
bool TestLineSphere(const LineSegment& line, const ColSphere& sphere) {
    const Vector3& s = line.start;
    const Vector3& c = sphere.centre;
    const float dx = line.end.x - s.x, dy = line.end.y - s.y, dz = line.end.z - s.z;
    const float length = std::sqrt(dz * dz + dx * dx + dy * dy);
    const float mx = c.x - s.x, my = c.y - s.y, mz = c.z - s.z;
    const float r = sphere.radius;
    if (!(length >= 1e-6f)) {
        // A point: inside or on the sphere.
        return !(r * r < mz * mz + my * my + mx * mx);
    }
    const float b = (mz * dz + mx * dx + my * dy) * -2.0f;
    const float a = length * length;
    const float cc = c.z * c.z + c.y * c.y + c.x * c.x;
    const float ss = s.z * s.z + s.y * s.y + s.x * s.x;
    const float cs = s.z * c.z + s.x * c.x + s.y * c.y;
    const float term = cc + ss - (cs + cs) - r * r;
    const float discriminant = b * b - term * a * 4.0f;
    if (discriminant < 0.0f) {
        return false;
    }
    const float t = (-b - std::sqrt(discriminant)) / (a + a);
    return !(t < 0.0f) && !(t > 1.0f);
}

bool TestLineTriangle(const LineSegment& line, const std::vector<ColVertex>& vertices, const ColTriangle& triangle,
                      const ColTrianglePlane& plane) {
    // Same arithmetic as ProcessLineTriangle; any t on the segment counts.
    ColPoint point;
    float touch = 3.0e38f;
    return ProcessLineTriangle(line, vertices, triangle, plane, point, touch);
}

bool TestLineOfSight(const LineSegment& line, const Matrix& transform, ColModel& model, bool seeThroughCheck,
                     bool shootThroughCheck, const SurfaceFilters* surfaces) {
    const Matrix inverse = Invert(transform);
    const LineSegment local{TransformPoint(inverse, line.start), TransformPoint(inverse, line.end)};
    if (!TestLineBox(local, model.boxMin, model.boxMax)) {
        return false;
    }
    const auto skip = [&](std::uint8_t material) {
        return (seeThroughCheck && surfaces && surfaces->seeThrough.test(material)) ||
               (shootThroughCheck && surfaces && surfaces->shootThrough.test(material));
    };
    for (const auto& sphere : model.spheres) {
        if (!skip(sphere.surface.material) && TestLineSphere(local, sphere)) return true;
    }
    for (const auto& box : model.boxes) {
        if (!skip(box.surface.material) && TestLineBox(local, box.min, box.max)) return true;
    }
    CalculateTrianglePlanes(model);
    for (std::size_t i = 0; i < model.triangles.size(); ++i) {
        if (!skip(model.triangles[i].material) &&
            TestLineTriangle(local, model.vertices, model.triangles[i], model.trianglePlanes[i])) {
            return true;
        }
    }
    return false;
}

}

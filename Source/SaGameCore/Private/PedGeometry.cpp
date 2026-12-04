// CPedGeometryAnalyser for the ped's way round a car or an object (docs/notes/ped-avoidance.ru.md).
// Each function follows the executable's x87 code: the order of the sums, the reciprocal
// multiplications and the comparisons as the instructions do them (PC=24, so every step is a
// float). tests/ped_avoidance_comparison.cpp compares it with the executable's own code.

#include "PedGeometry.h"
#include "PedPhysicsInternal.h"

#include <cfloat>
#include <cmath>

namespace sa::pedgeometry {

namespace {

constexpr float kPlaneEdge = 0.2f;           // 0x858CC4, -0x858FDC
constexpr float kRayParallel = 0.001f;       // 0x858CDC
constexpr float kSphereScale = 1.1f;         // 0x858F14
constexpr float kTallObject = 6.0f;          // 0x86C6A8

// CVector::Normalise (0x59C910): x is set to 1 when the squared length is not positive.
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f) && !std::isnan(squared)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v.x = inverse * v.x;
    v.y = inverse * v.y;
    v.z = inverse * v.z;
}

// The three products and sums of the squared distance as the executable lays them out
// (FLD x, y, z; then z*z + y*y + x*x).
float SquaredZyx(float x, float y, float z) {
    return z * z + y * y + x * x;
}

float Abs(float v) {
    return v < 0.0f ? -v : v;
}

} // namespace

Vector3 FromMultiply(const Matrix& m, const Vector3& v) {
    return {m.up.x * v.z + m.forward.x * v.y + m.right.x * v.x + m.position.x,
            m.up.y * v.z + m.right.y * v.x + m.forward.y * v.y + m.position.y,
            m.up.z * v.z + m.right.z * v.x + m.forward.z * v.y + m.position.z};
}

float NormaliseAndMag(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f) && !std::isnan(squared)) {
        v.x = 1.0f;
        return 1.0f;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v.x = inverse * v.x;
    v.y = inverse * v.y;
    v.z = inverse * v.z;
    return 1.0f / inverse;
}

// 0x5F1FA6.
Corners BoundingBoxCorners(float z, const Entity& entity, float radius) {
    const Matrix& m = entity.matrix;
    const ColModel& model = *entity.model;
    Vector3 lo, hi;
    if (entity.object && model.hasCollisionVolumes && model.boxMax.z - model.boxMin.z > kTallObject &&
        (!model.boxes.empty() || !model.spheres.empty())) {
        // An object over 6 m tall: the boxes and spheres within a metre of z (0x5F207B).
        const float below = z - 1.0f, above = z + 1.0f;
        lo = {FLT_MAX, FLT_MAX, FLT_MAX};
        hi = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        const auto take = [&](const Vector3& a, const Vector3& b) {
            const Vector3 wa = FromMultiply(m, a), wb = FromMultiply(m, b);
            if (wa.z < below && wb.z < below) return;
            if (wa.z > above && wb.z > above) return;
            lo.x = lo.x < a.x ? lo.x : a.x;
            lo.y = lo.y < a.y ? lo.y : a.y;
            lo.z = lo.z < a.z ? lo.z : a.z;
            hi.x = hi.x > b.x ? hi.x : b.x;
            hi.y = hi.y > b.y ? hi.y : b.y;
            hi.z = hi.z > b.z ? hi.z : b.z;
        };
        for (const ColBox& box : model.boxes) {
            take(box.min, box.max);
        }
        for (const ColSphere& sphere : model.spheres) {
            const Vector3& c = sphere.centre;
            const float r = sphere.radius;
            take({c.x - r, c.y - r, c.z - r}, {r + c.x, r + c.y, r + c.z});
        }
    } else {
        lo = model.boxMin;
        hi = model.boxMax;
    }
    // 0x5F23D3: grown by the ped's radius.
    const float minX = lo.x - radius, minY = lo.y - radius, minZ = lo.z - radius;
    const float maxX = radius + hi.x, maxY = radius + hi.y, maxZ = radius + hi.z;
    const float rightSq = m.right.x * m.right.x + m.right.y * m.right.y;
    const float forwardSq = m.forward.x * m.forward.x + m.forward.y * m.forward.y;
    const float upSq = m.up.x * m.up.x + m.up.y * m.up.y;
    const float halfX = (maxX - minX) * 0.5f;
    const float halfY = (maxY - minY) * 0.5f;
    const float halfZ = (maxZ - minZ) * 0.5f;
    const Vector3 centre = FromMultiply(m, {(maxX + minX) * 0.5f, (maxY + minY) * 0.5f, (maxZ + minZ) * 0.5f});
    float weightX = halfX * rightSq;
    weightX = weightX + weightX;
    float weightY = halfY * forwardSq;
    weightY = weightY + weightY;
    float weightZ = halfZ * upSq;
    weightZ = weightZ + weightZ;
    // The axis that spans most of the xy plane is the principal one (0x5F2503).
    const Vector3* axis;
    const Vector3* first;
    const Vector3* second;
    float half, halfFirst, halfSecond;
    if (weightX > weightY && weightX > weightZ) {
        axis = &m.right, half = halfX;
        first = &m.forward, halfFirst = halfY;
        second = &m.up, halfSecond = halfZ;
    } else if (weightY > weightZ) {
        axis = &m.forward, half = halfY;
        first = &m.right, halfFirst = halfX;
        second = &m.up, halfSecond = halfZ;
    } else {
        axis = &m.up, half = halfZ;
        first = &m.right, halfFirst = halfX;
        second = &m.forward, halfSecond = halfY;
    }
    const float alongX = axis->x * half, alongY = axis->y * half, alongZ = half * 0.0f;
    const Vector3 front{alongX + centre.x, centre.y + alongY, centre.z + alongZ};
    const Vector3 back{centre.x - alongX, centre.y - alongY, centre.z - alongZ};
    Vector3 dir{axis->x, axis->y, 0.0f};
    Normalise(dir);
    const float a = (dir.x * first->x + dir.y * first->y) * halfFirst;
    const float b = (dir.x * first->y - dir.y * first->x) * halfFirst;
    const float c = (dir.x * second->x + dir.y * second->y) * halfSecond;
    const float d = (dir.x * second->y - dir.y * second->x) * halfSecond;
    const float along = Abs(c) + Abs(a);
    const float across = Abs(b) + Abs(d);
    const float sideX = across * dir.y, sideY = -dir.x * across;
    const float upX = along * dir.x, upY = along * dir.y;
    const float frontX = upX + front.x, frontY = front.y + upY;
    const float backX = back.x - upX, backY = back.y - upY;
    Corners out;
    out[0] = {frontX - sideX, frontY - sideY, z};
    out[1] = {backX - sideX, backY - sideY, z};
    out[2] = {backX + sideX, backY + sideY, z};
    out[3] = {frontX + sideX, frontY + sideY, z};
    return out;
}

// 0x5F1600.
Vector3 BoundingBoxCentre(float z, const Corners& corners) {
    Vector3 c{corners[0].x, corners[0].y, z};
    c.x = corners[1].x + c.x;
    c.y = corners[1].y + c.y;
    c.x = corners[2].x + c.x;
    c.y = corners[2].y + c.y;
    c.x = corners[3].x + c.x;
    c.y = corners[3].y + c.y;
    c.x = c.x * 0.25f;
    c.y = c.y * 0.25f;
    return c;
}

// 0x5F1670.
Planes BoundingBoxPlanes(const Corners& corners) {
    Planes out;
    Vector3 previous = corners[3];
    for (std::size_t i = 0; i < 4; ++i) {
        Vector3 edge{corners[i].x - previous.x, corners[i].y - previous.y, corners[i].z - previous.z};
        Normalise(edge);
        const Vector3 n{edge.y, -edge.x, 0.0f};
        out.normals[i] = n;
        out.d[i] = -(previous.z * n.z + previous.y * n.y + previous.x * n.x);
        previous = corners[i];
    }
    return out;
}

// 0x5F1750.
Planes BoundingBoxSegmentPlanes(const Corners& corners, const Vector3& centre) {
    Planes out;
    for (std::size_t i = 0; i < 4; ++i) {
        const Vector3& c = corners[i];
        const float x = c.x - centre.x;
        const float y = c.y - centre.y;
        const Vector3 n{-y, x, 0.0f};
        out.normals[i] = n;
        out.d[i] = -(c.z * n.z + n.y * c.y + c.x * n.x);
    }
    return out;
}

// 0x5F1450.
std::int32_t HitSide(const Vector3& p, const Planes& planes) {
    for (std::int32_t i = 0; i < 4; ++i) {
        const std::size_t previous = static_cast<std::size_t>((i + 3) & 3), current = static_cast<std::size_t>(i);
        const Vector3& np = planes.normals[previous];
        const float before = np.y * p.y + np.z * p.z + p.x * np.x + planes.d[previous];
        if (!(before >= 0.0f)) {
            continue;
        }
        const Vector3& nc = planes.normals[current];
        const float after = nc.y * p.y + nc.z * p.z + p.x * nc.x + planes.d[current];
        if (after < 0.0f) {
            return i;
        }
    }
    return 0;
}

// 0x5F3AC0.
std::int32_t HitSide(const Vector3& point, const Entity& entity, float radius) {
    return HitSide(point, BoundingBoxSegmentPlanes(point.z, entity, radius));
}

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Peds/PedGeometryAnalyser.cpp (GPL-3.0). x87 operation order confirmed in 1.0 US.
Planes BoundingBoxSegmentPlanes(float z, const Entity& entity, float radius) { // 0x5F36A0
    const auto corners = BoundingBoxCorners(z, entity, radius);
    return BoundingBoxSegmentPlanes(corners, BoundingBoxCentre(z, corners));
}
Vector3 BoundingBoxCentre(float z, const Entity& entity, float radius) { // 0x5F3B40
    return BoundingBoxCentre(z, BoundingBoxCorners(z, entity, radius));
}
std::int32_t PedHitSide(const Matrix& ped, const Vector3& velocity) { // 0x5F3640 -> 0x5F1E70
    Vector3 direction{-velocity.x, -velocity.y, -velocity.z};
    Normalise(direction);
    const std::array<Vector3, 4> dirs{ped.forward, {-ped.right.x, -ped.right.y, -ped.right.z},
        {-ped.forward.x, -ped.forward.y, -ped.forward.z}, ped.right};
    float best = -1.0f;
    std::int32_t side = 0;
    for (std::int32_t i = 0; i < 4; ++i) {
        const auto& d = dirs[static_cast<std::size_t>(i)];
        const float dot = direction.z * d.z + direction.y * d.y + direction.x * d.x;
        if (dot >= best) { best = dot; side = i; }
    }
    return side;
}
bool LiesInsideBoundingBox(const Vector3& pedPosition, const Vector3& point, const Entity& entity, float radius) { // 0x5F3880
    using pedphys::Round24;
    const double x = Round24(static_cast<double>(point.x) - entity.matrix.position.x);
    const double y = Round24(static_cast<double>(point.y) - entity.matrix.position.y);
    const double z = Round24(static_cast<double>(point.z) - entity.matrix.position.z);
    const double distance = Round24(Round24(Round24(z*z) + Round24(y*y)) + Round24(x*x));
    const double bound = entity.model->sphereRadius;
    if (!(distance < Round24(bound * bound))) { return false; }
    const auto planes = BoundingBoxPlanes(BoundingBoxCorners(pedPosition.z, entity, radius));
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& n = planes.normals[i];
        const double dot = Round24(Round24(Round24(static_cast<double>(n.x)*point.x) +
            Round24(static_cast<double>(n.z)*point.z)) + Round24(static_cast<double>(n.y)*point.y));
        if (Round24(dot + planes.d[i]) < 0.0) { return true; } // any negative plane, as in the executable
    }
    return false;
}
bool IsEntityBlockingTarget(const Entity& entity, const Vector3& point, float targetRadius, float radius) { // 0x5F3970
    using pedphys::Round24;
    const float x = entity.matrix.position.x - point.x;
    const float y = entity.matrix.position.y - point.y;
    if (std::abs(Round24(static_cast<double>(entity.matrix.position.z) - point.z)) > 3.0) { return false; }
    const double distance = Round24(std::sqrt(Round24(Round24(static_cast<double>(y)*y) + Round24(static_cast<double>(x)*x))));
    const double bound = entity.model->sphereRadius;
    const double limit = Round24(Round24(bound*bound) + Round24(static_cast<double>(targetRadius)*targetRadius));
    if (distance > limit) { return false; } // original compares distance with a sum of squared radii
    const float obscuration = targetRadius * 0.5f;
    const auto planes = BoundingBoxPlanes(BoundingBoxCorners(entity.matrix.position.z, entity, radius));
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& n = planes.normals[i];
        const double dot = Round24(Round24(Round24(static_cast<double>(n.x)*point.x) +
            Round24(static_cast<double>(n.z)*point.z)) + Round24(static_cast<double>(n.y)*point.y));
        if (Round24(Round24(dot + planes.d[i]) + obscuration) > 0.0) { return false; }
    }
    return true;
}

// 0x5F2C10.
bool ClosestSurfacePoint(const Vector3& p, const Corners& corners, Vector3& out) {
    float best = FLT_MAX;
    bool found = false;
    for (std::size_t i = 0; i < 4; ++i) {
        const Vector3& a = corners[i];
        const Vector3& b = corners[(i + 1) & 3];
        const float ex = b.x - a.x, ey = b.y - a.y, ez = b.z - a.z;
        const float length = std::sqrt(ez * ez + ey * ey + ex * ex);
        const float inverse = 1.0f / length;
        const float dx = ex * inverse, dy = ey * inverse, dz = ez * inverse;
        const float t = (p.z - a.z) * dz + (p.y - a.y) * dy + (p.x - a.x) * dx;
        if (t < 0.0f || std::isnan(t) || !(t <= length)) {
            continue;
        }
        const Vector3 q{dx * t + a.x, dy * t + a.y, dz * t + a.z};
        const float distance = SquaredZyx(p.x - q.x, p.y - q.y, p.z - q.z);
        if (distance < best) {
            best = distance;
            out = q;
            found = true;
        }
    }
    if (found) {
        return true;
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const Vector3& c = corners[i];
        const float distance = SquaredZyx(c.x - p.x, c.y - p.y, c.z - p.z);
        if (distance < best) {
            best = distance;
            out = c;
            found = true;
        }
    }
    return found;
}

bool ClosestSurfacePoint(const Vector3& point, const Entity& entity, Vector3& out, float radius) {
    return ClosestSurfacePoint(point, BoundingBoxCorners(point.z, entity, radius), out);
}

// 0x5F3C20.
ColSphere BoundingSphere(float pedZ, const Entity& entity, float radius) {
    const Corners corners = BoundingBoxCorners(pedZ, entity, radius);
    const Vector3 centre = BoundingBoxCentre(pedZ, corners);
    float farthest = 0.0f;
    for (const Vector3& c : corners) {
        const float squared = SquaredZyx(c.x - centre.x, c.y - centre.y, c.z - centre.z);
        if (squared > farthest) {
            farthest = squared;
        }
    }
    ColSphere out;
    out.centre = centre;
    out.radius = std::sqrt(farthest) * kSphereScale;
    return out;
}

// 0x53CE30.
bool SolveQuadratic(float a, float b, float c, float& out1, float& out2) {
    const float discriminant = b * b - a * c * 4.0f;
    if (discriminant < 0.0f) {
        return false;
    }
    const float root = std::sqrt(discriminant);
    const float inverse = 1.0f / a;
    out2 = (root - b) * inverse * 0.5f;
    out1 = (-b - root) * inverse * 0.5f;
    return true;
}

// 0x40FF20.
bool IntersectRay(const ColSphere& sphere, const Vector3& origin, const Vector3& dir, Vector3& out1, Vector3& out2) {
    const float x = origin.x - sphere.centre.x, y = origin.y - sphere.centre.y, z = origin.z - sphere.centre.z;
    float b = x * dir.x + z * dir.z + y * dir.y;
    b = b + b;
    const float c = z * z + x * x + y * y - sphere.radius * sphere.radius;
    float t1, t2;
    if (!SolveQuadratic(1.0f, b, c, t1, t2)) {
        return false;
    }
    out1 = {t1 * dir.x + origin.x, t1 * dir.y + origin.y, t1 * dir.z + origin.z};
    out2 = {t2 * dir.x + origin.x, t2 * dir.y + origin.y, t2 * dir.z + origin.z};
    return true;
}

// 0x5F5A36.
bool IsLineOfSightClear(const Vector3& pedPosition, const Vector3& target, const Entity& entity, float& outLength) {
    const ColSphere sphere = BoundingSphere(pedPosition.z, entity);
    Vector3 dir{target.x - pedPosition.x, target.y - pedPosition.y, target.z - pedPosition.z};
    NormaliseAndMag(dir);
    Vector3 a, b;
    if (!IntersectRay(sphere, pedPosition, dir, a, b)) {
        return true;
    }
    const Planes planes = BoundingBoxPlanes(BoundingBoxCorners(pedPosition.z, entity));
    outLength = 0.0f;
    const float radius = kPedNominalRadius;
    Vector3 s = pedPosition, t = target;
    for (std::size_t i = 0; i < 4; ++i) {
        const Vector3& n = planes.normals[i];
        const float ds = s.x * n.x + s.y * n.y + s.z * n.z + planes.d[i];
        const float dt = t.x * n.x + t.y * n.y + t.z * n.z + planes.d[i];
        const std::int32_t from = ds > radius ? 1 : (ds < -radius ? -1 : 0);
        const std::int32_t to = dt > radius ? 1 : (-radius > dt ? -1 : 0);
        if (from < 0) {
            if (to > 0) {
                const float along = dir.x * n.x + dir.y * n.y + dir.z * n.z;
                if (along > kRayParallel) {
                    const float k = -1.0f / along * ds;
                    t = {dir.x * k + s.x, dir.y * k + s.y, dir.z * k + s.z};
                }
            }
        } else if (to >= 0) {
            return true;
        } else if (from > 0) {
            const float along = dir.x * n.x + dir.y * n.y + dir.z * n.z;
            if (along > kRayParallel) {
                const float k = -1.0f / along * ds;
                s = {s.x + dir.x * k, s.y + dir.y * k, s.z + dir.z * k};
            }
        }
    }
    outLength = std::sqrt(SquaredZyx(t.x - s.x, t.y - s.y, t.z - s.z));
    return false;
}

// 0x5F3DD0.
std::int32_t RouteRoundEntityBoundingBox(const Vector3& pedPosition, const Vector3& from, const Entity& entity,
                                         const Vector3& to, PointRoute& route, std::int32_t forceDirection,
                                         const LineOfSight& lineOfSight, float radius) {
    route.count = 0;
    const float pedZ = pedPosition.z;
    {
        // With the radius at 0.175 (0x5F3DE6, the caller's put back at 0x5F3E8D): nothing to do
        // when both ends lie outside one side.
        const Planes planes = BoundingBoxPlanes(BoundingBoxCorners(pedZ, entity, 0.175f));
        for (std::size_t i = 0; i < 4; ++i) {
            const Vector3& n = planes.normals[i];
            if (0.0f < from.x * n.x + n.y * from.y + n.z * from.z + planes.d[i] &&
                0.0f < to.x * n.x + to.y * n.y + to.z * n.z + planes.d[i]) {
                return 0;
            }
        }
    }
    {
        // Both ends in one segment of the box: no need to go round.
        const Corners corners = BoundingBoxCorners(pedZ, entity, radius);
        Vector3 centre{(corners[0].x + corners[1].x + corners[2].x + corners[3].x) * 0.25f,
                       (corners[0].y + corners[1].y + corners[2].y + corners[3].y) * 0.25f, pedZ};
        const Planes segments = BoundingBoxSegmentPlanes(corners, centre);
        if (HitSide(from, segments) == HitSide(to, segments)) {
            return 0;
        }
    }
    const Corners corners = BoundingBoxCorners(pedZ, entity, radius);
    const Planes planes = BoundingBoxPlanes(corners);
    Vector3 f = from, t = to;
    Vector3 dir{to.x - from.x, to.y - from.y, to.z - from.z};
    Normalise(dir);
    const Vector3 start = from;
    bool edge = false;
    for (std::size_t i = 0; i < 4; ++i) {
        const Vector3& n = planes.normals[i];
        const float df = f.z * n.z + f.x * n.x + f.y * n.y + planes.d[i];
        const std::int32_t sideF = df <= kPlaneEdge ? (-kPlaneEdge <= df ? 0 : -1) : 1;
        const float dt = t.z * n.z + t.x * n.x + t.y * n.y + planes.d[i];
        const std::int32_t sideT = dt <= kPlaneEdge ? (-kPlaneEdge <= dt ? 0 : -1) : 1;
        const auto along = [&] {
            return -((start.z * n.z + start.x * n.x + start.y * n.y + planes.d[i]) /
                     (dir.z * n.z + dir.x * n.x + dir.y * n.y));
        };
        if (sideF == -1) {
            if (sideT == 1) {
                const float k = along();
                t = {dir.x * k + start.x, dir.y * k + start.y, dir.z * k + start.z};
            }
        } else if (sideT == -1) {
            if (sideF == 1) {
                const float k = along();
                f = {dir.x * k + start.x, dir.y * k + start.y, dir.z * k + start.z};
            }
        } else {
            edge = true;
            if (sideF == 0) {
                const float s = kPlaneEdge - df;
                f = {s * n.x + f.x, s * n.y + f.y, s * n.z + f.z};
            }
            if (sideT == 0) {
                const float s = kPlaneEdge - dt;
                t = {s * n.x + t.x, s * n.y + t.y, s * n.z + t.z};
            }
        }
    }
    if (!edge) {
        // The ends taken where the straight way meets the bounding sphere (0x5F43AE).
        const ColSphere sphere = BoundingSphere(pedZ, entity, radius);
        Vector3 flat{to.x - from.x, to.y - from.y, 0.0f};
        if (std::sqrt(flat.y * flat.y + flat.x * flat.x) == 0.0f) {
            return 0;
        }
        Normalise(flat);
        if (!IntersectRay(sphere, from, flat, f, t)) {
            return 0;
        }
    }
    // The planes the way between the ends leaves (fromPlane) and enters (toPlane) by (0x5F4485).
    std::int32_t fromPlane = -1, toPlane = -1;
    const Vector3 f0 = f;
    Vector3 way{t.x - f.x, t.y - f.y, t.z - f.z};
    Normalise(way);
    for (std::int32_t i = 0; i < 4; ++i) {
        const Vector3& n = planes.normals[static_cast<std::size_t>(i)];
        const float d = planes.d[static_cast<std::size_t>(i)];
        float a, b, k;
        if (i == 0) {
            a = f.x * n.x + f.z * n.z + f.y * n.y + d;
            b = t.x * n.x + t.z * n.z + t.y * n.y + d;
        } else {
            a = n.z * f.z + f.y * n.y + n.x * f.x + d;
            b = t.z * n.z + t.y * n.y + n.x * t.x + d;
        }
        if (a == 0.0f && b == 0.0f) {
            continue;
        }
        if (i == 0) {
            k = -((f0.x * n.x + f0.y * n.y + f0.z * n.z + d) / (way.x * n.x + way.y * n.y + way.z * n.z));
        } else {
            k = -((f0.y * n.y + f0.z * n.z + n.x * f0.x + d) / (way.y * n.y + way.z * n.z + n.x * way.x));
        }
        if (a < 0.0f || 0.0f <= b) {
            if (a <= 0.0f && 0.0f <= b) {
                toPlane = i;
                t = {way.x * k + f0.x, way.y * k + f0.y, way.z * k + f0.z};
            }
        } else {
            fromPlane = i;
            f = {way.x * k + f0.x, way.y * k + f0.y, way.z * k + f0.z};
        }
    }
    if (toPlane < 0 || fromPlane < 0) {
        return 0;
    }
    // The two ways round (0x5F4DA8): left goes down the corner indices, right up.
    PointRoute left, right;
    std::int32_t leftCount = 0, rightCount = 0;
    std::array<Vector3, 8> leftPoints{}, rightPoints{};
    leftPoints[static_cast<std::size_t>(leftCount++)] = from;
    std::int32_t index = (fromPlane + 3) & 3;
    leftPoints[static_cast<std::size_t>(leftCount++)] = corners[static_cast<std::size_t>(index)];
    while (index != toPlane) {
        index = (index + 3) & 3;
        leftPoints[static_cast<std::size_t>(leftCount++)] = corners[static_cast<std::size_t>(index)];
    }
    leftPoints[static_cast<std::size_t>(leftCount++)] = to;
    rightPoints[static_cast<std::size_t>(rightCount++)] = from;
    index = fromPlane;
    rightPoints[static_cast<std::size_t>(rightCount++)] = corners[static_cast<std::size_t>(index)];
    const std::int32_t rightEnd = (toPlane + 3) & 3;
    while (index != rightEnd) {
        index = (index + 1) & 3;
        rightPoints[static_cast<std::size_t>(rightCount++)] = corners[static_cast<std::size_t>(index)];
    }
    rightPoints[static_cast<std::size_t>(rightCount++)] = to;

    std::int32_t side;
    if (forceDirection == 0) {
        const Vector3 centre{(corners[0].x + corners[1].x + corners[2].x + corners[3].x) * 0.25f,
                             (corners[0].y + corners[1].y + corners[2].y + corners[3].y) * 0.25f,
                             (corners[0].z + corners[1].z + corners[2].z + corners[3].z) * 0.25f};
        struct Checked {
            bool clear{true};
            std::int32_t last{};
            LineHit blocker{};
            float length{};
        };
        const auto check = [&](const std::array<Vector3, 8>& points, std::int32_t count) {
            Checked out;
            out.last = count;
            for (std::int32_t i = 1; i < count; ++i) {
                const Vector3& previous = points[static_cast<std::size_t>(i - 1)];
                const Vector3& current = points[static_cast<std::size_t>(i)];
                Vector3 e{current.x - previous.x, current.y - previous.y, 0.0f};
                Normalise(e);
                Vector3 offset{e.y * 0.5f, -(e.x * 0.5f), 0.0f};
                if ((current.z - centre.z) * 0.0f + (current.y - centre.y) * offset.y +
                        (current.x - centre.x) * offset.x < 0.0f) {
                    offset = {offset.x * -1.0f, offset.y * -1.0f, offset.z * -1.0f};
                }
                LineHit hit = lineOfSight(previous, current);
                if (!hit.hit) {
                    hit = lineOfSight({previous.x + offset.x, previous.y + offset.y, previous.z + offset.z},
                                      {offset.x + current.x, offset.y + current.y, offset.z + current.z});
                }
                if (!hit.hit || hit.selfOrEntity) {
                    continue;
                }
                out.blocker = hit;
                if (hit.ped && hit.moveState != 1 &&
                    0.0f <= (current.x - previous.x) * hit.forward.x + (current.y - previous.y) * hit.forward.y +
                                (current.z - previous.z) * hit.forward.z) {
                    continue; // a ped walking the same way does not block
                }
                out.clear = false;
                out.last = i;
                break;
            }
            for (std::int32_t i = 0; i + 1 < count; ++i) {
                const Vector3& a = points[static_cast<std::size_t>(i)];
                const Vector3& b = points[static_cast<std::size_t>(i + 1)];
                const float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
                out.length = std::sqrt(x * x + y * y + z * z) + out.length;
            }
            return out;
        };
        const Checked l = check(leftPoints, leftCount);
        const Checked r = check(rightPoints, rightCount);
        const auto byLength = [&] { return l.length < r.length ? 1 : 2; };
        const auto byBlocker = [&] {
            if (l.blocker.id == r.blocker.id) {
                return byLength();
            }
            return l.blocker.boundRadius < r.blocker.boundRadius ? 1 : 2;
        };
        if (!l.clear) {
            if (r.clear) {
                side = 2;
            } else if (l.last == 1) {
                side = r.last < 2 ? byBlocker() : 2;
            } else if (1 < l.last && r.last == 1) {
                side = 1;
            } else {
                side = byBlocker();
            }
        } else {
            side = r.clear ? byLength() : 1;
        }
    } else {
        side = forceDirection != 1 ? 2 : 1;
    }
    const std::array<Vector3, 8>& taken = side == 1 ? leftPoints : rightPoints;
    const std::int32_t takenCount = side == 1 ? leftCount : rightCount;
    for (std::int32_t i = 1; i < takenCount - 1; ++i) {
        route.Add(taken[static_cast<std::size_t>(i)]);
    }
    route.Add(to);
    if (route.count > 1) {
        // The first corner is dropped when the second point lies on the ped's side already.
        const auto sideOf = [&](const Vector3& p) {
            const Corners c = BoundingBoxCorners(p.z, entity, radius);
            const Vector3 centre{(c[0].x + c[1].x + c[2].x + c[3].x) * 0.25f, (c[0].y + c[1].y + c[2].y + c[3].y) * 0.25f,
                                 p.z};
            return HitSide(p, BoundingBoxSegmentPlanes(c, centre));
        };
        if (sideOf(from) == sideOf(route.points[1])) {
            for (std::int32_t i = 0; i < route.count - 1; ++i) {
                route.points[static_cast<std::size_t>(i)] = route.points[static_cast<std::size_t>(i + 1)];
            }
            --route.count;
        }
    }
    --route.count;
    return side;
}

// 0x5F6110: the ped-position overload delegates to the existing full route calculation.
std::int32_t RouteRoundEntityBoundingBox(const Vector3& pedPosition, const Entity& entity,
    const Vector3& to, PointRoute& route, std::int32_t forceDirection, const LineOfSight& lineOfSight, float radius) {
    return RouteRoundEntityBoundingBox(pedPosition, pedPosition, entity, to, route, forceDirection, lineOfSight, radius);
}

} // namespace sa::pedgeometry

#include "CameraCollision.h"
#include "CollisionTests.h"

#include <algorithm>
#include <cmath>

// Read from the gta_sa.exe 1.0 US disassembly. The original computes on the x87 stack with
// 24-bit precision (RenderWare's FPU control word), so every operation rounds like a float
// operation; the term order below is the original's.
namespace sa {
namespace {

constexpr float kVertexScale = 1.0f / 128.0f;    // 0x858B88
constexpr float kNormalScale = 1.0f / 4096.0f;   // 0x858BFC
constexpr float kParallel = 1e-5f;               // 0x858C14
constexpr float kBackFaceNormalZ = 0.05f;        // 0x858C28
constexpr float kSearchPrecision = 0.001f;       // 0x8A5B10
constexpr std::int32_t kCacheLimit = 99;         // 0x63: one entry is kept free

Vector3 Vertex(const std::vector<ColVertex>& vertices, std::uint16_t index) {
    const auto& v = vertices[index];
    return {static_cast<float>(v.x) * kVertexScale, static_cast<float>(v.y) * kVertexScale,
            static_cast<float>(v.z) * kVertexScale};
}

// CColSphere transformed by a matrix: only the centre moves.
ColSphere Moved(const Matrix& m, const Vector3& centre, float radius) {
    return {TransformPoint(m, centre), radius, ColSurface{0, 0, 0xFF, 0}};
}

}

// 0x415230: only a's radius is used.
ColBox GetBoundingBoxFromTwoSpheres(const ColSphere& a, const ColSphere& b) {
    const float r = a.radius;
    ColBox box;
    const auto axis = [r](float pa, float pb, float& lo, float& hi) {
        if (pa < pb) {
            lo = pa - r;
            hi = r + pb;
        } else {
            lo = pb - r;
            hi = r + pa;
        }
    };
    axis(a.centre.x, b.centre.x, box.min.x, box.max.x);
    axis(a.centre.y, b.centre.y, box.min.y, box.max.y);
    axis(a.centre.z, b.centre.z, box.min.z, box.max.z);
    return box;
}

// 0x415590: the centre line against the box grown by a's radius (TestLineBox 0x412C70).
bool SphereCastVsBBox(const ColSphere& a, const ColSphere& b, const Vector3& min, const Vector3& max) {
    const float r = a.radius;
    const Vector3 lo{min.x - r, min.y - r, min.z - r};
    const Vector3 hi{max.x + r, max.y + r, max.z + r};
    return TestLineBox({a.centre, b.centre}, lo, hi);
}

// 0x417F20: a already touches, b touches (TestSphereSphere 0x411E70), or the centre line
// reaches the sphere grown by a's radius (TestLineSphere 0x417470).
bool SphereCastVsSphere(const ColSphere& a, const ColSphere& b, const ColSphere& sphere) {
    const float dx = a.centre.x - sphere.centre.x, dy = a.centre.y - sphere.centre.y,
                dz = a.centre.z - sphere.centre.z;
    const float reach = sphere.radius + a.radius;
    if (reach * reach > dx * dx + dz * dz + dy * dy) {
        return true;
    }
    if (TestSphereSphere(b, sphere)) {
        return true;
    }
    ColSphere grown = sphere;
    grown.radius = grown.radius + a.radius;
    return TestLineSphere({a.centre, b.centre}, grown);
}

// 0x4156D0: 0 for x, 2 for y, 4 for z. |x| stays on the x87 stack and is compared with the
// stored |y| and |z| (FCOM, TEST AH,0x41: a NaN or a tie fails); otherwise |y| against |z| picks
// between 2 and 4 the same way.
int GetPrincipleAxis(const Vector3& normal) {
    const float absY = std::fabs(normal.y);
    const float absZ = std::fabs(normal.z);
    const float absX = std::fabs(normal.x);
    const bool xLeads = absX > absY && absX > absZ;
    if (xLeads) {
        return 0;
    }
    const bool yLeads = absY > absZ;
    return yLeads ? 2 : 4;
}

// 0x415730: the three edge tests in the plane of the two minor axes; all three must agree.
// The x and z cases put zero with the positive side, the y case with the negative side
// (fcom with C0 / C0|C3), and NaN is negative in the first and positive in the second.
bool PointInPoly(const Vector3& p, const Vector3& normal, const std::array<Vector3, 3>& v) {
    bool s0, s1, s2;
    switch (GetPrincipleAxis(normal)) {
    case 0:
        s0 = ((p.y - v[0].y) * (v[1].z - v[0].z) - (v[1].y - v[0].y) * (p.z - v[0].z) >= 0.0f);
        s1 = ((p.y - v[1].y) * (v[2].z - v[1].z) - (p.z - v[1].z) * (v[2].y - v[1].y) >= 0.0f);
        s2 = ((p.y - v[2].y) * (v[0].z - v[2].z) - (p.z - v[2].z) * (v[0].y - v[2].y) >= 0.0f);
        break;
    case 2: {
        // fcom with C0|C3: below or equal zero (NaN counts as above).
        const auto le = [](float value) { return value < 0.0f || value == 0.0f; };
        s0 = le((p.x - v[0].x) * (v[1].z - v[0].z) - (p.z - v[0].z) * (v[1].x - v[0].x));
        s1 = le((v[2].z - v[1].z) * (p.x - v[1].x) - (p.z - v[1].z) * (v[2].x - v[1].x));
        s2 = le((p.x - v[2].x) * (v[0].z - v[2].z) - (p.z - v[2].z) * (v[0].x - v[2].x));
        break;
    }
    default:
        s0 = ((p.x - v[0].x) * (v[1].y - v[0].y) - (p.y - v[0].y) * (v[1].x - v[0].x) >= 0.0f);
        s1 = ((p.x - v[1].x) * (v[2].y - v[1].y) - (p.y - v[1].y) * (v[2].x - v[1].x) >= 0.0f);
        s2 = ((p.x - v[2].x) * (v[0].y - v[2].y) - (p.y - v[2].y) * (v[0].x - v[2].x) >= 0.0f);
        break;
    }
    return s0 == s1 && s0 == s2;
}

// 0x415A40: the squared distance between the swept centre (point + s * velocity, s in
// [0, 1]) and the edge a..b, clamped as in Sunday's segment-segment distance.
float ClosestSquaredDistanceBetweenFiniteLines(const Vector3& p, const Vector3& a, const Vector3& b,
                                               const Vector3& v, float vv) {
    const Vector3 u{b.x - a.x, b.y - a.y, b.z - a.z};
    const Vector3 w{p.x - a.x, p.y - a.y, p.z - a.z};
    const float uv = u.z * v.z + u.y * v.y + u.x * v.x;
    const float uu = u.x * u.x + u.z * u.z + u.y * u.y;
    const float wv = w.z * v.z + w.y * v.y + w.x * v.x;
    const float wu = w.x * u.x + w.z * u.z + w.y * u.y;
    const float denominator = uu * vv - uv * uv;
    float sD = denominator, tD = denominator;
    float sN, tN;
    if (denominator < kParallel) {
        sD = 1.0f;
        sN = 0.0f;
        tN = wu;
        tD = uu;
    } else {
        sN = wu * uv - wv * uu;
        tN = wu * vv - wv * uv;
        if (sN < 0.0f) {
            sN = 0.0f;
            tN = wu;
            tD = uu;
        } else if (sN > denominator) {
            sN = denominator;
            tD = uu;
            tN = wu + uv;
        }
    }
    bool clamp = false;
    if (tN < 0.0f) {
        tN = 0.0f;
        sN = -wv;
        clamp = true;
    } else if (tN > tD) {
        tN = tD;
        sN = uv - wv;
        clamp = true;
    }
    if (clamp) {
        if (sN < 0.0f) {
            sN = 0.0f;
        } else if (sN > vv) {
            sN = sD;
        } else {
            sD = vv;
        }
    }
    const float sc = std::fabs(sN) < kParallel ? 0.0f : sN / sD;
    const float tc = std::fabs(tN) < kParallel ? 0.0f : tN / tD;
    const float dx = (sc * v.x + w.x) - u.x * tc;
    const float dy = (sc * v.y + w.y) - u.y * tc;
    const float dz = (sc * v.z + w.z) - u.z * tc;
    return dz * dz + dy * dy + dx * dx;
}

// 0x415CF0: does a sphere of a's radius moving from a to b reach the triangle?
bool SphereCastVersusVsPoly(const ColSphere& a, const ColSphere& b, const std::vector<ColVertex>& vertices,
                            const ColTriangle& triangle, const ColTrianglePlane& plane) {
    const Vector3& c = a.centre;
    const float r = a.radius;
    const Vector3 v{b.centre.x - c.x, b.centre.y - c.y, b.centre.z - c.z};
    const float vv = v.z * v.z + v.y * v.y + v.x * v.x;
    const Vector3 n{static_cast<float>(plane.normalX) * kNormalScale, static_cast<float>(plane.normalY) * kNormalScale,
                    static_cast<float>(plane.normalZ) * kNormalScale};
    const Vector3 va = Vertex(vertices, triangle.a);
    const float distance = (c.z * n.z + c.y * n.y + c.x * n.x) - static_cast<float>(plane.offset) * kVertexScale;
    Vector3 q;
    if (!(std::fabs(distance) > r)) {
        // The centre is within r of the plane: its foot on the plane.
        q = {c.x - n.x * distance, c.y - n.y * distance, c.z - n.z * distance};
    } else {
        // The sphere's nearest point to the plane, moved along v onto the plane.
        const Vector3 near{c.x - n.x * r, c.y - n.y * r, c.z - n.z * r};
        const float along = (va.z - near.z) * n.z + (va.y - near.y) * n.y + (va.x - near.x) * n.x;
        if (along > 0.0f) {
            return false;
        }
        const float approach = n.z * v.z + n.y * v.y + n.x * v.x;
        if (along < approach || along == approach) {
            return false;
        }
        const float k = along / approach;
        q = {v.x * k + near.x, v.y * k + near.y, v.z * k + near.z};
    }
    const std::array<Vector3, 3> corners{va, Vertex(vertices, triangle.b), Vertex(vertices, triangle.c)};
    if (PointInPoly(q, n, corners)) {
        return true;
    }
    const float r2 = r * r;
    return ClosestSquaredDistanceBetweenFiniteLines(c, corners[0], corners[1], v, vv) < r2 ||
           ClosestSquaredDistanceBetweenFiniteLines(c, corners[2], corners[1], v, vv) < r2 ||
           ClosestSquaredDistanceBetweenFiniteLines(c, corners[0], corners[2], v, vv) < r2;
}

// CCamera::IsExtraEntityToIgnore (0x50CE80).
bool CameraCollision::IsExtraEntityToIgnore(std::int32_t index) const {
    return std::find(extraEntitiesToIgnore.begin(), extraEntitiesToIgnore.end(), index) !=
           extraEntitiesToIgnore.end();
}

// The bounding sphere test of 0x41A913 / 0x41ABCD: the entity's sphere (GetBoundCentre
// 0x534250 and the model's radius) against the sphere around both cast spheres.
bool CameraCollision::BoundSphereTouches(const ColSphere& bound, std::int32_t index) {
    const auto& entity = world_.BuildingAt(index);
    const ColModel& model = world_.Model(entity.model);
    const Vector3 centre = TransformPoint(entity.matrix, model.sphereCentre);
    const float dx = bound.centre.x - centre.x, dy = bound.centre.y - centre.y, dz = bound.centre.z - centre.z;
    const float reach = model.sphereRadius + bound.radius;
    return reach * reach > dz * dz + dy * dy + dx * dx;
}

// CCollision::SphereCastVsEntity (0x419F00): appends the entity's spheres, triangles and
// boxes the cast reaches to the cache. Returns true when it added any, or when the cache
// is full (then it stops at once).
bool CameraCollision::SphereCastVsEntity(const ColSphere& a, const ColSphere& b, std::int32_t index) {
    const auto& entity = world_.BuildingAt(index);
    if (!entity.usesCollision || IsExtraEntityToIgnore(index)) {
        return false;
    }
    ColModel& model = world_.Model(entity.model);
    const Matrix inverse = Invert(entity.matrix);
    // Both spheres take a's radius.
    const ColSphere la = Moved(inverse, a.centre, a.radius);
    const ColSphere lb = Moved(inverse, b.centre, a.radius);
    if (!SphereCastVsBBox(la, lb, model.boxMin, model.boxMax)) {
        return false;
    }
    Cache& cache = caches_[0];
    bool added = false;
    // false when the cache is full.
    const auto add = [&](std::uint8_t type, std::uint16_t item) {
        if (cacheCount_ >= kCacheLimit) {
            return false;
        }
        auto& entry = cache[static_cast<std::size_t>(cacheCount_)];
        entry.type = CameraColCacheEntry::None;
        entry.entity = added ? -1 : index;
        added = true;
        auto& out = cache[static_cast<std::size_t>(cacheCount_++)];
        if (type == CameraColCacheEntry::Sphere) out.sphere = item;
        else if (type == CameraColCacheEntry::Triangle) out.triangle = item;
        else out.box = item;
        out.type = type;
        return true;
    };
    // Spheres, last first.
    for (std::int32_t i = static_cast<std::int32_t>(model.spheres.size()) - 1; i >= 0; --i) {
        if (SphereCastVsSphere(la, lb, model.spheres[static_cast<std::size_t>(i)]) &&
            !add(CameraColCacheEntry::Sphere, static_cast<std::uint16_t>(i))) {
            return true;
        }
    }
    const bool doubleSided = tryDoubleSidedCollision_;
    CalculateTrianglePlanes(model);
    // false when the cache is full.
    const auto triangle = [&](std::int32_t t) {
        const auto& tri = model.triangles[static_cast<std::size_t>(t)];
        const auto& plane = model.trianglePlanes[static_cast<std::size_t>(t)];
        if (SphereCastVersusVsPoly(la, lb, model.vertices, tri, plane) &&
            !add(CameraColCacheEntry::Triangle, static_cast<std::uint16_t>(t))) {
            return false;
        }
        // Buildings also test the back of near-vertical faces, swept the other way.
        if (doubleSided && std::fabs(static_cast<float>(plane.normalZ) * kNormalScale) < kBackFaceNormalZ &&
            SphereCastVersusVsPoly(lb, la, model.vertices, tri, plane) &&
            !add(CameraColCacheEntry::Triangle, static_cast<std::uint16_t>(0xFFFF - t))) {
            return false;
        }
        return true;
    };
    if (!model.triangles.empty()) {
        if (!model.faceGroups.empty()) {
            // The groups sit before the triangles in memory and are read backwards from
            // them: the last group of the file comes first.
            for (auto group = model.faceGroups.rbegin(); group != model.faceGroups.rend(); ++group) {
                if (!SphereCastVsBBox(la, lb, group->min, group->max)) {
                    continue;
                }
                const std::int32_t last = static_cast<std::int16_t>(group->last);
                for (std::int32_t t = static_cast<std::int16_t>(group->first); t <= last; ++t) {
                    if (!triangle(t)) {
                        return true;
                    }
                }
            }
        } else {
            for (std::int32_t t = static_cast<std::int32_t>(model.triangles.size()) - 1; t >= 0; --t) {
                if (!triangle(t)) {
                    return true;
                }
            }
        }
    }
    for (std::int32_t i = static_cast<std::int32_t>(model.boxes.size()) - 1; i >= 0; --i) {
        const auto& box = model.boxes[static_cast<std::size_t>(i)];
        if (SphereCastVsBBox(la, lb, box.min, box.max) && !add(CameraColCacheEntry::Box, static_cast<std::uint16_t>(i))) {
            return true;
        }
    }
    return added;
}

// CCollision::CheckCameraCollisionBuildings (0x41A820). The flyer test needs a player
// vehicle with bDontCollideWithFlyers, which the world does not hold.
bool CameraCollision::CheckBuildings(std::int32_t x, std::int32_t y, const ColSphere& bound, const ColSphere& a,
                                     const ColSphere& b) {
    bool any = false;
    const auto& list = world_.SectorBuildings(x, y);
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        if (!world_.TakeScan(index) || index == world_.ignoreEntity) {
            continue;
        }
        if (BoundSphereTouches(bound, index) && SphereCastVsEntity(a, b, index)) {
            any = true;
        }
    }
    return any;
}

// CCollision::CheckCameraCollisionObjects (0x41AB20): objects the camera ignores are
// skipped, as is pIgnoreEntity (gta-reversed afbc26d7 joins the two tests with &&).
bool CameraCollision::CheckObjects(std::int32_t x, std::int32_t y, const ColSphere& bound, const ColSphere& a,
                                   const ColSphere& b) {
    bool any = false;
    const auto& list = world_.RepeatSectorObjects(x, y);
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        if (!world_.TakeScan(index) || world_.CameraToIgnoreThisObject(index) || index == world_.ignoreEntity) {
            continue;
        }
        if (BoundSphereTouches(bound, index) && SphereCastVsEntity(a, b, index)) {
            any = true;
        }
    }
    return any;
}

void CameraCollision::VehicleModeSpecialCases(const Vector3& moveSpeed, std::int32_t towedEntity) {
    // 0x50CDEB: x*x + y*y + z*z against 0.2 * 0.2 (0x8CCC88), summed as the original does.
    const float limit = 0.2f * 0.2f;
    const float speed = (moveSpeed.x * moveSpeed.x + moveSpeed.y * moveSpeed.y) + moveSpeed.z * moveSpeed.z;
    if (limit < speed) {
        vehicleRelativeSpeed = 1.f;
        collideWithVehicles = true;
        collideWithPeds = false;
        collideWithObjects = false;
    } else {
        vehicleRelativeSpeed = 0.0100000007f; // 0x3C23D70B
        collideWithVehicles = true;
        collideWithPeds = true;
        collideWithObjects = true;
    }
    // 0x50CE5B: the vehicle the camera's target tows.
    if (towedEntity >= 0) {
        extraEntitiesToIgnore.push_back(towedEntity);
    }
}

void CameraCollision::PedModeSpecialCases() {
    collideWithVehicles = true;
    collideWithObjects = true;
    collideWithPeds = true;
}

bool CameraCollision::BuildCacheOfCameraCollision(const ColSphere& a, const ColSphere& b) {
    const ColBox box = GetBoundingBoxFromTwoSpheres(a, b);
    const float sx = box.max.x - box.min.x, sy = box.max.y - box.min.y, sz = box.max.z - box.min.z;
    ColSphere bound;
    bound.centre = {sx * 0.5f + box.min.x, sy * 0.5f + box.min.y, sz * 0.5f + box.min.z};
    bound.radius = std::sqrt(sz * sz + sy * sy + sx * sx) * 0.5f;
    bound.surface = {0, 0, 0xFF, 0};
    // Low edges clamp at 0 and high edges at 119 only.
    left = std::max(CollisionWorld::SectorX(box.min.x), 0);
    bottom = std::max(CollisionWorld::SectorY(box.min.y), 0);
    right = std::min(CollisionWorld::SectorX(box.max.x), CollisionWorld::kSectors - 1);
    top = std::min(CollisionWorld::SectorY(box.max.y), CollisionWorld::kSectors - 1);
    world_.AdvanceScanCode();
    cacheCount_ = 0;
    // With no pIgnoreEntity the original ignores the camera-avoid vehicle of the player's
    // enter-car task; the world holds no vehicles, so it stays unset.
    const std::int32_t ignore = world_.ignoreEntity;
    bool any = false;
    for (std::int32_t y = bottom; y <= top; ++y) {
        for (std::int32_t x = left; x <= right; ++x) {
            if (collideWithBuildings) {
                tryDoubleSidedCollision_ = true;
                if (CheckBuildings(x, y, bound, a, b)) {
                    any = true;
                }
                tryDoubleSidedCollision_ = false;
            }
            // CheckCameraCollisionVehicles (0x41A990): the vehicle lists are empty.
            if (collideWithObjects && CheckObjects(x, y, bound, a, b)) {
                any = true;
            }
        }
    }
    world_.ignoreEntity = ignore;
    return any;
}

bool CameraCollision::SphereCastVsCaches(const ColSphere& sphere, const Vector3& velocity, std::int32_t inCount,
                                         const Cache& in, std::int32_t& outCount, Cache& out) {
    const ColSphere a = sphere;
    const ColSphere b{{sphere.centre.x + velocity.x, sphere.centre.y + velocity.y, sphere.centre.z + velocity.z},
                      sphere.radius, sphere.surface};
    ColSphere la, lb;
    ColModel* model = nullptr;
    for (std::int32_t i = 0; i < inCount; ++i) {
        const auto& entry = in[static_cast<std::size_t>(i)];
        if (entry.entity >= 0) {
            const auto& entity = world_.BuildingAt(entry.entity);
            model = &world_.Model(entity.model);
            const Matrix inverse = Invert(entity.matrix);
            la = Moved(inverse, a.centre, a.radius);
            lb = Moved(inverse, b.centre, b.radius);
            auto& head = out[static_cast<std::size_t>(outCount)];
            head.entity = entry.entity;
            head.type = CameraColCacheEntry::None;
        }
        bool hit = false;
        switch (entry.type) {
        case CameraColCacheEntry::Triangle: {
            const std::uint16_t item = entry.triangle;
            if (item < 0x7FFF) {
                hit = SphereCastVersusVsPoly(la, lb, model->vertices, model->triangles[item],
                                             model->trianglePlanes[item]);
            } else {
                const std::uint16_t back = static_cast<std::uint16_t>(0xFFFF - item);
                hit = SphereCastVersusVsPoly(lb, la, model->vertices, model->triangles[back],
                                             model->trianglePlanes[back]);
            }
            if (hit) out[static_cast<std::size_t>(outCount)].triangle = item;
            break;
        }
        case CameraColCacheEntry::Sphere:
            hit = SphereCastVsSphere(la, lb, model->spheres[entry.sphere]);
            if (hit) out[static_cast<std::size_t>(outCount)].sphere = entry.sphere;
            break;
        case CameraColCacheEntry::Box: {
            const auto& box = model->boxes[entry.box];
            hit = SphereCastVsBBox(la, lb, box.min, box.max);
            if (hit) out[static_cast<std::size_t>(outCount)].box = entry.box;
            break;
        }
        default:
            break;
        }
        if (hit) {
            out[static_cast<std::size_t>(outCount)].type = entry.type;
            ++outCount;
            // The next slot starts as a continuation of the same entity.
            auto& next = out[static_cast<std::size_t>(outCount)];
            next.entity = -1;
            next.type = CameraColCacheEntry::None;
        }
    }
    return outCount > 0;
}

bool CameraCollision::CameraConeCastVsWorldCollision(const ColSphere& lookAt, const ColSphere& cameraSphere,
                                                     float& distance, float minDistance) {
    if (camera) {
        world_.cameraCollisionVars = camera->State().colVarsIndex;
    }
    if (!BuildCacheOfCameraCollision(lookAt, cameraSphere)) {
        return false;
    }
    const Vector3 velocity{cameraSphere.centre.x - lookAt.centre.x, cameraSphere.centre.y - lookAt.centre.y,
                           cameraSphere.centre.z - lookAt.centre.z};
    const float radius = lookAt.radius;
    ColSphere sphere{lookAt.centre, radius, lookAt.surface};
    // Bisection between minDistance and 1: a hit keeps only the entries hit at the smaller
    // sphere, so the cache shrinks as the search goes on.
    float low = minDistance, high = 1.0f;
    float range = 1.0f - minDistance;
    float middle;
    std::int32_t count = cacheCount_;
    std::size_t in = 0;
    do {
        middle = range * 0.5f + low;
        sphere.radius = middle * radius;
        const Vector3 moved{velocity.x * middle, velocity.y * middle, velocity.z * middle};
        std::int32_t hits = 0;
        if (SphereCastVsCaches(sphere, moved, count, caches_[in], hits, caches_[in ^ 1])) {
            count = hits;
            in ^= 1;
            high = middle;
        } else {
            low = middle;
        }
        // The original tests the range after the update (gta-reversed afbc26d7: before).
        range = high - low;
    } while (range > kSearchPrecision);
    distance = middle;
    // gLastRadiusUsedInCollisionPreventionOfCamera (0xB6EC6C) gets the last sphere's
    // radius (gta-reversed: the fraction).
    lastRadiusUsed_ = sphere.radius;
    if (camera) {
        camera->State().lastCollisionRadius = lastRadiusUsed_;
    }
    return true;
}

}

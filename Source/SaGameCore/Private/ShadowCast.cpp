#include "ShadowCast.h"

#include "Blood.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa::shadows {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kNormalScale = B(0x39800000u);   // 0x858BFC: 1 / 4096
constexpr float kMinNormalZ = B(0x3DCCCCCDu);    // 0x858B1C: 0.1
constexpr float kUpright = B(0x3F7851ECu);       // 0x872724: 0.97
constexpr float kLift = B(0x3D75C28Fu);          // 0x859934: 0.06
constexpr float kSectorScale = B(0x3CA3D70Au);   // 0x858B38: 0.02
constexpr float kSectorOffset = 60.0f;           // 0x858B34

// One point of the polygon being clipped: CastShadowEntityXY keeps the texture coordinates
// (0xC4B6B8, 0xC4B730) and the positions (0xC4B7A8, 0xC4B820) in parallel arrays of three floats.
struct Point {
    float u{}, v{};
    float x{}, y{}, z{};
};

// One pass of CastShadowEntityXY's clip against the edge from (ax, ay) along (ex, ey)
// (0x7088F0, 0x708FE0, 0x709290): it keeps the part where (P - A) x E > 0. The state is 0
// before the first point, 1 after a point inside, 2 after one outside; a crossing is
// prev + (cur - prev) * t with t = |c(prev)| / (|c(cur)| + |c(prev)|).
std::int32_t ClipPass(const Point* in, std::int32_t count, Point* out, float ax, float ay, float ex, float ey) {
    const auto cross = [&](const Point& p) { return (p.x - ax) * ey - (p.y - ay) * ex; };
    const auto crossing = [&](const Point& prev, const Point& cur, float cCur) {
        float t = std::fabs(cross(prev));
        t = t / (std::fabs(cCur) + t);
        const float s = 1.0f - t;
        Point p;
        p.u = s * prev.u + t * cur.u;
        p.v = s * prev.v + t * cur.v;
        p.x = s * prev.x + t * cur.x;
        p.y = s * prev.y + t * cur.y;
        return p;
    };
    std::int32_t made = 0;
    std::int32_t state = 0;
    for (std::int32_t i = 0; i < count; ++i) {
        const float c = cross(in[i]);
        if (c <= 0.0f) {
            if (state == 1) {
                out[made++] = crossing(in[i - 1], in[i], c);
            }
            state = 2;
        } else {
            if (state == 2) {
                out[made++] = crossing(in[i - 1], in[i], c);
            }
            out[made++] = in[i];
            state = 1;
        }
    }
    // The closing edge, from the last point back to the first (read even when nothing came in).
    const float c = cross(in[0]);
    if ((0.0f < c && state == 2) || (c <= 0.0f && state == 1)) {
        out[made++] = crossing(in[count > 0 ? count - 1 : 0], in[0], c);
    }
    return made;
}

Vector3 Corner(const ColModel& model, std::uint16_t index) {
    // CCollisionData::GetTrianglePoint: compressed vertices are metres times 128.
    if (!model.floatVertices.empty()) {
        return model.floatVertices[index];
    }
    return model.vertices[index].Get();
}

}

void ShadowBox(CastShadow& s) {
    s.minX = s.position.x - (std::fabs(s.frontX) + std::fabs(s.sideX));
    s.maxX = s.position.x + std::fabs(s.frontX) + std::fabs(s.sideX);
    s.minY = s.position.y - (std::fabs(s.frontY) + std::fabs(s.sideY));
    s.maxY = s.position.y + std::fabs(s.frontY) + std::fabs(s.sideY);
}

SectorRange ShadowSectors(const CastShadow& s) {
    // floor (0x8219F0) of the float, then _ftol; the low ends at least 0, the high ones at most 119.
    const auto cell = [](float v) {
        const float f = v * kSectorScale + kSectorOffset;
        return static_cast<std::int32_t>(std::floor(static_cast<double>(f)));
    };
    SectorRange r;
    r.x0 = std::max(0, cell(s.minX));
    r.y0 = std::max(0, cell(s.minY));
    r.x1 = cell(s.maxX) < 0x77 ? cell(s.maxX) : 0x77;
    r.y1 = cell(s.maxY) < 0x77 ? cell(s.maxY) : 0x77;
    return r;
}

BoundRect EntityBoundRect(const ColModel& model, const Matrix& matrix) {
    // CEntity::GetBoundRect (0x534120): CRect starts at +-1e6 and StretchToPoint takes four box
    // corners (min, max, then with x swapped) through the entity matrix.
    BoundRect r{1000000.0f, -1000000.0f, -1000000.0f, 1000000.0f};
    Vector3 lo = model.boxMin, hi = model.boxMax;
    for (int pass = 0; pass < 2; ++pass) {
        for (const Vector3& corner : {lo, hi}) {
            const Vector3 p = TransformPoint(matrix, corner);
            r.left = std::min(r.left, p.x);
            r.right = std::max(r.right, p.x);
            r.bottom = std::min(r.bottom, p.y);
            r.top = std::max(r.top, p.y);
        }
        std::swap(lo.x, hi.x);
    }
    return r;
}

bool ShadowEntityAccepts(const ColModel& model, const Matrix& matrix, bool usesCollision, bool dontCastShadowsOn,
                         bool honourDontCast, bool areaMatches, const CastShadow& s) {
    if (!usesCollision || (honourDontCast && dontCastShadowsOn) || !areaMatches) {
        return false;
    }
    if (!(kUpright < matrix.up.z)) {
        return false;
    }
    const BoundRect rect = EntityBoundRect(model, matrix);
    if (!(s.minX < rect.right) || !(rect.left < s.maxX) || !(s.minY < rect.top) || !(rect.bottom < s.maxY)) {
        return false;
    }
    return s.position.z - s.zDistance < model.boxMax.z + matrix.position.z &&
           model.boxMin.z + matrix.position.z < s.position.z;
}

void CastShadowEntityXY(ColModel& model, const Matrix& m, const CastShadow& s, std::vector<ShadowPolygon>& out) {
    if (model.triangles.empty()) {
        return;
    }
    if (model.trianglePlanes.size() != model.triangles.size()) {
        CalculateTrianglePlanes(model);
    }
    // The shadow's axes and centre in the entity's axes (0x708751..0x7088A4).
    const float frontX = s.frontX * m.right.x + s.frontY * m.right.y;
    const float frontY = s.frontX * m.forward.x + s.frontY * m.forward.y;
    const float sideX = s.sideX * m.right.x + s.sideY * m.right.y;
    const float sideY = s.sideX * m.forward.x + s.sideY * m.forward.y;
    const float dx = s.position.x - m.position.x;
    const float dy = s.position.y - m.position.y;
    const float centreX = dx * m.right.x + dy * m.right.y;
    const float centreY = dx * m.forward.x + dy * m.forward.y;
    // The quad: (0, 0), (1, 0), (1, 1), (0, 1) at centre + f - s, + f + s, - f + s, - f - s.
    Point quad[4];
    quad[0] = {0.0f, 0.0f, (centreX + frontX) - sideX, (frontY + centreY) - sideY, 0.0f};
    quad[1] = {1.0f, 0.0f, centreX + sideX + frontX, sideY + centreY + frontY, 0.0f};
    quad[2] = {1.0f, 1.0f, sideX + (centreX - frontX), (centreY - frontY) + sideY, 0.0f};
    quad[3] = {0.0f, 1.0f, (centreX - frontX) - sideX, (centreY - frontY) - sideY, 0.0f};
    const float height = s.position.z - m.position.z;
    const float minX = std::min(std::min(quad[0].x, quad[1].x), std::min(quad[2].x, quad[3].x));
    const float maxX = std::max(std::max(quad[0].x, quad[1].x), std::max(quad[2].x, quad[3].x));
    const float minY = std::min(std::min(quad[0].y, quad[1].y), std::min(quad[2].y, quad[3].y));
    const float maxY = std::max(std::max(quad[0].y, quad[1].y), std::max(quad[2].y, quad[3].y));

    const auto triangle = [&](std::int32_t t) {
        const ColTriangle& tri = model.triangles[static_cast<std::size_t>(t)];
        const ColTrianglePlane& plane = model.trianglePlanes[static_cast<std::size_t>(t)];
        if (!(kMinNormalZ < std::fabs(static_cast<float>(plane.normalZ) * kNormalScale))) {
            return;
        }
        const Vector3 a = Corner(model, tri.a), b = Corner(model, tri.b), c = Corner(model, tri.c);
        if (!(minX < a.x || minX < b.x || minX < c.x) || !(a.x < maxX || b.x < maxX || c.x < maxX) ||
            !(minY < a.y || minY < b.y || minY < c.y) || !(a.y < maxY || b.y < maxY || c.y < maxY) ||
            !(a.z < height || b.z < height || c.z < height)) {
            return;
        }
        const float low = height - s.zDistance;
        if (!(low < a.z || low < b.z || low < c.z)) {
            return;
        }
        Point first[16], second[16];
        std::int32_t n = ClipPass(quad, 4, first, a.x, a.y, b.x - a.x, b.y - a.y);
        n = ClipPass(first, n, second, b.x, b.y, c.x - b.x, c.y - b.y);
        n = ClipPass(second, n, first, c.x, c.y, a.x - c.x, a.y - c.y);
        if (n < 3) {
            return;
        }
        // Onto the triangle's plane (0x709560), then back to the world (0x7096A0).
        const float nx = static_cast<float>(plane.normalX) * kNormalScale;
        const float ny = static_cast<float>(plane.normalY) * kNormalScale;
        const float nz = static_cast<float>(plane.normalZ) * kNormalScale;
        const float d = nx * a.x + ny * a.y + a.z * nz;
        const float inverse = -1.0f / nz;
        ShadowPolygon poly;
        poly.lighting = tri.light;
        AffectColourWithLighting(s.type, tri.light, s.dnBalance, s.red, s.green, s.blue, poly.red, poly.green,
                                 poly.blue);
        poly.alpha = static_cast<std::uint8_t>(s.intensity & 0xFF);
        poly.vertices.reserve(static_cast<std::size_t>(n));
        for (std::int32_t i = 0; i < n; ++i) {
            const Point& p = first[i];
            const float z = ((nx * p.x + ny * p.y) - d) * inverse;
            ShadowVertex v;
            v.position = {m.right.x * p.x + m.forward.x * p.y + m.position.x,
                          p.x * m.right.y + m.forward.y * p.y + m.position.y, (m.position.z + z) + kLift};
            v.u = s.scale * p.u;
            v.v = s.scale * p.v;
            poly.vertices.push_back(v);
        }
        out.push_back(std::move(poly));
    };
    if (model.faceGroups.empty()) {
        for (std::int32_t t = 0; t < static_cast<std::int32_t>(model.triangles.size()); ++t) {
            triangle(t);
        }
        return;
    }
    // The face groups sit before the triangles and are read backwards (the file's last first).
    for (auto group = model.faceGroups.rbegin(); group != model.faceGroups.rend(); ++group) {
        if (group->min.x < maxX && minX < group->max.x && group->min.y < maxY && minY < group->max.y) {
            const std::int32_t last = static_cast<std::int16_t>(group->last);
            for (std::int32_t t = static_cast<std::int16_t>(group->first); t <= last; ++t) {
                triangle(t);
            }
        }
    }
}

}

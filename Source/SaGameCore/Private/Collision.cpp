#include "Collision.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace sa {
namespace {

constexpr float kVertexScale = 1.0f / 128.0f;    // 0x858B88
constexpr float kNormalScale = 1.0f / 4096.0f;   // 0x858BFC

// _ftol2 (0x821B40) stored as a 16-bit value.
std::int16_t Short(float value) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::int64_t>(value)));
}

// CVector::Normalise (0x59C910), as in Weather.cpp.
Vector3 Normalise(Vector3 v) {
    const float dot = v.x * v.x + v.y * v.y + v.z * v.z;
    if (dot <= 0.0f) {
        v.x = 1.0f;
        return v;
    }
    const float reciprocal = 1.0f / std::sqrt(dot);
    return {reciprocal * v.x, reciprocal * v.y, reciprocal * v.z};
}

Vector3 Vertex(const std::vector<ColVertex>& vertices, std::uint16_t index) {
    const auto& v = vertices[index];
    return {static_cast<float>(v.x) * kVertexScale, static_cast<float>(v.y) * kVertexScale,
            static_cast<float>(v.z) * kVertexScale};
}

void SetSurfaceB(ColPoint& point, const ColSurface& surface) {
    point.surfaceA = 0;
    point.pieceA = 0;
    point.surfaceB = surface.material;
    point.pieceB = surface.flag;
    point.lightingB = surface.brightness;
}

bool Skip(std::uint8_t material, bool check, const std::bitset<256>* bits) {
    return check && bits && bits->test(material);
}

}

Matrix Invert(const Matrix& m) {
    Matrix r;
    r.right = {m.right.x, m.forward.x, m.up.x};
    r.forward = {m.right.y, m.forward.y, m.up.y};
    r.up = {m.right.z, m.forward.z, m.up.z};
    const Vector3& p = m.position;
    r.position.x = (p.x * r.right.x + p.y * r.forward.x + p.z * r.up.x) * -1.0f;
    r.position.y = (r.right.y * p.x + r.forward.y * p.y + r.up.y * p.z) * -1.0f;
    r.position.z = (r.right.z * p.x + r.forward.z * p.y + r.up.z * p.z) * -1.0f;
    return r;
}

Vector3 TransformPoint(const Matrix& m, const Vector3& v) {
    return {m.up.x * v.z + m.forward.x * v.y + m.right.x * v.x + m.position.x,
            m.up.y * v.z + m.right.y * v.x + m.forward.y * v.y + m.position.y,
            m.up.z * v.z + m.right.z * v.x + m.forward.z * v.y + m.position.z};
}

Vector3 Multiply3x3(const Matrix& m, const Vector3& v) {
    return {m.up.x * v.z + m.forward.x * v.y + m.right.x * v.x,
            m.up.y * v.z + m.right.y * v.x + m.forward.y * v.y,
            m.up.z * v.z + m.right.z * v.x + m.forward.z * v.y};
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
    Matrix r;
    r.right = {a.forward.x * b.right.y + a.right.x * b.right.x + b.right.z * a.up.x,
               a.up.y * b.right.z + a.right.y * b.right.x + a.forward.y * b.right.y,
               a.forward.z * b.right.y + a.up.z * b.right.z + b.right.x * a.right.z};
    r.forward = {b.forward.z * a.up.x + a.forward.x * b.forward.y + b.forward.x * a.right.x,
                 a.up.y * b.forward.z + a.forward.y * b.forward.y + a.right.y * b.forward.x,
                 b.forward.x * a.right.z + a.up.z * b.forward.z + a.forward.z * b.forward.y};
    r.up = {a.forward.x * b.up.y + b.up.z * a.up.x + b.up.x * a.right.x,
            a.up.y * b.up.z + a.forward.y * b.up.y + b.up.x * a.right.y,
            b.up.x * a.right.z + a.up.z * b.up.z + a.forward.z * b.up.y};
    const Vector3& p = b.position;
    r.position = {a.forward.x * p.y + p.z * a.up.x + p.x * a.right.x + a.position.x,
                  p.z * a.up.y + p.y * a.forward.y + p.x * a.right.y + a.position.y,
                  p.x * a.right.z + a.forward.z * p.y + a.up.z * p.z + a.position.z};
    return r;
}

ColTrianglePlane MakeTrianglePlane(const std::vector<ColVertex>& vertices, const ColTriangle& triangle) {
    const Vector3 a = Vertex(vertices, triangle.a);
    const Vector3 b = Vertex(vertices, triangle.b);
    const Vector3 c = Vertex(vertices, triangle.c);
    const Vector3 ca{c.x - a.x, c.y - a.y, c.z - a.z};
    const Vector3 ba{b.x - a.x, b.y - a.y, b.z - a.z};
    // CrossProduct (0x59C730) of (c - a) and (b - a).
    const Vector3 cross{ca.y * ba.z - ca.z * ba.y, ca.z * ba.x - ca.x * ba.z, ca.x * ba.y - ca.y * ba.x};
    const Vector3 normal = Normalise(cross);
    ColTrianglePlane plane;
    plane.normalX = Short(normal.x * 4096.0f);
    plane.normalY = Short(normal.y * 4096.0f);
    plane.normalZ = Short(normal.z * 4096.0f);
    const float nx = static_cast<float>(plane.normalX) * kNormalScale;
    const float ny = static_cast<float>(plane.normalY) * kNormalScale;
    const float nz = static_cast<float>(plane.normalZ) * kNormalScale;
    plane.offset = Short((a.z * nz + a.y * ny + a.x * nx) * 128.0f);
    // The axis comes from the stored (decompressed) normal.
    const float ax = std::fabs(nx), ay = std::fabs(ny), az = std::fabs(nz);
    if (ax > ay && ax > az) {
        plane.orientation = nx > 0.0f ? 0 : 1;
    } else if (ay > az) {
        plane.orientation = ny > 0.0f ? 2 : 3;
    } else {
        plane.orientation = nz > 0.0f ? 4 : 5;
    }
    return plane;
}

void CalculateTrianglePlanes(ColModel& model) {
    if (model.triangles.empty() || model.trianglePlanes.size() == model.triangles.size()) {
        return;
    }
    model.trianglePlanes.clear();
    model.trianglePlanes.reserve(model.triangles.size());
    for (const auto& triangle : model.triangles) {
        model.trianglePlanes.push_back(MakeTrianglePlane(model.vertices, triangle));
    }
}

namespace {

std::uint32_t Raw(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

// The outcode TestLineBox_DW packs from sign bits (0x412C7C): bit 0 x < min, 1 x > max,
// 2 y < min, 3 y > max, 4 z < min, 5 z > max, built with the original shifts and masks.
std::uint32_t OutCode(const Vector3& p, const Vector3& min, const Vector3& max) {
    std::uint32_t code = Raw(max.x - p.x) & 0xBFFFFFFFu;
    code |= Raw(p.x - min.x) >> 1;
    code >>= 1;
    code |= Raw(p.y - min.y) & 0x9FFFFFFFu;
    code >>= 1;
    code |= Raw(max.y - p.y) & 0x8FFFFFFFu;
    code >>= 1;
    code |= Raw(p.z - min.z) & 0x87FFFFFFu;
    code >>= 1;
    code |= Raw(max.z - p.z) & 0x83FFFFFFu;
    return code >> 26;
}

}

bool TestLineBox(const LineSegment& line, const Vector3& min, const Vector3& max) {
    const Vector3& s = line.start;
    const Vector3& e = line.end;
    const std::uint32_t startCode = OutCode(s, min, max);
    const std::uint32_t endCode = OutCode(e, min, max);
    if (startCode & endCode) {
        return false;
    }
    if (startCode * endCode == 0) {
        return true; // an end inside the box
    }
    const std::uint32_t code = startCode | endCode;
    const float dx = e.x - s.x, dy = e.y - s.y, dz = e.z - s.z;
    const auto within = [](float v, float lo, float hi) { return v > lo && v < hi; };
    if (code & 3) {
        const float inverse = 1.0f / dx;
        if (code & 1) {
            const float t = -((s.x - min.x) * inverse);
            if (within(dy * t + s.y, min.y, max.y) && within(dz * t + s.z, min.z, max.z)) return true;
        }
        if (code & 2) {
            const float t = (max.x - s.x) * inverse;
            if (within(dy * t + s.y, min.y, max.y) && within(dz * t + s.z, min.z, max.z)) return true;
        }
    }
    if (code & 0xC) {
        const float inverse = 1.0f / dy;
        if (code & 4) {
            const float t = -((s.y - min.y) * inverse);
            if (within(dx * t + s.x, min.x, max.x) && within(dz * t + s.z, min.z, max.z)) return true;
        }
        if (code & 8) {
            const float t = (max.y - s.y) * inverse;
            if (within(dx * t + s.x, min.x, max.x) && within(dz * t + s.z, min.z, max.z)) return true;
        }
    }
    if (code & 0x30) {
        const float inverse = 1.0f / dz;
        if (code & 0x10) {
            const float t = -((s.z - min.z) * inverse);
            if (within(dx * t + s.x, min.x, max.x) && within(dy * t + s.y, min.y, max.y)) return true;
        }
        if (code & 0x20) {
            const float t = (max.z - s.z) * inverse;
            if (within(dx * t + s.x, min.x, max.x) && within(dy * t + s.y, min.y, max.y)) return true;
        }
    }
    return false;
}

bool ProcessLineSphere(const LineSegment& line, const ColSphere& sphere, ColPoint& point, float& maxTouchDistance) {
    const Vector3& s = line.start;
    const float dx = line.end.x - s.x, dy = line.end.y - s.y, dz = line.end.z - s.z;
    const float a = dz * dz + dx * dx + dy * dy; // this order, 0x412ABE
    const float mx = sphere.centre.x - s.x, my = sphere.centre.y - s.y, mz = sphere.centre.z - s.z;
    const float md = mz * dz + my * dy + mx * dx;
    const float mm = mz * mz + my * my + mx * mx;
    const float discriminant = md * md - (mm - sphere.radius * sphere.radius) * a;
    if (discriminant < 0.0f) {
        return false;
    }
    const float t = (md - std::sqrt(discriminant)) / a;
    if (t < 0.0f || t > 1.0f || !(t < maxTouchDistance)) {
        return false;
    }
    point.point = {dx * t + s.x, dy * t + s.y, dz * t + s.z};
    point.normal = Normalise({point.point.x - sphere.centre.x, point.point.y - sphere.centre.y,
                              point.point.z - sphere.centre.z});
    SetSurfaceB(point, sphere.surface);
    maxTouchDistance = t;
    return true;
}

// CalculateColPointInsideBox (0x411EC0): the nearest face of the box to an inside point.
void ColPointInsideBox(const ColBox& box, const Vector3& p, ColPoint& point) {
    const float cx = (box.max.x + box.min.x) * 0.5f;
    const float cy = (box.max.y + box.min.y) * 0.5f;
    const float cz = (box.max.z + box.min.z) * 0.5f;
    const float dx = p.x - cx, dy = p.y - cy, dz = p.z - cz;
    const float toX = dx <= 0.0f ? p.x - box.min.x : box.max.x - p.x;
    const float toY = dy <= 0.0f ? p.y - box.min.y : box.max.y - p.y;
    const float toZ = dz <= 0.0f ? p.z - box.min.z : box.max.z - p.z;
    point.point = p;
    if (toX < toZ && toX < toY) {
        point.normal = {dx > 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};
        point.depth = toX;
    } else if (toY < toX && toY < toZ) {
        point.normal = {0.0f, dy > 0.0f ? 1.0f : -1.0f, 0.0f};
        point.depth = toY;
    } else {
        point.normal = {0.0f, 0.0f, dz > 0.0f ? 1.0f : -1.0f};
        point.depth = toZ;
    }
}

bool ProcessLineBox(const LineSegment& line, const ColBox& box, ColPoint& point, float& maxTouchDistance) {
    const Vector3& s = line.start;
    const Vector3& e = line.end;
    const Vector3& min = box.min;
    const Vector3& max = box.max;
    // A line starting strictly inside the box hits at its start, whatever the nearest
    // hit so far (0x413104).
    if (s.x > min.x && s.y > min.y && s.z > min.z && s.x < max.x && s.y < max.y && s.z < max.z) {
        ColPointInsideBox(box, s, point);
        SetSurfaceB(point, box.surface);
        maxTouchDistance = 0.0f;
        return true;
    }
    // Each face: a and b are the start and end distances past the plane; they must have
    // opposite signs, t = a / (a - b) (0x413202).
    float mint = 1.0f;
    Vector3 p{}, normal{};
    const float dx = e.x - s.x, dy = e.y - s.y, dz = e.z - s.z;
    const auto face = [&](float a, float b, int axis, float value, float sign) {
        if (!(a * b < 0.0f)) {
            return;
        }
        const float t = a / (a - b);
        Vector3 hit;
        bool inside;
        if (axis == 0) {
            hit = {value, dy * t + s.y, dz * t + s.z};
            inside = hit.y > min.y && hit.y < max.y && hit.z > min.z && hit.z < max.z;
        } else if (axis == 1) {
            hit = {dx * t + s.x, value, dz * t + s.z};
            inside = hit.x > min.x && hit.x < max.x && hit.z > min.z && hit.z < max.z;
        } else {
            hit = {dx * t + s.x, dy * t + s.y, value};
            inside = hit.x > min.x && hit.x < max.x && hit.y > min.y && hit.y < max.y;
        }
        if (inside && t < mint) {
            mint = t;
            p = hit;
            normal = {axis == 0 ? sign : 0.0f, axis == 1 ? sign : 0.0f, axis == 2 ? sign : 0.0f};
        }
    };
    face(min.x - s.x, min.x - e.x, 0, min.x, -1.0f);
    face(s.x - max.x, e.x - max.x, 0, max.x, 1.0f);
    face(min.y - s.y, min.y - e.y, 1, min.y, -1.0f);
    face(s.y - max.y, e.y - max.y, 1, max.y, 1.0f);
    face(min.z - s.z, min.z - e.z, 2, min.z, -1.0f);
    face(s.z - max.z, e.z - max.z, 2, max.z, 1.0f);
    if (!(mint < maxTouchDistance)) {
        return false;
    }
    point.point = p;
    point.normal = normal;
    SetSurfaceB(point, box.surface);
    maxTouchDistance = mint;
    return true;
}

bool ProcessLineTriangle(const LineSegment& line, const std::vector<ColVertex>& vertices, const ColTriangle& triangle,
                         const ColTrianglePlane& plane, ColPoint& point, float& maxTouchDistance,
                         StoredCollPoly* poly) {
    const float nx = static_cast<float>(plane.normalX) * kNormalScale;
    const float ny = static_cast<float>(plane.normalY) * kNormalScale;
    const float nz = static_cast<float>(plane.normalZ) * kNormalScale;
    const float distance = static_cast<float>(plane.offset) * kVertexScale;
    const Vector3& s = line.start;
    const Vector3& e = line.end;
    const float sz = s.z * nz, sy = s.y * ny, sx = s.x * nx;
    const float endSide = e.z * nz + e.y * ny + e.x * nx - distance;
    const float startSide = sx + sy + sz - distance;
    if (!(startSide * endSide <= 0.0f)) {
        return false; // both ends on one side; touching the plane counts as crossing
    }
    const float dx = e.x - s.x, dy = e.y - s.y, dz = e.z - s.z;
    const float numerator = distance - sx - sy - sz;
    const float t = numerator / (dz * nz + dy * ny + dx * nx);
    const Vector3 ip{dx * t + s.x, dy * t + s.y, dz * t + s.z};
    // Project along the dominant normal axis. A keeps its components, B and C swap
    // between the positive and negative orientations so the edge tests keep their signs.
    const Vector3 va = Vertex(vertices, triangle.a);
    const Vector3 vb = Vertex(vertices, triangle.b);
    const Vector3 vc = Vertex(vertices, triangle.c);
    const auto uv = [&](const Vector3& v) -> std::array<float, 2> {
        switch (plane.orientation) {
        case 0: case 1: return {v.y, v.z};
        case 2: case 3: return {v.z, v.x};
        default: return {v.x, v.y};
        }
    };
    const bool positive = (plane.orientation & 1) == 0;
    const auto A = uv(va);
    const auto B = uv(positive ? vb : vc);
    const auto C = uv(positive ? vc : vb);
    const auto P = uv(ip);
    const float q0 = P[0] - A[0];
    const float q1 = P[1] - A[1];
    if ((C[0] - A[0]) * q1 - (C[1] - A[1]) * q0 < 0.0f) {
        return false;
    }
    if ((B[0] - A[0]) * q1 - (B[1] - A[1]) * q0 > 0.0f) {
        return false;
    }
    if ((P[1] - C[1]) * (B[0] - C[0]) - (P[0] - C[0]) * (B[1] - C[1]) < 0.0f) {
        return false;
    }
    if (!(t < maxTouchDistance)) {
        return false;
    }
    point.point = {s.x + dx * t, s.y + dy * t, s.z + dz * t};
    point.normal = {nx, ny, nz};
    point.surfaceB = triangle.material;
    point.pieceB = 0;
    point.lightingB = triangle.light;
    point.surfaceA = 0;
    point.pieceA = 0;
    if (poly) {
        poly->vertices = {va, vb, vc};
        poly->valid = true;
        poly->light = triangle.light;
    }
    maxTouchDistance = t;
    return true;
}

bool TestSphereBox(const ColSphere& sphere, const Vector3& min, const Vector3& max) {
    const Vector3& c = sphere.centre;
    const float r = sphere.radius;
    return !(c.x + r < min.x) && !(c.x - r > max.x) && !(r + c.y < min.y) && !(c.y - r > max.y) &&
           !(c.z + r < min.z) && !(c.z - r > max.z);
}

bool TestSphereSphere(const ColSphere& a, const ColSphere& b) {
    const float dx = a.centre.x - b.centre.x, dy = a.centre.y - b.centre.y, dz = a.centre.z - b.centre.z;
    const float reach = a.radius + b.radius;
    return reach * reach > dz * dz + dx * dx + dy * dy;
}

bool ProcessSphereSphere(const ColSphere& a, const ColSphere& b, ColPoint& point, float& maxTouchDistance) {
    const Vector3 d{a.centre.x - b.centre.x, a.centre.y - b.centre.y, a.centre.z - b.centre.z};
    float touch = std::sqrt(d.z * d.z + d.x * d.x + d.y * d.y) - b.radius;
    const float depth = a.radius - touch; // before the clamp below
    if (touch < 0.0f) {
        touch = 0.0f;
    }
    const float touchSquared = touch * touch;
    if (!(touchSquared < maxTouchDistance) || !(touch < a.radius)) {
        return false;
    }
    const Vector3 normal = Normalise(d);
    point.point = {a.centre.x - normal.x * touch, a.centre.y - normal.y * touch, a.centre.z - normal.z * touch};
    point.normal = normal;
    point.surfaceA = a.surface.material;
    point.pieceA = a.surface.flag;
    point.lightingA = a.surface.brightness;
    point.surfaceB = b.surface.material;
    point.pieceB = b.surface.flag;
    point.lightingB = b.surface.brightness;
    point.depth = depth;
    maxTouchDistance = touchSquared;
    return true;
}

bool ProcessSphereBox(const ColSphere& sphere, const ColBox& box, ColPoint& point, float& maxTouchDistance) {
    const Vector3& c = sphere.centre;
    const float r = sphere.radius;
    if (!TestSphereBox(sphere, box.min, box.max)) {
        return false;
    }
    // The nearest point of the box on each axis; equal to a face counts as inside.
    const auto nearest = [](float v, float lo, float hi, bool& inside) {
        inside = false;
        if (v < lo) return lo;
        if (v <= hi) { inside = true; return v; }
        return hi;
    };
    bool ix, iy, iz;
    const Vector3 p{nearest(c.x, box.min.x, box.max.x, ix), nearest(c.y, box.min.y, box.max.y, iy),
                    nearest(c.z, box.min.z, box.max.z, iz)};
    if (ix && iy && iz) {
        ColPointInsideBox(box, c, point);
        point.depth = point.depth + r;
        point.point = {c.x - point.normal.x * r, c.y - point.normal.y * r, c.z - point.normal.z * r};
        point.surfaceA = sphere.surface.material;
        point.pieceA = sphere.surface.flag;
        point.lightingA = sphere.surface.brightness;
        point.surfaceB = box.surface.material;
        point.pieceB = box.surface.flag;
        point.lightingB = box.surface.brightness;
        maxTouchDistance = 0.0f;
        return true;
    }
    const Vector3 d{c.x - p.x, c.y - p.y, c.z - p.z};
    const float distanceSquared = d.x * d.x + d.y * d.y + d.z * d.z;
    if (!(distanceSquared < maxTouchDistance)) {
        return false;
    }
    const float distance = std::sqrt(distanceSquared);
    if (!(distance <= r)) {
        return false; // touching at exactly the radius still counts
    }
    const float inverse = 1.0f / distance;
    point.point = p;
    point.normal = {d.x * inverse, d.y * inverse, d.z * inverse};
    point.surfaceA = sphere.surface.material;
    point.pieceA = sphere.surface.flag;
    point.lightingA = sphere.surface.brightness;
    point.surfaceB = box.surface.material;
    point.pieceB = box.surface.flag;
    point.lightingB = box.surface.brightness;
    point.depth = r - distance;
    maxTouchDistance = distanceSquared;
    return true;
}

namespace {

// CVector::Magnitude (0x4082C0) and operator- of two vectors.
float Magnitude(const Vector3& a, const Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

}

bool TestSphereTriangle(const ColSphere& sphere, const std::vector<ColVertex>& vertices, const ColTriangle& triangle,
                        const ColTrianglePlane& plane) {
    const Vector3& c = sphere.centre;
    const float nx = static_cast<float>(plane.normalX) * kNormalScale;
    const float ny = static_cast<float>(plane.normalY) * kNormalScale;
    const float nz = static_cast<float>(plane.normalZ) * kNormalScale;
    const float planeDistance = nx * c.x + nz * c.z + ny * c.y - static_cast<float>(plane.offset) * kVertexScale;
    const float absolute = std::fabs(planeDistance);
    if (!(absolute <= sphere.radius)) {
        return false;
    }
    const Vector3 a = Vertex(vertices, triangle.a);
    const Vector3 b = Vertex(vertices, triangle.b);
    const Vector3 cc = Vertex(vertices, triangle.c);
    // A 2D frame in the triangle plane: u along A->B, v = u x n.
    const float ex = b.x - a.x, ey = b.y - a.y, ez = b.z - a.z;
    const float bu = std::sqrt(ez * ez + ey * ey + ex * ex);
    const float inverse = 1.0f / bu;
    const Vector3 u{ex * inverse, ey * inverse, ez * inverse};
    const Vector3 v{u.y * nz - u.z * ny, u.z * nx - u.x * nz, u.x * ny - u.y * nx};
    const float cx = cc.x - a.x, cy = cc.y - a.y, cz = cc.z - a.z;
    const float cu = cy * u.y + cx * u.x + cz * u.z;
    const float cv = cx * v.x + cz * v.z + cy * v.y;
    const float px = c.x - a.x, py = c.y - a.y, pz = c.z - a.z;
    const float pu = px * u.x + pz * u.z + py * u.y;
    const float pv = px * v.x + pz * v.z + py * v.y;
    // Which side of each edge the centre lies on (>= 0 is inside).
    const float edgeAB = pv * bu - pu * 0.0f;
    const float puCv = pu * cv, pvCu = pv * cu;
    const float edgeAC = puCv - pvCu;
    const float cuBu = cu - bu, puBu = pu - bu;
    const float edgeBC = cuBu * pv - puBu * cv;
    const bool insideAB = !(edgeAB < 0.0f);
    const bool insideAC = !(edgeAC < 0.0f);
    const int inside = int(insideAB) + int(insideAC) + int(!(edgeBC < 0.0f));
    float distance;
    const auto edge = [&](float t, float height, float lengthSquared, const Vector3& from, const Vector3& to) {
        if (!(t > 0.0f)) return Magnitude(c, from);
        if (!(t < 1.0f)) return Magnitude(c, to);
        const float h = height / std::sqrt(lengthSquared);
        return std::sqrt(h * h + planeDistance * planeDistance);
    };
    switch (inside) {
    case 0:
        return false;
    case 1:
        // Outside two edges: the nearest vertex.
        distance = insideAB ? Magnitude(c, cc) : insideAC ? Magnitude(c, b) : Magnitude(c, a);
        break;
    case 2:
        if (!insideAB) {
            const float lengthSquared = bu * bu;
            distance = edge((pu * bu + pv * 0.0f) / lengthSquared, edgeAB, lengthSquared, a, b);
        } else if (!insideAC) {
            const float lengthSquared = cv * cv + cu * cu;
            distance = edge((pv * cv + pu * cu) / lengthSquared, pvCu - puCv, lengthSquared, a, cc);
        } else {
            const float lengthSquared = cv * cv + cuBu * cuBu;
            distance = edge((puBu * cuBu + pv * cv) / lengthSquared, pv * cuBu - puBu * cv, lengthSquared, b, cc);
        }
        break;
    default:
        distance = absolute;
        break;
    }
    return distance < sphere.radius;
}

bool ProcessSphereTriangle(const ColSphere& sphere, const std::vector<ColVertex>& vertices, const ColTriangle& triangle,
                           const ColTrianglePlane& plane, ColPoint& point, float& maxTouchDistance) {
    const Vector3& c = sphere.centre;
    const float nx = static_cast<float>(plane.normalX) * kNormalScale;
    const float ny = static_cast<float>(plane.normalY) * kNormalScale;
    const float nz = static_cast<float>(plane.normalZ) * kNormalScale;
    const float planeDistance = nz * c.z + ny * c.y + nx * c.x - static_cast<float>(plane.offset) * kVertexScale;
    const float absolute = std::fabs(planeDistance);
    if (absolute > sphere.radius) {
        return false;
    }
    const float planeSquared = planeDistance * planeDistance;
    if (planeSquared > maxTouchDistance) {
        return false;
    }
    const Vector3 a = Vertex(vertices, triangle.a);
    const Vector3 b = Vertex(vertices, triangle.b);
    const Vector3 cc = Vertex(vertices, triangle.c);
    const float ex = b.x - a.x, ey = b.y - a.y, ez = b.z - a.z;
    const float bu = std::sqrt(ex * ex + ez * ez + ey * ey);
    const float inverse = 1.0f / bu;
    const Vector3 u{ex * inverse, ey * inverse, ez * inverse};
    const Vector3 v{u.y * nz - u.z * ny, u.z * nx - u.x * nz, u.x * ny - u.y * nx};
    const float cx = cc.x - a.x, cy = cc.y - a.y, cz = cc.z - a.z;
    const float cu = cx * u.x + cz * u.z + cy * u.y;
    const float cv = cx * v.x + v.z * cz + v.y * cy;
    const float px = c.x - a.x, py = c.y - a.y, pz = c.z - a.z;
    const float pu = px * u.x + pz * u.z + py * u.y;
    const float pv = px * v.x + pz * v.z + py * v.y;
    const float edgeAB = pv * bu - pu * 0.0f;
    const float puCv = pu * cv, pvCu = pv * cu;
    const float cuBu = cu - bu, puBu = pu - bu;
    const bool insideAB = !(edgeAB < 0.0f);
    const bool insideAC = !(puCv - pvCu < 0.0f);
    const int inside = int(insideAB) + int(insideAC) + int(!(cuBu * pv - puBu * cv < 0.0f));
    // The nearest point q of the triangle and the distance to it.
    Vector3 q{};
    float distance = bu; // the original leaves the edge length here when no side is inside
    const auto vertex = [&](const Vector3& at) {
        q = at;
        distance = Magnitude(c, at);
    };
    const auto edge = [&](float t, float height, float lengthSquared, const Vector3& from, const Vector3& to) {
        if (!(t > 0.0f)) {
            vertex(from);
        } else if (!(t < 1.0f)) {
            vertex(to);
        } else {
            const float h = height / std::sqrt(lengthSquared);
            distance = std::sqrt(h * h + planeSquared);
            q = {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t};
        }
    };
    switch (inside) {
    case 0:
        break;
    case 1:
        vertex(insideAB ? cc : insideAC ? b : a);
        break;
    case 2:
        if (!insideAB) {
            const float lengthSquared = bu * bu;
            edge((pu * bu + pv * 0.0f) / lengthSquared, edgeAB, lengthSquared, a, b);
        } else if (!insideAC) {
            const float lengthSquared = cv * cv + cu * cu;
            edge((pv * cv + pu * cu) / lengthSquared, pvCu - puCv, lengthSquared, a, cc);
        } else {
            const float lengthSquared = cv * cv + cuBu * cuBu;
            edge((puBu * cuBu + pv * cv) / lengthSquared, pv * cuBu - puBu * cv, lengthSquared, b, cc);
        }
        break;
    default:
        distance = absolute;
        q = {c.x - nx * planeDistance, c.y - ny * planeDistance, c.z - nz * planeDistance};
        break;
    }
    const float distanceSquared = distance * distance;
    if (!(distance < sphere.radius) || !(distanceSquared < maxTouchDistance)) {
        return false;
    }
    point.point = q;
    point.normal = Normalise({c.x - q.x, c.y - q.y, c.z - q.z});
    point.surfaceA = sphere.surface.material;
    point.pieceA = sphere.surface.flag;
    point.lightingA = sphere.surface.brightness;
    point.surfaceB = triangle.material;
    point.pieceB = 0;
    point.depth = sphere.radius - distance;
    maxTouchDistance = distanceSquared;
    return true;
}

bool ProcessLineOfSight(const LineSegment& line, const Matrix& transform, ColModel& model, ColPoint& point,
                        float& maxTouchDistance, bool seeThroughCheck, bool shootThroughCheck,
                        const SurfaceFilters* surfaces) {
    const Matrix inverse = Invert(transform);
    const LineSegment local{TransformPoint(inverse, line.start), TransformPoint(inverse, line.end)};
    if (!TestLineBox(local, model.boxMin, model.boxMax)) {
        return false;
    }
    const auto skip = [&](std::uint8_t material) {
        return Skip(material, seeThroughCheck, surfaces ? &surfaces->seeThrough : nullptr) ||
               Skip(material, shootThroughCheck, surfaces ? &surfaces->shootThrough : nullptr);
    };
    float nearest = maxTouchDistance;
    for (const auto& sphere : model.spheres) {
        if (!skip(sphere.surface.material)) {
            ProcessLineSphere(local, sphere, point, nearest);
        }
    }
    for (const auto& box : model.boxes) {
        if (!skip(box.surface.material)) {
            ProcessLineBox(local, box, point, nearest);
        }
    }
    CalculateTrianglePlanes(model);
    for (std::size_t i = 0; i < model.triangles.size(); ++i) {
        if (!skip(model.triangles[i].material)) {
            ProcessLineTriangle(local, model.vertices, model.triangles[i], model.trianglePlanes[i], point, nearest);
        }
    }
    if (!(nearest < maxTouchDistance)) {
        return false;
    }
    point.point = TransformPoint(transform, point.point);
    point.normal = Multiply3x3(transform, point.normal);
    maxTouchDistance = nearest;
    return true;
}

bool ProcessVerticalLine(const LineSegment& line, const Matrix& transform, ColModel& model, ColPoint& point,
                         float& maxTouchDistance, bool seeThroughCheck, StoredCollPoly* poly,
                         const SurfaceFilters* surfaces) {
    // Inline transpose of the rotation (0x417C16), not Invert.
    const auto local = [&](const Vector3& p) {
        const float dx = p.x - transform.position.x;
        const float dy = p.y - transform.position.y;
        const float dz = p.z - transform.position.z;
        const Matrix& m = transform;
        return Vector3{dx * m.right.x + dz * m.right.z + dy * m.right.y,
                       dx * m.forward.x + dz * m.forward.z + dy * m.forward.y,
                       dx * m.up.x + dz * m.up.z + dy * m.up.y};
    };
    const LineSegment localLine{local(line.start), local(line.end)};
    if (!TestLineBox(localLine, model.boxMin, model.boxMax)) {
        return false;
    }
    const auto skip = [&](std::uint8_t material) {
        return Skip(material, seeThroughCheck, surfaces ? &surfaces->seeThrough : nullptr);
    };
    float nearest = maxTouchDistance;
    for (const auto& sphere : model.spheres) {
        if (!skip(sphere.surface.material)) {
            ProcessLineSphere(localLine, sphere, point, nearest);
        }
    }
    for (const auto& box : model.boxes) {
        if (!skip(box.surface.material)) {
            ProcessLineBox(localLine, box, point, nearest);
        }
    }
    CalculateTrianglePlanes(model);
    StoredCollPoly stored;
    for (std::size_t i = 0; i < model.triangles.size(); ++i) {
        if (!skip(model.triangles[i].material)) {
            ProcessLineTriangle(localLine, model.vertices, model.triangles[i], model.trianglePlanes[i], point,
                                nearest, &stored);
        }
    }
    if (!(nearest < maxTouchDistance)) {
        return false;
    }
    point.point = TransformPoint(transform, point.point);
    point.normal = Multiply3x3(transform, point.normal);
    if (stored.valid && poly) {
        *poly = stored;
        for (auto& vertex : poly->vertices) {
            vertex = TransformPoint(transform, vertex);
        }
    }
    maxTouchDistance = nearest;
    return true;
}

}

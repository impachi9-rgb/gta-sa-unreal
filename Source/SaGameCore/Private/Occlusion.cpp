#include "Occlusion.h"
#include "CommonHelpers.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

// Ported from the gta_sa.exe 1.0 US instructions (docs/notes/occlusion.ru.md). The x87 runs at
// 24-bit precision (control word 0x7F), so every operation rounds to float as below; sums keep
// the executable's grouping, which differs between the face tests and is not what a decompiler
// prints.

namespace sa {
namespace {

constexpr float kQuarter = 0.25f;                     // 0x858C84
constexpr float kEighth = 0.125f;                     // 0x858C48
constexpr float kDegreesToRadians = std::bit_cast<float>(0x3C8EFA35u); // 0x8595EC
constexpr float kRadiansToByte = std::bit_cast<float>(0x4222F983u);    // 0x85A778, 256 / 2pi
constexpr float kByteToRadians = std::bit_cast<float>(0x3CC90FDBu);    // 0x859BBC, 2pi / 256
constexpr float kNearClipDepth = std::bit_cast<float>(0x3F8CCCCDu);    // 0x858F14, 1.1
constexpr float kNearCameraDistance = 250.0f;          // 0x859F80
constexpr float kMinCentreDepth = -150.0f;             // 0x86D1D8
constexpr float kMaxCentreDepth = 300.0f;              // 0x858FD8
constexpr float kBigNumber = std::bit_cast<float>(0x497423FEu); // 999999.9, 0x71E82C
constexpr float kBoxMinWidth = std::bit_cast<float>(0x3E19999Au);   // 0x858FCC, 0.15
constexpr float kBoxMinHeight = std::bit_cast<float>(0x3DCCCCCDu);  // 0x858B1C, 0.1
constexpr float kFlatMinWidth = std::bit_cast<float>(0x3DCCCCCDu);  // 0x858B1C, 0.1
constexpr float kFlatMinHeight = std::bit_cast<float>(0x3D8F5C29u); // 0x858CA8, 0.07
constexpr float kScreenRadiusScale = std::bit_cast<float>(0x3F666666u); // 0x858C20, 0.9
constexpr float kSmallBoxSide = 60.0f;   // 0x858B34
constexpr float kSmallBoxHeight = 30.0f; // 0x858CA4

// _ftol (0x821B40): truncation into 64 bits; NaN and values out of range give 0x8000000000000000.
std::int64_t Ftol(float value) {
    if (!(std::fabs(value) < 9.2e18f)) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return static_cast<std::int64_t>(value);
}

std::int16_t Low16(std::int64_t value) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(value)));
}

std::uint8_t Low8(std::int64_t value) {
    return static_cast<std::uint8_t>(static_cast<std::uint64_t>(value));
}

// AddOne's loops (0x71DD22): an angle below 0 gains 360 until it is not, one above 360 loses it.
float WrapDegrees(float angle) {
    while (angle < 0.0f) {
        angle += 360.0f;
    }
    while (angle > 360.0f) {
        angle -= 360.0f;
    }
    return angle;
}

// CMatrix::SetRotateX / Y / Z (0x59B060 / 0x59B0A0 / 0x59B0E0): fcos and fsin of the float angle.
Matrix RotateX(float angle) {
    const float c = static_cast<float>(std::cos(static_cast<double>(angle)));
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    Matrix m;
    m.right = {1.0f, 0.0f, 0.0f};
    m.forward = {0.0f, c, s};
    m.up = {0.0f, -s, c};
    return m;
}

Matrix RotateY(float angle) {
    const float c = static_cast<float>(std::cos(static_cast<double>(angle)));
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    Matrix m;
    m.right = {c, 0.0f, -s};
    m.forward = {0.0f, 1.0f, 0.0f};
    m.up = {s, 0.0f, c};
    return m;
}

Matrix RotateZ(float angle) {
    const float c = static_cast<float>(std::cos(static_cast<double>(angle)));
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    Matrix m;
    m.right = {c, s, 0.0f};
    m.forward = {-s, c, 0.0f};
    m.up = {0.0f, 0.0f, 1.0f};
    return m;
}

// CVector::Normalise (0x59C910): a vector whose squared length is not above 0 becomes (1, y, z).
void Normalise(Vector3& v) {
    const float lengthSquared = (v.x * v.x + v.y * v.y) + v.z * v.z;
    if (lengthSquared > 0.0f) {
        const float inverse = 1.0f / std::sqrt(lengthSquared);
        v.x = inverse * v.x;
        v.y = inverse * v.y;
        v.z = inverse * v.z;
    } else {
        v.x = 1.0f;
    }
}

// CVector::CrossProduct (0x59C730).
Vector3 Cross(const Vector3& a, const Vector3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// base + sign * step per component; sign is +1 or -1, so this is the exe's fadd or fsub exactly.
Vector3 Step(const Vector3& base, float sign, const Vector3& step) {
    Vector3 result = base;
    float* r = &result.x;
    const float* d = &step.x;
    for (int axis = 0; axis < 3; ++axis) {
        r[axis] += sign * d[axis];
    }
    return result;
}

float Quarter(std::int16_t value) { return static_cast<float>(value) * kQuarter; }

// Common::CalcScreenCoors (0x71DAB0), the form without the size.
bool CalcScreenXY(const OcclusionCamera& camera, const Vector3& world, Vector3& out) {
    out = TransformPoint(camera.view, world);
    if (!(out.z > 1.0f)) {
        return false;
    }
    const float recip = 1.0f / out.z;
    out.x = static_cast<float>(camera.screenWidth) * recip * out.x;
    out.y = static_cast<float>(camera.screenHeight) * recip * out.y;
    return true;
}

// Common::DoesInfiniteLineTouchScreen's segment test (0x71DB30): the line through (x, y) along
// (dx, dy) passes between the two points.
bool LineCrossesSegment(float ax, float ay, float bx, float by, float x, float y, float dx, float dy) {
    return ((bx - x) * dy - (by - y) * dx) * ((ax - x) * dy - (ay - y) * dx) < 0.0f;
}

// Common::DoesInfiniteLineTouchScreen (0x71DB80).
bool DoesInfiniteLineTouchScreen(float x, float y, float dx, float dy, std::int32_t screenWidth,
                                 std::int32_t screenHeight) {
    const float width = static_cast<float>(screenWidth);
    const float height = static_cast<float>(screenHeight);
    if (x > 0.0f && y > 0.0f && width > x && height > y) {
        return true;
    }
    const float topLeft = (-x) * dy - (-y) * dx;
    if (((width - x) * dy - (-y) * dx) * topLeft < 0.0f) {
        return true;
    }
    if (((-x) * dy - (height - y) * dx) * topLeft < 0.0f) {
        return true;
    }
    return LineCrossesSegment(width, 0.0f, width, height, x, y, dx, dy) ||
           LineCrossesSegment(0.0f, height, width, height, x, y, dx, dy);
}

// COcclusion::OccluderHidesBehind (0x71E080): every end of a's lines lies inside every line of b.
bool OccluderHidesBehind(const ActiveOccluder& a, const ActiveOccluder& b) {
    if (a.numLines == 0) {
        return b.numLines == 0;
    }
    for (int i = 0; i < a.numLines; ++i) {
        const OccluderLine& line = a.lines[static_cast<std::size_t>(i)];
        for (int j = 0; j < b.numLines; ++j) {
            const OccluderLine& edge = b.lines[static_cast<std::size_t>(j)];
            if ((line.originX - edge.originX) * edge.directionY - (line.originY - edge.originY) * edge.directionX < 0.0f) {
                return false;
            }
            const float endX = line.directionX * line.length + line.originX;
            const float endY = line.directionY * line.length + line.originY;
            if ((endX - edge.originX) * edge.directionY - (endY - edge.originY) * edge.directionX < 0.0f) {
                return false;
            }
        }
    }
    return true;
}

}

OcclusionCamera OcclusionCamera::Make(const Vector3& position, const Vector3& right, const Vector3& forward,
                                      const Vector3& up, float fovDegrees, std::int32_t screenWidth,
                                      std::int32_t screenHeight) {
    OcclusionCamera camera;
    camera.position = position;
    camera.screenWidth = screenWidth;
    camera.screenHeight = screenHeight;
    camera.fov = fovDegrees;
    const float viewWindowX = static_cast<float>(std::tan(static_cast<double>(fovDegrees) * 3.14159265358979 / 360.0));
    const float viewWindowY = viewWindowX * static_cast<float>(screenHeight) / static_cast<float>(screenWidth);
    // Rows of the view matrix: x = depth / 2 + right / (2 wx), y = depth / 2 - up / (2 wy), z = depth.
    const float halfOverX = 0.5f / viewWindowX;
    const float halfOverY = 0.5f / viewWindowY;
    // The rows: x' = depth / 2 + right / (2 wx), y' = depth / 2 - up / (2 wy), z' = depth, each
    // taken relative to the camera. TransformPoint takes columns: view.right is the column for x.
    float rows[3][3];
    const float* f = &forward.x;
    const float* r = &right.x;
    const float* u = &up.x;
    for (int axis = 0; axis < 3; ++axis) {
        rows[0][axis] = 0.5f * f[axis] + halfOverX * r[axis];
        rows[1][axis] = 0.5f * f[axis] - halfOverY * u[axis];
        rows[2][axis] = f[axis];
    }
    Vector3* columns[3] = {&camera.view.right, &camera.view.forward, &camera.view.up};
    float* translation = &camera.view.position.x;
    const float* p = &position.x;
    for (int row = 0; row < 3; ++row) {
        float along = 0.0f;
        for (int axis = 0; axis < 3; ++axis) {
            (&columns[axis]->x)[row] = rows[row][axis];
            along += rows[row][axis] * p[axis];
        }
        translation[row] = -along;
    }
    return camera;
}

bool ActiveOccluder::IsPointWithinOcclusionArea(float x, float y, float margin) const {
    for (int i = 0; i < numLines; ++i) {
        const OccluderLine& line = lines[static_cast<std::size_t>(i)];
        if (!common::IsPointInsideLine(line.originX, line.originY, line.directionX, line.directionY, x, y, margin)) {
            return false;
        }
    }
    return true;
}

bool ActiveOccluder::IsPointBehindOccluder(const Vector3& camera, const Vector3& point, float radius) const {
    for (int i = 0; i < numPlanes; ++i) {
        const Vector3& n = normals[static_cast<std::size_t>(i)];
        const float d = offsets[static_cast<std::size_t>(i)];
        const float side = (point.y * n.y + point.z * n.z) + point.x * n.x - d;
        const float cameraSide = (camera.z * n.z + camera.y * n.y) + camera.x * n.x - d;
        const float product = cameraSide * side;
        // fcomp sets C0 for a NaN too: only an ordered product of 0 or more fails.
        if (product >= 0.0f) {
            return false;
        }
        if (std::fabs(side) < radius) {
            return false;
        }
    }
    return true;
}

void Occlusion::Init() {
    // 0x71DCA0: both counts 0, the four list indices -1 (the members' defaults).
    *this = Occlusion{};
}

void Occlusion::AddOne(float x, float y, float z, float sizeX, float sizeY, float height, float rotZ, float rotY,
                       float rotX, std::int32_t flags, bool interior) {
    // 0x71DCD6: each side truncated to whole metres first; two zero sides drop the box.
    const auto metresY = static_cast<std::int32_t>(Ftol(std::fabs(sizeY)));
    const auto metresX = static_cast<std::int32_t>(Ftol(std::fabs(sizeX)));
    const auto metresZ = static_cast<std::int32_t>(Ftol(std::fabs(height)));
    const int zeros = (metresY == 0 ? 1 : 0) + (metresX == 0 ? 1 : 0) + (metresZ == 0 ? 1 : 0);
    if (zeros > 1) {
        return;
    }
    const float radiansZ = WrapDegrees(rotZ) * kDegreesToRadians;
    const float radiansY = WrapDegrees(rotY) * kDegreesToRadians;
    const float radiansX = WrapDegrees(rotX) * kDegreesToRadians;
    std::vector<Occluder>& list = interior ? interiorOccluders_ : occluders_;
    if (static_cast<std::int32_t>(list.size()) >= (interior ? kMaxInteriorOccluders : kMaxOccluders)) {
        return;
    }
    Occluder o;
    o.midX = Low16(Ftol(x * 4.0f));
    o.midY = Low16(Ftol(y * 4.0f));
    o.midZ = Low16(Ftol(z * 4.0f));
    o.sizeY = Low16(Ftol(static_cast<float>(metresY) * 4.0f));
    o.sizeX = Low16(Ftol(static_cast<float>(metresX) * 4.0f));
    o.height = Low16(Ftol(static_cast<float>(metresZ) * 4.0f));
    o.rotZ = Low8(Ftol(radiansZ * kRadiansToByte));
    o.rotY = Low8(Ftol(radiansY * kRadiansToByte));
    o.rotX = Low8(Ftol(radiansX * kRadiansToByte));
    if (!interior) {
        // 0x71DF17: the flag bit, then the box goes to the head of the far list. Interior boxes
        // keep the word as the array held it (never read).
        o.flag = flags != 0;
        o.next = farAwayList_;
        farAwayList_ = static_cast<std::int16_t>(list.size());
    }
    list.push_back(o);
}

void Occlusion::LoadOcclusionVolume(std::string_view line, std::string_view fileName) {
    // sscanf "%f %f %f %f %f %f %f %f %f %d": the last two angles and the flags start at 0; the
    // rest are left as the stack held them, 0 here.
    float values[9]{};
    std::int32_t flags = 0;
    std::string text(line);
    const char* cursor = text.c_str();
    int parsed = 0;
    for (; parsed < 9; ++parsed) {
        char* end = nullptr;
        const double value = std::strtod(cursor, &end);
        if (end == cursor) {
            break;
        }
        values[parsed] = static_cast<float>(value);
        cursor = end;
    }
    if (parsed == 9) {
        char* end = nullptr;
        const long value = std::strtol(cursor, &end, 10);
        if (end != cursor) {
            flags = static_cast<std::int32_t>(value);
        }
    }
    // 0x5B4CDD: the IPL gives the bottom; the centre is half the height above it.
    const float midZ = values[5] * 0.5f + values[2];
    // 0x5B4D09: "int" just before the extension marks an interior file (occluint.ipl).
    const std::size_t length = fileName.size();
    const bool interior = length >= 7 && fileName[length - 7] == 'i' && fileName[length - 6] == 'n' &&
                          fileName[length - 5] == 't';
    AddOne(values[0], values[1], midZ, values[3], values[4], values[5], values[6], values[7], values[8], flags,
           interior);
}

std::int32_t Occlusion::LoadIpl(std::string_view text, std::string_view fileName) {
    std::int32_t loaded = 0;
    bool inSection = false;
    std::size_t position = 0;
    std::string line;
    while (position < text.size()) {
        // CFileLoader::LoadLine (0x536F80): control characters and commas become spaces, leading
        // spaces go.
        std::size_t end = text.find('\n', position);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        line.assign(text.substr(position, end - position));
        position = end + 1;
        for (char& c : line) {
            if (static_cast<unsigned char>(c) < ' ' || c == ',') {
                c = ' ';
            }
        }
        line.erase(0, line.find_first_not_of(' '));
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (!inSection) {
            inSection = line.rfind("occl", 0) == 0;
            continue;
        }
        if (line.rfind("end", 0) == 0) {
            inSection = false;
            continue;
        }
        LoadOcclusionVolume(line, fileName);
        ++loaded;
    }
    return loaded;
}

bool Occlusion::CalcScreenCoors(const OcclusionCamera& camera, const Vector3& world, ScreenPoint& out) {
    out.point = TransformPoint(camera.view, world);
    if (!(out.point.z > 1.0f)) {
        return false;
    }
    const float recip = 1.0f / out.point.z;
    out.point.x = static_cast<float>(camera.screenWidth) * recip * out.point.x;
    out.point.y = static_cast<float>(camera.screenHeight) * recip * out.point.y;
    out.width = static_cast<float>(camera.screenWidth) * recip;
    out.height = static_cast<float>(camera.screenHeight) * recip;
    out.width = out.width / camera.fov * 70.0f;
    out.height = out.height / camera.fov * 70.0f;
    return true;
}

bool Occlusion::NearCamera(const Occluder& occluder) const {
    const float sizeY = static_cast<float>(occluder.sizeY) * kQuarter;
    const float sizeX = static_cast<float>(occluder.sizeX) * kQuarter;
    const float longest = sizeY > sizeX ? sizeY : sizeX;
    const float dx = camera_.position.x - static_cast<float>(occluder.midX) * kQuarter;
    const float dy = camera_.position.y - static_cast<float>(occluder.midY) * kQuarter;
    const float dz = camera_.position.z - static_cast<float>(occluder.midZ) * kQuarter;
    const float distance = std::sqrt((dz * dz + dy * dy) + dx * dx);
    return distance - longest * 0.5f < kNearCameraDistance;
}

bool Occlusion::ProcessLineSegment(int first, int second, ActiveOccluder& out) {
    const auto a = static_cast<std::size_t>(first);
    const auto b = static_cast<std::size_t>(second);
    if (!cornerOnScreen_[a] && !cornerOnScreen_[b]) {
        return true;
    }
    // A corner behind the camera moves along the edge to where its depth is 1.1 (0x71E184).
    auto clipped = [&](Vector3& screen) {
        const float depthA = TransformPoint(camera_.view, corners_[a]).z - kNearClipDepth;
        const float depthB = std::fabs(TransformPoint(camera_.view, corners_[b]).z - kNearClipDepth);
        const float t = depthB / (std::fabs(depthA) + depthB);
        const float s = 1.0f - t;
        const Vector3 point{t * corners_[a].x + s * corners_[b].x, t * corners_[a].y + s * corners_[b].y,
                            t * corners_[a].z + s * corners_[b].z};
        ScreenPoint projected;
        if (!CalcScreenCoors(camera_, point, projected)) {
            return false;
        }
        screen = projected.point;
        return true;
    };
    Vector3 p1, p2;
    if (cornerOnScreen_[a]) {
        p1 = screenCorners_[a];
    } else if (!clipped(p1)) {
        return true;
    }
    if (cornerOnScreen_[b]) {
        p2 = screenCorners_[b];
    } else if (!clipped(p2)) {
        return true;
    }
    // 0x71E36A: the silhouette's screen rectangle (a NaN takes the new value).
    float m = minX_ < p1.x ? minX_ : p1.x;
    minX_ = m < p2.x ? m : p2.x;
    m = maxX_ > p1.x ? maxX_ : p1.x;
    maxX_ = m > p2.x ? m : p2.x;
    m = minY_ < p1.y ? minY_ : p1.y;
    minY_ = m < p2.y ? m : p2.y;
    m = maxY_ > p1.y ? maxY_ : p1.y;
    maxY_ = m > p2.y ? m : p2.y;

    float dx = p2.x - p1.x;
    float dy = p2.y - p1.y;
    float originX = p1.x;
    float originY = p1.y;
    // 0x71E474: the line turns so that the centre lies on its inner side.
    if ((centreOnScreen_.x - p1.x) * dy - (centreOnScreen_.y - p1.y) * dx < 0.0f) {
        originX = dx + p1.x;
        originY = p1.y + dy;
        dx = -dx;
        dy = -dy;
    }
    OccluderLine& line = out.lines[static_cast<std::size_t>(out.numLines)];
    line.length = std::sqrt(dy * dy + dx * dx);
    const float inverse = 1.0f / line.length;
    line.originX = originX;
    line.originY = originY;
    line.directionX = inverse * dx;
    line.directionY = inverse * dy;
    if (DoesInfiniteLineTouchScreen(line.originX, line.originY, line.directionX, line.directionY, camera_.screenWidth,
                                    camera_.screenHeight)) {
        ++out.numLines;
        return false;
    }
    // A line off the screen is kept out; the box fails when the screen centre lies outside it.
    const float centreX = static_cast<float>(camera_.screenWidth) * 0.5f;
    const float centreY = static_cast<float>(camera_.screenHeight) * 0.5f;
    return (centreX - line.originX) * line.directionY - (centreY - line.originY) * line.directionX < 0.0f;
}

bool Occlusion::ProcessOneOccluder(const Occluder& occluder, ActiveOccluder& out) {
    out.numLines = 0;
    const Vector3 centre{Quarter(occluder.midX), Quarter(occluder.midY), Quarter(occluder.midZ)};
    ScreenPoint projected;
    if (!CalcScreenCoors(camera_, centre, projected)) {
        return false;
    }
    centreOnScreen_ = projected.point;
    if (centreOnScreen_.z < kMinCentreDepth || centreOnScreen_.z > kMaxCentreDepth) {
        return false;
    }
    const float quarterY = Quarter(occluder.sizeY);
    const float quarterX = Quarter(occluder.sizeX);
    const float quarterZ = Quarter(occluder.height);
    // 0x71E6DB: the centre's depth less the whole diagonal.
    out.distanceToCamera =
        Low16(Ftol(centreOnScreen_.z - std::sqrt((quarterY * quarterY + quarterX * quarterX) + quarterZ * quarterZ)));

    const Matrix rotation = Multiply(Multiply(RotateY(static_cast<float>(occluder.rotY) * kByteToRadians),
                                              RotateX(static_cast<float>(occluder.rotX) * kByteToRadians)),
                                     RotateZ(static_cast<float>(occluder.rotZ) * kByteToRadians));
    minX_ = kBigNumber;
    maxX_ = -kBigNumber;
    minY_ = kBigNumber;
    maxY_ = -kBigNumber;
    const float halfY = static_cast<float>(occluder.sizeY) * kEighth;
    const float halfX = static_cast<float>(occluder.sizeX) * kEighth;
    const float halfZ = static_cast<float>(occluder.height) * kEighth;
    const Vector3& camera = camera_.position;

    if (quarterY != 0.0f && quarterX != 0.0f && quarterZ != 0.0f) {
        const Vector3 v1 = TransformPoint(rotation, {0.0f, halfY, 0.0f});
        const Vector3 v2 = TransformPoint(rotation, {halfX, 0.0f, 0.0f});
        const Vector3 v3 = TransformPoint(rotation, {0.0f, 0.0f, halfZ});
        // fchs: -0 + (-v) is -v for every v, zeros' signs included.
        const Vector3 negativeZero{-0.0f, -0.0f, -0.0f};
        const std::array<Vector3, 6> normals{v1, Step(negativeZero, -1.0f, v1), v2, Step(negativeZero, -1.0f, v2), v3,
                                             Step(negativeZero, -1.0f, v3)};
        // 0x71EAFF: a face looks at the camera when (face centre - camera) . normal < 0. The three
        // products are summed in a different order for each pair of faces.
        std::array<bool, 6> facing{};
        for (std::size_t i = 0; i < 6; ++i) {
            const Vector3& n = normals[i];
            const float dx = (n.x + centre.x) - camera.x;
            const float dy = (centre.y + n.y) - camera.y;
            const float dz = (centre.z + n.z) - camera.z;
            float dot;
            if (i < 4 && (i & 1) == 0) {
                dot = (dx * n.x + dy * n.y) + dz * n.z;
            } else if (i < 4) {
                dot = (dx * n.x + dz * n.z) + dy * n.y;
            } else {
                dot = (dz * n.z + dy * n.y) + dx * n.x;
            }
            facing[i] = dot < 0.0f;
        }
        // 0x71EDDD: corner i takes -v1 for bit 0, -v2 for bit 1, -v3 for bit 2.
        for (std::size_t i = 0; i < 8; ++i) {
            const float s1 = (i & 1) != 0 ? -1.0f : 1.0f;
            const float s2 = (i & 2) != 0 ? -1.0f : 1.0f;
            const float s3 = (i & 4) != 0 ? -1.0f : 1.0f;
            corners_[i] = Step(Step(Step(centre, s1, v1), s2, v2), s3, v3);
        }
        for (std::size_t i = 0; i < 8; ++i) {
            ScreenPoint corner;
            cornerOnScreen_[i] = CalcScreenCoors(camera_, corners_[i], corner);
            screenCorners_[i] = corner.point;
        }
        // 0x71F1BD: the edges between a face that looks at the camera and one that does not.
        struct Edge {
            std::uint8_t faceA, faceB, cornerA, cornerB;
        };
        constexpr std::array<Edge, 12> kEdges{{{2, 0, 0, 4}, {3, 0, 2, 6}, {4, 0, 0, 2}, {5, 0, 4, 6},
                                               {1, 2, 1, 5}, {1, 3, 3, 7}, {1, 4, 1, 3}, {1, 5, 5, 7},
                                               {4, 2, 0, 1}, {4, 3, 2, 3}, {5, 3, 6, 7}, {5, 2, 4, 5}}};
        for (const Edge& edge : kEdges) {
            if (facing[edge.faceA] != facing[edge.faceB] && ProcessLineSegment(edge.cornerA, edge.cornerB, out)) {
                return false;
            }
        }
        if (static_cast<float>(camera_.screenWidth) * kBoxMinWidth > maxX_ - minX_) {
            return false;
        }
        if (static_cast<float>(camera_.screenHeight) * kBoxMinHeight > maxY_ - minY_) {
            return false;
        }
        // 0x71F36B: a plane per face turned to the camera, through the face's centre.
        out.numPlanes = 0;
        for (std::size_t i = 0; i < 6; ++i) {
            if (!facing[i]) {
                continue;
            }
            Vector3 n = normals[i];
            const Vector3 point{n.x + centre.x, n.y + centre.y, n.z + centre.z};
            Normalise(n);
            const auto plane = static_cast<std::size_t>(out.numPlanes);
            out.normals[plane] = n;
            out.offsets[plane] = (point.x * n.x + n.y * point.y) + n.z * point.z;
            ++out.numPlanes;
        }
        return true;
    }

    // 0x71F42A: a flat occluder, one side 0.
    Vector3 a, b;
    if (quarterY == 0.0f) {
        a = TransformPoint(rotation, {halfX, 0.0f, 0.0f});
        b = TransformPoint(rotation, {0.0f, 0.0f, halfZ});
    } else if (quarterX == 0.0f) {
        a = TransformPoint(rotation, {0.0f, halfY, 0.0f});
        b = TransformPoint(rotation, {0.0f, 0.0f, halfZ});
    } else {
        a = TransformPoint(rotation, {0.0f, halfY, 0.0f});
        b = TransformPoint(rotation, {halfX, 0.0f, 0.0f});
    }
    // 0x71F5D7: the corners go round the rectangle: +a+b, -a+b, -a-b, +a-b; then its four sides.
    constexpr float kSignA[4] = {1.0f, -1.0f, -1.0f, 1.0f};
    constexpr float kSignB[4] = {1.0f, 1.0f, -1.0f, -1.0f};
    for (std::size_t i = 0; i < 4; ++i) {
        corners_[i] = Step(Step(centre, kSignA[i], a), kSignB[i], b);
        ScreenPoint corner;
        cornerOnScreen_[i] = CalcScreenCoors(camera_, corners_[i], corner);
        screenCorners_[i] = corner.point;
    }
    for (int side = 0; side < 4; ++side) {
        if (ProcessLineSegment(side, (side + 1) % 4, out)) {
            return false;
        }
    }
    if (static_cast<float>(camera_.screenWidth) * kFlatMinWidth > maxX_ - minX_) {
        return false;
    }
    if (static_cast<float>(camera_.screenHeight) * kFlatMinHeight > maxY_ - minY_) {
        return false;
    }
    Vector3 n = Cross(a, b);
    Normalise(n);
    out.normals[0] = n;
    out.numPlanes = 1;
    out.offsets[0] = (n.x * centre.x + n.y * centre.y) + n.z * centre.z;
    return true;
}

void Occlusion::ProcessBeforeRendering(const OcclusionCamera& camera, std::int32_t currArea, std::int32_t walkFrames) {
    camera_ = camera;
    numActive_ = 0;
    auto process = [&](const Occluder& occluder) {
        if (numActive_ < kMaxActiveOccluders &&
            ProcessOneOccluder(occluder, active_[static_cast<std::size_t>(numActive_)])) {
            ++numActive_;
        }
    };
    if (currArea != 0) {
        for (const Occluder& occluder : interiorOccluders_) {
            process(occluder);
        }
    } else {
        // 0x7201DA: sixteen steps of the walk through the far list; an occluder within 250 m moves
        // to the head of the near list.
        for (std::int32_t walkFrame = 0; walkFrame < walkFrames; ++walkFrame) {
            std::int16_t cursor = listWalkThroughFA_;
            std::int16_t previous;
            bool walk = true;
            if (cursor == -1) {
                previous = -1;
                previousListWalkThroughFA_ = -1;
                cursor = farAwayList_;
                listWalkThroughFA_ = cursor;
                walk = cursor != -1;
            } else {
                previous = previousListWalkThroughFA_;
            }
            for (int step = 0; walk && step < 16 && cursor != -1; ++step) {
                Occluder& occluder = occluders_[static_cast<std::size_t>(cursor)];
                const std::int16_t next = occluder.next;
                if (NearCamera(occluder)) {
                    if (previous == -1) {
                        farAwayList_ = next;
                    } else {
                        occluders_[static_cast<std::size_t>(previous)].next = next;
                    }
                    occluder.next = nearbyList_;
                    nearbyList_ = cursor;
                } else {
                    previous = cursor;
                    previousListWalkThroughFA_ = cursor;
                }
                cursor = next;
                listWalkThroughFA_ = cursor;
            }
        }
        // 0x7202F1: the near list is projected; an occluder no longer within 250 m goes back to
        // the head of the far list (after it was projected this frame).
        std::int16_t previous = -1;
        std::int16_t cursor = nearbyList_;
        while (cursor != -1) {
            Occluder& occluder = occluders_[static_cast<std::size_t>(cursor)];
            process(occluder);
            const std::int16_t next = occluder.next;
            if (!NearCamera(occluder)) {
                if (previous == -1) {
                    nearbyList_ = next;
                } else {
                    occluders_[static_cast<std::size_t>(previous)].next = next;
                }
                occluder.next = farAwayList_;
                farAwayList_ = cursor;
            } else {
                previous = cursor;
            }
            cursor = next;
        }
    }
    // 0x72043A: an occluder whose silhouette lies inside a nearer one's is dropped.
    for (std::int32_t i = 0; i < numActive_; ++i) {
        for (std::int32_t j = 0; j < numActive_; ++j) {
            const ActiveOccluder& outer = active_[static_cast<std::size_t>(i)];
            const ActiveOccluder& inner = active_[static_cast<std::size_t>(j)];
            if (i != j && inner.distanceToCamera < outer.distanceToCamera && OccluderHidesBehind(outer, inner)) {
                for (std::int32_t k = i; k + 1 < numActive_; ++k) {
                    active_[static_cast<std::size_t>(k)] = active_[static_cast<std::size_t>(k + 1)];
                }
                --numActive_;
                --i;
                break;
            }
        }
    }
}

bool Occlusion::IsEntityOccluded(const Matrix& matrix, const Vector3& sphereCentre, float sphereRadius,
                                 const Vector3& boxMin, const Vector3& boxMax) const {
    if (numActive_ == 0) {
        return false;
    }
    const Vector3 centre = TransformPoint(matrix, sphereCentre); // CEntity::GetBoundCentre (0x534290)
    ScreenPoint screen;
    if (!CalcScreenCoors(camera_, centre, screen)) {
        return false;
    }
    const float scale = screen.width > screen.height ? screen.width : screen.height;
    const float screenRadius = sphereRadius * scale * kScreenRadiusScale;
    const Vector3& camera = camera_.position;
    // A corner of the box on the screen, inside the occluder and behind its planes.
    auto cornerHidden = [&](const ActiveOccluder& occluder, const Vector3& local) {
        const Vector3 world = TransformPoint(matrix, local);
        Vector3 xy;
        return CalcScreenXY(camera_, world, xy) && occluder.IsPointWithinOcclusionArea(xy.x, xy.y, 0.0f) &&
               occluder.IsPointBehindOccluder(camera, world, 0.0f);
    };
    for (std::int32_t i = 0; i < numActive_; ++i) {
        const ActiveOccluder& occluder = active_[static_cast<std::size_t>(i)];
        if (!(static_cast<float>(occluder.distanceToCamera) < screen.point.z - sphereRadius)) {
            continue;
        }
        if (occluder.IsPointWithinOcclusionArea(screen.point.x, screen.point.y, screenRadius) &&
            occluder.IsPointBehindOccluder(camera, centre, sphereRadius)) {
            return true;
        }
        if (!occluder.IsPointWithinOcclusionArea(screen.point.x, screen.point.y, 0.0f)) {
            continue;
        }
        // 0x71FC0F: four corners (two of the eight are never tried), then for a big box two more.
        bool visible = !cornerHidden(occluder, boxMin);
        visible = visible || !cornerHidden(occluder, boxMax);
        visible = visible || !cornerHidden(occluder, {boxMin.x, boxMax.y, boxMax.z});
        if (visible || !cornerHidden(occluder, {boxMax.x, boxMin.y, boxMin.z})) {
            continue;
        }
        if (!(boxMax.x - boxMin.x > kSmallBoxSide) && !(boxMax.y - boxMin.y > kSmallBoxSide)) {
            return true;
        }
        if (!(boxMax.z - boxMin.z > kSmallBoxHeight)) {
            return true;
        }
        if (cornerHidden(occluder, {boxMin.x, boxMin.y, boxMax.z}) &&
            cornerHidden(occluder, {boxMax.x, boxMin.y, boxMax.z})) {
            return true;
        }
    }
    return false;
}

bool Occlusion::IsPositionOccluded(const Vector3& position, float radius) const {
    if (numActive_ == 0) {
        return false;
    }
    ScreenPoint screen;
    if (!CalcScreenCoors(camera_, position, screen)) {
        return false;
    }
    const float scale = screen.width > screen.height ? screen.width : screen.height;
    const float screenRadius = scale * radius;
    const float depth = screen.point.z - radius;
    for (std::int32_t i = 0; i < numActive_; ++i) {
        const ActiveOccluder& occluder = active_[static_cast<std::size_t>(i)];
        if (static_cast<float>(occluder.distanceToCamera) < depth &&
            occluder.IsPointWithinOcclusionArea(screen.point.x, screen.point.y, screenRadius) &&
            occluder.IsPointBehindOccluder(camera_.position, position, radius)) {
            return true;
        }
    }
    return false;
}

}

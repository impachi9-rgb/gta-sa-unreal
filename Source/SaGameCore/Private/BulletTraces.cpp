#include "BulletTraces.h"

#include "FollowCameraMath.h"

#include <cmath>

namespace sa {
namespace {

using follow_camera::Cross;
using follow_camera::Normalise;

// _ftol (0x821B40) of a non-negative value: truncation, the low 32 bits of the 64-bit result.
std::uint32_t Ftol(float value) {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

// The camera modes in which the player's own trace needs him moving (0x726B1B): 34 (sniper),
// 7 (rocket launcher), 46 (heat-seeking rocket), 8 (M16 first person), 51 (camera), 42, 39, 40,
// 52 and 45 (the first-person and aiming modes).
bool FirstPersonMode(std::int16_t mode) {
    return mode == 0x22 || mode == 7 || mode == 0x2E || mode == 8 || mode == 0x33 || mode == 0x2A || mode == 0x27 ||
           mode == 0x28 || mode == 0x34 || mode == 0x2D;
}

} // namespace

void BulletTraces::Init() {
    // 0x721D50
    for (BulletTrace& trace : traces) {
        trace.existent = false;
    }
}

int BulletTraces::Alive() const {
    int alive = 0;
    for (const BulletTrace& trace : traces) {
        alive += trace.existent ? 1 : 0;
    }
    return alive;
}

BulletTraceSound BulletTraces::AddTrace(const Vector3& start, const Vector3& end, float radius, std::uint32_t lifetimeMs,
                                        std::uint8_t transparency, std::uint32_t nowMs, const BulletTraceCamera& camera) {
    // 0x723750
    const int alive = Alive();
    if (alive >= 10) {
        lifetimeMs = Ftol(static_cast<float>(lifetimeMs) * 0.25f); // 0x858C84
    } else if (alive >= 5) {
        lifetimeMs = Ftol(static_cast<float>(lifetimeMs) * 0.5f); // 0x858B8C
    }
    for (BulletTrace& trace : traces) {
        if (!trace.existent) {
            trace.start = start;
            trace.end = end;
            trace.createdMs = nowMs;
            trace.transparency = transparency;
            trace.existent = true;
            trace.radius = radius;
            trace.lifetimeMs = lifetimeMs;
            break;
        }
    }

    // The line against TheCamera's m_mCameraMatrix, in the order of the instructions (0x7238F7..).
    const Vector3& p = camera.position;
    const Vector3& r = camera.right;
    const Vector3& f = camera.forward;
    const Vector3& u = camera.up;
    const float sx = start.x - p.x, sy = start.y - p.y, sz = start.z - p.z;
    const float startRight = (sz * r.z + sy * r.y) + sx * r.x;
    const float startUp = (sx * u.x + sz * u.z) + sy * u.y;
    const float ex = end.x - p.x, ey = end.y - p.y, ez = end.z - p.z;
    const float endRight = (ey * r.y + ez * r.z) + ex * r.x;
    const float endUp = (ez * u.z + ey * u.y) + ex * u.x;
    const float startForward = (sx * f.x + sz * f.z) + sy * f.y;
    const float endForward = (ez * f.z + ey * f.y) + ex * f.x;
    BulletTraceSound sound;
    if (!(endForward * startForward < 0.0f)) {
        return sound; // the line does not cross the camera's plane
    }
    const float a = std::fabs(startForward);
    const float t = a / (std::fabs(endForward) + a);
    const float x = (endRight - startRight) * t + startRight;
    const float dy = endUp - startUp;
    const float y = dy * t + startUp;
    const float distance = std::sqrt(y * y + x * x);
    if (!(distance < 2.0f)) { // 0x858CA0
        return sound;
    }
    const float level = 1.0f - distance * 0.5f;
    // FLDLG2, FYL2X: log10 at the FPU's full width, then the product rounded to a float.
    sound.volume = level != 0.0f ? static_cast<float>(static_cast<double>(std::log10(static_cast<double>(level))) * 20.0)
                                 : -100.0f;
    if (x >= 0.0f) {
        sound.event = startForward > 0.0f ? 28 : 27;
    } else {
        sound.event = startForward > 0.0f ? 30 : 29;
    }
    return sound;
}

BulletTraceSound BulletTraces::AddTrace(const Vector3& start, const Vector3& end, const BulletTraceFirer& firer,
                                        std::uint32_t nowMs, const BulletTraceCamera& camera,
                                        const std::function<std::int32_t()>& rand) {
    // 0x726AF0
    if (firer.playerOrPlayerVehicle && FirstPersonMode(firer.activeCameraMode)) {
        const Vector3& v = firer.playerMoveSpeed;
        if (std::sqrt((v.z * v.z + v.y * v.y) + v.x * v.x) < 0.05f) { // 0x858C28
            return {};
        }
    }
    Vector3 dir{end.x - start.x, end.y - start.y, end.z - start.z};
    float length = std::sqrt((dir.z * dir.z + dir.y * dir.y) + dir.x * dir.x);
    Normalise(dir);
    constexpr float kRandScale = 3.0518509e-05f; // 1 / 32767 (0x858C7C)
    const float skip = static_cast<float>(rand()) * kRandScale * length;
    const Vector3 from{dir.x * skip + start.x, dir.y * skip + start.y, dir.z * skip + start.z};
    length = length - skip;
    if (static_cast<float>(rand()) * kRandScale * 3.0f + 2.0f < length) {
        length = static_cast<float>(rand()) * kRandScale * 3.0f + 2.0f;
    }
    const Vector3 to{dir.x * length + from.x, dir.y * length + from.y, dir.z * length + from.z};
    return AddTrace(from, to, 0.01f, 300, 70, nowMs, camera);
}

void BulletTraces::Update(std::uint32_t nowMs) {
    // 0x723FB0: unsigned comparison of the age with the lifetime.
    for (BulletTrace& trace : traces) {
        if (trace.existent && trace.lifetimeMs <= nowMs - trace.createdMs) {
            trace.existent = false;
        }
    }
}

BulletTraceVertices BulletTraceGeometry(const BulletTrace& trace, const Vector3& cameraPosition, std::uint32_t nowMs) {
    // 0x723C10: the visible part shrinks towards the end and fades as the trace ages.
    Vector3 view{trace.start.x - cameraPosition.x, trace.start.y - cameraPosition.y, trace.start.z - cameraPosition.z};
    Normalise(view);
    Vector3 dir{trace.end.x - trace.start.x, trace.end.y - trace.start.y, trace.end.z - trace.start.z};
    const float length = std::sqrt(dir.z * dir.z + dir.y * dir.y + dir.x * dir.x);
    Normalise(dir);
    Vector3 side = Cross(view, dir);
    Normalise(side);
    // (now - created) / lifetime, both unsigned (FILD with 2^32 added when negative).
    const float age = static_cast<float>(static_cast<double>(nowMs - trace.createdMs) / static_cast<double>(trace.lifetimeMs));
    const float left = 1.0f - age;
    const std::uint32_t alpha = Ftol(static_cast<float>(trace.transparency) * left) & 0xFFu;
    const float width = left * trace.radius;
    const float wx = side.x * width, wy = side.y * width, wz = side.z * width;
    const Vector3 tail{trace.end.x - dir.x * length * left, trace.end.y - dir.y * length * left,
                       trace.end.z - dir.z * length * left};
    BulletTraceVertices v;
    v.positions[0] = tail;
    v.positions[1] = {wx + tail.x, wy + tail.y, wz + tail.z};
    v.positions[2] = {tail.x - wx, tail.y - wy, tail.z - wz};
    v.positions[3] = trace.end;
    v.positions[4] = {wx + trace.end.x, wy + trace.end.y, wz + trace.end.z};
    v.positions[5] = {trace.end.x - wx, trace.end.y - wy, trace.end.z - wz};
    constexpr std::uint32_t kColour = 0xFFFF80; // pale yellow; alpha 0 but at the end
    v.argb = {kColour, kColour, kColour, alpha << 24 | kColour, kColour, kColour};
    return v;
}

} // namespace sa

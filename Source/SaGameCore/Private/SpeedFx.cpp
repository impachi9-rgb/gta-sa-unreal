#include "SpeedFx.h"

#include "FollowCameraMath.h"

#include <cmath>

// CPostEffects::SpeedFX (0x7030A0) and its call in CPostEffects::Render (0x704D7B..0x704F1F)
// from the gta_sa.exe 1.0 US disassembly (x87 at precision control 24); gta-reversed served as
// the map of names.
namespace sa {

namespace {

using follow_camera::Bits;

// The table at 0x8D5190: from this speed on, so many copies, zoomed in so far, so shaky.
struct SpeedStep {
    float speed;
    std::int32_t count, shift, wobble;
};
constexpr SpeedStep kSteps[7] = {
    {Bits(0x3F19999A), 1, 4, 0}, // 0.6
    {Bits(0x3F333333), 2, 4, 0}, // 0.7
    {Bits(0x3F4CCCCD), 3, 4, 0}, // 0.8
    {Bits(0x3F666666), 3, 4, 0}, // 0.9
    {Bits(0x3F6E147B), 4, 4, 1}, // 0.93
    {Bits(0x3F75C28F), 4, 4, 2}, // 0.96
    {Bits(0x3F800000), 5, 4, 3}, // 1.0
};

float ClampManual(float v) {
    // SetSpeedFXManualSpeedCurrentFrame (0x700BE0).
    if (v < 0.0f) {
        return 0.0f;
    }
    if (1.0f < v) {
        return 1.0f;
    }
    return v;
}

}

SpeedFxCall SpeedFxForFrame(const SpeedFxGate& in) {
    SpeedFxCall r;
    if (!in.speedFx || !in.userFlag || !in.userFlagCurrentFrame) {
        return r;
    }
    if (in.manualSpeed != 0.0f) {
        r.call = true;
        r.speed = in.manualSpeed;
        return r;
    }
    if (!in.inVehicle || in.vehicleType == 4 || in.vehicleType == 3 || in.vehicleType == 5 || in.vehicleType == 6) {
        return r;
    }
    if (in.vehicleType == 0 && in.nosInstalled && in.nitro < 0.0f) {
        // 0x704E2A: the nitro: twice the forward speed times (gas + 1), at most 1.
        const float forward = in.moveSpeed.z * in.forward.z + in.moveSpeed.y * in.forward.y + in.moveSpeed.x * in.forward.x;
        if (forward > Bits(0x3E4CCCCD)) { // 0.2
            float v = forward * (in.gasPedal + 1.0f);
            v = v + v;
            if (v > 1.0f) {
                v = 1.0f;
            }
            r.call = true;
            r.speed = ClampManual(v);
            return r;
        }
    }
    if (in.cutsceneRunning) {
        return r;
    }
    r.call = true;
    r.speed = std::sqrt(in.playerSpeed.x * in.playerSpeed.x + in.playerSpeed.y * in.playerSpeed.y +
                        in.playerSpeed.z * in.playerSpeed.z);
    return r;
}

std::vector<SpeedFxPass> SpeedFxPasses(float speed, std::int32_t lookDirection, const std::array<float, 4>& uvRect,
                                       const std::function<std::int32_t()>& rand) {
    std::vector<SpeedFxPass> passes;
    std::int32_t count = 0, shift = 0, wobble = 0;
    for (std::int32_t i = 6; i >= 0; --i) {
        if (kSteps[i].speed <= speed) {
            count = kSteps[i].count;
            shift = kSteps[i].shift;
            wobble = kSteps[i].wobble;
            break;
        }
    }
    const bool left = lookDirection == 1, right = lookDirection == 2;
    if (left || right) {
        shift = shift / 2;
        wobble = 0;
    }
    if (count < 1) {
        return passes;
    }
    const float u1 = uvRect[0], v1 = uvRect[1], u2 = uvRect[2], v2 = uvRect[3];
    float ju = 0.0f, jv = 0.0f;
    if (wobble > 0) {
        const float w = static_cast<float>(wobble) * Bits(0x3B83126F); // 0.004
        const float baseU = u2 * w, baseV = v2 * w;
        const float k = Bits(0x38000100); // 1 / 32767
        ju = static_cast<float>(rand()) * k * baseU;
        jv = static_cast<float>(rand()) * k * baseV;
    }
    const float s = static_cast<float>(shift);
    const float du = u2 * s * Bits(0x3B23D70A); // 0.0025
    const float dv = s * v2 * Bits(0x3B23D70A);
    // The stack slots of 0x703244: a and b move the left edge, c and d the right, e and f the
    // top, g and h the bottom; the jitter has copies the one-sided views clear.
    float a = du, b = du, c = -du, d = -du, e = dv, f = dv, g = -dv, h = -dv;
    float ju0 = ju, ju1 = ju, jv0 = jv, jv1 = jv;
    for (std::int32_t pass = 0; pass < count; ++pass) {
        if (left) {
            ju0 = ju1 = jv0 = jv1 = 0.0f;
            e = c = f = d = g = h = 0.0f;
        }
        if (right) {
            ju0 = ju1 = jv0 = jv1 = 0.0f;
            a = e = f = g = b = h = 0.0f;
        }
        SpeedFxPass p;
        p.uv[0] = (u1 + a) + ju0;
        p.uv[1] = (v1 + e) + jv0;
        p.uv[2] = (u2 + c) - ju1;
        p.uv[3] = (v1 + f) + jv0;
        p.uv[4] = (u1 + b) + ju0;
        p.uv[5] = (v2 + h) - ju1;   // the bottom left's v takes the u jitter (0x703388)
        p.uv[6] = (u2 + d) - ju1;
        p.uv[7] = (v2 + g) - jv1;
        passes.push_back(p);
        a = a + du;
        e = e + dv;
        c = c - du;
        f = f + dv;
        d = d - du;
        g = g - dv;
        b = b + du;
        h = h - dv;
    }
    return passes;
}

}

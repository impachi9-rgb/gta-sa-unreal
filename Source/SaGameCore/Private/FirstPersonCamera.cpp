#include "FirstPersonCamera.h"

#include "FollowCameraMath.h"
#include "PedPhysicsInternal.h"

#include <cmath>
#include <cstdlib>

// CCam::Process_M16_1stPerson, CCam::Process_Rocket and WellBufferMe from the gta_sa.exe 1.0 US
// disassembly. The x87 precision control is 24 bits: fadd/fsub/fmul/fdiv round to float,
// fsin/fcos/fpatan and the CRT pow do not (FollowCameraMath.h).
namespace sa {

using namespace follow_camera;

namespace {

constexpr float kSniperMaxFov = 70.0f;                 // 0x858CE0
constexpr float kMaxPitch = Bits(0x3F860A92);          // 1.0471976 (0x8630F8)
constexpr float kMinPitchM16 = Bits(0xBFBF0243);       // -1.4922565 (0x8631BC)
constexpr float kMinPitchRocket = Bits(0xBFC7F1E7);    // -1.5620698 (0x8630F4)
constexpr float kClampPitch = Bits(0x3F99999A);        // 1.2 (0x8CCC90)
constexpr float kThreeHalfPi = Bits(0x4096CBE4);       // 0x863AC4

// CGeneral::GetATanOfXY (0x53CC70), as CameraTransition.cpp reads it: a quadrant sum rounds once
// to float, the first octant's bare arc tangent comes back unrounded.
double GetATanOfXYWide(float x, float y) {
    if (x == 0.0f && y == 0.0f) {
        return 0.0;
    }
    const auto arc = [](float ratio) { return std::atan(static_cast<double>(ratio)); };
    const auto rounded = [](double value) { return static_cast<double>(static_cast<float>(value)); };
    const float ax = x < 0.0f ? -x : x, ay = y < 0.0f ? -y : y;
    if (ax < ay) {
        if (y > 0.0f) {
            return rounded(x > 0.0f ? double{kHalfPi} - arc(x / y) : arc(-1.0f / y * x) + double{kHalfPi});
        }
        return rounded(x > 0.0f ? arc(-1.0f / y * x) + double{kThreeHalfPi} : double{kThreeHalfPi} - arc(x / y));
    }
    if (y > 0.0f) {
        return x > 0.0f ? arc(y / x) : rounded(double{kPi} - arc(-1.0f / x * y));
    }
    return rounded(x > 0.0f ? double{kTwoPi} - arc(-1.0f / x * y) : arc(y / x) + double{kPi});
}

// 0x509C50: beta into (-pi, pi].
void ClipBeta(float& beta) {
    if (beta > kPi) {
        beta = beta - kTwoPi;
    } else if (beta < -kPi) {
        beta = beta + kTwoPi;
    }
}

// m_vecFront from the angles (0x5117AB): each product rounded once.
Vector3 FrontOf(float alpha, float beta) {
    const double ca = std::cos(static_cast<double>(alpha));
    return {-ToFloat(std::cos(static_cast<double>(beta)) * ca), -ToFloat(std::sin(static_cast<double>(beta)) * ca),
            ToFloat(std::sin(static_cast<double>(alpha)))};
}

// The resets both cameras make (0x510643, 0x511BD2).
bool KeepsAngles(const FirstPersonPed& ped, const FirstPersonInputs& in) {
    return in.useMouse3rdPerson && !ped.hasTargetedObject;
}

} // namespace

bool IsFirstPersonWeaponMode(std::int16_t mode) {
    return mode == cam_mode::Sniper || mode == cam_mode::RocketLauncher || mode == cam_mode::M16FirstPerson ||
           mode == cam_mode::HeliCannonFirstPerson || mode == cam_mode::Camera || mode == cam_mode::RocketLauncherHs;
}

std::int16_t FirstPersonModeForWeapon(std::int32_t weaponType) {
    switch (weaponType) {
    case 35: return cam_mode::RocketLauncher;
    case 36: return cam_mode::RocketLauncherHs;
    case 34: return cam_mode::Sniper;
    case 43: return cam_mode::Camera;
    default: return cam_mode::M16FirstPerson;
    }
}

bool SniperZoomIn(const PadInput& pad) {
    if (pad.disablePlayerControls != 0) {
        return false;
    }
    switch (pad.mode) {
    case 0: case 1: case 3: return pad.newState.leftShoulder2 != 0 || pad.newState.buttonSquare != 0;
    case 2: return pad.newState.buttonTriangle != 0;
    default: return false;
    }
}

bool SniperZoomOut(const PadInput& pad) {
    // The exe tests the dword at +0x10E, DisablePlayerControls and the field after it.
    if (pad.disablePlayerControls != 0) {
        return false;
    }
    switch (pad.mode) {
    case 0: case 1: case 3: return pad.newState.rightShoulder2 != 0 || pad.newState.buttonCross != 0;
    case 2: return pad.newState.buttonSquare != 0;
    default: return false;
    }
}

namespace {

std::int16_t LookAround(const PadInput& pad, std::int16_t right, std::int16_t left, bool useMouse, bool swap,
                        bool flag, bool attached) {
    if (pad.disablePlayerControls != 0) {
        return 0;
    }
    // 0x540BE0: the left stick unless the byte at 0x8CD782 is set.
    std::int16_t primary = swap ? right : left;
    const std::int16_t other = swap ? left : right;
    if (!useMouse && (!flag || attached)) {
        if (std::abs(static_cast<std::int32_t>(primary)) < std::abs(static_cast<std::int32_t>(other))) {
            primary = other;
        }
    }
    const float v = static_cast<float>(primary);
    if (!(std::fabs(v) > 35.0f)) {
        return 0;
    }
    const float scaled = (v > 0.0f ? v - 35.0f : v + 35.0f) * Bits(0x3FB02C0B); // 1.376344
    return static_cast<std::int16_t>(static_cast<std::int32_t>(scaled));
}

}

std::int16_t LookAroundLeftRight(const PadInput& pad, bool useMouse3rdPerson, bool swapSticks, bool padFlagB73403,
                                 bool pedAttached) {
    return LookAround(pad, pad.newState.rightStickX, pad.newState.leftStickX, useMouse3rdPerson, swapSticks,
                      padFlagB73403, pedAttached);
}

std::int16_t LookAroundUpDown(const PadInput& pad, bool useMouse3rdPerson, bool swapSticks, bool padFlagB73403,
                              bool pedAttached) {
    return LookAround(pad, pad.newState.rightStickY, pad.newState.leftStickY, useMouse3rdPerson, swapSticks,
                      padFlagB73403, pedAttached);
}

void WellBufferMe(float target, float& current, float& speed, float maxSpeed, float acceleration, bool isAngle,
                  float timeStep) {
    float difference = target - current;
    if (isAngle) {
        while (difference >= kPi) {
            difference = difference - kTwoPi;
        }
        while (difference < -kPi) {
            difference = difference + kTwoPi;
        }
    }
    const float wanted = difference * maxSpeed;
    const float change = wanted - speed;
    const float step = std::fabs(change) * timeStep * acceleration;
    speed = change > 0.0f ? step + speed : speed - step;
    if (wanted < 0.0f) {
        if (wanted > speed) {
            speed = wanted;
        }
    } else if (wanted > 0.0f && wanted < speed) {
        speed = wanted;
    }
    const float used = timeStep > 10.0f ? 10.0f : timeStep;
    current = used * speed + current;
}

FirstPersonOutputs ProcessM16FirstPerson(FollowCameraState& s, FirstPersonState& fp, const FirstPersonPed& ped,
                                         const FirstPersonInputs& in, FirstPersonWorld& world) {
    FirstPersonOutputs out;
    const bool attached = ped.isPlayer && ped.attached;
    if (attached) {
        out.notPorted = true; // the attached ped's limits (0x510E64 .. 0x51155B) are not ported
    }
    const float step = in.timeStep;
    if (s.resetStatics) {
        if (!KeepsAngles(ped, in)) {
            // No mouse camera or a target: behind the ped, level (the attached heading is not ported).
            s.beta = ped.currentRotation - kHalfPi;
            s.alpha = 0.0f;
        }
        fp.targetFov = s.fov;
        fp.initialPlayerOrientation = ped.currentRotation - kHalfPi;
        s.resetStatics = false;
        fp.lineBlocked = false;
        s.collisionChecksOn = true;
        fp.fovSpeed = 0.0f;
        s.alphaSpeed = 0.0f;
        s.betaSpeed = 0.0f;
    }
    if (in.mode == cam_mode::Sniper || in.mode == cam_mode::Camera) {
        // 0x51071C: the zoom. The wheel moves the target FOV by (|z|·7 + 10000)·1e-4 per notch
        // value, the zoom buttons move the FOV itself by (step·255 + 10000)·1e-4 per frame.
        bool wheel = false;
        const float z = in.mouseWheel;
        const auto factor = [&] { return (std::fabs(z) * 7.0f + 10000.0f) * Bits(0x38D1B717); };
        if ((z > 0.0f && in.zoomOutMouseButton == 4) || (z < 0.0f && in.zoomOutMouseButton == 5)) {
            fp.targetFov = (std::fabs(z) * 7.0f + 10000.0f) * fp.targetFov * Bits(0x38D1B717);
            wheel = true;
        } else if ((z > 0.0f && in.zoomInMouseButton == 4) || (z < 0.0f && in.zoomInMouseButton == 5)) {
            fp.targetFov = fp.targetFov / factor();
            wheel = true;
        }
        bool smooth = true;
        if (in.sniperZoomOut && !wheel) {
            s.fov = (step * 255.0f + 10000.0f) * s.fov * Bits(0x38D1B717);
            fp.targetFov = s.fov;
            smooth = false;
        } else if (in.sniperZoomIn && !wheel) {
            s.fov = s.fov / ((step * 255.0f + 10000.0f) * Bits(0x38D1B717));
            fp.targetFov = s.fov;
            smooth = false;
        } else if (!(std::fabs(fp.targetFov - s.fov) <= 0.5f)) {
            WellBufferMe(fp.targetFov, s.fov, fp.fovSpeed, 0.5f, 0.25f, false, step);
        } else {
            smooth = false;
        }
        if (!smooth) {
            fp.fovSpeed = 0.0f;
        }
        if (s.fov > kSniperMaxFov) {
            s.fov = kSniperMaxFov;
        }
        if (fp.targetFov > kSniperMaxFov) {
            fp.targetFov = kSniperMaxFov;
        } else {
            const float least = in.mode == cam_mode::Camera ? 3.0f : 15.0f;
            if (s.fov < least) {
                s.fov = least;
            }
            if (fp.targetFov < least) {
                fp.targetFov = least;
            }
        }
        // TheCamera +0x84..+0xA0 (0xB6F0AC..0xB6F0C8, the scope's colour and alpha) are written here;
        // nothing of the port reads them.
    } else {
        s.fov = kSniperMaxFov;
    }
    // 0x510AB6: looking around.
    float dBeta, dAlpha;
    if (in.mouseX == 0.0f && in.mouseY == 0.0f) {
        const float x = static_cast<float>(-static_cast<std::int32_t>(in.lookAroundLeftRight));
        const float y = static_cast<float>(static_cast<std::int32_t>(in.lookAroundUpDown));
        const float signX = x < 0.0f ? -1.0f : 1.0f;
        const float signY = y < 0.0f ? -1.0f : 1.0f;
        const float f = s.fov * Bits(0x3C4CCCCD); // 0.0125
        dBeta = x * x * Bits(0x38D1B717) * (f * Bits(0x3D6A0EA1)) * step * signX;          // 0.0571429
        dAlpha = y * y * Bits(0x383A69DC) * (f * Bits(0x3D924925)) * step * signY;         // 4.44e-5, 0.0714286
        const float base = (std::fabs(x) < 2.0f && std::fabs(y) < 2.0f) ? 0.5f : 0.8f;    // 0x8CCC94, 0x8CCC98
        const float p = ToFloat(Pow(base, step));
        const float q = 1.0f - p;
        s.betaSpeed = q * dBeta + p * s.betaSpeed;
        s.alphaSpeed = p * s.alphaSpeed + q * dAlpha;
        dBeta = s.betaSpeed;
        dAlpha = s.alphaSpeed;
    } else {
        float x = in.mouseX * -3.0f;
        const float y3 = in.mouseY * 3.0f;
        float y = y3;
        if (in.padDisabled || !(step > 0.0f)) {
            x = 0.0f;
            y = 0.0f;
        }
        const float f = s.fov * Bits(0x3C4CCCCD);
        dBeta = f * in.mouseAccelHorizontal * x;
        dAlpha = f * in.mouseAccelVertical * y;
        s.alphaSpeed = 0.0f;
        s.betaSpeed = 0.0f;
    }
    s.beta = dBeta + s.beta;
    s.alpha = dAlpha + s.alpha;
    ClipBeta(s.beta);
    // 0x510D83: the bump after a hit (m_nCamBumpedTime > 0) needs CCam::Bump, which is not
    // ported; the field stays 0 and the exe skips the block then too.
    // 0x511560, the ped not attached: pitch limits, the head, back from the face.
    if (s.alpha > kMaxPitch) {
        s.alpha = kMaxPitch;
    } else if (s.alpha < kMinPitchM16) {
        s.alpha = kMinPitchM16;
    }
    s.source = ped.head;
    s.source.z = s.source.z + 0.1f;
    if (ped.ducking) {
        s.source.x = s.source.x - 0.5f * ped.forward.x;
        s.source.y = s.source.y - 0.5f * ped.forward.y;
        s.source.x = s.source.x - Bits(0x3E3851EC) * ped.right.x; // 0.18
        s.source.y = s.source.y - Bits(0x3E3851EC) * ped.right.y;
    } else {
        s.source.x = s.source.x - Bits(0x3E99999A) * ped.forward.x; // 0.3
        s.source.y = s.source.y - Bits(0x3E99999A) * ped.forward.y;
    }
    if (-kClampPitch > s.alpha) {
        s.alpha = -kClampPitch;
    } else if (s.alpha > kClampPitch) {
        s.alpha = kClampPitch;
    }
    s.front = FrontOf(s.alpha, s.beta);
    const Vector3 ahead{s.front.x * 3.0f + s.source.x, s.front.y * 3.0f + s.source.y, s.front.z * 3.0f + s.source.z};
    s.source = {s.front.x * 0.4f + s.source.x, s.front.y * 0.4f + s.source.y, s.front.z * 0.4f + s.source.z};
    bool nearClipDone = false;
    if (s.collisionChecksOn) {
        // Three lines back to the source: ahead, and 35 degrees to each side 20 degrees down.
        const auto side = [&](float sign) {
            const float b = sign > 0.0f ? s.beta + Bits(0x3F1C61AA) : s.beta - Bits(0x3F1C61AA); // 0.6108652
            const float a = s.alpha - Bits(0x3EB2B8C3);                                          // 0.3490659
            const double ca = std::cos(static_cast<double>(a));
            const float x = ToFloat(std::cos(static_cast<double>(b)) * ca);
            const float y = ToFloat(std::sin(static_cast<double>(b)) * ca);
            const double sz = std::sin(static_cast<double>(a));
            return Vector3{x * 3.0f + s.source.x, y * 3.0f + s.source.y, ToFloat(sz * 3.0) + s.source.z};
        };
        if (!world.LineOfSightClear(ahead, s.source) || !world.LineOfSightClear(side(1.0f), s.source) ||
            !world.LineOfSightClear(side(-1.0f), s.source)) {
            out.nearClipSet = true;
            out.nearClip = Bits(0x3E99999A);
            fp.lineBlocked = true;
            nearClipDone = true;
        } else {
            fp.lineBlocked = false;
        }
    } else if (fp.lineBlocked) {
        nearClipDone = true;
    }
    if (!nearClipDone && in.mode == cam_mode::Camera) {
        const float least = 15.0f < s.fov ? 15.0f : s.fov;
        out.nearClipSet = true;
        out.nearClip = ((15.0f - least) * Bits(0x3E19999A) + 1.0f) * Bits(0x3E99999A);
    }
    s.source = {s.source.x - s.front.x * 0.4f, s.source.y - s.front.y * 0.4f, s.source.z - s.front.z * 0.4f};
    GetVectorsReadyForRW(s.front, s.up);
    out.heading = ToFloat(Atan2(-s.front.x, s.front.y));
    out.source = s.source;
    out.front = s.front;
    out.up = s.up;
    out.fov = s.fov;
    return out;
}

FirstPersonOutputs ProcessRocket(FollowCameraState& s, FirstPersonState& fp, const FirstPersonPed& ped,
                                 const FirstPersonInputs& in, bool heatSeeking) {
    FirstPersonOutputs out;
    s.fov = 70.0f;
    if (s.resetStatics) {
        if (!KeepsAngles(ped, in)) {
            s.alpha = 0.0f;
            s.beta = ped.currentRotation - kHalfPi;
        }
        fp.initialPlayerOrientation = s.beta;
        s.resetStatics = false;
        s.collisionChecksOn = true;
    }
    s.source = ped.head;
    s.source.z = s.source.z + 0.1f;
    const float step = in.timeStep;
    float dBeta, dAlpha;
    if (in.mouseX == 0.0f && in.mouseY == 0.0f) {
        const float x = static_cast<float>(-static_cast<std::int32_t>(in.lookAroundLeftRight));
        const float y = static_cast<float>(static_cast<std::int32_t>(in.lookAroundUpDown));
        const float signX = x < 0.0f ? -1.0f : 1.0f;
        const float signY = y < 0.0f ? -1.0f : 1.0f;
        const float f = s.fov * Bits(0x3C4CCCCD);
        dBeta = x * x * Bits(0x38D1B717) * (f * Bits(0x3D6A0EA1)) * step * signX;
        dAlpha = y * y * Bits(0x383A69DC) * (f * Bits(0x3D924925)) * step * signY;
    } else {
        const float x = in.mouseX * -3.0f;
        const float y = in.mouseY * 4.0f;
        const float f = s.fov * Bits(0x3C4CCCCD);
        dBeta = f * in.mouseAccelHorizontal * x;
        dAlpha = f * in.mouseAccelVertical * y;
    }
    s.beta = dBeta + s.beta;
    s.alpha = dAlpha + s.alpha;
    ClipBeta(s.beta);
    if (s.alpha > kMaxPitch) {
        s.alpha = kMaxPitch;
    } else if (s.alpha < kMinPitchRocket) {
        s.alpha = kMinPitchRocket;
    }
    s.front = FrontOf(s.alpha, s.beta);
    GetVectorsReadyForRW(s.front, s.up);
    out.heading = ToFloat(GetATanOfXYWide(s.front.x, s.front.y) - static_cast<double>(kHalfPi));
    if (heatSeeking) {
        out.notPorted = true; // PickTargetForHeatSeekingMissile and the lock-on (0x511EC8) are not ported
    }
    out.nearClipSet = true;
    out.nearClip = Bits(0x3E19999A); // 0.15 (0x8CCC9C)
    out.source = s.source;
    out.front = s.front;
    out.up = s.up;
    out.fov = s.fov;
    return out;
}

} // namespace sa

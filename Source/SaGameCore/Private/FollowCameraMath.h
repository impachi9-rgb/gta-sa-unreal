#pragma once

#include "PlayerControl.h"
#include "TimeCycle.h"

#include <bit>
#include <cmath>
#include <cstdint>

// Shared constants and x87-shaped helpers of the follow camera port. Float operations round
// like x87 with the precision control at 24 bits; fsin/fcos/fpatan/pow results are not
// rounded by the precision control, so they stay double until the next operation.
namespace sa::follow_camera {

constexpr float Bits(std::uint32_t value) { return std::bit_cast<float>(value); }

constexpr float kPi = Bits(0x40490FDB);       // 0x858CB8
constexpr float kTwoPi = Bits(0x40C90FDB);    // 0x858CBC
constexpr float kHalfPi = Bits(0x3FC90FDB);   // 0x858FE4, 0x8CCE90

// The two camera settings blocks at 0x8CC548 (outdoors) and 0x8CC584 (CGame::currArea != 0).
struct PedCameraSettings {
    float targetZOffset;      // +0x00 added to the player position
    float distanceOffset;     // +0x04 added to m_fPedZoomSmoothed
    float heightOffset;       // +0x08 pitch offset base (radians)
    float minLagDistance;     // +0x0C
    float minHistoryDistance; // +0x10
    float alphaBlend;         // +0x14 pow(x, step) for the automatic pitch
    float alphaStep;          // +0x18 per step limit of the automatic pitch
    float unused1C;           // +0x1C
    float betaBlend;          // +0x20 pow(x, step) for the yaw and pitch speeds
    float betaSpeedLimit;     // +0x24
    float rotateRate;         // +0x28 per step rate of turning behind a moving player
    float rotateLimit;        // +0x2C per step limit of that turn
    float unused30;           // +0x30
    float alphaMax;           // +0x34 highest pitch (looking down)
    float alphaMin;           // +0x38 lowest pitch is -alphaMin
};
inline constexpr PedCameraSettings kPedCameraSettings[2] = {
    {Bits(0x3F19999A), Bits(0x40000000), Bits(0x3E19999A), Bits(0x40000000), Bits(0x40800000),
     Bits(0x3F4CCCCD), Bits(0x3DCCCCCD), Bits(0x3F000000), Bits(0x3F4CCCCD), Bits(0x3DCCCCCD),
     Bits(0x3DCCCCCD), Bits(0x3CA3D70A), Bits(0x3F800000), Bits(0x3F490FDB), Bits(0x3FBDE44F)},
    {Bits(0x3F19999A), Bits(0x40000000), Bits(0x3E19999A), Bits(0x40000000), Bits(0x40400000),
     Bits(0x3F666666), Bits(0x3DCCCCCD), Bits(0x3F800000), Bits(0x3F4CCCCD), Bits(0x3DCCCCCD),
     Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3F800000), Bits(0x3F490FDB), Bits(0x3F490FDB)},
};

// The camera collision variables at 0x8CC8E0, 28 rows of six floats; SetColVarsPed picks
// 3 + zoom outdoors and 6 + zoom indoors, SetColVarsVehicle (0x50CCA0) 9/12/15/18/21/24 + the
// car zoom by camera type.
struct CamColVars {
    float radiusScale;   // [0] radius = distance * [0] * 0.2939
    float radiusMax;     // [1]
    float minDistance;   // [2] minimum free fraction for gCurCamColVars above 9
    float nearClipBelow; // [3] set the near clip when the free fraction is at most this
    float nearClip;      // [4]
    float recoverRate;   // [5] per step rate gCurDistForCam returns to 1
};
inline constexpr CamColVars kCamColVars[28] = {
    {Bits(0x3F800000), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3F400000), Bits(0x3D23D70A), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3F000000), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3D4CCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3F000000), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3D4CCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3E4CCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3D8F5C29), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3D4CCCCD), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3CA3D70A), Bits(0x3E99999A), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x40400000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3E800000), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
    {Bits(0x3F266666), Bits(0x3F266666), Bits(0x3DCCCCCD), Bits(0x3DCCCCCD), Bits(0x3D4CCCCD), Bits(0x3DCCCCCD)},
};

// The float result of one x87 operation on a value that is still unrounded (double here).
inline float ToFloat(double value) { return static_cast<float>(value); }

// fpatan: atan2(y, x) without precision-control rounding.
inline double Atan2(float y, float x) { return std::atan2(static_cast<double>(y), static_cast<double>(x)); }

// The CRT asin at 0x821E70: fpatan(x, sqrt((1 + x) * (1 - x))) with the caller's precision
// control kept (24 bits), so the sum, difference, product and root are float operations.
inline double Asin(float x) {
    const float sum = 1.f + x;
    const float difference = 1.f - x;
    const float root = std::sqrt(sum * difference);
    return std::atan2(static_cast<double>(x), static_cast<double>(root));
}

// The CRT pow at 0x822130 (SSE2 path on SSE2 machines).
inline double Pow(float base, float exponent) {
    return std::pow(static_cast<double>(base), static_cast<double>(exponent));
}

// CVector::Normalise (0x59C910): x is set to 1 when the squared length is not positive.
inline void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared <= 0.f)) {
        const float reciprocal = 1.f / std::sqrt(squared);
        v = {reciprocal * v.x, reciprocal * v.y, reciprocal * v.z};
    } else {
        v.x = 1.f;
    }
}

// CVector::Magnitude (0x4082C0).
inline float Magnitude(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// CrossProduct (0x59C730).
inline Vector3 Cross(const Vector3& a, const Vector3& b) {
    return {b.z * a.y - a.z * b.y, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y};
}

// CPad::AimWeaponLeftRight / AimWeaponUpDown (0x541040, 0x5410C0) with a ped.
inline std::int16_t AimStick(const PadInput& pad, bool useMouse3rdPerson, bool eitherStick, std::int16_t left,
                             std::int16_t right) {
    if (pad.disablePlayerControls != 0) {
        return 0;
    }
    if (!useMouse3rdPerson && eitherStick) {
        const float l = std::fabs(static_cast<float>(left));
        const float r = std::fabs(static_cast<float>(right));
        if (r < l) {
            return left;
        }
    }
    return right;
}

}

#include "PedShadows.h"

#include <bit>
#include <cmath>

namespace sa::shadows {
namespace {

constexpr float kHalf = 0.5f;                  // 0x858B8C
constexpr float kMaxDistance = 15.0f;          // 0x8D5240 (MAX_DISTANCE_PED_SHADOWS)
constexpr float kMaxDistanceSq = 225.0f;       // 0xC4B6B0, 0x8D5240 squared at start-up (0x854A60)
constexpr float kRealTimeDisplacement = 2.5f;  // 0x858FA0
constexpr float kRealTimeQuadScale = 1.5f;     // 0x858CE8
constexpr float kFadeHundredth = std::bit_cast<float>(0x3C23D70Au);  // 0.01, 0x858C58
constexpr float kDegreesPerRadian = std::bit_cast<float>(0x42652EE0u);  // 0x859878
constexpr float kRadiansPerDegree = std::bit_cast<float>(0x3C8EFA35u);  // 0x8595EC
constexpr float kSpineDrop = std::bit_cast<float>(0x3E4CCCCDu);      // 0.2, 0x858CC4
constexpr float kRealTimeZDistance = 4.0f;
constexpr float kRealTimeScale = 1.0f;

// _ftol: truncation towards zero of the x87 value, here always in the int16 range.
std::int16_t TruncateShort(float value) {
    return static_cast<std::int16_t>(static_cast<std::int32_t>(value));
}

// The strength a shadow keeps at a ground distance from the camera: full nearer than half
// the maximum, then falling linearly to none at the maximum (0x707BEB, 0x707D74).
std::int16_t FadedStrength(float distanceSq, std::int16_t strength) {
    const float distance = std::sqrt(distanceSq);
    const float near = kMaxDistance * kHalf;
    if (distance < near) {
        return strength;
    }
    const float t = (distance - near) / near;
    return TruncateShort((1.0f - t) * static_cast<float>(strength));
}

// The ground distance squared as the executable sums it: (y - cy)^2 + (x - cx)^2.
float GroundDistanceSq(const Vector3& p, const Vector3& camera) {
    const float dy = p.y - camera.y;
    const float dx = p.x - camera.x;
    return dy * dy + dx * dx;
}

// The matrix _rwMatrixRotate (0x7F1D00) builds for a unit axis, the cosine complement and sine
// as floats; flags and position are not needed here.
struct RwRows {
    Vector3 right, up, at;
};
RwRows RotationRows(const Vector3& n, float c1, float s) {
    const float local84 = 1.0f - n.z * n.z;
    const float local8c = (1.0f - n.x * n.x) * c1;
    const float local90 = n.y * n.x;
    const float local98 = n.y * n.z * c1;
    const float zxc = n.z * n.x * c1;
    const float localA4 = s * n.x;
    const float localA0 = n.y * s;
    RwRows m;
    m.right = {1.0f - local8c, n.z * s + local90 * c1, zxc - localA0};
    m.up = {local90 * c1 - n.z * s, 1.0f - (1.0f - n.y * n.y) * c1, localA4 + local98};
    m.at = {localA0 + zxc, local98 - localA4, 1.0f - local84 * c1};
    return m;
}

// RwMatrixRotate (0x7F1FD0): degrees to radians in single precision; the axis scaled by RW's
// table reciprocal square root of its length squared, exactly 1 for the unit axes used here;
// fsin, and the cosine complement rounded once.
RwRows Rotation(const Vector3& axis, float degrees) {
    const float radians = degrees * kRadiansPerDegree;
    const double angle = static_cast<double>(radians);
    const float s = static_cast<float>(std::sin(angle));
    const float c1 = static_cast<float>(1.0 - std::cos(angle));
    return RotationRows(axis, c1, s);
}

// CVector::Normalise (0x59C910).
Vector3 Normalise(Vector3 v) {
    const float lengthSq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (lengthSq <= 0.0f) {
        v.x = 1.0f;
        return v;
    }
    const float inverse = 1.0f / std::sqrt(lengthSq);
    return {inverse * v.x, inverse * v.y, inverse * v.z};
}

bool RealTimeBike(std::int32_t subType) {
    // VEHICLE_TYPE_BMX, VEHICLE_TYPE_BIKE, VEHICLE_TYPE_QUAD (0x5E681B).
    return subType == 10 || subType == 9 || subType == 2;
}

}  // namespace

PedShadowValues CalcPedShadowValues(const Vector3& sun) {
    // 0x7076C0: the x87 stack keeps -x and -y; one reciprocal of the ground length scales the
    // front by (length + 1) / length and the side by 1 / length; all six halve at the end.
    const float nx = -sun.x;
    const float ny = -sun.y;
    const float length = std::sqrt(nx * nx + ny * ny);
    const float inverse = 1.0f / length;
    const float k = (length + 1.0f) * inverse;
    PedShadowValues v;
    v.frontX = k * nx;
    v.frontY = k * ny;
    v.sideX = -(sun.y * inverse);
    v.sideY = inverse * sun.x;
    v.displacementX = nx;
    v.displacementY = ny;
    v.frontX = v.frontX * kHalf;
    v.frontY = v.frontY * kHalf;
    v.sideX = v.sideX * kHalf;
    v.sideY = v.sideY * kHalf;
    v.displacementX = v.displacementX * kHalf;
    v.displacementY = v.displacementY * kHalf;
    return v;
}

std::optional<StoredShadow> StoreShadowForPedObject(const PedObjectShadowInputs& in) {
    const float distanceSq = GroundDistanceSq(in.rootBone, in.camera);
    if (!(distanceSq < kMaxDistanceSq)) {
        return std::nullopt;
    }
    if (!in.isPlayer && !in.sphereVisible) {
        return std::nullopt;
    }
    const std::int16_t strength = FadedStrength(distanceSq, in.shadowStrength);
    // The intensity and the colour bytes are the same strength (0x707C62).
    const auto byte = static_cast<std::uint8_t>(strength);
    StoredShadow s;
    s.type = kShadowDefault;
    s.position = {in.rootBone.x + in.values.displacementX, in.rootBone.y + in.values.displacementY, in.rootBone.z};
    s.frontX = in.values.frontX;
    s.frontY = in.values.frontY;
    s.sideX = in.values.sideX;
    s.sideY = in.values.sideY;
    s.intensity = strength;
    s.red = s.green = s.blue = byte;
    s.zDistance = kRealTimeZDistance;
    s.drawOnWater = false;
    s.scale = kRealTimeScale;
    s.drawOnBuildings = in.isPlayer;
    return s;
}

ShadowLightFrame RealTimeShadowLight(const Vector3& vectorToSun) {
    // 0x707E11: the x87 angles from the negated vector, in degrees in single precision; the
    // second angle (about the light's own x) is computed but SetLightProperties ignores it.
    const double ax = -static_cast<double>(vectorToSun.x);
    const double ay = -static_cast<double>(vectorToSun.y);
    const float yaw = static_cast<float>(std::atan2(ax, ay) * static_cast<double>(kDegreesPerRadian));
    // rwCOMBINEREPLACE about (0, 1, 0), then rwCOMBINEPOSTCONCAT about (1, 0, 0) by -90.
    const RwRows m = Rotation({0.0f, 1.0f, 0.0f}, yaw);
    const RwRows r = Rotation({1.0f, 0.0f, 0.0f}, -90.0f);
    // _rwMatrixMultiply (0x7F12F0) of m by r, each row in the executable's order of products.
    ShadowLightFrame f;
    f.right = {m.right.x * r.right.x + m.right.z * r.at.x + r.up.x * m.right.y,
               r.up.y * m.right.y + r.right.y * m.right.x + r.at.y * m.right.z,
               r.up.z * m.right.y + r.right.z * m.right.x + r.at.z * m.right.z};
    f.up = {m.up.z * r.at.x + m.up.x * r.right.x + m.up.y * r.up.x,
            m.up.x * r.right.y + m.up.z * r.at.y + m.up.y * r.up.y,
            m.up.x * r.right.z + m.up.z * r.at.z + m.up.y * r.up.z};
    f.at = {m.at.y * r.up.x + m.at.z * r.at.x + m.at.x * r.right.x,
            r.at.y * m.at.z + r.up.y * m.at.y + m.at.x * r.right.y,
            r.at.z * m.at.z + r.up.z * m.at.y + m.at.x * r.right.z};
    return f;
}

std::optional<StoredShadow> StoreRealTimeShadow(const RealTimeShadowInputs& in, ShadowLightFrame* light) {
    const float distanceSq = GroundDistanceSq(in.position, in.camera);
    if (light) {
        *light = RealTimeShadowLight(in.vectorToSun);
    }
    if (!(distanceSq < kMaxDistanceSq)) {
        return std::nullopt;
    }
    if (!in.isPlayer && !in.sphereVisible) {
        return std::nullopt;
    }
    const std::int16_t strength = FadedStrength(distanceSq, in.shadowStrength);
    // 0x707DBA: m_nIntensity * 0.01 * strength.
    const float faded = static_cast<float>(in.fade) * kFadeHundredth * static_cast<float>(strength);
    const std::int16_t intensity = TruncateShort(faded);
    const ShadowLightFrame frame = light ? *light : RealTimeShadowLight(in.vectorToSun);
    const PedShadowValues v = CalcPedShadowValues(Normalise(frame.at));
    const auto byte = static_cast<std::uint8_t>(intensity);
    StoredShadow s;
    s.type = kShadowInvColour;
    s.realTime = true;
    s.position = {in.position.x - v.displacementX * kRealTimeDisplacement,
                  in.position.y - v.displacementY * kRealTimeDisplacement, in.position.z};
    s.frontX = v.frontX * kRealTimeQuadScale;
    s.frontY = v.frontY * kRealTimeQuadScale;
    s.sideX = v.sideX * kRealTimeQuadScale;
    s.sideY = v.sideY * kRealTimeQuadScale;
    s.intensity = intensity;
    s.red = s.green = s.blue = byte;
    s.zDistance = kRealTimeZDistance;
    s.drawOnWater = false;
    s.scale = kRealTimeScale;
    s.drawOnBuildings = false;
    return s;
}

bool PedVehicleAllowsShadow(const PedPreRenderInputs& in) {
    bool shadow = true;
    if (in.inVehicle) {
        shadow = in.vehicle && RealTimeBike(in.vehicleSubType);
    }
    if (in.enteringCarAsDriver) {
        shadow = in.enterTargetCar && RealTimeBike(in.enterTargetSubType);
    }
    return shadow;
}

PedPreRenderShadow PedPreRenderShadowRequest(const PedPreRenderInputs& in) {
    PedPreRenderShadow out;
    if (!in.visible || in.shadowStrength == 0) {
        return out;
    }
    const bool realTimeQuality = in.fxQuality == 3 || (in.fxQuality == 2 && in.isPlayer1);
    if (!realTimeQuality) {
        // 0x5E68B7 straight from 0x5E6789.
        out.blob = !in.inVehicle || in.leavingCar;
        return out;
    }
    // 0x5E67DE: farther than the maximum (or NaN), no shadow of either kind.
    if (!(GroundDistanceSq(in.rootBone, in.camera) <= kMaxDistanceSq)) {
        return out;
    }
    if (in.submerged) {
        return out;
    }
    bool shadow = PedVehicleAllowsShadow(in);
    // 0x5E6864: a dead ped, or one whose spine is more than 0.2 below its position, has a
    // shadow only while ducking. gta-reversed tests IsAlive() together with the height; the
    // executable sends a dead ped to the ducking test.
    if (!in.alive || in.positionZ - kSpineDrop > in.spine1Z) {
        shadow = in.ducking;
    }
    if (!shadow) {
        return out;
    }
    out.realTimeRequested = true;
    out.blobUnlessRealTime = !in.inVehicle || in.leavingCar;
    return out;
}

int RealTimeShadowManager::SlotOf(std::int32_t owner) const {
    for (int i = 0; i < kShadows; ++i) {
        if (slots_[static_cast<std::size_t>(i)].owner == owner && owner >= 0) {
            return i;
        }
    }
    return -1;
}

void RealTimeShadowManager::DoShadowThisFrame(std::int32_t owner, bool isPed, bool isPlayer1,
                                              std::int32_t fxQuality, bool focusPlayerDrivingFast) {
    const bool player = isPed && isPlayer1;
    if (fxQuality != 3 && (fxQuality != 2 || !player)) {
        return;
    }
    if (const int held = SlotOf(owner); held >= 0) {
        slots_[static_cast<std::size_t>(held)].renderedThisFrame = true;
        return;
    }
    // GetRealTimeShadow (0x706970).
    if (!player && focusPlayerDrivingFast) {
        return;
    }
    int chosen = -1;
    if (player) {
        chosen = 0;
    } else {
        // The last free slot of 1..15 wins.
        for (int i = 1; i < kShadows; ++i) {
            if (slots_[static_cast<std::size_t>(i)].owner < 0) {
                chosen = i;
            }
        }
    }
    if (chosen < 0) {
        return;
    }
    Slot& slot = slots_[static_cast<std::size_t>(chosen)];
    slot.owner = owner;
    slot.renderedThisFrame = true;
    slot.intensity = 0;
}

bool RealTimeShadowManager::DrivingFast(const Vector3& moveSpeed) {
    const float speedSq = moveSpeed.x * moveSpeed.x + moveSpeed.y * moveSpeed.y + moveSpeed.z * moveSpeed.z;
    return speedSq > std::bit_cast<float>(0x3DB851ECu);  // 0.09, 0x85B324
}

void RealTimeShadowManager::ReturnRealTimeShadow(std::int32_t owner) {
    if (const int held = SlotOf(owner); held >= 0) {
        slots_[static_cast<std::size_t>(held)].owner = -1;
    }
}

void RealTimeShadowManager::StepFade(Slot& slot) {
    // 0x706AE0: the byte read signed, 3 a frame, clamped to 0..100.
    std::int32_t value = slot.intensity;
    if (slot.renderedThisFrame) {
        value += 3;
        if (value > 99) {
            value = 100;
        }
    } else {
        value -= 3;
        if (value < 1) {
            value = 0;
        }
    }
    slot.intensity = static_cast<std::int8_t>(value);
}

}

#include "VehicleLights.h"

#include <bit>
#include <cmath>

namespace sa::coronas {
namespace {

constexpr std::int32_t kModelTram = 449;
constexpr std::int32_t kModelStallion = 439;
constexpr std::int32_t kModelSabre = 475;
constexpr std::int32_t kModelZr350 = 477;
constexpr std::int32_t kModelForklift = 530;
constexpr float kOneOver150 = std::bit_cast<float>(0x3BDA740Eu); // 0x862D6C

std::int32_t Ftol(float value) {
    return static_cast<std::int32_t>(value);
}

// CVector::NormaliseAndMag (0x59C970): (x^2 + y^2) + z^2; the length returned is 1 / (1 / sqrt).
float NormaliseAndMag(Vector3& v) {
    const float dot = v.x * v.x + v.y * v.y + v.z * v.z;
    if (0.0f < dot) {
        const float recip = 1.0f / std::sqrt(dot);
        v = {recip * v.x, recip * v.y, recip * v.z};
        return 1.0f / recip;
    }
    v.x = 1.0f;
    return 1.0f;
}

// CVector::Normalise (0x59C910).
Vector3 Normalise(Vector3 v) {
    const float dot = v.x * v.x + v.y * v.y + v.z * v.z;
    if (dot <= 0.0f) {
        v.x = 1.0f;
        return v;
    }
    const float recip = 1.0f / std::sqrt(dot);
    return {recip * v.x, recip * v.y, recip * v.z};
}

bool FullSizeTrain(const VehicleLightsState& v) {
    return v.isTrain && v.modelIndex != kModelTram;
}

bool AlarmActive(const VehicleLightsState& v) {
    // 0x4F4CE0.
    return v.alarmState != 0 && v.alarmState != 0xFFFF && v.status != 5;
}

}

bool GetVehicleLightsStatus(const VehicleLightsState& v, const VehicleLightsInputs& in) {
    const std::uint8_t hours = in.clockHours;
    const std::uint8_t minutes = in.clockMinutes;
    const std::uint32_t late = v.randomSeed & 0x3F;
    const float threshold = static_cast<float>(v.randomSeed) * std::bit_cast<float>(0x37A7C5ACu); // 0x871E78
    bool on = 20 < hours || (19 < hours && late < minutes) || hours < 6 || (hours < 7 && minutes < late) ||
        threshold < in.foggyness || threshold < in.wetRoads;
    if (v.contactSurfaceBrightness < 0.05f && in.camNoRain) {
        on = true; // a dark surface under the car: a tunnel
    } else if (!on) {
        return false;
    }
    if (v.hasDriver && 7 <= v.driverPedType && v.driverPedType <= 16 && (v.driverRandomSeed & 1) &&
        in.currentZoneIsGangArea) {
        return false;
    }
    return on;
}

bool DoHeadLightEffect(CoronaSink& coronas, const VehicleLightsState& v, const VehicleLightsInputs& in,
    std::int32_t lightId, bool isRight, bool disabled, std::int32_t entity, std::uint32_t idBase, bool sizeAngleFirst) {
    const Vector3& dummy = v.dummies[lightId == 0 ? 0 : 2];
    if (lightId == 1 && dummy.x == 0.0f && dummy.y == 0.0f && dummy.z == 0.0f) {
        return false;
    }
    // 0x6E0AF0: the model-space dummy moves 5 cm along the vehicle's world forward axis.
    Vector3 local{v.matrix.forward.x * 0.05f + dummy.x, v.matrix.forward.y * 0.05f + dummy.y,
        v.matrix.forward.z * 0.05f + dummy.z};
    if (!isRight) {
        local.x = local.x - (dummy.x + dummy.x);
    }
    const Vector3 world = TransformPoint(v.matrix, local);
    Vector3 toCamera{in.cameraPosition.x - world.x, in.cameraPosition.y - world.y, in.cameraPosition.z - world.z};
    const float distance = NormaliseAndMag(toCamera);
    const Vector3& f = v.matrix.forward;
    float angle = toCamera.z * f.z + toCamera.y * f.y + toCamera.x * f.x;
    if (disabled) {
        return false;
    }
    if (!(0.0f < angle) || (in.firstPersonCamera && in.isPlayerVehicle)) {
        return true;
    }
    angle = std::sqrt(angle);
    const bool train = FullSizeTrain(v);
    const float range = in.lodDistMultiplier * 150.0f;
    const std::uint32_t pair = static_cast<std::uint32_t>(lightId) * 2 + (isRight ? 1u : 0u);
    if ((train ? 0.85f : 0.9f) < angle && distance < 40.0f) {
        CoronaRequest line;
        line.id = idBase + pair;
        line.attachTo = entity;
        if (v.halogenLights) {
            line.red = 150;
            line.green = 150;
            line.blue = 195;
        } else {
            line.red = 160;
            line.green = 160;
            line.blue = 140;
        }
        line.intensity = 255;
        line.position = local;
        line.size = train ? std::bit_cast<float>(0x3E99999Au) : std::bit_cast<float>(0x3D99999Au);
        line.range = range;
        line.texture = kHeadlightLine;
        line.normalAngle = angle;
        line.pullTowardsCamera = std::bit_cast<float>(0x3E99999Au);
        line.fadeSpeed = 15.0f;
        coronas.RegisterCorona(line);
    }
    float intensity = angle * 0.5f + std::bit_cast<float>(0x3E99999Au);
    float size = sizeAngleFirst ? (1.0f - distance * kOneOver150) * angle * std::bit_cast<float>(0x3ECCCCCDu)
                                : (1.0f - distance * kOneOver150) * std::bit_cast<float>(0x3ECCCCCDu) * angle;
    if (train) {
        intensity = intensity + intensity;
        if (1.0f < intensity) {
            intensity = 1.0f;
        }
        size = size * 4.0f;
    }
    CoronaRequest light;
    light.id = idBase + 4 + pair;
    light.attachTo = entity;
    std::uint8_t red, blue;
    if (v.halogenLights) {
        red = static_cast<std::uint8_t>(Ftol(190.0f * intensity));
        blue = static_cast<std::uint8_t>(Ftol(intensity * 255.0f));
    } else {
        red = static_cast<std::uint8_t>(Ftol(210.0f * intensity));
        blue = static_cast<std::uint8_t>(Ftol(intensity * 195.0f));
    }
    light.red = red;
    light.green = red;
    light.blue = blue;
    light.intensity = 128;
    light.position = local;
    light.size = size;
    light.range = range;
    light.texture = kHeadlight;
    light.reflectionType = 1;
    light.normalAngle = angle;
    light.pullTowardsCamera = 0.5f;
    light.fadeSpeed = 15.0f;
    coronas.RegisterCorona(light);
    return true;
}

bool DoTailLightEffect(CoronaSink& coronas, const VehicleLightsState& v, const VehicleLightsInputs& in,
    std::int32_t lightId, bool isRight, bool disabled, bool staticEmission, std::int32_t entity, std::uint32_t idBase) {
    if ((v.modelIndex == kModelStallion || v.modelIndex == kModelSabre) && v.rearBumperDamaged) {
        return false; // their tail lights are on the bumper
    }
    const Vector3& dummy = v.dummies[lightId == 0 ? 1 : 3];
    if (lightId == 1 && dummy.x == 0.0f && dummy.y == 0.0f && dummy.z == 0.0f) {
        return false;
    }
    Vector3 local = dummy;
    if (!isRight) {
        local.x = dummy.x - (dummy.x + dummy.x);
    }
    const Vector3 world = TransformPoint(v.matrix, local);
    Vector3 toCamera{in.cameraPosition.x - world.x, in.cameraPosition.y - world.y, in.cameraPosition.z - world.z};
    const float distance = NormaliseAndMag(toCamera);
    const Vector3& f = v.matrix.forward;
    // 0x6E18A3: ((-fz dz) + (-fy dy)) + (-fx dx).
    const float angle = -f.z * toCamera.z + -f.y * toCamera.y + -f.x * toCamera.x;
    if (disabled || !(0.0f < angle) || (in.firstPersonCamera && in.isPlayerVehicle)) {
        return false;
    }
    float intensity = angle * 0.5f + std::bit_cast<float>(0x3E4CCCCDu);
    float size = (1.0f - distance * kOneOver150) * std::bit_cast<float>(0x3E4CCCCDu) * angle;
    if (FullSizeTrain(v)) {
        intensity = intensity * 3.0f;
        if (1.0f < intensity) {
            intensity = 1.0f;
        }
        size = size * 4.0f;
    }
    std::uint8_t red = 0;
    bool lit = false;
    if (0.0f < v.brakePedal && !v.handbrakeOn && v.hasDriver) {
        red = static_cast<std::uint8_t>(Ftol(intensity * 128.0f));
        lit = true;
    } else if (staticEmission) {
        red = static_cast<std::uint8_t>(Ftol(intensity * 96.0f));
        lit = true;
    }
    CoronaRequest light;
    light.id = idBase + 8 + static_cast<std::uint32_t>(lightId) * 2 + (isRight ? 1u : 0u);
    light.attachTo = entity;
    light.red = red;
    light.intensity = 128;
    light.position = local;
    light.size = size;
    light.range = in.lodDistMultiplier * 150.0f;
    light.texture = kHeadlight;
    light.reflectionType = 1;
    light.normalAngle = std::sqrt(angle);
    light.pullTowardsCamera = 0.5f;
    light.fadeSpeed = 15.0f;
    coronas.RegisterCorona(light);
    return lit;
}

void DoVehicleLights(CoronaSink& coronas, VehicleLightsState& v, const VehicleLightsInputs& in, std::uint32_t flags,
    std::int32_t entity, std::uint32_t idBase, VehicleLightsEffects* effects) {
    if (in.forceLightsOff) {
        return;
    }
    const bool status = GetVehicleLightsStatus(v, in);
    if (status != v.lightsOn && v.status != 5) {
        if (v.status == 4 && !v.isTrain) {
            // 0x6E1AE0: an abandoned car keeps its lights on until the camera is 100 m away.
            if (v.lightsOn) {
                const Vector3& p = v.matrix.position;
                const float dx = std::fabs(in.cameraPosition.x - p.x);
                const float dy = std::fabs(in.cameraPosition.y - p.y);
                if (100.0f < dy + dx) {
                    v.lightsOn = false;
                }
            }
        } else {
            v.lightsOn = status;
        }
    }
    bool forceOn = false;
    bool forceOff = false;
    if (v.overrideLights != 0) {
        if (v.overrideLights == 1) {
            v.lightsOn = false;
        }
        if (v.overrideLights == 2) {
            forceOn = true;
        }
    }
    if (AlarmActive(v)) {
        forceOff = (in.timeInMs & 0x100) == 0;
        forceOn = !forceOff;
    }
    if (v.modelIndex == kModelZr350 && v.status != 5 && v.engineOn) {
        // 0x6E1C30: the ZR-350's pop-up lights turn up before they light.
        constexpr float kUp = std::bit_cast<float>(0x3F32B8C3u);
        if (v.lightsOn || forceOn || AlarmActive(v)) {
            float r = in.timeStep * std::bit_cast<float>(0x3C23D70Au) + v.popUpRotation;
            if (kUp < r) {
                r = kUp;
            }
            v.popUpRotation = r;
            if (r < kUp) {
                return;
            }
        } else if (0.0f < v.popUpRotation) {
            const float r = v.popUpRotation - in.timeStep * std::bit_cast<float>(0x3C23D70Au);
            v.popUpRotation = r < 0.0f ? 0.0f : r;
        }
    }
    v.renderLights &= 0xF0;
    const bool ignoreDamage = (flags & kVehicleLightsIgnoreDamage) != 0;
    const bool twin = (flags & kVehicleLightsTwin) != 0;
    const auto intact = [&](std::int32_t light) { return v.isAutomobile && v.lightStatus[static_cast<std::size_t>(light)] == 0; };
    bool okRightFront = ignoreDamage || intact(1);
    bool okLeftFront = twin && (ignoreDamage || intact(0));
    // 0x6E1D46: both rear lights read light 3.
    bool okRightRear = ignoreDamage || intact(3);
    bool okLeftRear = twin && (ignoreDamage || intact(3));
    if (flags & kVehicleLightsDisableFront) {
        okLeftFront = false;
        okRightFront = false;
    }
    if (flags & kVehicleLightsDisableRear) {
        okLeftRear = false;
        okRightRear = false;
    }
    if (!v.engineOn) {
        return;
    }
    const auto tail = [&](bool isRight, bool disabled, bool emission, std::uint8_t bit) {
        const bool lit = DoTailLightEffect(coronas, v, in, 0, isRight, disabled, emission, entity, idBase);
        v.renderLights = static_cast<std::uint8_t>(lit ? v.renderLights | bit : v.renderLights & ~bit);
        if (v.renderLights & bit) {
            DoTailLightEffect(coronas, v, in, 1, isRight, disabled, emission, entity, idBase);
        }
    };
    if (!v.lightsOn && !forceOn) {
        if (forceOff) {
            return;
        }
        // 0x6E1DE4: lights off, the tail lights only for the brakes.
        tail(true, !okRightRear, false, kRenderRightRear);
        if (twin) {
            tail(false, !okLeftRear, false, kRenderLeftRear);
        }
        return;
    }
    const bool rightHead = DoHeadLightEffect(coronas, v, in, 0, true, forceOff || !okRightFront, entity, idBase);
    v.renderLights = static_cast<std::uint8_t>(rightHead ? v.renderLights | kRenderRightFront : v.renderLights & ~kRenderRightFront);
    const bool leftHead = DoHeadLightEffect(coronas, v, in, 0, false, forceOff || !okLeftFront, entity, idBase);
    v.renderLights = static_cast<std::uint8_t>(leftHead ? v.renderLights | kRenderLeftFront : v.renderLights & ~kRenderLeftFront);
    if (v.renderLights & kRenderRightFront) {
        DoHeadLightEffect(coronas, v, in, 1, true, forceOff || !okRightFront, entity, idBase, true);
    }
    if (v.renderLights & kRenderLeftFront) {
        DoHeadLightEffect(coronas, v, in, 1, false, forceOff || !okLeftFront, entity, idBase, true);
    }
    tail(true, forceOff || !okRightRear, true, kRenderRightRear);
    if (twin) {
        tail(false, forceOff || !okLeftRear, true, kRenderLeftRear);
    }
    // 0x6E2711: the alarm's dark half ends here; trains skip the light pool.
    if (forceOff || !effects) {
        return;
    }
    if (!v.isTrain) {
        effects->reflection = true;
        effects->reflectionLeft = okLeftFront;
        effects->reflectionRight = okRightFront;
    }
    const Matrix& m = v.matrix;
    if (okRightFront || okLeftFront) {
        // 0x6E2753: the headlights light 20 m ahead; slower than 0.45 m per frame, with fog.
        const float vx = v.moveSpeed.x, vy = v.moveSpeed.y;
        VehiclePointLight light;
        light.position = m.position;
        light.direction = m.forward;
        light.radius = 20.0f;
        light.red = light.green = light.blue = 1.0f;
        light.fogType = (vx * vx + vy * vy) < std::bit_cast<float>(0x3E4F5C28u) ? 1 : 0;  // 0x871FDC: 0.2025
        effects->pointLights.push_back(light);
    }
    if ((okRightRear || okLeftRear) && 0.0f < v.brakePedal && !v.handbrakeOn && v.hasDriver) {
        // 0x6E2850: the brakes light 10 m behind, from 4 m back (0x858B90), colour 0x8D368C.
        const float bx = m.forward.x * 4.0f, by = m.forward.y * 4.0f, bz = m.forward.z * 4.0f;
        VehiclePointLight light;
        light.position = {m.position.x - bx, m.position.y - by, m.position.z - bz};
        light.direction = {-m.forward.x, -m.forward.y, -m.forward.z};
        light.radius = 10.0f;
        light.red = std::bit_cast<float>(0x3DCCCCCDu);
        light.green = light.blue = std::bit_cast<float>(0x3CA3D70Au);
        light.attached = true;
        effects->pointLights.push_back(light);
    }
}

bool DoHeadLightReflection(const VehicleLightsState& v, const Matrix& m, std::uint32_t flags, bool left, bool right,
                           CarLightShadow& out) {
    constexpr std::int32_t kCombine = 532;  // 0x214
    constexpr std::int32_t kQuad = 471;     // 0x1D7
    const Vector3& dummy = v.dummies[0];
    // The forward axis flattened onto the ground (0x6E1475 / 0x6E1645).
    const auto flatForward = [&](float& fx, float& fy) {
        const float fy0 = m.forward.y, fx0 = m.forward.x;
        float inv = fx0 * fx0 + fy0 * fy0;
        if (inv != 0.0f) {
            inv = 1.0f / std::sqrt(inv);
        }
        fx = fx0 * inv;
        fy = inv * fy0;
    };
    const auto single = [&](bool isRight) {
        // DoHeadLightReflectionSingle (0x6E1440): one 2.5 m wide pool ahead of the light.
        const float dx = isRight ? dummy.x : -dummy.x;
        float fx = 0.0f, fy = 0.0f;
        flatForward(fx, fy);
        const float rx0 = m.right.x, ry0 = m.right.y;
        float inv = rx0 * rx0 + ry0 * ry0;
        if (inv != 0.0f) {
            inv = 1.0f / std::sqrt(inv);
        }
        float size = std::fabs(dx) * 4.0f;
        if (v.isBike || v.modelIndex == kQuad) {
            size = 1.25f;  // 0x8595F0
        }
        const float length = size + size;
        const float ahead = 1.0f + length + dummy.y;
        out.twin = false;
        // 0x6E156E: the offset along the flattened axis is added to the position first.
        out.position = {rx0 * inv * dx + (fx * ahead + m.position.x), ry0 * inv * dx + (ahead * fy + m.position.y),
                        m.position.z + 2.0f};
        out.frontX = length * fx;
        out.frontY = fy * length;
        out.sideX = size * fy;
        out.sideY = -(size * fx);
    };
    const auto twin = [&]() {
        // DoHeadLightReflectionTwin (0x6E1600): one pool as wide as both lights, centred.
        float fx = 0.0f, fy = 0.0f;
        flatForward(fx, fy);
        const float size = dummy.x * 4.0f;
        const float length = size + size;
        const float ahead = length + 1.0f + dummy.y;
        out.twin = true;
        out.position = {fx * ahead + m.position.x, ahead * fy + m.position.y, m.position.z + 2.0f};
        out.frontX = length * fx;
        out.frontY = length * fy;
        out.sideX = size * fy;
        out.sideY = -(fx * size);
    };
    if ((flags & kVehicleLightsTwin) == 0) {
        if (v.modelIndex == kCombine) {
            twin();
            return true;
        }
        single(true);
        return true;
    }
    if (left) {
        if (!right) {
            single(false);
        } else {
            twin();
        }
        return true;
    }
    if (!right) {
        return false;
    }
    single(true);
    return true;
}

CarLightShadowKind StoreCarLightShadow(CarLightShadow& s, const CarLightShadowInputs& in) {
    const float dy = s.position.y - in.cameraPosition.y;
    const float dx = s.position.x - in.cameraPosition.x;
    const float distance2 = dx * dx + dy * dy;
    const bool any = in.cameraOverride;
    if (distance2 < 729.0f) {  // 0x872748
        if (!any && !(-s.behind < dy * in.cameraFrontY + dx * in.cameraFrontX)) {
            return CarLightShadowKind::None;
        }
    } else if (!any) {
        return CarLightShadowKind::None;
    }
    const float distance = std::sqrt(distance2);
    if (!(distance < 20.25f) && !any) {  // 0x872744
        // 0x70C5F3: 1 - (d - 18) / 9, truncated into each byte.
        const float k = 1.0f - (distance - 18.0f) * std::bit_cast<float>(0x3DE38E39u);
        s.red = static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(s.red) * k));
        s.green = static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(s.green) * k));
        s.blue = static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<float>(s.blue) * k));
    }
    const Vector3& v = in.moveSpeed;
    const float speed = std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
    if (speed * in.timeStep <= 0.4f && !in.isPlayerVehicle) {  // 0x858EE8
        return CarLightShadowKind::Static;
    }
    return CarLightShadowKind::Stored;
}

std::uint32_t AutomobileLightsFlags(std::int32_t modelIndex) {
    if (modelIndex == 441 || modelIndex == -2 || modelIndex == 432) {
        return 0xFFFFFFFFu;
    }
    if (modelIndex == 532 || modelIndex == 471) {
        return 0;
    }
    return 3;
}

HeadLightBeam DoHeadLightBeam(const VehicleLightsState& v, const Vector3& camera, std::int32_t lightId, bool isRight) {
    HeadLightBeam beam;
    const Vector3& dummy = v.dummies[lightId == 0 ? 0 : 2];
    if (lightId == 1 && dummy.x == 0.0f && dummy.y == 0.0f && dummy.z == 0.0f) {
        return beam;
    }
    const Matrix& m = v.matrix;
    Vector3 point = TransformPoint(m, dummy);
    if (!isRight) {
        const float twice = dummy.x + dummy.x;
        point = {point.x - twice * m.right.x, point.y - twice * m.right.y, point.z - twice * m.right.z};
    }
    Vector3 toCamera{camera.x - point.x, camera.y - point.y, camera.z - point.z};
    NormaliseAndMag(toCamera);
    // 0x6E0F3F: (x fz... ) as z, then y, then x.
    const float dot = toCamera.z * m.forward.z + toCamera.y * m.forward.y + toCamera.x * m.forward.x;
    const auto alpha = static_cast<std::uint8_t>(Ftol((1.0f - std::fabs(dot)) * 32.0f));
    const float tilt = v.modelIndex == kModelForklift ? 0.5f : std::bit_cast<float>(0x3E19999Au);
    const Vector3 normal = Normalise({m.forward.x - tilt * m.up.x, m.forward.y - tilt * m.up.y, m.forward.z - tilt * m.up.z});
    // CVector::CrossProduct(normal, toCamera).
    const Vector3 right = Normalise({normal.y * toCamera.z - normal.z * toCamera.y,
        normal.z * toCamera.x - normal.x * toCamera.z, normal.x * toCamera.y - normal.y * toCamera.x});
    const float back = std::bit_cast<float>(0x3DCCCCCDu);
    const Vector3 p{point.x - m.forward.x * back, point.y - m.forward.y * back, point.z - m.forward.z * back};
    const float near = 0.05f;
    beam.vertices[0] = {p.x - right.x * near, p.y - right.y * near, p.z - right.z * near};
    beam.vertices[1] = {right.x * near + p.x, right.y * near + p.y, right.z * near + p.z};
    const Vector3 far{normal.x * 3.0f, normal.y * 3.0f, normal.z * 3.0f};
    const Vector3 side{right.x * 0.5f, right.y * 0.5f, right.z * 0.5f};
    beam.vertices[2] = {(far.x + p.x) - side.x, (far.y + p.y) - side.y, (far.z + p.z) - side.z};
    beam.vertices[3] = {far.x + p.x + side.x, far.y + p.y + side.y, far.z + p.z + side.z};
    beam.vertices[4] = {normal.x * std::bit_cast<float>(0x3E4CCCCDu) + p.x, normal.y * std::bit_cast<float>(0x3E4CCCCDu) + p.y,
        normal.z * std::bit_cast<float>(0x3E4CCCCDu) + p.z};
    beam.alpha = {alpha, alpha, 0, 0, alpha};
    beam.drawn = true;
    return beam;
}

}

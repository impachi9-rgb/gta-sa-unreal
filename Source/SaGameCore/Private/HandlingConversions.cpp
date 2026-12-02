#include "HandlingData.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
constexpr float kAcceleration = F(0x39D1B717);
constexpr float kVelocity = F(0x3BB60B6A);
constexpr float kRadians = F(0x3C8EFA35);
constexpr float kDegrees = F(0x42652EE0);

float SubtractHundredth(float value) {
    // FSUB uses the binary64 constant at 0x85A308 even with x87 PC=24.
    // Integer rounding avoids replacing that operand with the different float 0.01.
    const auto raw = std::bit_cast<std::uint32_t>(value);
    const int exponent = static_cast<int>((raw >> 23) & 255)-127;
    if (exponent < -36) { return -F(0x3C23D70A); }
    if (exponent > 4) { return value - F(0x3C23D70A); }
    const auto scaled = std::uint64_t{(raw & 0x7FFFFF) | 0x800000} << (exponent+36);
    constexpr std::uint64_t kOperand = 0x147AE147AE147B;
    const bool negative = scaled < kOperand;
    const auto magnitude = negative ? kOperand-scaled : scaled-kOperand;
    if (!magnitude) { return 0.f; }
    const unsigned width = static_cast<unsigned>(std::bit_width(magnitude));
    unsigned shift = width > 24 ? width-24 : 0;
    auto mantissa = magnitude >> shift;
    if (shift) {
        const auto remainder = magnitude & ((std::uint64_t{1} << shift)-1);
        const auto half = std::uint64_t{1} << (shift-1);
        if (remainder > half || (remainder == half && (mantissa & 1))) { ++mantissa; }
    }
    if (mantissa == 0x1000000) { mantissa >>= 1; ++shift; }
    const auto resultExponent = static_cast<unsigned>(static_cast<int>(shift)+23-59+127);
    const auto result = (negative ? 0x80000000u : 0u) | (resultExponent << 23)
        | (static_cast<std::uint32_t>(mantissa) & 0x7FFFFF);
    return F(result);
}

}

bool Transmission::InitGearRatios() {
    // cTransmission::InitGearRatios, 0x6D0460; independently proven with exe-only generated inputs.
    if (!numberOfGears || numberOfGears >= gears.size()) { return false; }
    gears.fill({});
    const float inverse = 1.f / numberOfGears;
    const float half = (.5f * maxVelocity) * inverse;
    const float span = maxVelocity - half;
    for (unsigned i = 1; i <= numberOfGears; ++i) {
        auto& gear = gears[i];
        const float previous = gears[i-1].maxVelocity;
        gear.maxVelocity = ((static_cast<float>(i) * span) * inverse) + half;
        const float difference = gear.maxVelocity - previous;
        if (i == numberOfGears) { gear.changeUpVelocity = maxVelocity; }
        else {
            gears[i+1].changeDownVelocity = F(0x3ED70A3D) * difference + previous;
            gear.changeUpVelocity = F(0x3F2AACDA) * difference + previous;
        }
    }
    gears[0] = {maxReverseVelocity,-.01f,maxReverseVelocity};
    gears[1].changeDownVelocity = -.01f;
    return true;
}

bool HandlingDataMgr::ConvertDataToGameUnits(VehicleHandling& h) {
    auto& t = h.transmission;
    if (!(h.mass > 0.f) || !h.percentSubmerged || !t.numberOfGears || t.numberOfGears > 5
        || !std::isfinite(h.mass) || !std::isfinite(h.dragMultiplier)
        || !std::isfinite(t.maxVelocity) || !std::isfinite(t.engineAcceleration)
        || t.maxVelocity < 0.f || t.maxVelocity > 100000.f) { return false; }
    t.engineAcceleration *= kAcceleration;
    t.maxVelocity *= kVelocity;
    h.brakeDeceleration *= kAcceleration;
    h.massReciprocal = 1.f / h.mass;
    h.buoyancyConstant = (h.mass * .8f) / h.percentSubmerged;
    h.collisionDamageMultiplier = (h.massReciprocal * h.collisionDamageMultiplier) * 2000.f;
    const float requested = t.maxVelocity;
    const float accelerationLimit = t.engineAcceleration / 6.f;
    float speed = requested;
    while (speed > 0.f) {
        speed = SubtractHundredth(speed);
        float drag;
        if (h.dragMultiplier < .01f) {
            drag = -((1.f / ((speed*speed)*h.dragMultiplier + 1.f) - 1.f) * speed);
        } else { drag = (((h.dragMultiplier / 1000.f) * .5f) * speed) * speed; }
        if (accelerationLimit >= drag) { break; }
    }
    if (h.vehicleId == 38) {
        t.maxFlatVelocity = requested;
        t.maxReverseVelocity = -requested;
    } else if (h.HasHandlingFlag(0x1000000)) {
        t.maxFlatVelocity = requested * F(0x3F555555);
        t.maxReverseVelocity = std::min(t.maxFlatVelocity * -.25f,-.2f);
    } else {
        t.maxFlatVelocity = speed;
        t.maxVelocity = speed * 1.2f;
        t.maxReverseVelocity = h.vehicleId >= 162 && h.vehicleId <= 174
            ? -.05f : std::min(speed * -.3f,-.2f);
    }
    t.engineAcceleration *= t.driveType == '4' ? .25f : .5f;
    return t.InitGearRatios();
}

void HandlingDataMgr::ConvertDataToWorldUnits(VehicleHandling& h) {
    auto& t = h.transmission;
    t.maxVelocity /= kVelocity;
    const float inverseAcceleration = 1.f / kAcceleration;
    h.brakeDeceleration *= inverseAcceleration;
    t.engineAcceleration = (inverseAcceleration * t.engineAcceleration) * (t.driveType == '4' ? 4.f : 2.f);
    h.collisionDamageMultiplier = (h.collisionDamageMultiplier * h.mass) * .0005f;
}

void HandlingDataMgr::ConvertBikeDataToGameUnits(BikeHandling& h) {
    h.maxLean = std::sin(h.maxLean * kRadians);
    h.fullAnimationLean *= kRadians;
    h.wheelieAngle = std::sin(h.wheelieAngle * kRadians);
    h.stoppieAngle = std::sin(h.stoppieAngle * kRadians);
}

void HandlingDataMgr::ConvertBikeDataToWorldUnits(BikeHandling& h) {
    h.maxLean = std::asin(h.maxLean) * kDegrees;
    h.fullAnimationLean *= kDegrees;
    h.wheelieAngle = std::asin(h.wheelieAngle) * kDegrees;
    h.stoppieAngle = std::asin(h.stoppieAngle) * kDegrees;
}

}

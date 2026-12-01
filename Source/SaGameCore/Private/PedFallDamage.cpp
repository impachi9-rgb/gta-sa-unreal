// The landing damage events of CPed::ProcessEntityCollision (0x5E2D06..0x5E3094) from the
// gta_sa.exe 1.0 US disassembly. Every operation rounds to float as the x87 unit at precision
// control 24 does.
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>
#include <cstdint>

namespace sa::pedphys {
namespace {

constexpr std::uint32_t kPushedAlongByCar = 0x8000000; // [1] bPushedAlongByCar
constexpr std::int32_t kPedStateIdle = 1;

float F(std::uint32_t bits) {
    return std::bit_cast<float>(bits);
}

}

std::uint8_t GetLocalDirection(float x, float y, float currentRotation) {
    // fpatan of (-x, y): binary64 here, the x87 keeps 64 bits; both round once in the fsub below.
    const double heading = std::atan2(-static_cast<double>(x), static_cast<double>(y));
    float angle = static_cast<float>(heading - static_cast<double>(currentRotation));
    angle = angle + F(0x3F490FDBu); // pi / 4
    while (angle < 0.0f) {
        angle = angle + F(0x40C90FDBu); // 2 pi
    }
    const float quarters = angle * F(0x3F22F983u); // 2 / pi
    std::int32_t q = static_cast<std::int32_t>(static_cast<std::int64_t>(quarters)); // _ftol
    if (q > 3) {
        q = q - 4 - static_cast<std::int32_t>((static_cast<std::uint32_t>(q - 4) >> 2) << 2);
    }
    return static_cast<std::uint8_t>(q);
}

void LandingDamage(Context& c, std::int32_t entity, const Vector3* physicalSpeed, std::uint8_t surface) {
    PedPhysicsState& ped = c.ped;
    float speedLimit = F(0x3EA8F5C3u); // 0.33
    float zLimit = -0.25f;
    if (ped.pedState == kPedStateIdle) {
        speedLimit = speedLimit + speedLimit;
        zLimit = zLimit * 1.5f;
    }
    // The landing speed relative to a vehicle, ped or object (CEntity types 2..4) landed on.
    Vector3 v = ped.moveSpeed;
    if (physicalSpeed) {
        v = {v.x - physicalSpeed->x, v.y - physicalSpeed->y, v.z - physicalSpeed->z};
    }
    if ((ped.pedFlags[0] & PedFlag::kWasStanding) != 0) {
        return;
    }
    const float horizontal = std::sqrt(v.y * v.y + v.x * v.x);
    // 0x5E2DEC also skips the ped's m_pEntityIgnoredCollision (the vehicle that knocked it down)
    // and its own vehicle.
    if (((horizontal > speedLimit && (ped.pedFlags[1] & kPushedAlongByCar) == 0) || v.z < zLimit) &&
        entity != ped.entityIgnoredCollision && entity != ped.vehicle) {
        float zThreshold = -0.25f;
        float hThreshold = 0.25f;
        if (c.world.Surfaces().IsSoftLanding(surface)) {
            hThreshold = 0.375f;
            zThreshold = zThreshold * 1.5f;
        }
        float h = horizontal - hThreshold;
        if (0.0f > h) {
            h = 0.0f;
        }
        h = h * 100.0f;
        float z = zThreshold - v.z;
        if (0.0f > z) {
            z = 0.0f;
        }
        z = z * 400.0f;
        float damage = z + h;
        if (v.z < F(0xBF19999Au)) { // -0.6
            damage = 500.0f;
        }
        std::uint8_t direction = 2;
        if (v.x > 0.01f || v.x < -0.01f || v.y > 0.01f || v.y < -0.01f) {
            direction = GetLocalDirection(v.x * -1.0f, v.y * -1.0f, ped.currentRotation);
        }
        c.world.fallDamage.push_back({entity, damage, direction, false, c.world.timeInMilliseconds, ped.worldId});
        return;
    }
    // 0x5E2FB9: a slow landing while FALL_FALL plays still hurts a little.
    if (ped.fallFallAnimation && c.timeStep() * F(0xBC83126Fu) > v.z && entity != ped.vehicle) { // -0.016, 0x5E2FE4
        c.world.fallDamage.push_back({entity, 15.0f, 2, true, c.world.timeInMilliseconds, ped.worldId});
    }
}

}

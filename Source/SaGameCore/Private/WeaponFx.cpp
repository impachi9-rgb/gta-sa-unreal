#include "WeaponFx.h"

#include "ClothesBuilder.h"
#include "SurfaceInfos.h"
#include "WeaponInfo.h"

#include <array>
#include <bit>
#include <limits>

namespace sa::weaponfx {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kZero = B(0x00000000u);       // 0x858B50
constexpr float kOne = B(0x3F800000u);
constexpr float kMinusOne = B(0xBF800000u);   // 0x858C1C
constexpr float kFlashRange2 = B(0x441C4000u); // 0x85A6E8: 625 (25 m)
constexpr float kImpactRange2 = B(0x46AFC800u); // 0x85A6FC: 22500 (150 m)
constexpr float kStep = B(0x3D4CCCCDu);       // 0x858C28: 0.05 s between the particles of one call
constexpr float kRand10000 = B(0x38D1B717u);  // 0x858FC4: 0.0001
constexpr float kLightMult = B(0x3F19999Au);  // 0.6
constexpr float kNoRotation = B(0xBF800000u); // -1

// _ftol2 (0x821B40): truncation; out of range gives 0x80000000.
std::int32_t Ftol(float v) {
    if (!(v > -2147483648.0f && v < 2147483648.0f)) {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(v);
}

// The camera distance of these functions: camera minus point, (dz² + dx²) + dy².
float DistanceSquaredZxy(const Vector3& camera, const Vector3& p) {
    const float dx = camera.x - p.x;
    const float dy = camera.y - p.y;
    const float dz = camera.z - p.z;
    return (dz * dz + dx * dx) + dy * dy;
}

// FxPrtMult_c::FxPrtMult_c (0x4AB290): r, g, b, a, size, rotation, life.
fx::ParticleMult Mult(std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a, std::uint32_t size,
                      std::uint32_t rotation, std::uint32_t life) {
    fx::ParticleMult m;
    m.colour = {B(r), B(g), B(b), B(a)};
    m.size = B(size);
    m.rotation = B(rotation);
    m.life = B(life);
    return m;
}

void Add(vehfx::World& world, vehfx::StaticSystem system, const Vector3& position, const Vector3& velocity,
         float timeSince, const fx::ParticleMult& mult, float brightness) {
    vehfx::Particle p;
    p.system = system;
    p.position = position;
    p.velocity = velocity;
    p.timeSince = timeSince;
    p.mult = mult;
    p.rotZ = kNoRotation;
    p.brightness = brightness;
    p.lightMult = kLightMult;
    p.local = false;
    if (world.addParticle) {
        world.addParticle(p);
    }
}

// rand() % 10000 * 0.0001 * scale + offset (the x87 runs at single precision under Direct3D).
float Rand10000(vehfx::World& world, float scale, float offset) {
    const std::int32_t r = world.rand() % 10000;
    return static_cast<float>(r) * kRand10000 * scale + offset;
}

}

AnimRwMatrix CreateMatFromVec(const Vector3& position, const Vector3& direction) {
    AnimRwMatrix m;
    m.pos = position;
    std::array<float, 3> up{direction.x, direction.y, direction.z};
    RwV3dNormalize(up, up);
    m.up = {up[0], up[1], up[2]};
    // up x (0, 0, 1) as the executable multiplies it out: zero and minus one from 0x858B50 / 0x858C1C.
    const float z0 = m.up.z * kZero;
    m.right.x = z0 - m.up.y * kMinusOne;
    m.right.y = m.up.x * kMinusOne - z0;
    m.right.z = m.up.y * kZero - m.up.x * kZero;
    m.at.x = m.right.y * m.up.z - m.right.z * m.up.y;
    m.at.y = m.right.z * m.up.x - m.right.x * m.up.z;
    m.at.z = m.right.x * m.up.y - m.right.y * m.up.x;
    // The flags get rwMATRIXTYPEORTHONORMAL | rwMATRIXINTERNALIDENTITY, which RwMatrixUpdate
    // (0x7F18A0) clears again (flags & 0xFFFDFFFC): a fresh matrix ends with none.
    m.flags = 0u;
    return m;
}

bool InstantHitTriggersGunshot(std::int32_t weaponType, const WeaponInfo& info, bool muzzle, std::uint8_t& rifleCounter) {
    if (!muzzle) {
        return false;
    }
    // The switch at 0x740C85 over types 22..38 (table 0x741348).
    switch (weaponType) {
    case 22: case 23: case 24: case 34: // pistols, desert eagle, sniper rifle
    case 25: case 26: case 27:          // shotguns
    case 28: case 29: case 32:          // micro uzi, MP5, tec-9
        return true;
    case 30: case 31: case 38: {        // AK-47, M4, minigun
        if (Ftol((info.animLoopEnd - info.animLoopStart) * B(0x44610000u)) >= 50) { // 0x858978: 900
            return true;
        }
        ++rifleCounter;
        return (rifleCounter & 1u) == 0;
    }
    default:
        return false;
    }
}

Gunshot TriggerGunshot(const Vector3& camera, const Vector3& point, const Vector3& direction, const Matrix* entity,
                       bool hasRwObject, bool doGunflash) {
    Gunshot g;
    if (DistanceSquaredZxy(camera, point) > kFlashRange2) { // fcomp: unordered counts as near
        return g;
    }
    g.inRange = true;
    if (entity) {
        const Vector3 d{point.x - entity->position.x, point.y - entity->position.y, point.z - entity->position.z};
        // 0x59C810: the transposed rotation of the entity's matrix.
        const Matrix& m = *entity;
        g.point.x = (m.right.y * d.y + m.right.z * d.z) + d.x * m.right.x;
        g.point.y = (m.forward.y * d.y + m.forward.x * d.x) + m.forward.z * d.z;
        g.point.z = (m.up.y * d.y + m.up.x * d.x) + m.up.z * d.z;
        if (!hasRwObject) {
            return g;
        }
        g.onEntity = true;
    } else {
        g.matrix = CreateMatFromVec(point, direction);
    }
    g.gunflash = doGunflash;
    g.gunsmoke = true;
    return g;
}

void AddWood(const Vector3& point, const Vector3& normal, std::int32_t amount, float brightness, vehfx::World& world) {
    const float dx = world.camera.x - point.x;
    const float dy = world.camera.y - point.y;
    const float dz = world.camera.z - point.z;
    if ((dx * dx + dz * dz) + dy * dy > kFlashRange2) {
        return;
    }
    fx::ParticleMult mult = Mult(0x3F000000u, 0x3E800000u, 0, 0x3F800000u, 0x3E99999Au, 0, 0x3F800000u);
    for (std::int32_t i = amount; i > 0; --i) {
        mult.colour[0] = Rand10000(world, B(0x3DF5C290u), B(0x3E051EB8u)); // 0.12, 0.13
        mult.colour[1] = Rand10000(world, B(0x3CF5C294u), B(0x3DF5C28Fu)); // 0.03, 0.12
        mult.colour[2] = Rand10000(world, B(0x3CF5C290u), B(0x3D23D70Au)); // 0.03, 0.04
        mult.size = Rand10000(world, B(0x3E99999Au), B(0x3F333333u));      // 0.3, 0.7
        Vector3 velocity{normal.x * B(0x40800000u), normal.y * B(0x40800000u), normal.z * B(0x40800000u)}; // 4
        velocity.x = (static_cast<float>(world.rand() % 10000) * kRand10000 * B(0x40800000u) - B(0x40000000u)) + velocity.x;
        velocity.y = (static_cast<float>(world.rand() % 10000) * kRand10000 * B(0x40800000u) - B(0x40000000u)) + velocity.y;
        velocity.z = (static_cast<float>(world.rand() % 10000) * kRand10000 * B(0x40800000u) - B(0x40000000u)) + velocity.z;
        Add(world, vehfx::StaticSystem::Blood, point, velocity, 0.0f, mult, brightness);
    }
}

void AddBulletImpact(const Vector3& point, const Vector3& normal, std::uint32_t surface, std::int32_t amount,
                     float brightness, const SurfaceInfos& surfaces, vehfx::World& world) {
    const unsigned kind = surfaces.GetBulletFx(surface);
    if (kind == 0 || DistanceSquaredZxy(world.camera, point) > kImpactRange2) {
        return;
    }
    if (kind == 1) {
        // AddSparks(point, normal, 3, amount, (0, 0, 0), 1, 0.4, 1) then the smoke.
        vehfx::AddSparks(point, normal, B(0x40400000u), amount, Vector3{}, 1, B(0x3ECCCCCDu), kOne, world);
        fx::ParticleMult mult = Mult(0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3E19999Au, 0x3ECCCCCDu, 0, 0x3D99999Au);
        std::int32_t count = 2;
        if (amount >= 8) {
            count = 1;
            mult.colour[3] = mult.colour[3] + mult.colour[3];
        }
        for (std::int32_t i = 0; i < count; ++i) {
            Add(world, vehfx::StaticSystem::SmokeII3Expand, point, normal, static_cast<float>(i) * kStep, mult, brightness);
        }
    } else if (kind == 2 || kind == 4) {
        fx::ParticleMult mult = Mult(0x3F4F5C29u, 0x3F2B851Fu, 0x3F11EB85u, 0x3E19999Au, 0x3ECCCCCDu, 0, 0x3E99999Au);
        if (kind == 4) {
            mult.colour[0] = mult.colour[1] = mult.colour[2] = B(0x3F19999Au); // 0.6
        }
        std::int32_t count = 4;
        if (amount >= 8) {
            count = 2;
            mult.colour[3] = mult.colour[3] + mult.colour[3];
        }
        for (std::int32_t i = 0; i < count; ++i) {
            const Vector3 velocity{normal.x * B(0x3E99999Au), normal.y * B(0x3E99999Au), normal.z * B(0x3E99999Au)}; // 0.3
            Add(world, vehfx::StaticSystem::Sand, point, velocity, static_cast<float>(i) * kStep, mult, brightness);
        }
    } else if (kind == 3) {
        AddWood(point, normal, Ftol(static_cast<float>(amount) * B(0x3F000000u)), kOne, world);
    }
}

}

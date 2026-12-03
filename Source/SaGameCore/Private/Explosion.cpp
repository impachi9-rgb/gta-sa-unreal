#include "Explosion.h"
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

// Ported from the gta_sa.exe 1.0 US disassembly. The game runs the x87 at single precision, so
// every operation rounds to float in the order written here.
namespace sa {
namespace {

constexpr float kRandToFloat = 3.0518509e-05f;      // 0x858C7C (0x38000100): 1 / 32767
constexpr float kRandTo32768 = 3.0517578125e-05f;   // 0x858B14: 1 / 32768
constexpr float kInverse1400 = 0.00071428571f;      // 0x864F98 (0x3A3B3EE7)
const float kFireTimeScale = std::bit_cast<float>(0x3ECCCCCEu); // 0x872820: one ulp above 0.4f

float RandUnit(ExplosionWorld& world) { return static_cast<float>(world.Rand()) * kRandToFloat; }

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90).
float RandRange(ExplosionWorld& world, float a, float b) {
    const float r = RandUnit(world);
    return (b - a) * r + a;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandRange(ExplosionWorld& world, std::int32_t a, std::int32_t b) {
    const float r = static_cast<float>(world.Rand() & 0xFFFF) * kRandTo32768;
    return static_cast<std::int32_t>(r * static_cast<float>(b - a)) + a;
}

// An unsigned time as the x87 loads it (exact), minus or plus a float, rounded once.
float TimeAsFloat(std::uint32_t time) { return static_cast<float>(time); }

// CVector::Normalise (0x59C910): x becomes 1 when the squared length is not positive.
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

bool ProcessesBombTimer(std::int32_t type) {
    return type == explosion_type::Rocket || type == explosion_type::QuickCar || type == explosion_type::Mine ||
        type == explosion_type::Object || type == explosion_type::TankFire;
}

// CVector * CMatrix (0x59C810): the vector in the matrix's axes.
Vector3 VectorTimesMatrix(const Vector3& v, const Matrix& m) {
    return {(m.right.y * v.y + m.right.z * v.z) + v.x * m.right.x,
            (m.forward.y * v.y + m.forward.x * v.x) + m.forward.z * v.z,
            (m.up.y * v.y + m.up.x * v.x) + m.up.z * v.z};
}

Vector3 Cross(const Vector3& a, const Vector3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

constexpr std::uint32_t kDisableTurnForce = 0x10, kDisableMoveForce = 0x20, kInfiniteMass = 0x40, kDisableZ = 0x80;

Vector3 WorldCentreOfMass(const ExplosionTarget& e) {
    if ((e.physicalFlags & kInfiniteMass) != 0) {
        return {};
    }
    return Multiply3x3(e.matrix, e.centreOfMass);
}

// CPhysical::ApplyMoveForce (0x5429F0).
void ApplyMoveForce(ExplosionTarget& e, const Vector3& force) {
    if ((e.physicalFlags & (kDisableMoveForce | kInfiniteMass)) != 0) {
        return;
    }
    const float fz = (e.physicalFlags & kDisableZ) != 0 ? 0.0f : force.z;
    const float inverse = 1.0f / e.mass;
    e.moveSpeed.x = force.x * inverse + e.moveSpeed.x;
    e.moveSpeed.y = force.y * inverse + e.moveSpeed.y;
    e.moveSpeed.z = fz * inverse + e.moveSpeed.z;
}

// CPhysical::ApplyTurnForce (0x542A50).
void ApplyTurnForce(ExplosionTarget& e, Vector3 force, Vector3 point) {
    if ((e.physicalFlags & kDisableTurnForce) != 0) {
        return;
    }
    const Vector3 com = WorldCentreOfMass(e);
    if ((e.physicalFlags & kDisableMoveForce) != 0) {
        force.z = 0.0f;
        point.z = 0.0f;
    }
    const Vector3 c = Cross({point.x - com.x, point.y - com.y, point.z - com.z}, force);
    const float inverse = 1.0f / e.turnMass;
    e.turnSpeed.x = inverse * c.x + e.turnSpeed.x;
    e.turnSpeed.y = inverse * c.y + e.turnSpeed.y;
    e.turnSpeed.z = inverse * c.z + e.turnSpeed.z;
}

// CPhysical::ApplyForce(force, point, true) (0x542B50).
void ApplyForce(ExplosionTarget& e, Vector3 force, Vector3 point) {
    const float fz = (e.physicalFlags & kDisableZ) != 0 ? 0.0f : force.z;
    if ((e.physicalFlags & (kDisableMoveForce | kInfiniteMass)) == 0) {
        const float inverse = 1.0f / e.mass;
        e.moveSpeed.x = force.x * inverse + e.moveSpeed.x;
        e.moveSpeed.y = force.y * inverse + e.moveSpeed.y;
        e.moveSpeed.z = fz * inverse + e.moveSpeed.z;
    }
    if ((e.physicalFlags & kDisableTurnForce) != 0) {
        return;
    }
    float turnMass = e.turnMass;
    Vector3 com{};
    if ((e.physicalFlags & kInfiniteMass) != 0) {
        const float z = e.centreOfMass.z;
        turnMass = z * e.mass * z * 0.5f + turnMass;
    } else {
        com = Multiply3x3(e.matrix, e.centreOfMass);
    }
    if ((e.physicalFlags & kDisableMoveForce) != 0) {
        point.z = 0.0f;
        force.z = 0.0f;
    }
    const Vector3 c = Cross({point.x - com.x, point.y - com.y, point.z - com.z}, force);
    const float inverse = 1.0f / turnMass;
    e.turnSpeed.x = inverse * c.x + e.turnSpeed.x;
    e.turnSpeed.y = inverse * c.y + e.turnSpeed.y;
    e.turnSpeed.z = inverse * c.z + e.turnSpeed.z;
}

// CPhysical::GetSpeed (0x542CE0).
Vector3 GetSpeed(const ExplosionTarget& e, const Vector3& point) {
    const Vector3 com = WorldCentreOfMass(e);
    const Vector3 d{point.x - com.x, point.y - com.y, point.z - com.z};
    const Vector3 turn{e.turnSpeed.x + e.frictionTurnSpeed.x, e.turnSpeed.y + e.frictionTurnSpeed.y,
                       e.turnSpeed.z + e.frictionTurnSpeed.z};
    const Vector3 c = Cross(turn, d);
    return {e.moveSpeed.x + c.x + e.frictionMoveSpeed.x, c.y + e.moveSpeed.y + e.frictionMoveSpeed.y,
            c.z + e.moveSpeed.z + e.frictionMoveSpeed.z};
}

// 0x420800 and 0x404330: the larger and the smaller of two floats as the exe's helpers pick them.
float Larger(float a, float b) { return a > b ? a : b; }
float Smaller(float a, float b) { return a < b ? a : b; }

}

namespace explosion_fx {
const char* Name(std::int32_t fx) {
    switch (fx) {
    case Small: return "explosion_small";
    case Molotov: return "explosion_molotov";
    case Medium: return "explosion_medium";
    case Large: return "explosion_large";
    case Tiny: return "explosion_tiny";
    case FuelCar: return "explosion_fuel_car";
    default: return "";
    }
}
}

ExplosionEntity ExplosionWorld::Entity(std::int32_t) { return {}; }
bool ExplosionWorld::FindGroundZ(float, float, float, float&) { return false; }
bool ExplosionWorld::WaterLevel(float, float, float, float&) { return false; }
bool ExplosionWorld::VerticalLine(const Vector3&, float, float&) { return false; }
void ExplosionWorld::PlayerHavoc() {}
bool ExplosionWorld::CreateFx(std::int32_t, const Vector3&, std::int32_t, bool) { return true; }
void ExplosionWorld::Audio(const Vector3&, float) {}
void ExplosionWorld::ReportCrime(std::int32_t) {}
void ExplosionWorld::InterestingEvent(std::int32_t) {}
void ExplosionWorld::StartFire(const Vector3&, float, bool, std::int32_t, std::uint32_t, std::int8_t, bool) {}
void ExplosionWorld::FiresStartedStat() {}
void ExplosionWorld::PermanentShadow(const Vector3&) {}
void ExplosionWorld::TriggerExplosion(const Vector3&, float, float, std::int32_t, std::int32_t, bool, float) {}
void ExplosionWorld::CamShake(float, const Vector3&) {}
void ExplosionWorld::PadShake(std::int32_t, const Vector3&) {}
void ExplosionWorld::PointLight(const Vector3&, float, float, float, float) {}
void ExplosionWorld::CreepingFire(const Vector3&) {}
void ExplosionWorld::SetPedsOnFire(const Vector3&, float, std::int32_t) {}
void ExplosionWorld::SetCarsOnFire(const Vector3&, float, std::int32_t) {}
void ExplosionWorld::SetWorldOnFire(const Vector3&, float, std::int32_t) {}

void Explosions::Clear() { // 0x736840
    for (Explosion& e : slots) {
        e.position = {};
        e.type = explosion_type::Grenade;
        e.radius = 1.0f;
        e.visibleDistance = 0.0f;
        e.propagationRate = 0.0f;
        e.groundZ = 0.0f;
        e.creator = -1;
        e.victim = -1;
        e.expireTime = 0.0f;
        e.activeCounter = 0;
        e.createdTime = 0.0f;
        e.makeSound = true;
        e.fuelTimer = 0;
        // Native inner-loop index shadows the outer one: only jets [i] of slots [i].
        for (std::size_t jet = 0; jet < 3; ++jet) {
            slots[jet].fuelDirection[jet] = {};
            slots[jet].fuelOffsetDistance[jet] = 0.f;
            slots[jet].fuelSpeed[jet] = 0.f;
        }
    }
}

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Weapons/Explosion.cpp (GPL-3.0); verified against 1.0 US instructions.
void Explosions::Initialise() { Clear(); } // 0x736A40
void Explosions::Shutdown() {} // 0x7368F0
std::uint8_t Explosions::GetExplosionActiveCounter(std::uint8_t index) const { return slots[index].triggered; } // 0x736900
void Explosions::ResetExplosionActiveCounter(std::uint8_t index) { slots[index].triggered = 0; } // 0x736910
bool Explosions::DoesExplosionMakeSound(std::uint8_t index) const { return slots[index].makeSound; } // 0x736920
std::int32_t Explosions::GetExplosionType(std::uint8_t index) const { return slots[index].type; } // 0x736930
Vector3& Explosions::GetExplosionPosition(std::uint8_t index) { return slots[index].position; } // 0x736940
bool Explosions::TestForExplosionInArea(std::int32_t type, const Vector3& minimum, const Vector3& maximum) const {
    // 0x736950: closed box; wildcard -1; only nonzero lifetime counters participate.
    for (const auto& e : slots) {
        if (e.activeCounter && (type == -1 || e.type == type) &&
            e.position.x >= minimum.x && e.position.x <= maximum.x &&
            e.position.y >= minimum.y && e.position.y <= maximum.y &&
            e.position.z >= minimum.z && e.position.z <= maximum.z) { return true; }
    }
    return false;
}
void Explosions::RemoveAllExplosionsInArea(const Vector3& centre, float radius) {
    // 0x7369E0: open sphere; x87 PC24 sums (dx*dx + dz*dz) + dy*dy.
    using pedphys::Round24;
    const auto squaredRadius = Round24(static_cast<double>(radius) * radius);
    for (auto& e : slots) {
        if (!e.activeCounter) { continue; }
        const auto dx = Round24(static_cast<double>(centre.x) - e.position.x);
        const auto dy = Round24(static_cast<double>(centre.y) - e.position.y);
        const auto dz = Round24(static_cast<double>(centre.z) - e.position.z);
        const auto squaredDistance = Round24(Round24(Round24(dx * dx) + Round24(dz * dz)) + Round24(dy * dy));
        if (squaredDistance < squaredRadius) { e.activeCounter = 0; }
    }
}

bool Explosions::Add(std::int32_t victim, std::int32_t creator, std::int32_t type, Vector3 position,
                     std::uint32_t lifetime, bool makeSound, float cameraShake, bool invisible, ExplosionWorld& world) {
    // FindPlayerPed() == creator, null against null included.
    if (creator == world.playerPed) {
        world.PlayerHavoc();
    }
    std::size_t index = 0;
    while (index < slots.size() && slots[index].activeCounter != 0) {
        ++index;
    }
    if (index == slots.size()) {
        return false;
    }
    Explosion& e = slots[index];
    e.type = type;
    e.position = position;
    e.radius = 1.0f;
    e.visibleDistance = 0.0f;
    e.groundZ = 0.0f;
    e.damagePercentage = 1.0f;
    e.creator = creator;
    e.victim = victim;
    e.activeCounter = 1;
    e.triggered = 1;
    e.makeSound = makeSound;
    e.fuelTimer = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        if (i != 0 && world.Rand() >= 0x3FFF) {
            e.fuelOffsetDistance[i] = 0.0f;
            continue;
        }
        float x = RandUnit(world);
        x = x + x;
        e.fuelDirection[i].x = x - 1.0f;
        float y = RandUnit(world);
        y = y + y;
        e.fuelDirection[i].y = y - 1.0f;
        e.fuelDirection[i].z = RandUnit(world) * 0.8f + 0.2f;
        e.fuelOffsetDistance[i] = RandUnit(world) * 1.5f + 0.5f;
        e.fuelSpeed[i] = RandUnit(world) * 10.0f + 20.0f;
    }
    const std::uint32_t now = world.timeInMilliseconds;
    e.particlesExpireTime = lifetime != 0 ? now + lifetime : 0;

    const auto setSize = [&](float radius, float visible) {
        e.radius = invisible ? 0.0f : radius;
        e.visibleDistance = invisible ? 0.0f : visible;
    };
    const auto expireAfter = [&](std::uint32_t milliseconds) {
        e.expireTime = TimeAsFloat(now + lifetime + milliseconds);
        e.propagationRate = 0.5f;
    };
    const auto sound = [&](float volume) {
        if (e.makeSound) {
            world.Audio(e.position, volume);
        }
    };
    // The system at the explosion, or in the victim's frame at its offset from the victim.
    const auto effect = [&](std::int32_t fx, float volume) {
        bool created;
        if (victim != -1) {
            const ExplosionEntity entity = world.Entity(victim);
            if (!entity.hasRwObject) {
                return;
            }
            created = world.CreateFx(fx, {position.x - entity.position.x, position.y - entity.position.y,
                                          position.z - entity.position.z}, victim, true);
        } else {
            created = world.CreateFx(fx, position, -1, false);
        }
        if (created) {
            sound(volume);
        }
    };

    bool noFire = false;
    switch (type) {
    case explosion_type::Grenade:
        setSize(9.0f, 300.0f);
        expireAfter(750);
        effect(explosion_fx::Small, 0.0f);
        break;
    case explosion_type::Molotov: {
        e.visibleDistance = 0.0f;
        e.radius = invisible ? 0.0f : 6.0f;
        expireAfter(3000);
        float ground{};
        if (world.FindGroundZ(position.x, position.y, position.z + 3.0f, ground)) {
            position.z = ground;
        }
        float level{};
        if (world.WaterLevel(position.x, position.y, position.z, level) && position.z < level) {
            noFire = true;
            break;
        }
        effect(explosion_fx::Molotov, -36.0f);
        break;
    }
    case explosion_type::Rocket:
    case explosion_type::WeakRocket:
        setSize(10.0f, 300.0f);
        expireAfter(750);
        if (type == explosion_type::WeakRocket) {
            e.visibleDistance = 200.0f;
            e.damagePercentage = 0.2f;
        }
        effect(explosion_fx::Small, 0.0f);
        break;
    case explosion_type::Car:
    case explosion_type::QuickCar:
        setSize(9.0f, 300.0f);
        expireAfter(4250);
        e.createdTime = static_cast<float>(static_cast<std::int32_t>(now));
        if (victim != -1) {
            world.ReportCrime(victim);
            // "explosion_medium" at the model's engine dummy, in the victim's frame.
            const ExplosionEntity entity = world.Entity(victim);
            if (entity.hasRwObject && world.CreateFx(explosion_fx::Medium, entity.engineDummy, victim, true)) {
                sound(0.0f);
            }
        }
        break;
    case explosion_type::Boat:
    case explosion_type::Aircraft:
        setSize(25.0f, 600.0f);
        expireAfter(3000);
        e.createdTime = static_cast<float>(static_cast<std::int32_t>(now));
        effect(explosion_fx::Large, 0.0f);
        break;
    case explosion_type::Mine: {
        setSize(10.0f, 150.0f);
        expireAfter(750);
        float ground{};
        world.FindGroundZ(position.x, position.y, position.z + 4.0f, ground); // the result is dropped
        sound(0.0f);
        break;
    }
    case explosion_type::Object:
        setSize(10.0f, 150.0f);
        expireAfter(750);
        sound(0.0f);
        break;
    case explosion_type::TankFire:
        setSize(10.0f, 150.0f);
        expireAfter(750);
        effect(explosion_fx::Large, 0.0f);
        break;
    case explosion_type::Small:
        setSize(3.0f, 90.0f);
        expireAfter(750);
        effect(explosion_fx::Small, 0.0f);
        break;
    case explosion_type::RcVehicle:
        setSize(3.0f, 90.0f);
        expireAfter(750);
        effect(explosion_fx::Tiny, 0.0f);
        break;
    default:
        break;
    }

    if (victim != -1) {
        world.InterestingEvent(victim);
    }
    if (noFire) {
        e.activeCounter = 0;
        return false;
    }

    if (type == explosion_type::Molotov || type == explosion_type::Rocket || type == explosion_type::WeakRocket ||
        type == explosion_type::Object) {
        const std::int32_t count = (type == explosion_type::Molotov ? world.Rand() - 2 : world.Rand() + 1) & 3;
        if (count != 0) {
            for (std::int32_t i = 0; i < count; ++i) {
                Vector3 fire = e.position;
                if (i != 0) {
                    fire.x = RandUnit(world) * 8.0f + fire.x - 4.0f;
                    fire.y = RandUnit(world) * 8.0f + fire.y - 4.0f;
                }
                float ground{};
                const bool hit = world.FindGroundZ(fire.x, fire.y, fire.z + 3.0f, ground);
                if (hit && std::fabs(ground - e.position.z) < 10.0f) {
                    const float time = RandUnit(world) * kFireTimeScale * 7000.0f + 5600.0f;
                    world.StartFire({fire.x, fire.y, ground}, 0.8f, i != 0, e.creator,
                                    static_cast<std::uint32_t>(static_cast<std::int64_t>(time)), 3, true);
                }
            }
            if (creator != -1) {
                const ExplosionEntity entity = world.Entity(creator);
                if (entity.type == 3 && entity.pedType == 0) {
                    world.FiresStartedStat();
                }
            }
        }
    }

    world.PermanentShadow({position.x, position.y, position.z + 5.0f});
    if (e.visibleDistance != 0.0f && e.particlesExpireTime == 0) {
        world.TriggerExplosion(position, e.radius, e.visibleDistance, victim, creator, ProcessesBombTimer(type),
                               e.damagePercentage);
    }
    if (type == explosion_type::Molotov) {
        world.CamShake(cameraShake == -1.0f ? 0.2f : cameraShake, position);
        return true;
    }
    world.CamShake(cameraShake == -1.0f ? 0.6f : cameraShake, position);
    world.PadShake(0, position);
    if (world.coopGame) {
        world.PadShake(1, position);
    }
    return true;
}

void Explosions::Update(ExplosionWorld& world) {
    for (std::size_t index = 0; index < slots.size(); ++index) {
        // Add (the aircraft's secondary explosions) fills other slots while this one is read.
        if (slots[index].activeCounter == 0) {
            continue;
        }
        if (slots[index].particlesExpireTime != 0) {
            Explosion& e = slots[index];
            if (world.timeInMilliseconds > e.particlesExpireTime) {
                e.particlesExpireTime = 0;
                if (e.visibleDistance != 0.0f) {
                    world.TriggerExplosion(e.position, e.radius, e.visibleDistance, e.victim, e.creator,
                                           ProcessesBombTimer(e.type), e.damagePercentage);
                }
            }
            continue;
        }
        {
            Explosion& e = slots[index];
            e.radius = world.timeStep * e.propagationRate + e.radius;
        }
        const Vector3 position = slots[index].position;
        const std::int32_t type = slots[index].type;
        // expire - now with the time loaded exactly, rounded once, then truncated.
        const auto remaining = static_cast<std::int32_t>(static_cast<std::int64_t>(static_cast<float>(
            static_cast<double>(slots[index].expireTime) - static_cast<double>(world.timeInMilliseconds))));
        switch (type) {
        case explosion_type::Grenade:
        case explosion_type::Rocket:
        case explosion_type::WeakRocket:
        case explosion_type::Aircraft:
        case explosion_type::Mine:
        case explosion_type::Object:
            if ((world.frameCounter & 1) != 0) {
                world.PointLight(position, 20.0f, 1.0f, 1.0f, 0.5f);
            }
            // Rolled once a frame (sim-rate: on the steps a 30 FPS frame begins).
            if (type == explosion_type::Aircraft && world.rate.Tick() && RandRange(world, 0, 100) < 5 &&
                slots[index].victim != -1) {
                const std::int32_t victim = slots[index].victim;
                Add(victim, slots[index].creator, explosion_type::Rocket, world.Entity(victim).position, 0, true, -1.0f,
                    false, world);
            }
            break;
        case explosion_type::Molotov: {
            const std::int32_t creator = slots[index].creator;
            world.SetPedsOnFire(position, 6.0f, creator);
            world.SetCarsOnFire(position, 6.0f, creator);
            world.SetWorldOnFire(position, 0.1f, creator);
            if (slots[index].activeCounter == 1) {
                float z{};
                const bool hit = world.VerticalLine({position.x, position.y, position.z + 5.0f}, -1000.0f, z);
                slots[index].groundZ = hit ? z : position.z;
            }
            break;
        }
        case explosion_type::Car:
        case explosion_type::QuickCar:
        case explosion_type::Boat:
            if (slots[index].victim != -1 && world.rate.Tick() && (world.Rand() & 0x1F) == 0) {
                Vector3 offset{};
                offset.y = RandRange(world, -0.5f, 0.5f);
                offset.x = RandRange(world, -0.5f, 0.5f);
                Normalise(offset);
                const float length = RandRange(world, 1.0f, 2.0f);
                offset = {offset.x * length, offset.y * length, offset.z * length};
                const Vector3 at = world.Entity(slots[index].victim).position;
                offset = {offset.x + at.x, offset.y + at.y, offset.z + at.z};
                offset.z = offset.z + 2.0f;
                world.CreepingFire(offset);
            }
            if ((world.frameCounter & 1) != 0) {
                world.PointLight(position, 15.0f, 1.0f, 0.7f, 0.5f);
            }
            break;
        default:
            break;
        }
        Explosion& e = slots[index];
        if (remaining > 0) {
            // A byte of frames: wraps to 0 after 255 frames (sim-rate: counts 30 FPS frames).
            if (world.rate.Tick()) {
                ++e.activeCounter;
            }
        } else {
            e.activeCounter = 0;
        }
        e.fuelTimer -= world.rate.scaled ? -static_cast<std::int32_t>(world.rate.frameMs)
                                         : static_cast<std::int32_t>(world.timeStep * 0.02f * -1000.0f);
        if (type < explosion_type::Car || type > explosion_type::Aircraft ||
            static_cast<std::uint32_t>(e.fuelTimer) > 200) {
            continue;
        }
        // One fuel stream system per frame (sim-rate: once per 30 FPS frame).
        for (std::size_t i = 0; i < 3 && world.rate.Tick(); ++i) {
            if (!(e.fuelOffsetDistance[i] > 0.0f)) {
                continue;
            }
            const float distance =
                static_cast<float>(static_cast<std::uint32_t>(e.fuelTimer)) * 0.001f * e.fuelSpeed[i] +
                e.fuelOffsetDistance[i];
            const Vector3& dir = e.fuelDirection[i];
            world.CreateFx(explosion_fx::FuelCar,
                           {distance * dir.x + e.position.x, distance * dir.y + e.position.y,
                            distance * dir.z + e.position.z}, -1, false);
        }
    }
}

bool ExplosionTargets::IsPed(std::int32_t) { return false; }
void ExplosionTargets::ObjectExplode(ExplosionTarget&) {}
void ExplosionTargets::SetNotStatic(ExplosionTarget& target) { target.entityFlags &= ~0x4u; }
void ExplosionTargets::WindowRespondsToExplosion(ExplosionTarget&, const Vector3&) {}
void ExplosionTargets::WaterHydrant(ExplosionTarget&) {}
void ExplosionTargets::ObjectDamage(ExplosionTarget&, float, std::int32_t) {}
void ExplosionTargets::KnockRiderOff(ExplosionTarget&, const Vector3&, std::int32_t) {}
void ExplosionTargets::SwitchToRealPhysics(ExplosionTarget&) {}
void ExplosionTargets::InflictDamage(ExplosionTarget&, std::int32_t, float) {}
void ExplosionTargets::PlaneDamage(ExplosionTarget&, std::int32_t, const Vector3&, const Vector3&) {}
std::int32_t ExplosionTargets::LocalDirection(const ExplosionTarget&, float, float) { return 0; }
void ExplosionTargets::PedDamage(ExplosionTarget&, std::int32_t, float, std::int32_t) {}
void ExplosionTargets::ReportCrime(std::int32_t, ExplosionTarget&, std::int32_t) {}

void ExplodeTarget(ExplosionTarget& e, const Vector3& point, float radius, float visibleDistance, std::int32_t victim,
                   std::int32_t creator, bool processVehicleBombTimer, float damage, ExplosionTargets& world) {
    constexpr std::uint32_t kStatic = 0x4, kStaticWaiting = 0x40000;
    const Vector3 position = e.matrix.position;
    const float dz = position.z - point.z;
    const float dy = position.y - point.y;
    const float dx = position.x - point.x;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(distance < radius)) {
        return;
    }
    if (e.type == 4 && e.causesExplosion && (e.objectFlags & 0x40) == 0) {
        // CObject::TryToExplode.
        e.objectFlags |= 0x40;
        world.ObjectExplode(e);
    }
    if ((e.physicalFlags & 0x800000) != 0) {
        return;
    }
    if (e.type == 3 && (e.pedFlags & 0x100) != 0) {
        return;
    }
    if ((e.entityFlags & (kStatic | kStaticWaiting)) != 0) {
        if (e.type == 4) {
            if ((e.physicalFlags & 0x4) == 0 && (visibleDistance > e.uprootLimit || e.fence)) {
                if (e.glass) {
                    world.WindowRespondsToExplosion(e, point);
                } else {
                    world.SetNotStatic(e);
                    if (e.fireHydrant && (e.objectFlags & 0x40) == 0) {
                        world.WaterHydrant(e);
                        e.objectFlags |= 0x40;
                    } else if (!e.causesExplosion) {
                        e.objectFlags |= 0x40;
                    }
                }
            }
            // The exe takes 2 * an uninitialised stack float off an ATM's health here when the
            // player made the explosion; that is not reproduced.
            if ((e.entityFlags & (kStatic | kStaticWaiting)) != 0) {
                float factor = (radius - distance) / radius;
                factor = factor + factor;
                if (!(factor < 1.0f)) {
                    factor = 1.0f;
                }
                world.ObjectDamage(e, factor * 300.0f, creator);
            }
        } else if ((e.entityFlags & 1) != 0) {
            world.SetNotStatic(e);
        }
    }
    if ((e.entityFlags & (kStatic | kStaticWaiting)) != 0 || (e.entityFlags & 1) == 0) {
        return;
    }
    const float inverseRadius = 1.0f / radius;
    float factor = (radius - distance) * inverseRadius;
    factor = factor + factor;
    if (!(factor < 1.0f)) {
        factor = 1.0f;
    }
    float force = e.mass * kInverse1400 * factor * visibleDistance;
    const float inverseDistance = 1.0f / (0.01f > distance ? 0.01f : distance);
    Vector3 dir{dx * inverseDistance, dy * inverseDistance, dz * inverseDistance};
    if (dir.z < 0.0f) {
        dir.z = 0.0f;
    }

    if (e.type == 2) {
        if (e.subType == 10 && e.hasDriver) {
            world.KnockRiderOff(e, dir, static_cast<std::int32_t>(static_cast<std::int64_t>(factor * damage * 1100.0f)));
        }
        if (e.status == 2) {
            world.SwitchToRealPhysics(e);
        }
        world.InflictDamage(e, creator, factor * damage * 1100.0f);
        if (processVehicleBombTimer && e.bombTimer != 0) {
            e.bombTimer = static_cast<std::uint16_t>(e.bombTimer / 10 + 1);
        }
        // The explosion as a sphere about the vehicle's box, in the vehicle's axes.
        ColSphere sphere;
        sphere.centre = VectorTimesMatrix({-dx, -dy, -dz}, e.matrix);
        sphere.radius = distance;
        sphere.surface = {0, 0, 0xFF, 0};
        ColBox box;
        box.min = e.boxMin;
        box.max = e.boxMax;
        box.surface = {0, 0, 0xFF, 0};
        ColPoint contact{};
        float maxTouch = 100000.0f;
        Vector3 contactPosition{};
        if (ProcessSphereBox(sphere, box, contact, maxTouch)) {
            contactPosition = Multiply3x3(e.matrix, contact.point);
            Vector3 normal = Multiply3x3(e.matrix, {-contact.normal.x, -contact.normal.y, -contact.normal.z});
            if (normal.z < -0.2f) {
                normal.z = -0.2f;
            } else if (normal.z < 0.2f && normal.z > 0.0f) {
                normal.z = normal.z + 0.2f;
            }
            const float x = contactPosition.x + e.matrix.position.x - point.x;
            const float y = contactPosition.y + e.matrix.position.y - point.y;
            const float z = contactPosition.z + e.matrix.position.z - point.z;
            const float reach = std::sqrt(z * z + y * y + x * x);
            float push = (radius - reach) * inverseRadius;
            push = push + push;
            if (!(push < 1.0f)) {
                push = 1.0f;
            }
            if (e.id == victim) {
                push = push * 0.2f;      // 0x8CDF10
            }
            float massShare = e.mass / 3000.0f; // 0x8CDF0C
            if (1.0f < massShare) {
                massShare = 1.0f;
            }
            push = massShare * push * visibleDistance;
            const Vector3 speed = GetSpeed(e, contactPosition);
            const float approach = (normal.y * speed.y + normal.z * speed.z + normal.x * speed.x) * e.mass;
            if (approach > push * 3.0f) {
                const float rest = push - approach;
                push = 0.0f <= rest ? rest : 0.0f;
            }
            normal = {normal.x * push, normal.y * push, normal.z * push};
            if ((e.physicalFlags & 0x4) == 0) {
                ApplyForce(e, normal, contactPosition);
            }
        }
        if (e.subType == 4) {
            world.PlaneDamage(e, creator,
                              {contactPosition.x + e.matrix.position.x, contactPosition.y + e.matrix.position.y,
                               contactPosition.z + e.matrix.position.z},
                              {-contact.normal.x, -contact.normal.y, -contact.normal.z});
        }
        return;
    }

    if (e.type == 3) {
        const std::int32_t direction = world.LocalDirection(e, -dir.x, -dir.y);
        if (e.attached && e.attachedToWreck) {
            world.PedDamage(e, creator, 1000.0f, direction);
        } else {
            if (!e.attached) {
                const float cap = e.mass * 0.25f;
                if (force > cap) {
                    force = cap;
                }
                const float approach =
                    (dir.y * e.moveSpeed.y + dir.z * e.moveSpeed.z + dir.x * e.moveSpeed.x) * e.mass;
                if (approach > force + force) {
                    force = Larger(0.0f, force - approach);
                }
                dir.x = dir.x * force;
                dir.y = dir.y * force;
                float z = force * dir.z;
                if ((e.pedFlags & 1) != 0 && (e.entityFlags & 1) != 0) {
                    z = z + 4.0f;
                    e.pedFlags &= ~1u;
                } else {
                    z = world.timeStep * e.mass * 0.008f + z;
                }
                dir.z = z;
                ApplyMoveForce(e, dir);
            }
            world.PedDamage(e, creator, factor * 250.0f, direction);
        }
        if (creator != -1 && world.IsPed(creator)) {
            world.ReportCrime(e.pedType == 6 ? 5 : 4, e, creator);
        }
        return;
    }

    if (e.type == 4) {
        if ((e.physicalFlags & 0x84) == 0) {
            if (dir.z < 0.1f) {
                dir.z = 0.2f;
            }
            const float approach = (dir.z * e.moveSpeed.z + dir.y * e.moveSpeed.y + dir.x * e.moveSpeed.x) * e.mass;
            if (approach > force * 4.0f) {
                force = Larger(0.0f, force - approach);
            }
            dir = {dir.x * force, dir.y * force, dir.z * force};
            ApplyMoveForce(e, dir);
            const float turn = Smaller(1.0f, e.turnMass / e.mass);
            dir = {dir.x * turn, dir.y * turn, dir.z * turn};
            ApplyTurnForce(e, dir, {0.0f, 0.0f, e.boundRadius * 0.5f});
        }
        world.ObjectDamage(e, factor * 300.0f, creator);
    }
}

std::int32_t ExplosionSector(float coordinate) {
    return static_cast<std::int32_t>(std::floor(coordinate * 0.02f + 60.0f));
}

void TriggerExplosion(const Vector3& point, float radius, float visibleDistance, std::int32_t victim,
                      std::int32_t creator, bool processVehicleBombTimer, float damage, ExplosionTargets& world) {
    const std::int32_t startX = ExplosionSector(point.x - radius);
    const std::int32_t startY = ExplosionSector(point.y - radius);
    const std::int32_t endX = ExplosionSector(radius + point.x);
    const std::int32_t endY = ExplosionSector(radius + point.y);
    std::vector<std::int32_t> ids;
    for (std::int32_t y = startY; y <= endY; ++y) {
        for (std::int32_t x = startX; x <= endX; ++x) {
            for (std::int32_t list = 0; list < 3; ++list) {
                ids.clear();
                world.SectorList(x, y, list, ids);
                for (const std::int32_t id : ids) {
                    ExplosionTarget target;
                    if (!world.Read(id, target)) {
                        continue;
                    }
                    ExplodeTarget(target, point, radius, visibleDistance, victim, creator, processVehicleBombTimer,
                                  damage, world);
                    world.Write(target);
                }
            }
        }
    }
}

bool BlowUpBike(BikeBlowUp& bike) {
    if ((bike.vehicleFlags & 0x200000) == 0) {
        return false;
    }
    bike.moveSpeed.z = bike.moveSpeed.z + 0.13f;
    bike.status = 5;
    bike.physicalFlags |= 0x20000000;
    bike.health = 0.0f;
    bike.bombTimer = 0;
    bike.bombAndLights &= 0xE7;
    bike.vehicleFlags &= ~0x50u;
    return true;
}

void CamShake(CameraShake& shake, float strength, const Vector3& from, const Vector3& source, std::uint32_t now) {
    const float dx = source.x - from.x, dy = source.y - from.y, dz = source.z - from.z;
    const float flat = std::sqrt(dy * dy + dx * dx);
    float distance = std::sqrt(dz * dz + flat * flat);
    if (distance > 100.0f) {
        distance = 100.0f;
    } else if (distance < 0.0f) {
        distance = 0.0f;
    }
    // 1.0 - distance * 0.01 with the exe's double constants, each result rounded to float.
    const float share = static_cast<float>(1.0 - static_cast<double>(static_cast<float>(static_cast<double>(distance) * 0.01)));
    float current = (shake.force - static_cast<float>(now - shake.start) * 0.001f) * share;
    if (!(current < 2.0f)) {
        current = 2.0f;
    } else if (!(current > 0.0f)) {
        current = 0.0f;
    }
    const float wanted = share * strength * 0.35f;
    if (wanted > current) {
        shake.force = wanted;
        shake.start = now;
    }
}

Vector3 CameraShakeOffset(const CameraShake& shake, std::uint32_t now, std::int32_t rand) {
    float strength = shake.force - static_cast<float>(now - shake.start) * 0.00028f;
    if (!(strength < 2.0f)) {
        strength = 2.0f;
    } else if (!(strength > 0.0f)) {
        strength = 0.0f;
    }
    const float scale = strength * 0.1f;
    const std::uint32_t r = static_cast<std::uint32_t>(rand) & 0xFFFF;
    return {static_cast<float>(static_cast<std::int32_t>(r & 0xF) - 7) * scale,
            static_cast<float>(static_cast<std::int32_t>((r >> 4) & 0xF) - 7) * scale,
            static_cast<float>(static_cast<std::int32_t>((r >> 8) & 0xF) - 7) * scale};
}

}

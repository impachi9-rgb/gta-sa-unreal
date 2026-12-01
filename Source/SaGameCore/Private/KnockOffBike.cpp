#include "KnockOffBike.h"

#include "PedJump.h"
#include "PedPhysics.h"
#include "Weather.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

float Dot(const Vector3& a, const Vector3& b) {
    // (a.y * b.y + a.z * b.z) + a.x * b.x: the order 0x6B5B27 and its neighbours load the terms in.
    return (a.y * b.y + a.z * b.z) + a.x * b.x;
}

float SquaredZYX(const Vector3& v) {
    return (v.z * v.z + v.y * v.y) + v.x * v.x;
}

// CPhysical::ApplyMoveForce (0x5429F0) on the ped, through the (x, y, z) overload 0x4ABBA0.
void ApplyMoveForce(PedPhysicsState& ped, float x, float y, float z) {
    if ((ped.physicalFlags & (PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) != 0) {
        return;
    }
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0) {
        z = 0.0f;
    }
    const float inverse = 1.0f / ped.mass;
    ped.moveSpeed.x = x * inverse + ped.moveSpeed.x;
    ped.moveSpeed.y = y * inverse + ped.moveSpeed.y;
    ped.moveSpeed.z = z * inverse + ped.moveSpeed.z;
}

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90): rand() * (1 / 32767) at PC 24.
float RandomInRange(CrtRandom& random, float a, float b) {
    const float r = static_cast<float>(static_cast<double>(random.Next()) *
                                       static_cast<double>(std::bit_cast<float>(0x38000100u))); // 0x858C7C
    return (b - a) * r + a;
}

// fpatan(y over x): the precision control does not round transcendental results, so the angle
// stays exact until the next fadd / fsub (or fstp) rounds it to a float.
double Fpatan(float y, float x) {
    return std::atan2(static_cast<double>(y), static_cast<double>(x));
}

std::uint8_t Status(const VehiclePhysicsState& v) { return v.status; }

bool IsBmx(const VehiclePhysicsState& v) { return v.kind == VehicleKind::Bmx; }

constexpr std::int32_t kAnimNone = 0xBF;
constexpr std::uint8_t kBikeOnSideStand = 0x10, kBikeBurning = 0x40;
constexpr std::uint32_t kCanBeDamaged = 0x200000;     // m_nVehicleFlags bCanBeDamaged (+0x42A bit 0x20)
constexpr std::uint32_t kIsLawEnforcer = 0x1;         // bIsLawEnforcer (+0x428 bit 1)
constexpr std::uint32_t kCollisionProof = 0x100000;   // m_nPhysicalFlags (+0x40) bCollisionProof

}

std::int32_t PedLocalDirection(float x, float y, float currentRotation) {
    // 0x5DEF64: fpatan(-x, y) - m_fCurrentRotation + pi / 4, raised by 2 pi until it is >= 0.
    float angle = static_cast<float>(Fpatan(-x, y) - static_cast<double>(currentRotation));
    angle = angle + std::bit_cast<float>(0x3F490FDBu); // 0x859AB0
    while (angle < 0.0f) {
        angle = angle + std::bit_cast<float>(0x40C90FDBu); // 0x858CBC
    }
    std::int32_t quarter = static_cast<std::int32_t>(angle * std::bit_cast<float>(0x3F22F983u)); // 0x858FB8
    if (quarter > 3) {
        quarter = quarter & 3; // 0x5DEFB3: eax - 4 * ((eax - 4) / 4 + 1)
    }
    return quarter;
}

float PlayerBikeRidingSkill(float stat) {
    const float skill = stat / 1000.0f; // 0x86C2A4
    return 1.0f < skill ? 1.0f : skill;
}

KnockOffBikeEvent RiderAnimsKnockOffEvent(const VehiclePhysicsState& bike, bool driver) {
    KnockOffBikeEvent e;
    e.moveSpeed = bike.moveSpeed;            // EBP = &m_vecMoveSpeed (0x6B73D9)
    e.collisionImpactVelocity = {0.0f, 0.0f, 1.0f};
    e.type = knock_off_type::SkidBackFallR;  // PUSH 0x36
    e.direction = 2;
    e.victimDriver = driver;                 // 1 for the rider, 0 for the passenger (0x6B74C7)
    return e;
}

bool DamageKnockOffRider(const VehiclePhysicsState& bike, float intensity, const Vector3& n,
                         const BikeRiderForKnockOff& driver, const BikeRiderForKnockOff& passenger,
                         bool playerOnStairs, BikeDamageResult& result) {
    // 0x6B5A2B: intensity / m_fMass * 800.
    float force = intensity / bike.mass * 800.0f;
    if (Status(bike) == 0) {
        force = force * 0.75f;
        if (driver.present) {
            force = (1.0f - driver.ridingSkill * 0.5f) * force;
        }
    } else if (driver.present && driver.cantBeKnockedOff != cant_be_knocked_off::AlwaysNormal) {
        force = (1.0f - driver.ridingSkill * std::bit_cast<float>(0x3F19999Au)) * force; // 0.6
    }
    if (!driver.present || !driver.driving || !(force > 10.0f)) {
        return false;
    }
    if (driver.beHitTask && !driver.cop) {
        return false;
    }
    const Matrix& m = bike.matrix;
    // 0x6B5B1D: the forward weight.
    float fwdWeight;
    if (std::fabs(Dot(m.forward, n)) > std::bit_cast<float>(0x3F59999Au)) { // 0.85
        // 0x6B5B4B: (n.y + n.x) * 0 + n.z, 0 when it is under 0 or under 0.85.
        float vertical = (n.y + n.x) * 0.0f + n.z;
        if (!(vertical >= 0.0f) || !(vertical >= std::bit_cast<float>(0x3F59999Au))) {
            vertical = 0.0f;
        }
        fwdWeight = 7.0f * vertical * vertical + std::bit_cast<float>(0x3F19999Au);
    } else {
        fwdWeight = std::bit_cast<float>(0x3F19999Au);
    }
    float backWeight = 1.5f;
    if (m.up.z < 0.0f) {
        fwdWeight = 5.0f;
    }
    float upWeight = std::bit_cast<float>(0x3D4CCCCDu); // 0.05
    if (bike.modelId == 0x1D4) {                        // MODEL_SANCHEZ
        fwdWeight = std::bit_cast<float>(0x3F266666u) * fwdWeight; // 0.65
        upWeight = 0.75f * std::bit_cast<float>(0x3D4CCCCDu);
    } else if (bike.subTypeOverride == 2) {              // m_nVehicleSubType == VEHICLE_QUAD
        backWeight = 2.0f * 1.5f;
        fwdWeight = std::bit_cast<float>(0x3F266666u) * fwdWeight;
        upWeight = 0.75f * std::bit_cast<float>(0x3D4CCCCDu);
    }
    if (driver.present && Dot(m.forward, n) > 0.0f) {
        fwdWeight = (1.0f - driver.ridingSkill * std::bit_cast<float>(0x3F19999Au)) * fwdWeight;
    }
    const float up = Dot(m.up, n);
    const float upPositive = up >= 0.0f ? up : 0.0f;  // 0x6B5C7D: below 0 gives 0
    const float upNegative = up <= 0.0f ? up : 0.0f;  // 0x6B5CBC: above 0 gives 0
    const float right = std::fabs(Dot(m.right, n));
    const float forward = std::fabs(Dot(m.forward, n));
    // 0x6B5D1B: ((|fwd| * fwdWeight + upPositive * upWeight) + |right| * 0.45 - upNegative * back) * force.
    force = (((forward * fwdWeight + upPositive * upWeight) + right * std::bit_cast<float>(0x3EE66666u)) -
             upNegative * backWeight) * force;
    if (driver.player && playerOnStairs) {
        force = 0.0f;
    }
    if (!(force > 75.0f)) {
        if (driver.cantBeKnockedOff != cant_be_knocked_off::AlwaysHard || !(force > 20.0f)) {
            return false;
        }
    }
    if (driver.cantBeKnockedOff == cant_be_knocked_off::Never ||
        (passenger.present && passenger.cantBeKnockedOff == cant_be_knocked_off::Never)) {
        return false;
    }
    // 0x6B5DEE: GetLocalDirection(-n.x, -n.y) of the driver, the passenger takes the same.
    const float dx = n.x * -1.0f, dy = n.y * -1.0f;
    const std::int32_t direction = PedLocalDirection(dx, dy, driver.currentRotation);
    KnockOffBikeEvent e;
    e.moveSpeed = bike.moveSpeed;
    e.collisionImpactVelocity = n;
    e.damageIntensity = intensity;
    e.damage = std::bit_cast<float>(0x3D4CCCCDu) * force; // 0x8712C0
    e.type = knock_off_type::SkidBackFront;
    e.direction = static_cast<std::uint8_t>(direction);
    e.victimDriver = true;
    result.driverEvent = true;
    result.driver = e;
    if (passenger.present) {
        e.victimDriver = false;
        result.passengerEvent = true;
        result.passenger = e;
    }
    result.knockOff = true;
    return true;
}

BikeDamageResult BikeVehicleDamage(VehiclePhysicsState& bike, const BikeDamager& damager,
                                   const BikeRiderForKnockOff& driver, const BikeRiderForKnockOff& passenger,
                                   const BikeDamageWorld& world) {
    BikeDamageResult result;
    // 0x6B8EC0: intensity <= 0 (always, from ProcessControl), m_fDamageIntensity >= 1, bCanBeDamaged.
    if (!(bike.damageIntensity >= 1.0f) || (bike.vehicleFlags & kCanBeDamaged) == 0) {
        return result;
    }
    float damage = bike.damageIntensity;
    if (Status(bike) == 0 && world.progressComplete) {
        damage = damage * 0.5f;
    }
    if ((bike.bike.flags & kBikeOnSideStand) != 0 && damage > 20.0f) {
        bike.bike.flags = static_cast<std::uint8_t>(bike.bike.flags & ~kBikeOnSideStand);
    }
    DamageKnockOffRider(bike, bike.damageIntensity, bike.lastCollisionImpactVelocity, driver, passenger,
                        world.playerOnStairs, result);
    if (damager.type == 2) {
        result.recordedDamager = true;
    }
    if ((bike.physicalFlags & kCollisionProof) != 0) {
        return result;
    }
    if (damager.type == 1 && !(Dot(bike.lastCollisionImpactVelocity, bike.matrix.up) <= std::bit_cast<float>(0x3F19999Au))) {
        return result; // 0x6B8FD4: CVector::DotProduct(normal, up) > 0.6, a landing on a building
    }
    if (damage > 25.0f && Status(bike) != 5) {
        if ((bike.vehicleFlags & kIsLawEnforcer) != 0 && world.playerHasVehicle && damager.playerVehicle &&
            Status(bike) != 4) {
            const Vector3& own = bike.moveSpeed;
            const Vector3& theirs = world.playerVehicleMoveSpeed;
            const float ownSpeed = std::sqrt(own.x * own.x + own.y * own.y + own.z * own.z);
            const float theirSpeed = std::sqrt(theirs.x * theirs.x + theirs.y * theirs.y + theirs.z * theirs.z);
            if (!(theirSpeed < ownSpeed) && theirSpeed > std::bit_cast<float>(0x3DCCCCCDu)) {
                result.wantedLevelNoDrop = true;
            }
        }
        float lost = (damage - 25.0f) * bike.handling.collisionDamageMultiplier;
        if (lost > 0.0f) {
            if (lost > 5.0f && driver.present && damager.type == 2 &&
                (!world.playerVehicle || !damager.createdByMission) && damager.hasDriver) {
                result.driverSays = true;
            }
            const float oldHealth = bike.health;
            const bool takeLess = (bike.vehicleFlags & VehicleFlag::kTakeLessDamage) != 0;
            if (world.playerVehicle) {
                lost = lost * (takeLess ? std::bit_cast<float>(0x3E2AAAABu) : 0.5f); // 1/6
            } else if (takeLess) {
                lost = lost * std::bit_cast<float>(0x3DAAAAABu); // 1/12
            } else if (damager.type != 0 && damager.playerVehicle) {
                lost = lost * std::bit_cast<float>(0x3F2AAAABu); // 2/3
            } else {
                lost = lost * 0.25f;
            }
            bike.health = bike.health - lost;
            result.healthLost = lost;
            if (bike.health <= 1.0f && oldHealth > 1.0f) {
                bike.health = 1.0f;
            }
        }
    }
    if (bike.health < 250.0f && (bike.bike.flags & kBikeBurning) == 0) {
        bike.bike.flags = static_cast<std::uint8_t>(bike.bike.flags | kBikeBurning);
        bike.bike.blowUpTimer = 0.0f;
        result.caughtFire = true;
    }
    return result;
}

bool KnockOffBikeAffectsPed(const KnockOffBikeEvent& event, bool pedAlive, bool pedInVehicle, std::uint8_t bikeStatus,
                            std::uint8_t cantBeKnockedOff) {
    if (!pedAlive || bikeStatus == 12) {
        return false;
    }
    if (cantBeKnockedOff == cant_be_knocked_off::Never && !event.forceKnockOff) {
        return false;
    }
    return pedInVehicle;
}

bool SetKnockOffPedSafePosition(const KnockOffBikeEvent& event, const VehiclePhysicsState& bike,
                                const KnockOffBikeSafePosition& in, PedPhysicsState& ped, KnockOffBikeWorld& world) {
    if (in.vehicleType == 9) {
        ped.matrix = in.seated; // CPed::SetPedPositionInCar with the lean cleared (0x4B4AED)
    }
    // 0x4B4AF2: the bike's heading, turned by pi when it lies upside down.
    const Matrix& m = bike.matrix;
    const double angle = Fpatan(-m.forward.x, m.forward.y);
    float heading = static_cast<float>(angle);
    if (m.up.z < 0.0f) {
        heading = static_cast<float>(angle + static_cast<double>(std::bit_cast<float>(0x40490FDBu))); // 0x858CB8
        // CGeneral::LimitRadianAngle (0x53CB50).
        if (heading < -25.0f) {
            heading = -25.0f;
        } else if (heading > 25.0f) {
            heading = 25.0f;
        }
        while (heading >= std::bit_cast<float>(0x40490FDBu)) heading = heading - std::bit_cast<float>(0x40C90FDBu);
        while (heading < -std::bit_cast<float>(0x40490FDBu)) heading = heading + std::bit_cast<float>(0x40C90FDBu);
    }
    ped.aimingRotation = heading;
    ped.currentRotation = heading;
    SetRotateZOnly(ped.matrix, heading); // CMatrix::SetRotateZOnly (0x59B020), position kept
    if (in.vehicleType == 9 && !event.victimDriver) {
        // 0x4B4B8E: a passenger steps back by (1 - |bike forward . ped forward|) * 0.8.
        const Vector3& f = ped.matrix.forward;
        const float back = (1.0f - std::fabs((m.forward.z * f.z + m.forward.y * f.y) + m.forward.x * f.x)) *
                           std::bit_cast<float>(0x3F4CCCCDu); // 0x858C98
        const Vector3 shift{back * f.x, back * f.y, back * f.z};
        ped.matrix.position = {ped.matrix.position.x - shift.x, ped.matrix.position.y - shift.y,
                               ped.matrix.position.z - shift.z};
    }
    const bool findClosestNode = !(ped.health > 0.0f) || event.forcedPed;
    const Vector3 saved = ped.matrix.position;
    const Vector3& from = m.position;
    bool placed = true;
    if (!world.PedCollides(ped) && world.LineOfSightClear(from, ped.matrix.position)) {
        if (event.type == knock_off_type::SkidBackFront) {
            ped.matrix.position.z = ped.matrix.position.z + 0.5f;
            if (world.PedCollides(ped) || !world.LineOfSightClear(from, ped.matrix.position)) {
                ped.matrix.position = saved;
            }
        }
    } else {
        ped.matrix.position.z = ped.matrix.position.z + std::bit_cast<float>(0x3F19999Au); // 0.6
        if (world.PedCollides(ped) || !world.LineOfSightClear(from, ped.matrix.position)) {
            ped.matrix.position = saved;
            ped.matrix.position.z = ped.matrix.position.z - std::bit_cast<float>(0x3F19999Au);
            if (world.PedCollides(ped) || !world.LineOfSightClear(from, ped.matrix.position)) {
                placed = world.PositionPedOutOfCollision(ped, in.exitDoor, findClosestNode);
                if (!placed) {
                    return false;
                }
            }
        }
    }
    // 0x4B4E3D: bKnockedOffBike, no ground entity, bIsStanding and bWasStanding cleared.
    ped.pedFlags[1] |= PedFlag::kKnockedOffBike;
    ped.pedFlags[0] &= ~(PedFlag::kIsStanding | PedFlag::kWasStanding);
    return placed;
}

std::int32_t KnockOffBikeForcesAndAnims(const KnockOffBikeEvent& e, const VehiclePhysicsState& bike,
                                        std::uint8_t numContactWheels, PedPhysicsState& ped, CrtRandom& random) {
    const float massRatio = ped.mass / bike.mass;
    const Matrix& m = bike.matrix;
    switch (e.type) {
    case knock_off_type::None:
    case knock_off_type::None55:
        ped.moveSpeed = e.moveSpeed;
        return kAnimNone;
    case knock_off_type::SkidBackFront: {
        ped.moveSpeed = e.moveSpeed;
        const float k = IsBmx(bike) ? std::bit_cast<float>(0xBE4CCCCDu) : std::bit_cast<float>(0xBE99999Au);
        ApplyMoveForce(ped, k * e.collisionImpactVelocity.x * massRatio * e.damageIntensity,
                       k * e.collisionImpactVelocity.y * massRatio * e.damageIntensity, 0.0f);
        const float top = IsBmx(bike) ? 6.0f : 5.0f;
        const float lift = RandomInRange(random, 3.0f, top);
        ped.moveSpeed.z = lift * std::bit_cast<float>(0x3C6A0EA1u) + ped.moveSpeed.z; // 1/70
        std::int32_t anim = 0xF;
        switch (e.direction) {
        case 0: anim = 0x1A; break;
        case 1: anim = 0x17; break;
        case 2: anim = 0x18; break;
        case 3: anim = 0x16; break;
        default: break;
        }
        ped.pedFlags[1] |= PedFlag::kKnockedOffBike;
        return anim;
    }
    case knock_off_type::Fall:
        ped.moveSpeed = {bike.moveSpeed.x * 0.2f, bike.moveSpeed.y * 0.2f, 0.0f};
        // The exe stores 0.2 * the z speed, then 0 (0x4B0599).
        return 0x78;
    case knock_off_type::SkidBackFallR: {
        ped.moveSpeed = e.moveSpeed;
        const float z = RandomInRange(random, 3.0f, 5.0f);
        const float k = std::bit_cast<float>(0xBE99999Au); // -0.3, 0x85AB10
        ApplyMoveForce(ped, k * e.collisionImpactVelocity.x * massRatio * e.damageIntensity,
                       k * e.collisionImpactVelocity.y * massRatio * e.damageIntensity, z);
        std::int32_t anim = 0xF;
        switch (e.direction) {
        case 0: anim = 0x1A; break;
        case 1: anim = 0x17; break;
        case 2: anim = 0x6A; break;
        case 3: anim = 0x16; break;
        default: break;
        }
        if (numContactWheels == 0) {
            ped.pedFlags[1] |= PedFlag::kKnockedOffBike;
        }
        return anim;
    }
    default:
        break;
    }
    // The other types (EXPLOSION 0x33 among them) by direction.
    const float speed = SquaredZYX(bike.moveSpeed);
    const float limit = std::bit_cast<float>(0x3DB851ECu); // 0.09, 0x85B324
    switch (e.direction) {
    case 0:
        if (speed < limit) {
            ApplyMoveForce(ped, m.forward.x * -6.0f + m.up.x * 5.0f, m.forward.y * -6.0f + m.up.y * 5.0f,
                           m.forward.z * -6.0f + m.up.z * 5.0f);
        }
        return 0x6A;
    case 1:
    case 2:
        if (!(speed > limit)) {
            ped.moveSpeed = bike.moveSpeed;
            ApplyMoveForce(ped, m.right.x * 8.0f + m.up.x * 4.0f, m.right.y * 8.0f + m.up.y * 4.0f,
                           m.right.z * 8.0f + m.up.z * 4.0f);
            return 0x16;
        }
        ped.moveSpeed = {bike.moveSpeed.x * std::bit_cast<float>(0x3E99999Au),
                         bike.moveSpeed.y * std::bit_cast<float>(0x3E99999Au),
                         bike.moveSpeed.z * std::bit_cast<float>(0x3E99999Au)};
        ApplyMoveForce(ped, m.right.x * 6.0f + m.up.x * 5.0f, m.right.y * 6.0f + m.up.y * 5.0f,
                       m.right.z * 6.0f + m.up.z * 5.0f);
        return 0x19;
    case 3:
        if (speed > limit) {
            ped.moveSpeed = {bike.moveSpeed.x * std::bit_cast<float>(0x3E99999Au),
                             bike.moveSpeed.y * std::bit_cast<float>(0x3E99999Au),
                             bike.moveSpeed.z * std::bit_cast<float>(0x3E99999Au)};
            ApplyMoveForce(ped, m.right.x * -6.0f + m.up.x * 5.0f, m.right.y * -6.0f + m.up.y * 5.0f,
                           m.right.z * -6.0f + m.up.z * 5.0f);
            return 0x1B;
        }
        ped.moveSpeed = bike.moveSpeed;
        ApplyMoveForce(ped, m.right.x * -8.0f + m.up.x * 4.0f, m.right.y * -8.0f + m.up.y * 4.0f,
                       m.right.z * -8.0f + m.up.z * 4.0f);
        return 0x17;
    default:
        return 0xF;
    }
}

KnockOffBikeResponse ComputeKnockOffBikeResponseTask(const KnockOffBikeEvent& e, std::int32_t animId, float health) {
    KnockOffBikeResponse r;
    r.animId = animId;
    r.weapon = e.type;
    if (e.type == knock_off_type::Fall) {
        r.kind = health <= 0.0f ? KnockOffBikeResponse::Kind::Die : KnockOffBikeResponse::Kind::InAirAndLand;
        return r;
    }
    if (health > 0.0f) {
        if (e.type != knock_off_type::None) {
            r.kind = KnockOffBikeResponse::Kind::FallAndGetUp;
            r.downTime = e.time;
        }
        return r;
    }
    // 0x4BA67A: a dead rider without an animation falls by direction.
    if (animId == kAnimNone) {
        switch (e.direction) {
        case 0: r.animId = 0x6A; break;
        case 1: case 2: r.animId = 0x19; break;
        case 3: r.animId = 0x1B; break;
        default: break;
        }
    }
    r.kind = KnockOffBikeResponse::Kind::Die;
    return r;
}

}

// CPed::KillPedWithCar (0x5F0360) and the vehicle case of
// CCollisionEventScanner::ScanForCollisionEvents (0x604500), from the gta_sa.exe 1.0 US
// disassembly. Floats are rounded where the exe stores them; values the x87 keeps on its stack
// at precision control 24 are floats with a wider exponent, which these speeds never need.
#include "CarHitsPed.h"

#include "ObjectPhysicsInternal.h"
#include "PedJump.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

using pedphys::GetLocalDirection;
using pedphys::IsPlayer;

constexpr std::uint32_t kPedTypeCop = 6;
constexpr std::int32_t kTaskDieInCar = 0xDA;    // returns at once (0x5F03BE)
constexpr float kPi = 3.1415927f;               // 0x858CB8

Vector3 Add(const Vector3& a, const Vector3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vector3 Sub(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
// operator*(float, CVector) (0x40FE90) and operator*(CVector, float) (0x40FEC0).
Vector3 Scale(const Vector3& v, float s) { return {s * v.x, s * v.y, s * v.z}; }
// DotProduct (0x40FDB0): (a.z*b.z + a.y*b.y) + a.x*b.x.
float DotZYX(const Vector3& a, const Vector3& b) { return a.z * b.z + a.y * b.y + a.x * b.x; }
// The inlined order (a.y*b.y + a.z*b.z) + a.x*b.x.
float DotYZX(const Vector3& a, const Vector3& b) { return a.y * b.y + a.z * b.z + a.x * b.x; }
// CVector::MagnitudeSqr (0x406DA0) and Magnitude (0x4082C0): (x*x + y*y) + z*z.
float MagnitudeSqr(const Vector3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
float Magnitude(const Vector3& v) { return std::sqrt(MagnitudeSqr(v)); }
// 0x404330: the first argument unless it is not below the second.
float Lesser(float a, float b) { return a < b ? a : b; }

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v) {
    const float squared = MagnitudeSqr(v);
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

// The vehicle as a CPhysical body for CPhysical::ApplyForce.
objphys::Body CarBody(CarHitVehicle& car) {
    objphys::Body b;
    b.id = car.entity;
    b.m = &car.matrix;
    b.move = &car.moveSpeed;
    b.turn = &car.turnSpeed;
    b.frictionMove = &car.moveSpeed;
    b.frictionTurn = &car.turnSpeed;
    b.mass = &car.mass;
    b.turnMass = &car.turnMass;
    b.entityFlags = &car.entityFlags;
    b.physicalFlags = &car.physicalFlags;
    b.centreOfMass = car.centreOfMass;
    return b;
}

PedDamageEvent MakeEvent(const CarHitPed& p, const CarHitVehicle& car, std::int32_t weapon, std::uint8_t side) {
    PedDamageEvent e; // CEventDamage(car, time, weapon, PED_PIECE_TORSO, side, false, bInVehicle) (0x4AD830)
    e.source = car.entity;
    e.sourceType = DamageSource::Vehicle;
    e.startTime = p.timeInMilliseconds;
    e.weapon = weapon;
    e.piece = ped_piece::Torso;
    e.direction = side;
    return e;
}

// The world the damage code reads, with the vehicle as the source.
PedDamageWorld& DamageWorld(CarHitPed& p, const CarHitVehicle& car) {
    p.damage.timeInMilliseconds = p.timeInMilliseconds;
    p.damage.attacker = {};
    p.damage.attacker.isFocusPlayerVehicle = car.isPlayerVehicle;
    return p.damage;
}

// 0x5F1132: the ped slows the vehicle down. diff is ped position - vehicle position.
void SlowVehicle(const PedPhysicsState& ped, CarHitVehicle& car, const Vector3& diff) {
    const Matrix& m = car.matrix;
    const float along = DotYZX(diff, m.up);
    const Vector3 flat = Sub(diff, Scale(m.up, along));
    Vector3 n = flat;
    Normalise(n);
    const float approach = DotYZX(n, car.moveSpeed);
    if ((ped.pedFlags[1] & PedFlag::kKnockedUpIntoAir) == 0) {
        n.z = n.z - 0.2f;
    }
    // 0x8D22AC / 0x8D22A8: a bike loses three quarters of the approach speed, others half.
    const float share = approach * (car.vehicleType == PedVehicleType::kBike ? -0.75f : -0.5f);
    const Vector3 point{flat.x * 0.25f, flat.y * 0.25f, flat.z * 0.25f};
    const float light = Lesser(1.0f, car.mass / 1600.0f);
    const float force = Lesser(car.mass, 1600.0f) * light * share;
    objphys::Body body = CarBody(car);
    objphys::ApplyForce(body, {n.x * force, n.y * force, force * n.z}, point, true);
}

// CEventGroup::Add (0x4AB420) of the event.
void AddEvent(CarHitPed& p, const PedDamageEvent& event, CarHitEffects& effects) {
    effects.events.push_back(event);
    p.intelligence.AddDamageEvent(event, p.damage);
}

}

void KillPedWithCar(CarHitPed& p, CarHitVehicle& car, float intensity, bool playAnimation, CarHitEffects& effects) {
    PedPhysicsState& ped = p.ped;
    ++effects.killCalls;
    // 0x5F0380: a ped that lies falling or dying only starts to ignore the vehicle.
    const std::int32_t task = p.intelligence.SimplestActiveTaskType();
    if (task == task_type::SimpleFall || task == task_type::SimpleDie) {
        if (ped.entityIgnoredCollision < 0 || car.status == 0) {
            ped.entityIgnoredCollision = car.entity;
        }
        return;
    }
    if (task == kTaskDieInCar) {
        return;
    }
    // 0x5F03C9: standing on a vehicle - never on a boat, never the player; else the ped's own
    // boat or plane.
    if (p.contactIsVehicle) {
        if (p.contactVehicleType == PedVehicleType::kBoat || IsPlayer(ped)) {
            return;
        }
    } else if (ped.vehicle >= 0 && ped.vehicle == car.entity &&
               (car.vehicleType == PedVehicleType::kBoat || car.vehicleSubType == 4)) {
        return;
    }
    // 0x5F042B: a ped diving out of this vehicle's way while it crawls.
    if (p.divingFromVehicle && MagnitudeSqr(car.moveSpeed) < 0.0225f) {
        return;
    }
    const Matrix& m = car.matrix;
    Vector3 diff = Sub(ped.matrix.position, m.position);
    PedDamageWorld& world = DamageWorld(p, car);
    const bool player = IsPlayer(ped);

    if (intensity > 12.0f && !player) {
        // 0x5F04E7: knocked down for good (1000 damage): onto the bonnet, run over or hit by a side.
        std::uint8_t carSide = 0;   // 1 bonnet, 2 run over, 3 / 4 the vehicle's sides
        const std::uint8_t roll = static_cast<std::uint8_t>(p.rand() & 3);
        std::int32_t weapon = weapon_type::RammedByCar;
        if (car.isPlayerVehicle) {
            // 0x5F0512: CPad::StartShake(40000 / frequency, frequency).
            const float inverse = 1.0f / car.mass;
            float frequency = Magnitude(car.moveSpeed) * inverse * 200000.0f + 80.0f;
            if (frequency > 250.0f) {
                frequency = 250.0f;
            }
            const auto byte = static_cast<std::uint8_t>(static_cast<std::int64_t>(frequency));
            effects.padShake = true;
            effects.padShakeFrequency = byte;
            effects.padShakeDuration = byte != 0 ? 40000 / byte : 0;
        }
        ped.pedFlags[0] &= ~PedFlag::kIsStanding;
        std::int32_t side = GetLocalDirection(-car.moveSpeed.x, -car.moveSpeed.y, ped.currentRotation);
        const float localX = DotZYX(diff, m.right);
        const float localZ = DotZYX(diff, m.up);
        bool runOver = false;       // the ped takes 0.9 of the vehicle's speed (0x5F0B6F)
        bool bonnet = false;
        if (car.vehicleSubType == PedVehicleType::kTrain) {
            carSide = 2;
            runOver = true;
        } else if (!(DotZYX(car.moveSpeed, m.forward) < 0.0f)) {
            // A vehicle that reverses only does the damage.
            const float absX = localX < 0.0f ? -localX : localX;
            if (absX > car.boxMax.x * 0.99f) {
                carSide = localX > 0.0f ? 4 : 3;
                const float localY = DotZYX(diff, m.forward);
                runOver = std::fabs(localY) < car.boxMax.y * 0.85f;
            } else if ((roll != 0 && (!(localZ > 0.1f) || roll <= 1)) || (car.handlingModelFlags & 8u) != 0) {
                carSide = 2;
                runOver = true;
            } else {
                bonnet = true;
            }
        }
        if (bonnet) {
            // 0x5F071C: thrown over the bonnet. The height to clear and the length to travel
            // depend on the vehicle's pitch.
            carSide = 1;
            float topZ, length;
            if (m.forward.z < -0.2f) {
                topZ = (m.position.z + car.boxMax.z * m.up.z) + car.boxMin.y * m.forward.z;
                length = car.boxMax.y - car.boxMin.y;
            } else if (m.forward.z > 0.1f) {
                topZ = (m.position.z + car.boxMax.z * m.up.z) + car.boxMax.y * m.forward.z;
                length = car.boxMax.y;
                float& z = ped.matrix.position.z;
                if (topZ - z > 0.0f) {
                    z = (topZ - z) * 0.5f + z;
                    topZ = (topZ - z) * 0.25f + topZ;
                }
            } else {
                topZ = m.position.z + car.boxMax.z * m.up.z;
                length = car.boxMax.y;
            }
            const float speed = Magnitude(car.moveSpeed);
            const float time = length / speed;
            float lift = (topZ - ped.matrix.position.z) / time;
            // (rand & 0xFF) * 0.002 + 1.5 with the binary64 constants at 0x8631F8 and 0x86C680.
            const float byte = static_cast<float>(p.rand() & 0xFF);
            lift = (pedphys::MulPow(0.002, byte) + 1.5f) * lift;
            Vector3 n = car.moveSpeed;
            Normalise(n);
            const Vector3 along = Scale(n, lift * 0.2f);
            ped.moveSpeed = {along.x, along.y, along.z + lift};
            side += 2;
            if (side > 3) {
                side -= 4;
            }
            if (car.vehicleType == PedVehicleType::kAutomobile && car.bonnetWouldFly) {
                // 0x5F09F9: the open bonnet flies off with the ped's speed and a spin.
                const Vector3 sideways = Scale(m.right, 0.1f);
                const Vector3 upwards = Scale(m.up, 0.5f);
                effects.bonnetRemoved = true;
                effects.bonnetMoveSpeed = (p.rand() & 1) != 0 ? Add(Add(ped.moveSpeed, sideways), upwards)
                                                            : Add(Sub(ped.moveSpeed, sideways), upwards);
                effects.bonnetTurnForce = Scale(m.up, 10.0f);
                effects.bonnetTurnPoint = m.forward;
            }
            diff = Sub(ped.matrix.position, m.position);
            if (world.knockDownPeds) {
                effects.vehicleAudio.push_back(0x7A);
            }
        } else {
            if (runOver) {
                weapon = weapon_type::RunOverByCar;
                ped.moveSpeed = Scale(car.moveSpeed, 0.9f);
                ped.moveSpeed.z = 0.0f;
                if (side == 1 || side == 3) {
                    side = 2;
                }
            }
            if (world.knockDownPeds) {
                effects.vehicleAudio.push_back(0x77);
            }
        }
        if (car.hasDriver) {
            effects.crime = ped.pedType == static_cast<std::int32_t>(kPedTypeCop) ? 11 : 10;
        }
        PedDamageEvent event = MakeEvent(p, car, weapon, static_cast<std::uint8_t>(side));
        // 0x5F0C46: the clip by the side the ped was hit on (the jump table at 0x5F130C).
        const std::uint8_t pick = static_cast<std::uint8_t>(p.rand() & 3);
        std::int32_t animId = 191;
        switch (side) {
        case 0:
            animId = carSide == 3 && pick > 1 ? 0x19 : carSide == 4 && pick > 1 ? 0x1B : 0x18;
            break;
        case 1:
            animId = 0x16;
            break;
        case 2:
            animId = carSide == 3 && pick > 1 ? 0x16 : carSide == 4 && pick > 1 ? 0x17 : 0x1A;
            break;
        case 3:
            animId = 0x17;
            break;
        default:
            break;
        }
        if (DamageAffectsPed(ped, event, world)) {
            float blend, speed = 1.0f;
            const float carSpeed = Magnitude(car.moveSpeed);
            if (weapon == weapon_type::RammedByCar) {
                blend = carSpeed * 8.0f + 4.0f;
            } else {
                blend = carSpeed * 12.0f + 4.0f;
                speed = carSpeed * 16.0f + 1.0f;
            }
            world.said = -1;
            ComputeDamageResponse(ped, event, 1000.0f, false, true, world);
            if (world.said >= 0) {
                effects.said.push_back(world.said);
            }
            event.animGroup = 0;
            event.animId = animId;
            event.animBlend = blend;
            event.animSpeed = speed;
            (void)playAnimation; // true would blend the clip at once (0x5F0D62); no call site passes it
            AddEvent(p, event, effects);
            if (ped.entityIgnoredCollision < 0) {
                ped.entityIgnoredCollision = car.entity;
            }
            if (carSide == 1) {
                ped.pedFlags[1] |= PedFlag::kKnockedUpIntoAir;
            } else {
                ped.pedFlags[1] &= ~PedFlag::kKnockedUpIntoAir;
            }
            p.intelligence.alreadyHitByCar = true;
        } else {
            ped.pedFlags[1] &= ~PedFlag::kKnockedUpIntoAir;
        }
        effects.said.push_back(0x156);
        SlowVehicle(ped, car, diff);
        return;
    }

    // 0x5F0E0D: a light hit (30 damage; 150 for the player under a train). Pressed down from above
    // it takes an intensity above 3; otherwise above 6, and above 10 for the player.
    const bool fromAbove = ped.lastCollisionImpactVelocity.z < -0.8f;
    if (!(fromAbove && intensity > 3.0f)) {
        if (!(intensity > 6.0f)) {
            return;
        }
        if (player && !(intensity > 10.0f)) {
            return;
        }
    }
    ped.pedFlags[0] &= ~PedFlag::kIsStanding;
    const std::uint8_t side = GetLocalDirection(-car.moveSpeed.x, -car.moveSpeed.y, ped.currentRotation);
    const bool train = car.vehicleSubType == PedVehicleType::kTrain;
    const float damage = player && train ? 150.0f : 30.0f;
    PedDamageEvent event = MakeEvent(p, car, weapon_type::RammedByCar, side);
    if (DamageAffectsPed(ped, event, world)) {
        world.said = -1;
        ComputeDamageResponse(ped, event, damage, false, true, world);
        if (world.said >= 0) {
            effects.said.push_back(world.said);
        }
        event.animGroup = 0;
        event.animId = side + 0x18;
        event.animBlend = 8.0f;
        event.animSpeed = 1.0f;
        AddEvent(p, event, effects);
        // 0x5F0FBF: the player keeps colliding unless it is against a wall, under a train or
        // pressed from above.
        if (!player || ped.HasHitWall() || train || fromAbove) {
            ped.entityIgnoredCollision = car.entity;
        }
        p.intelligence.alreadyHitByCar = true;
    }
    ped.pedFlags[1] &= ~PedFlag::kKnockedUpIntoAir;
    if (train) {
        if (ped.HasHitWall()) {
            ped.moveSpeed = {};
        } else {
            Vector3 n = car.moveSpeed;
            Normalise(n);
            const float along = DotYZX(n, ped.moveSpeed);
            ped.moveSpeed = Sub(ped.moveSpeed, {n.x * along, n.y * along, n.z * along});
            ped.moveSpeed = Add(Scale(car.moveSpeed, 0.3f), ped.moveSpeed);
        }
    } else if (!ped.HasHitWall()) {
        ped.moveSpeed = Scale(car.moveSpeed, 0.75f);
    }
    ped.moveSpeed.z = 0.0f;
    if (world.knockDownPeds) {
        effects.vehicleAudio.push_back(0x79);
    }
    effects.said.push_back(0x159);
    SlowVehicle(ped, car, diff);
}

bool ScanVehicleCollisionEvent(CarHitPed& p, CarHitVehicle& car, CarHitEffects& effects) {
    PedPhysicsState& ped = p.ped;
    // 0x604523: no damage entity or no intensity - only the flag is cleared (0x6052C4).
    if (ped.damageEntity < 0 || ped.damageIntensity == 0.0f) {
        p.intelligence.alreadyHitByCar = false;
        return false;
    }
    const auto leave = [&] {
        p.intelligence.alreadyHitByCar = false;
        return true;
    };
    if (p.intelligence.alreadyHitByCar) {
        return leave(); // 0x60459D: the vehicle's own pass has knocked the ped down already
    }
    const bool player = IsPlayer(ped);
    const bool standing = ped.IsStanding();
    const float speedSqr = MagnitudeSqr(car.moveSpeed);
    // 0x6045D8: a train that cannot be pushed runs over a stuck ped standing on the ground.
    if (car.vehicleSubType == PedVehicleType::kTrain &&
        (car.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0 &&
        (ped.entityFlags & PedEntityFlag::kIsStuck) != 0 && standing && ped.standingOnEntity < 0 &&
        speedSqr > 0.0001f) {
        KillPedWithCar(p, car, 15.0f, false, effects);
    }
    // 0x604624: the thresholds at 0x86C920 (and 0x86C924 for a vehicle with a trailer) are both 0.0025.
    if (!(speedSqr > 0.0025f)) {
        // 0x604A17: a slow vehicle only makes a ped that is not the player walk round it.
        if (!player) {
            ++effects.vehicleCollisionEvents;
        }
        return leave();
    }
    float intensity = ped.damageIntensity;
    if (standing) {
        // 0x60464A: a ped walking into the vehicle hits it softer by its own push
        // (m_vecAnimMovingShift, +0x550, of the last frame).
        const Vector3& n = ped.lastCollisionImpactVelocity;
        const float push = n.y * ped.animMovingShiftY + n.x * ped.animMovingShiftX;
        if (push < 0.0f) {
            const float reduced = push * ped.mass + intensity;
            intensity = 0.0f <= reduced ? reduced : 0.0f;
        }
    }
    if (!player) {
        // 0x6049FB: the unreduced intensity.
        KillPedWithCar(p, car, ped.damageIntensity, false, effects);
        return leave();
    }
    if (intensity > 20.0f) {
        intensity = 20.0f;
    }
    // 0x6046C2: which way the vehicle has to move to count: towards the ped at its ends, sideways
    // at its sides. The ends are the angles within atan2(width, length) of its axis.
    const Matrix& m = car.matrix;
    const float heading = static_cast<float>(std::atan2(-static_cast<double>(m.forward.x), static_cast<double>(m.forward.y)));
    const float half = 1.0f / 2.0f;
    const Vector3 centreLocal{half * (car.boxMin.x + car.boxMax.x), half * (car.boxMin.y + car.boxMax.y),
                              half * (car.boxMax.z + car.boxMin.z)};
    const Vector3 centre = TransformPoint(m, centreLocal);
    const Vector3 toCentre = Sub(centre, ped.matrix.position);
    const double bearing = std::atan2(-static_cast<double>(toCentre.x), static_cast<double>(toCentre.y));
    // CGeneral::LimitRadianAngle (0x53CB50) of heading - bearing, rounded once by the fsub.
    float relative = static_cast<float>(static_cast<double>(heading) - bearing);
    if (relative < -25.0f) {
        relative = -25.0f;
    } else if (relative > 25.0f) {
        relative = 25.0f;
    }
    while (relative >= kPi) {
        relative = relative - 6.2831855f;
    }
    while (relative < -kPi) {
        relative = relative + 6.2831855f;
    }
    const float corner = static_cast<float>(std::atan2(static_cast<double>(car.boxMax.x - car.boxMin.x),
                                                       static_cast<double>(car.boxMax.y - car.boxMin.y)));
    Vector3 away = Sub(ped.matrix.position, m.position);
    Normalise(away);
    const float absolute = std::fabs(relative);
    float approach;
    if (absolute < corner || absolute > kPi - corner) {
        approach = DotYZX(away, car.moveSpeed);
    } else if (relative > 0.0f) {
        approach = DotZYX(Scale(m.right, -1.0f), car.moveSpeed);
    } else {
        // 0x604886: the branch for a ped facing along the vehicle's side stores nothing that is
        // read again (0x6048D7); the sideways speed decides.
        approach = DotZYX(m.right, car.moveSpeed);
    }
    if (approach > 0.1f) {
        KillPedWithCar(p, car, intensity, false, effects);
    }
    return leave();
}

}

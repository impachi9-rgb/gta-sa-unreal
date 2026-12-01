#include "VehiclePhysics.h"
#include "ObjectDamage.h"
#include "ObjectPhysicsInternal.h"

#include <bit>
#include <cmath>

// The CPhysical collision responses with a CObject (or, for the soft responses, the ped) as
// `this`, from the gta_sa.exe 1.0 US disassembly. Sums of three products keep the operand
// order of the exe; values the exe keeps on the x87 stack go through X().
namespace sa::objphys {
namespace {

using pedphys::CrossProduct;

constexpr std::uint8_t kWeaponUnidentified = 0x37;

Vector3 Sub(const Vector3& a, const Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vector3 Scale(const Vector3& v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}

// SquaredMagnitude (0x406DA0) on the stack: (x*x + y*y) + z*z.
double Squared(const Vector3& v) {
    return X(X(X(double{v.x} * v.x) + X(double{v.y} * v.y)) + X(double{v.z} * v.z));
}

// 1 / (squared / turn mass + 1 / mass), the effective mass at a point, stored as a float.
float PointMass(double squared, float turnMass, float mass) {
    return static_cast<float>(X(1.0 / X(X(squared / turnMass) + X(1.0 / mass))));
}

// The same with mass factors: 1 / (sq / (f * turn mass) + 1 / (f * mass)), the move term
// left out for a door (bDisableMoveForce).
float FactoredMass(double squared, float factor, float turnMass, float mass, bool door) {
    double sum = X(squared / (factor * turnMass));
    if (!door) {
        sum = X(sum + X(1.0 / (factor * mass)));
    }
    return static_cast<float>(X(1.0 / sum));
}

Vector3 Offset(const Body& b, const Vector3& point) {
    const Vector3& p = b.m->position;
    return {point.x - p.x, point.y - p.y, point.z - p.z};
}

// (a.y*n.y + a.z*n.z) + a.x*n.x
float DotYZX(const Vector3& a, const Vector3& n) {
    return (a.y * n.y + a.z * n.z) + a.x * n.x;
}

// (a.z*n.z + a.y*n.y) + a.x*n.x
float DotZYX(const Vector3& a, const Vector3& n) {
    return (a.z * n.z + a.y * n.y) + a.x * n.x;
}

bool Stuck(const Body& b) {
    return (*b.entityFlags & PedEntityFlag::kIsStuck) != 0;
}

bool HitWall(const Body& b) {
    return (*b.entityFlags & PedEntityFlag::kHasHitWall) != 0;
}

bool Safe(const Body& b) {
    return (*b.entityFlags & PedEntityFlag::kIsInSafePosition) != 0;
}

}

void UnsetIsInSafePosition(PedPhysicsWorld& world, Body& e) {
    if ((*e.entityFlags & PedEntityFlag::kIsInSafePosition) != 0) {
        if (e.object) {
            ObjectUnsetIsInSafePosition(world, e.id);
        } else if (e.vehicle) {
            // CPhysical::UnsetIsInSafePosition of a vehicle (its CPhysical::ApplySpeed) is not
            // ported; the host keeps vehicles out of a safe position while peds collide.
            ++world.unportedResponses;
        } else if (e.car) {
            vehphys::CarUnsetIsInSafePosition(*e.carWorld, *e.car);
        } else {
            // CPhysical::UnsetIsInSafePosition (0x548320) for the ped: CPhysical::ApplySpeed of
            // a ped is ApplyMoveSpeed and ApplyTurnSpeed, then the time step is kept >= 1e-5.
            PedPhysicsState& ped = *e.ped;
            const auto negate = [](Vector3& v) { v = {v.x * -1.0f, v.y * -1.0f, v.z * -1.0f}; };
            negate(ped.moveSpeed);
            negate(ped.turnSpeed);
            pedphys::Context c{world, ped};
            const float old = world.timeStep;
            pedphys::ApplySpeed(c);
            world.timeStep = old > std::bit_cast<float>(0x3727C5ACu) ? old : std::bit_cast<float>(0x3727C5ACu);
            negate(ped.moveSpeed);
            negate(ped.turnSpeed);
            ped.entityFlags &= ~PedEntityFlag::kIsInSafePosition;
        }
    }
}

namespace {

void UnsetSafe(PedPhysicsWorld& world, Body& e) {
    UnsetIsInSafePosition(world, e);
}

// The model effects of an object knocked loose by another body (0x548F45 / 0x54A82B):
// fire hydrants and parking meters, then bIsExploded.
void KnockedLoose(PedPhysicsWorld& world, Body& e, bool explodedUnlessCausesExplosion) {
    PedPhysicsObject& o = *e.object;
    const bool exploded = (o.objectFlags & PedObjectFlag::kIsExploded) != 0;
    if (o.fireHydrant && !exploded) {
        world.objectEffects.push_back({PedObjectEffect::Kind::WaterHydrant, e.id, e.m->position});
        o.objectFlags |= PedObjectFlag::kIsExploded;
    } else if (o.parkingMeter && !exploded) {
        world.objectEffects.push_back({PedObjectEffect::Kind::Money, e.id, e.m->position});
        o.objectFlags |= PedObjectFlag::kIsExploded;
    } else if (explodedUnlessCausesExplosion ? o.info.causesExplosion == 0 : !o.atomicModel) {
        o.objectFlags |= PedObjectFlag::kIsExploded;
    }
}

// The mass factors and flags that ApplyCollision (0x548680) and ApplySoftCollision (0x54A2C0)
// set up at their start.
struct Factors {
    float thisFactor{1.0f};
    float entityFactor{1.0f};
    bool entityPedOnThis{};
    bool thisPedOnEntity{};
    bool entityForceDisabled{};
    Vector3 thisCom{};
    Vector3 entityCom{};
};

}

bool ApplyCollisionAlt(PedPhysicsWorld&, Body& b, const ColPoint& point, float& intensity, Vector3& outMove,
                       Vector3& outTurn) {
    Trace("Alt", b);
    const Vector3& n = point.normal;
    const Vector3 d = Offset(b, point.point);
    const Vector3 s = GetSpeed(b, d);
    const float dot = (n.x * s.x + s.z * n.z) + n.y * s.y;
    if (!(dot < 0.0f)) {
        return false;
    }
    const Vector3 com = b.Has(PedPhysicalFlag::kInfiniteMass) ? Vector3{} : CentreOfMassWorld(b);
    const float mass = PointMass(Squared(CrossProduct(Sub(d, com), n)), *b.turnMass, *b.mass);
    // 0x5450A1: the object case also computes a -0.98 response for a slow uncontacted object,
    // but the elasticity response below always replaces it (only the audio sees it).
    intensity = -(((*b.elasticity + 1.0f) * mass) * dot);
    const Vector3 force{n.x * intensity, n.y * intensity, n.z * intensity};
    if (b.Has(PedPhysicalFlag::kDisableZ | PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        ApplyForce(b, force, d, true);
        return true;
    }
    const float inverse = 1.0f / *b.mass;
    outMove = {force.x * inverse + outMove.x, force.y * inverse + outMove.y, force.z * inverse + outMove.z};
    const Vector3 cross = CrossProduct(Sub(d, CentreOfMassWorld(b)), force);
    const float inverseTurn = 1.0f / *b.turnMass;
    outTurn = {cross.x * inverseTurn + outTurn.x, cross.y * inverseTurn + outTurn.y,
               cross.z * inverseTurn + outTurn.z};
    return true;
}

bool ApplyFriction(PedPhysicsWorld& world, Body& b, float friction, const ColPoint& point) {
    Trace("Friction1", b);
    if (b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        return false;
    }
    const Vector3& n = point.normal;
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        // 0x5454DC, as the ped's port (PedPhysicsCollision.cpp).
        const Vector3& v = *b.move;
        const double dot = X(X(X(double{v.z} * n.z) + X(double{v.y} * n.y)) + X(double{v.x} * n.x));
        const double dnx = X(dot * n.x);
        const float dny = static_cast<float>(X(dot * n.y));
        const float dnz = static_cast<float>(X(dot * n.z));
        const double tx = X(v.x - dnx), ty = X(double{v.y} - dny), tz = X(double{v.z} - dnz);
        const double stacked = X(std::sqrt(X(X(X(tz * tz) + X(ty * ty)) + X(tx * tx))));
        const float length = static_cast<float>(stacked);
        if (!(stacked > 0.0)) {
            return false;
        }
        const double inverse = X(1.0 / length);
        const float dirX = static_cast<float>(X(inverse * tx));
        const double dirY = X(ty * inverse);
        const float limit = static_cast<float>(-X(X(X(double{world.timeStep} / *b.mass) * friction)));
        double speed = -double{length};
        if (!(speed >= limit)) {
            speed = limit;
        }
        const float fx = static_cast<float>(X(dirX * speed));
        b.frictionMove->x = static_cast<float>(X(double{fx} + b.frictionMove->x));
        b.frictionMove->y = static_cast<float>(X(X(dirY * speed) + b.frictionMove->y));
        return true;
    }
    // 0x5455C0: a body that turns.
    const Vector3 d = Offset(b, point.point);
    const Vector3 s = GetSpeed(b, d);
    const double dot = X(X(X(double{s.y} * n.y) + X(double{s.z} * n.z)) + X(double{s.x} * n.x));
    const double dnx = X(dot * n.x);
    const float dny = static_cast<float>(X(dot * n.y));
    const float dnz = static_cast<float>(X(dot * n.z));
    const double tx = X(s.x - dnx);
    const float ty = static_cast<float>(X(double{s.y} - dny));
    const double tz = X(double{s.z} - dnz);
    const double stacked = X(std::sqrt(X(X(X(tz * tz) + X(double{ty} * ty)) + X(tx * tx))));
    const float length = static_cast<float>(stacked);
    if (!(stacked > 0.0)) {
        return false;
    }
    const double inverse = X(1.0 / length);
    const Vector3 dir{static_cast<float>(X(inverse * tx)), static_cast<float>(X(ty * inverse)),
                      static_cast<float>(X(tz * inverse))};
    const Vector3 cross = CrossProduct(Sub(d, CentreOfMassWorld(b)), dir);
    const double sq = Squared(cross);
    double change = -X(X(1.0 / X(X(sq / *b.turnMass) + X(1.0 / *b.mass))) * length);
    const float negative = -friction;
    if (!(change >= negative)) {
        change = negative;
    }
    const Vector3 force{static_cast<float>(X(dir.x * change)), static_cast<float>(X(dir.y * change)),
                        static_cast<float>(X(dir.z * change))};
    ApplyFrictionForce(b, force, d);
    // 0x5457A6: sparks from metal on a hard surface (g_fx.AddSparks) are the host's.
    return true;
}

bool ApplyCollisionOne(PedPhysicsWorld& world, Body& b, const ColPoint& point, float& intensity, const Body* entity) {
    Trace("Collision1", b);
    const Vector3& n = point.normal;
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        const Vector3& v = *b.move;
        const float dot = (v.z * n.z + v.y * n.y) + n.x * v.x;
        if (!(dot < 0.0f)) {
            return false;
        }
        intensity = -(dot * *b.mass);
        ApplyMoveForce(b, {intensity * n.x, intensity * n.y, intensity * n.z});
        if (entity) {
            // 0x543676 with the impulse over m_fMass.
            ReportCollisionAudio(world, b, *entity, point.surfaceA, point.surfaceB, point, intensity / *b.mass);
        }
        return true;
    }
    const Vector3 d = Offset(b, point.point);
    const Vector3 s = GetSpeed(b, d);
    const float dot = (n.y * s.y + n.x * s.x) + s.z * n.z;
    if (!(dot < 0.0f)) {
        return false;
    }
    // 0x543727: the squared length of cross(point - centre of mass, normal); gta-reversed
    // squares the normal instead.
    const Vector3 cross = CrossProduct(Sub(d, CentreOfMassWorld(b)), n);
    const float mass = PointMass(Squared(cross), *b.turnMass, *b.mass);
    intensity = -(((*b.elasticity + 1.0f) * mass) * dot);
    if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ApplyForce(b, {n.x * intensity, n.y * intensity, n.z * intensity}, d, true);
    }
    if (entity) {
        // 0x543676 with the impulse over the effective mass.
        ReportCollisionAudio(world, b, *entity, point.surfaceA, point.surfaceB, point, intensity / mass);
    }
    return true;
}

bool ApplySoftCollisionOne(PedPhysicsWorld& world, Body& b, const ColPoint& point, float& intensity) {
    Trace("Soft1", b);
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        ApplyCollisionOne(world, b, point, intensity, nullptr);
    }
    const Vector3& n = point.normal;
    const Vector3 d = Offset(b, point.point);
    const Vector3 s = GetSpeed(b, d);
    const float dot = (s.y * n.y + s.z * n.z) + s.x * n.x;
    const Vector3 com = b.Has(PedPhysicalFlag::kInfiniteMass) ? Vector3{} : CentreOfMassWorld(b);
    const float mass = PointMass(Squared(CrossProduct(Sub(d, com), n)), *b.turnMass, *b.mass);
    // 0x543C18 (the car line branch for pieces 13..16 of a car is not reachable).
    const float depth = 0.5f >= point.depth ? point.depth : 0.5f;
    intensity = ((depth * world.timeStep) * 2.0f) * mass * 0.008f;
    if (!(dot < 0.0f)) {
        intensity = 0.0f;
        return false;
    }
    intensity = intensity - (mass * dot) * std::bit_cast<float>(0x3F733333u);  // 0.95
    if (intensity == 0.0f) {
        return false;
    }
    ApplyForce(b, {n.x * intensity, n.y * intensity, n.z * intensity}, d, true);
    if (intensity < 0.0f) {
        intensity = intensity * -1.0f;
    }
    return true;
}

namespace {

Factors MakeFactors(Body& b, Body& e, bool soft) {
    Factors f;
    const bool eTurnless = e.Has(PedPhysicalFlag::kDisableTurnForce);
    const std::uint32_t thisLimits = soft ? (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass)
                                          : PedPhysicalFlag::kDisableMoveForce;
    if (eTurnless && !b.Has(thisLimits)) {
        f.thisFactor = 10.0f;
        if (e.ped && e.ped->standingOnEntity == b.id) {
            f.entityPedOnThis = true;
        }
    } else {
        f.thisFactor = b.Has(0x1) ? 2.0f : 1.0f;
    }
    const std::uint32_t entityLimits = soft ? (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass)
                                            : PedPhysicalFlag::kDisableMoveForce;
    bool heavy = false;
    const float vehicleFactor = b.ped ? pedphys::PlayerVehicleMassFactor(*b.ped, e, heavy) : 0.0f;
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        if (soft) {
            if (!e.Has(entityLimits)) {
                // 0x54A33A: the player against an abandoned or wrecked vehicle.
                f.entityFactor = heavy ? vehicleFactor : 10.0f;
                if (b.ped && b.ped->standingOnEntity == e.id) {
                    f.thisPedOnEntity = true;
                }
            } else {
                f.entityFactor = e.Has(0x1) ? 2.0f : 1.0f;
            }
        } else {
            if (heavy) {
                f.entityFactor = vehicleFactor;  // 0x548705
            } else if (!e.Has(entityLimits)) {
                f.entityFactor = 10.0f;
            }
            if (b.ped && b.ped->standingOnEntity == e.id) {
                f.thisPedOnEntity = true;
                f.entityFactor = 10.0f;
            }
        }
    } else {
        f.entityFactor = e.Has(0x1) ? 2.0f : 1.0f;
    }
    if (e.Has(PedPhysicalFlag::kDisableCollisionForce) && !e.Has(PedPhysicalFlag::kCollidable)) {
        f.entityForceDisabled = true;
        f.thisPedOnEntity = false;
    }
    f.thisCom = CentreOfMassWorld(b);
    f.entityCom = CentreOfMassWorld(e);
    if (b.Has(PedPhysicalFlag::kInfiniteMass)) {
        f.thisCom = {};
    }
    if (e.Has(PedPhysicalFlag::kInfiniteMass)) {
        f.entityCom = {};
    }
    return f;
}

// 0x549F85 / 0x54A067: a vehicle of the vehicle lists that has not hit a wall and takes
// collision force keeps less of the push along z from a surface that is not under (over) it,
// the player's takes it on a shorter arm, and after the first collision pass
// (CWorld::bNoMoreCollisionTorque) it takes 0.3 of the push back as friction. Only for the
// vehicles stepped by their own physics (Body::car, VehiclePhysicsVehicles.cpp).
void VehicleImpact(Body& v, Vector3& force, Vector3& point, float normalZ, bool soft) {
    // The soft response (0x54B73C / 0x54B825) does not ask whether the vehicle takes the force.
    if (!v.car || HitWall(v) || (!soft && v.Has(PedPhysicalFlag::kDisableCollisionForce))) {
        return;
    }
    if (normalZ < 0.7f) {
        force.z = force.z * 0.3f;
    }
    if (v.car->status == 0) {
        point = {point.x * 0.8f, point.y * 0.8f, point.z * 0.8f};
    }
    if (v.carWorld->noMoreCollisionTorque) {
        ApplyFrictionForce(v, {force.x * -0.3f, force.y * -0.3f, force.z * -0.3f}, point);
    }
}

// The elastic exchange along the normal both responses share: the common speed, the
// speeds after the impact and the two intensities.
struct Exchange {
    float speed;
    float thisIntensity;
    float entityIntensity;
};

bool Exchanged(Body& b, Body& e, float thisDot, float entityDot, float thisMass, float entityMass, bool entityFixed,
               Exchange& out) {
    out.speed = entityFixed ? entityDot : (entityMass * entityDot + thisMass * thisDot) / (entityMass + thisMass);
    const float thisDifference = thisDot - out.speed;
    if (!(thisDifference < 0.0f)) {
        return false;
    }
    const float elasticity = (*e.elasticity + *b.elasticity) * 0.5f;
    const float thisAfter = HitWall(b) ? out.speed : out.speed - elasticity * thisDifference;
    const float entityAfter = HitWall(e) ? out.speed : out.speed - (entityDot - out.speed) * elasticity;
    out.thisIntensity = (thisAfter - thisDot) * thisMass;
    out.entityIntensity = -((entityAfter - entityDot) * entityMass);
    return true;
}

// The object `this` against a static object (0x548B76 / 0x54A4ED): the uproot check, the
// impulse on `this` and the knock-loose effects. Returns 0 to go on (the entity may have
// been knocked loose), 1 for a response that returns true, 2 for one that returns false.
int StaticObjectResponse(PedPhysicsWorld& world, Body& b, Body& e, ColPoint& point, const Factors& f,
                         float& thisIntensity, float& entityIntensity, bool soft) {
    const Vector3& n = point.normal;
    const Vector3 d = Offset(b, point.point);
    const Vector3 s = GetSpeed(b, d);
    const float dot = DotYZX(s, n);
    if (!(dot < 0.0f)) {
        return 0;
    }
    if (!e.object) {
        // A static ped or vehicle: they are never static here.
        ++world.unportedResponses;
        return 0;
    }
    PedPhysicsObject& eo = *e.object;
    const Vector3 cross = CrossProduct(Sub(d, f.thisCom), n);
    const double sq = Squared(cross);
    const float mass = static_cast<float>(X(1.0 / X(X(sq / *b.turnMass) + X(1.0 / *b.mass))));
    float intensity;
    if (HitWall(b)) {
        intensity = mass * dot * -1.0f;
    } else {
        intensity = -(((*b.elasticity + 1.0f) * mass) * dot);
    }
    thisIntensity = intensity;
    entityIntensity = intensity;
    if (eo.colDamageEffect != 0) {
        const float damage = 1.0f * intensity;
        if (damage > 20.0f) {
            ReportObjectDamage(world, {e.id, damage, point.point, point.normal, kWeaponUnidentified, b.id});
            if ((eo.entityFlags & PedEntityFlag::kUsesCollision) == 0) {
                // ObjectDamage removed the object's collision (the host's damage did).
                if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
                    if (soft) {
                        ApplyForce(b, Scale(Scale(n, 0.2f), intensity), d, true);
                    } else {
                        const float twice = eo.info.colDamageMultiplier + eo.info.colDamageMultiplier;
                        const Vector3 v = Scale(n, intensity);
                        const float inverse = 1.0f / twice;
                        ApplyForce(b, Scale(v, inverse), d, true);
                    }
                }
                if (!soft) {
                    // 0x548E80: the hit that broke the object still sounds, with the impulse
                    // m_fColDamageMultiplier / mass * intensity * 2 (24-bit x87, float steps).
                    const float impulse = eo.info.colDamageMultiplier / mass * thisIntensity;
                    ReportCollisionAudio(world, b, e, point.surfaceA, point.surfaceB, point, impulse + impulse);
                }
                return 2;
            }
        }
    }
    const float uproot = eo.info.uprootLimit;
    bool knock;
    if (soft) {
        knock = (intensity > uproot || Stuck(b)) && !e.Has(PedPhysicalFlag::kDisableCollisionForce);
    } else {
        knock = !e.Has(PedPhysicalFlag::kDisableCollisionForce) && uproot < 9999.0f &&
            (intensity > uproot || (Stuck(b) && HitWall(b)));
    }
    if (!knock) {
        // CGlass::WindowRespondsToSoftCollision for a glass object is the host's.
        if (soft) {
            if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
                ApplyForce(b, Scale(n, intensity), d, true);
            }
            return 0;
        }
        return ApplyCollisionOne(world, b, point, thisIntensity, &e) ? 1 : 2;
    }
    if (eo.glass) {
        world.windowCollisions.push_back({e.id, intensity, point.point, *b.move, false});
    } else if (!soft || !e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ObjectSetIsStatic(eo, *e.m, false);
    }
    KnockedLoose(world, e, !soft);
    if (!soft && !b.Has(PedPhysicalFlag::kDisableCollisionForce) && uproot > 200.0f) {
        ApplyForce(b, Scale(Scale(n, 0.2f), intensity), d, true);
    }
    return 0;
}

}

bool ApplyCollisionTwo(PedPhysicsWorld& world, Body& b, Body& e, ColPoint& point, float& thisIntensity,
                       float& entityIntensity) {
    Trace("Collision2", b);
    const Factors f = MakeFactors(b, e, false);
    const Vector3& n = point.normal;
    if (e.Static() && !f.entityForceDisabled) {
        if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
            ++world.unportedResponses;  // the ped's side lives in PedPhysicsObjects.cpp
            return false;
        }
        const int r = StaticObjectResponse(world, b, e, point, f, thisIntensity, entityIntensity, false);
        if (r == 1) {
            return true;
        }
        if (r == 2) {
            return false;
        }
        if (e.Static()) {
            return false;
        }
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            AddToMovingList(world, e.id);
        }
    }
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        ++world.unportedResponses;
        return false;
    }
    if (e.Has(PedPhysicalFlag::kDisableTurnForce)) {
        // 0x5496F6: the object against a ped.
        const Vector3 d = Offset(b, point.point);
        const Vector3 s = GetSpeed(b, d);
        const float thisDot = DotYZX(s, n);
        const Vector3& ev = *e.move;
        const float entityDot = (ev.z * n.z + ev.y * n.y) + n.x * ev.x;
        const Vector3 cross = CrossProduct(Sub(d, f.thisCom), n);
        const float thisMass =
            FactoredMass(Squared(cross), f.thisFactor, *b.turnMass, *b.mass, b.Has(PedPhysicalFlag::kDisableMoveForce));
        const float entityMass = f.entityFactor * *e.mass;
        Exchange x;
        if (!Exchanged(b, e, thisDot, entityDot, thisMass, entityMass, false, x)) {
            return false;
        }
        thisIntensity = x.thisIntensity;
        entityIntensity = x.entityIntensity;
        const float q = thisIntensity / f.thisFactor;
        Vector3 thisForce{q * n.x, q * n.y, q * n.z};
        const float r = -(entityIntensity / f.entityFactor);
        Vector3 entityForce{r * n.x, r * n.y, r * n.z};
        if (!b.Has(PedPhysicalFlag::kDisableCollisionForce) && !f.entityPedOnThis) {
            if (thisForce.z < 0.0f) {
                thisForce.z = 0.0f;
            }
            ApplyForce(b, thisForce, d, true);
        }
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            if (entityForce.z < 0.0f) {
                entityForce.z = 0.0f;
                if (std::fabs(static_cast<double>(thisDot)) < 0.01) {
                    entityForce.x = entityForce.x * 0.5f;
                    entityForce.y = entityForce.y * 0.5f;
                }
            }
            if (f.entityPedOnThis) {
                entityForce.x = entityForce.x + entityForce.x;
                entityForce.y = entityForce.y + entityForce.y;
            }
            UnsetSafe(world, e);
            ApplyMoveForce(e, entityForce);
        }
        // 0x549AF5, 0x549B29: both bodies report the contact, each with its own impulse.
        ReportCollisionAudio(world, b, e, point.surfaceA, point.surfaceB, point, thisIntensity / thisMass);
        ReportCollisionAudio(world, e, b, point.surfaceB, point.surfaceA, point, entityIntensity / entityMass);
        return true;
    }
    // 0x549B3D: two bodies that turn.
    const Vector3 d1 = Offset(b, point.point);
    const Vector3 d2 = Offset(e, point.point);
    const Vector3 s1 = GetSpeed(b, d1);
    const Vector3 s2 = GetSpeed(e, d2);
    const float thisDot = DotYZX(s1, n);
    const float entityDot = DotZYX(s2, n);
    const float thisMass = FactoredMass(Squared(CrossProduct(Sub(d1, f.thisCom), n)), f.thisFactor, *b.turnMass,
                                        *b.mass, b.Has(PedPhysicalFlag::kDisableMoveForce));
    const float entityMass = FactoredMass(Squared(CrossProduct(Sub(d2, f.entityCom), n)), f.entityFactor,
                                          *e.turnMass, *e.mass, e.Has(PedPhysicalFlag::kDisableMoveForce));
    Exchange x;
    if (!Exchanged(b, e, thisDot, entityDot, thisMass, entityMass, false, x)) {
        return false;
    }
    thisIntensity = x.thisIntensity;
    entityIntensity = x.entityIntensity;
    const float q = thisIntensity / f.thisFactor;
    Vector3 thisForce{q * n.x, q * n.y, q * n.z};
    const float r = -(entityIntensity / f.entityFactor);
    Vector3 entityForce{r * n.x, r * n.y, r * n.z};
    Vector3 thisPoint = d1, entityPoint = d2;
    VehicleImpact(b, thisForce, thisPoint, n.z, false);
    VehicleImpact(e, entityForce, entityPoint, n.z * -1.0f, false);
    // 0x54A155: CARS_FLOAT_AWAY_WHEN_HIT takes the gravity (bApplyGravity) of a car that is not a
    // mission vehicle when it and the player's vehicle hit each other. Only vehicles under
    // their own physics (Body::car) are bodies here.
    if (b.car && e.car && b.carWorld && b.carWorld->carsFloatAwayWhenHit) {
        if (e.car->playerVehicle && !b.car->missionVehicle) {
            *b.physicalFlags &= ~PedPhysicalFlag::kApplyGravity;
        }
        if (b.car->playerVehicle && !e.car->missionVehicle) {
            *e.physicalFlags &= ~PedPhysicalFlag::kApplyGravity;
        }
    }
    if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ApplyForce(b, thisForce, thisPoint, true);
    }
    if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        UnsetSafe(world, e);
        ApplyForce(e, entityForce, entityPoint, true);
    }
    // 0x54A274, 0x54A2A8
    ReportCollisionAudio(world, b, e, point.surfaceA, point.surfaceB, point, thisIntensity / thisMass);
    ReportCollisionAudio(world, e, b, point.surfaceB, point.surfaceA, point, entityIntensity / entityMass);
    return true;
}

bool ApplyFrictionTwo(PedPhysicsWorld& world, Body& b, Body& e, float friction, const ColPoint& point) {
    Trace("Friction2", b);
    const Vector3& n = point.normal;
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        ++world.unportedResponses;  // the ped's side lives in PedPhysicsObjects.cpp
        return false;
    }
    const Vector3 d1 = Offset(b, point.point);
    const Vector3 s1 = GetSpeed(b, d1);
    if (e.Has(PedPhysicalFlag::kDisableTurnForce)) {
        // 0x545EF6: the object rubbing on a ped.
        const Vector3& ev = *e.move;
        const double thisDot = X(X(X(double{s1.y} * n.y) + X(double{s1.z} * n.z)) + X(double{s1.x} * n.x));
        const double entityDot = X(X(X(double{ev.z} * n.z) + X(double{ev.y} * n.y)) + X(double{n.x} * ev.x));
        const float d1nz = static_cast<float>(X(thisDot * n.z));
        const Vector3 t1{static_cast<float>(X(s1.x - X(thisDot * n.x))), static_cast<float>(X(s1.y - X(thisDot * n.y))),
                         static_cast<float>(X(double{s1.z} - d1nz))};
        const float e1 = static_cast<float>(X(entityDot * n.x)), e2 = static_cast<float>(X(entityDot * n.y));
        const double e3 = X(entityDot * n.z);
        const double t2x = X(double{ev.x} - e1), t2y = X(double{ev.y} - e2), t2z = X(ev.z - e3);
        const float thisLength = static_cast<float>(
            X(std::sqrt(X(X(X(double{t1.x} * t1.x) + X(double{t1.z} * t1.z)) + X(double{t1.y} * t1.y)))));
        const float entityLength =
            static_cast<float>(X(std::sqrt(X(X(X(t2x * t2x) + X(t2z * t2z)) + X(t2y * t2y)))));
        const double inverse = X(1.0 / thisLength);
        const Vector3 dir{static_cast<float>(X(t1.x * inverse)), static_cast<float>(X(t1.y * inverse)),
                          static_cast<float>(X(t1.z * inverse))};
        const float thisMass = PointMass(Squared(CrossProduct(Sub(d1, CentreOfMassWorld(b)), dir)), *b.turnMass, *b.mass);
        const float entityMass = *e.mass;
        const float speed = (entityMass * entityLength + thisMass * thisLength) / (entityMass + thisMass);
        if (!(thisLength - speed > 0.0f)) {
            return false;
        }
        float thisChange = (speed - thisLength) * thisMass;
        float entityChange = (speed - entityLength) * entityMass;
        const float limit = world.timeStep * friction;
        if (!(thisChange >= -limit)) {
            thisChange = -limit;
        }
        if (!(entityChange <= limit)) {
            entityChange = limit;
        }
        if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            ApplyFrictionForce(b, Scale(dir, thisChange), d1);
        }
        ApplyFrictionMoveForce(e, Scale(dir, entityChange));
        return true;
    }
    // 0x546217: two bodies that turn.
    const Vector3 d2 = Offset(e, point.point);
    const Vector3 s2 = GetSpeed(e, d2);
    const double thisDot = X(X(X(double{s1.y} * n.y) + X(double{s1.z} * n.z)) + X(double{s1.x} * n.x));
    const float entityDot = (s2.y * n.y + s2.z * n.z) + s2.x * n.x;
    if (static_cast<float>(0.2f * 0.707f) > std::fabs(thisDot)) {
        friction = 0.05f * friction;
    }
    const float d1nz = static_cast<float>(X(thisDot * n.z));
    const float t1x = static_cast<float>(X(s1.x - X(thisDot * n.x)));
    const double t1y = X(s1.y - X(thisDot * n.y));
    const double t1z = X(double{s1.z} - d1nz);
    const float d2nz = entityDot * n.z;
    const float t2x = s2.x - entityDot * n.x;
    const double t2y = X(s2.y - X(double{entityDot} * n.y));
    const double t2z = X(double{s2.z} - d2nz);
    const float thisLength = static_cast<float>(X(std::sqrt(X(X(X(double{t1x} * t1x) + X(t1z * t1z)) + X(t1y * t1y)))));
    const float entityLength = static_cast<float>(X(std::sqrt(X(X(X(double{t2x} * t2x) + X(t2z * t2z)) + X(t2y * t2y)))));
    const double inverse = X(1.0 / thisLength);
    const Vector3 dir{static_cast<float>(X(t1x * inverse)), static_cast<float>(X(t1y * inverse)),
                      static_cast<float>(X(t1z * inverse))};
    const float thisMass = PointMass(Squared(CrossProduct(Sub(d1, CentreOfMassWorld(b)), dir)), *b.turnMass, *b.mass);
    const float entityMass = PointMass(Squared(CrossProduct(Sub(d2, CentreOfMassWorld(e)), dir)), *e.turnMass, *e.mass);
    const float speed = (entityLength * entityMass + thisMass * thisLength) / (entityMass + thisMass);
    if (!(thisLength - speed > 0.0f)) {
        return false;
    }
    float thisChange = (speed - thisLength) * thisMass;
    float entityChange = (speed - entityLength) * entityMass;
    if (!(thisChange >= -friction)) {
        thisChange = -friction;
    }
    if (!(entityChange <= friction)) {
        entityChange = friction;
    }
    if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ApplyFrictionForce(b, Scale(dir, thisChange), d1);
    }
    if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ApplyFrictionForce(e, Scale(dir, entityChange), d2);
    }
    return true;
}

bool ApplySoftCollisionTwo(PedPhysicsWorld& world, Body& b, Body& e, ColPoint& point, float& thisIntensity,
                           float& entityIntensity) {
    Trace("Soft2", b);
    const Factors f = MakeFactors(b, e, true);
    const Vector3& n = point.normal;
    bool elastic = !e.Static() || f.entityForceDisabled;
    if (!elastic) {
        if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
            return ApplySoftCollisionOne(world, b, point, thisIntensity);
        }
        const int r = StaticObjectResponse(world, b, e, point, f, thisIntensity, entityIntensity, true);
        if (r == 2) {
            return false;
        }
        if (e.Static()) {
            return false;
        }
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            AddToMovingList(world, e.id);
        }
    }
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        if (e.Has(PedPhysicalFlag::kDisableTurnForce)) {
            // 0x54A8A8: two peds (PedPhysicsPeds.cpp).
            return ApplySoftCollisionTwoPeds(world, b, e, point, thisIntensity, entityIntensity);
        }
        // 0x54AC9D: the ped against a body that turns.
        const Vector3 d = Offset(e, point.point);
        const Vector3 s = GetSpeed(e, d);
        const Vector3& v = *b.move;
        const float thisDot = (v.z * n.z + v.y * n.y) + v.x * n.x;
        const float entityDot = (s.z * n.z + s.y * n.y) + s.x * n.x;
        const float thisMass = f.thisFactor * *b.mass;
        const Vector3 cross = CrossProduct(Sub(d, f.entityCom), n);
        const float entityMass = FactoredMass(Squared(cross), f.entityFactor, *e.turnMass, *e.mass, false);
        Exchange x;
        if (!Exchanged(b, e, thisDot, entityDot, thisMass, entityMass, f.entityForceDisabled, x)) {
            return false;
        }
        thisIntensity = x.thisIntensity;
        entityIntensity = x.entityIntensity;
        const float q = thisIntensity / f.thisFactor;
        Vector3 thisForce{q * n.x, q * n.y, q * n.z};
        const float r = -(entityIntensity / f.entityFactor);
        const Vector3 entityForce{r * n.x, r * n.y, r * n.z};
        if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            if (thisForce.z < 0.0f) {
                thisForce.z = 0.0f;
            }
            if (f.thisPedOnEntity) {
                thisForce.x = thisForce.x + thisForce.x;
                thisForce.y = thisForce.y + thisForce.y;
            }
            ApplyMoveForce(b, thisForce);
        }
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce) && !f.thisPedOnEntity) {
            ApplyForce(e, entityForce, d, true);
        }
        return true;
    }
    if (e.Has(PedPhysicalFlag::kDisableTurnForce)) {
        // 0x54AFED: the object against a ped.
        const Vector3 d = Offset(b, point.point);
        const Vector3 s = GetSpeed(b, d);
        const float thisDot = DotYZX(s, n);
        const Vector3& ev = *e.move;
        const float entityDot = (ev.z * n.z + ev.y * n.y) + n.x * ev.x;
        const Vector3 cross = CrossProduct(Sub(d, f.thisCom), n);
        const float thisMass = FactoredMass(Squared(cross), f.thisFactor, *b.turnMass, *b.mass, false);
        const float entityMass = f.entityFactor * *e.mass;
        Exchange x;
        if (!Exchanged(b, e, thisDot, entityDot, thisMass, entityMass, false, x)) {
            return false;
        }
        thisIntensity = x.thisIntensity;
        entityIntensity = x.entityIntensity;
        const float q = thisIntensity / f.thisFactor;
        Vector3 thisForce{q * n.x, q * n.y, q * n.z};
        const float r = -(entityIntensity / f.entityFactor);
        Vector3 entityForce{r * n.x, r * n.y, r * n.z};
        if (!b.Has(PedPhysicalFlag::kDisableCollisionForce) && !f.entityPedOnThis) {
            if (thisForce.z < 0.0f) {
                thisForce.z = 0.0f;
            }
            ApplyForce(b, thisForce, d, true);
        }
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            if (entityForce.z < 0.0f) {
                entityForce.z = 0.0f;
                if (std::fabs(static_cast<double>(thisDot)) < 0.01) {
                    entityForce.x = entityForce.x * 0.5f;
                    entityForce.y = entityForce.y * 0.5f;
                }
            }
            if (f.entityPedOnThis) {
                entityForce.x = entityForce.x + entityForce.x;
                entityForce.y = entityForce.y + entityForce.y;
            }
            ApplyMoveForce(e, entityForce);
        }
        return true;
    }
    // Two bodies that turn.
    const Vector3 d1 = Offset(b, point.point);
    const Vector3 d2 = Offset(e, point.point);
    const Vector3 s1 = GetSpeed(b, d1);
    const Vector3 s2 = GetSpeed(e, d2);
    const float thisDot = DotYZX(s1, n);
    const float entityDot = DotZYX(s2, n);
    const float thisMass = FactoredMass(Squared(CrossProduct(Sub(d1, f.thisCom), n)), f.thisFactor, *b.turnMass,
                                        *b.mass, false);
    const float entityMass = FactoredMass(Squared(CrossProduct(Sub(d2, f.entityCom), n)), f.entityFactor,
                                          *e.turnMass, *e.mass, false);
    Exchange x;
    if (!Exchanged(b, e, thisDot, entityDot, thisMass, entityMass, false, x)) {
        return false;
    }
    thisIntensity = x.thisIntensity;
    entityIntensity = x.entityIntensity;
    const float q = thisIntensity / f.thisFactor;
    const float r = -(entityIntensity / f.entityFactor);
    Vector3 thisForce{q * n.x, q * n.y, q * n.z}, entityForce{r * n.x, r * n.y, r * n.z};
    Vector3 thisPoint = d1, entityPoint = d2;
    VehicleImpact(b, thisForce, thisPoint, n.z, true);
    VehicleImpact(e, entityForce, entityPoint, n.z * -1.0f, true);
    if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ApplyForce(b, thisForce, thisPoint, true);
    }
    if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        UnsetSafe(world, e);  // 0x54B954: CPhysical::UnsetIsInSafePosition inlined
        ApplyForce(e, entityForce, entityPoint, true);
    }
    return true;
}

}

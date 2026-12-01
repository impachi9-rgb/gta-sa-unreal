#include "ObjectPhysicsInternal.h"

#include <cmath>

// A ped against another ped, from the gta_sa.exe 1.0 US disassembly (gta-reversed afbc26d7 is
// the map of names): the branches of CPhysical::ApplyCollision (0x548680), ApplyFriction
// (0x545980) and ApplySoftCollision (0x54A2C0) for two bodies that both have bDisableTurnForce.
// Only peds have it, so `this` and the entity are peds. Values the exe keeps on the x87 stack
// are doubles rounded to 24 bits (X); the ones it stores are floats.
// docs/notes/ambient-ped-physics.ru.md.
namespace sa::objphys {

namespace {

constexpr std::uint32_t kDontApplySpeed = PedPhysicalFlag::kDontApplySpeed;
constexpr std::uint32_t kPushOtherPeds = 0x80000000u;  // CPed::bPushOtherPeds, m_nThirdPedFlags bit 31
constexpr std::int32_t kPedStateFollowPath = 11;       // m_nPedState the soft response tests (0x54A8B7)

bool HitWall(const Body& b) {
    return (*b.entityFlags & PedEntityFlag::kHasHitWall) != 0;
}

// (v.z * n.z + v.y * n.y) + v.x * n.x, left on the stack.
double DotOnStack(const Vector3& v, const Vector3& n) {
    return X(X(X(double{v.z} * n.z) + X(double{v.y} * n.y)) + X(double{v.x} * n.x));
}

}

bool ApplyCollisionTwoPeds(PedPhysicsWorld& world, Body& b, Body& e, const ColPoint& point, float& thisIntensity,
                           float& entityIntensity) {
    const Vector3& n = point.normal;
    // 0x548AB5: the speeds along the normal and the plain masses (the factors of 10 that the head
    // of the function sets for a ped are not used here).
    const double thisDot = DotOnStack(*b.move, n);
    const float thisMass = *b.mass, entityMass = *e.mass;
    const float entityDot = static_cast<float>(DotOnStack(*e.move, n));
    // The speed both end up with along the normal, and whether the entity takes a force.
    float speed;
    bool pushEntity = false;
    if (b.Has(PedPhysicalFlag::kDisableCollisionForce) || b.Has(kDontApplySpeed)) {
        speed = static_cast<float>(thisDot);  // 0x5490FE: this ped does not give way
        pushEntity = true;
    } else if (e.Has(PedPhysicalFlag::kDisableCollisionForce) || e.Has(kDontApplySpeed)) {
        speed = entityDot;                    // 0x5490F4: the entity does not give way
    } else if (b.ped && (b.ped->pedFlags[2] & kPushOtherPeds) != 0) {
        // 0x548B30: a ped that pushes others counts four times its mass.
        const double top = X(X(X(double{thisMass} * thisDot) * 4.0f) + X(double{entityMass} * entityDot));
        const double bottom = X(X(double{thisMass} * 4.0f) + entityMass);
        speed = static_cast<float>(X(top / bottom));
        pushEntity = true;
    } else {
        // 0x5490CF: an ordinary ped does not move the other: it stops against it, or follows
        // one that is moving away.
        speed = entityDot < 0.0f ? entityDot : 0.0f;
    }
    const double difference = X(thisDot - speed);
    const float storedDifference = static_cast<float>(difference);
    if (!(difference < 0.0)) {
        return false;
    }
    const float elasticity = (*e.elasticity + *b.elasticity) * 0.5f;
    const double thisAfter = HitWall(b) ? double{speed} : X(double{speed} - X(double{elasticity} * storedDifference));
    const double thisForce = X(X(thisAfter - thisDot) * thisMass);
    thisIntensity = static_cast<float>(thisForce);
    if (!b.Has(PedPhysicalFlag::kDisableCollisionForce) && !b.Has(kDontApplySpeed)) {
        ApplyMoveForce(b, {static_cast<float>(X(thisForce * n.x)), static_cast<float>(X(thisForce * n.y)),
                           static_cast<float>(X(thisForce * n.z))});
        // CAudioEngine::ReportCollision follows.
    }
    if (pushEntity) {
        const double entityAfter = HitWall(e)
            ? double{speed}
            : X(double{speed} - X(X(double{entityDot} - speed) * elasticity));
        const double entityForce = -X(X(entityAfter - entityDot) * entityMass);
        entityIntensity = static_cast<float>(entityForce);
        const double back = -entityForce;
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce) && !e.Has(kDontApplySpeed)) {
            const Vector3 force{static_cast<float>(X(back * n.x)), static_cast<float>(X(back * n.y)),
                                static_cast<float>(X(back * n.z))};
            UnsetIsInSafePosition(world, e);  // 0x549246: when it is in a safe position
            ApplyMoveForce(e, force);
        }
    }
    return true;
}

bool ApplySoftCollisionTwoPeds(PedPhysicsWorld&, Body& b, Body& e, const ColPoint& point, float& thisIntensity,
                               float& entityIntensity) {
    const Vector3& n = point.normal;
    const double thisDot = DotOnStack(*b.move, n);
    const float thisMass = *b.mass, entityMass = *e.mass;
    const float entityDot = static_cast<float>(DotOnStack(*e.move, n));
    float speed;
    bool pushEntity = false;
    if (b.ped && b.ped->pedState == kPedStateFollowPath) {
        // 0x54A901: this ped counts twice its mass.
        pushEntity = true;
        const double doubled = X(X(double{thisMass} * thisDot) + X(double{thisMass} * thisDot));
        const double top = X(X(double{entityMass} * entityDot) + doubled);
        const double bottom = X(X(double{thisMass} + thisMass) + entityMass);
        speed = static_cast<float>(X(top / bottom));
    } else {
        speed = entityDot < 0.0f ? entityDot : 0.0f;  // 0x54AAB7
    }
    const double difference = X(thisDot - speed);
    const float storedDifference = static_cast<float>(difference);
    if (!(difference < 0.0)) {
        return false;
    }
    const float elasticity = (*e.elasticity + *b.elasticity) * 0.5f;
    const double thisAfter = HitWall(b) ? double{speed} : X(double{speed} - X(double{storedDifference} * elasticity));
    const double thisForce = X(X(thisAfter - thisDot) * thisMass);
    thisIntensity = static_cast<float>(thisForce);
    if (!b.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        ApplyMoveForce(b, {static_cast<float>(X(thisForce * n.x)), static_cast<float>(X(thisForce * n.y)),
                           static_cast<float>(X(thisForce * n.z))});
    }
    if (pushEntity) {
        const float entityDifference = entityDot - speed;
        if (!(entityDifference < 0.0f)) {
            return true;  // 0x54ABCF
        }
        const double entityAfter = HitWall(e) ? double{speed}
                                              : X(double{speed} - X(double{entityDifference} * elasticity));
        const double entityForce = -X(X(entityAfter - entityDot) * entityMass);
        entityIntensity = static_cast<float>(entityForce);
        const float back = static_cast<float>(-entityForce);  // the float argument of CVector * float (0x40FEC0)
        if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
            ApplyMoveForce(e, {n.x * back, n.y * back, n.z * back});
        }
    }
    return true;
}

bool ApplyFrictionTwoPeds(PedPhysicsWorld& world, Body& b, Body& e, float friction, const ColPoint& point) {
    const Vector3& n = point.normal;
    const Vector3& v = *b.move;
    const Vector3& w = *e.move;
    // 0x5459AA: the speeds across the normal.
    const double thisDot = DotOnStack(v, n);
    const double entityDot = DotOnStack(w, n);
    const float tx = static_cast<float>(X(v.x - X(thisDot * n.x)));
    const float ty = static_cast<float>(X(v.y - X(thisDot * n.y)));
    const float tz = static_cast<float>(X(double{v.z} - static_cast<float>(X(thisDot * n.z))));
    const double ex = X(double{w.x} - static_cast<float>(X(entityDot * n.x)));
    const double ey = X(double{w.y} - static_cast<float>(X(entityDot * n.y)));
    const double ez = X(w.z - X(entityDot * n.z));
    const float thisLength =
        static_cast<float>(X(std::sqrt(X(X(X(double{tx} * tx) + X(double{tz} * tz)) + X(double{ty} * ty)))));
    const float entityLength = static_cast<float>(X(std::sqrt(X(X(X(ex * ex) + X(ez * ez)) + X(ey * ey)))));
    const double inverse = X(1.0 / thisLength);
    const float dirX = static_cast<float>(X(tx * inverse));
    const float dirY = static_cast<float>(X(ty * inverse));
    const double dirZ = X(inverse * tz);
    const float thisMass = *b.mass, entityMass = *e.mass;
    const float speed = static_cast<float>(
        X(X(X(double{entityMass} * entityLength) + X(double{thisMass} * thisLength)) / X(double{entityMass} + thisMass)));
    if (!(thisLength - speed > 0.0f)) {
        return false;
    }
    double thisChange = X(X(double{speed} - thisLength) * thisMass);
    const float entityChange = (speed - entityLength) * entityMass;
    // 0x545AFA: only this ped's change is held to the friction limit (the exe tests it twice).
    const float limit = -(world.timeStep * friction);
    if (thisChange < limit) {
        thisChange = limit;
    }
    ApplyFrictionMoveForce(b, {static_cast<float>(X(dirX * thisChange)), static_cast<float>(X(dirY * thisChange)),
                               static_cast<float>(X(dirZ * thisChange))});
    ApplyFrictionMoveForce(e, {dirX * entityChange, dirY * entityChange,
                               static_cast<float>(X(dirZ * entityChange))});
    return true;
}

}

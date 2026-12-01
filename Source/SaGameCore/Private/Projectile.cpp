// CProjectileInfo::AddProjectile (0x737C80) of gta_sa.exe 1.0 US, the thrown branches.
// The x87 runs at precision control 24: every fadd/fmul rounds to float, fsin/fcos/fpatan do not.
#include "Projectile.h"

#include "PedPhysicsInternal.h"

#include <cmath>

namespace sa::projectile {
namespace {

constexpr float kPi = 3.1415927f;        // 0x858CB8
constexpr float kForceScale = 0.22f;     // 0x8717AC
constexpr float kForceBase = 0.15f;      // 0x858FCC
constexpr float kLift = 0.4f;            // 0x858EE8
constexpr float kMolotovMin = 0.2f;      // 0x858CC4

// CGeneral::LimitRadianAngle (0x53CB50).
float LimitRadianAngle(float angle) {
    if (angle < -25.0f) {
        angle = -25.0f;
    } else if (angle > 25.0f) {
        angle = 25.0f;
    }
    while (angle >= kPi) {
        angle = angle - 6.2831855f;
    }
    while (angle < -kPi) {
        angle = angle + 6.2831855f;
    }
    return angle;
}

// fpatan(-forward.x, forward.y) stored to float, or the placement heading.
float Heading(const Creator& c) {
    if (!c.hasMatrix) {
        return c.placementHeading;
    }
    return static_cast<float>(std::atan2(-static_cast<double>(c.matrix.forward.x),
                                         static_cast<double>(c.matrix.forward.y)));
}

// CMatrix::SetTranslate(0, 0, 0) (0x59AF40), RotateZ(heading) (0x59B390), then the origin added.
Matrix LaunchMatrix(float heading, Vector3 origin) {
    const double c = std::cos(static_cast<double>(heading));
    const float s = static_cast<float>(std::sin(static_cast<double>(heading)));
    const float cf = pedphys::MulPow(c, 1.0f);
    const float c0 = pedphys::MulPow(c, 0.0f);
    const float s0 = s * 0.0f;
    Matrix m{};
    m.right = {cf - s0, c0 + s, 0.0f};
    m.forward = {c0 - s, cf + s0, 0.0f};
    m.up = {c0 - s0, c0 + s0, 1.0f};
    m.position = {(c0 - s0) + origin.x, (c0 + s0) + origin.y, 0.0f + origin.z};
    return m;
}

} // namespace

bool ThrownLaunch(const Creator& creator, std::int32_t type, Vector3 origin, float force, std::uint32_t nowMs,
                  Launch& out) {
    out = Launch{};
    float speed = 0.0f;
    float heading = 0.0f;
    float lift = 0.0f;
    if (type == kGrenade || type == kSatchel) {
        out.fuseTime = nowMs + 2000u;
        speed = force == 0.0f ? 0.0f : force * kForceScale + kForceBase;
        if (type == kSatchel) {
            speed = speed * 0.5f;
        }
        heading = Heading(creator);
        if (creator.entityType == 2) {
            heading = LimitRadianAngle(heading + kPi);
        }
        lift = (force + 1.0f) * kLift * speed;
    } else if (type == kTeargas) {
        out.fuseTime = nowMs + 20000u;
        speed = force == 0.0f ? 0.0f : force * kForceScale + kForceBase;
        heading = Heading(creator);
        lift = (force + 1.0f) * kLift * speed;
    } else if (type == kMolotov) {
        out.fuseTime = nowMs + 2000u;
        speed = force * kForceScale + kForceBase;
        if (!(speed >= kMolotovMin)) { // fcomp; test ah, 5: below or unordered
            speed = kMolotovMin;
        }
        heading = Heading(creator);
        lift = (force * kMolotovMin + kLift) * speed;
    } else {
        return false;
    }
    out.matrix = LaunchMatrix(heading, origin);
    const double sine = std::sin(static_cast<double>(heading));
    const double cosine = std::cos(static_cast<double>(heading));
    out.moveSpeed = {-pedphys::MulPow(sine, speed), pedphys::MulPow(cosine, speed), lift};
    if ((type == kGrenade || type == kSatchel) && creator.modelIndex == 0x195) {
        out.moveSpeed.x = out.moveSpeed.x + creator.moveSpeed.x;
        out.moveSpeed.y = out.moveSpeed.y + creator.moveSpeed.y;
        out.moveSpeed.z = out.moveSpeed.z + creator.moveSpeed.z;
    }
    if (type != kMolotov) {
        out.explosiveFlag = true;
        out.elasticity = type == kSatchel ? 0.03f : 0.5f;
    }
    return true;
}

ThrownResult UpdateThrown(ThrownState& st, const ThrownInputs& in) {
    ThrownResult r{};
    if (st.type == kSatchel || st.type == kGrenade || st.type == kTeargas) {
        // 0x858B1C 0.1, 0x858C28 0.05: a resting bomb stops bouncing.
        if (0.1f < st.elasticity && std::fabs(st.moveSpeed.x) < 0.05f && std::fabs(st.moveSpeed.y) < 0.05f &&
            std::fabs(st.moveSpeed.z) < 0.05f) {
            st.elasticity = 0.03f;
        }
        // Unsigned compare (jbe 0x738C14) of fuse - 17500 with the clock: gas from 2.5 s on.
        if (st.type == kTeargas && st.fuseTime - 17500u < in.nowMs) {
            r.drewRandom = true;
            r.choke = in.random100 < 10;
        }
    }
    if (st.fuseTime < in.nowMs && st.fuseTime != 0) {
        if (st.type == kSatchel) {
            // The satchel never explodes by its fuse; a player without the detonator loses it.
            if (in.hasCreator && in.creatorIsPlayerPed && !in.creatorHasDetonator) {
                st.fuseTime = 0;
            }
        } else {
            r.remove = true;
        }
    } else if (st.type == kMolotov) {
        bool test = true;
        if (in.hasCreator) {
            const float dx = st.lastPosition.x - in.creatorPosition.x;
            const float dy = st.lastPosition.y - in.creatorPosition.y;
            const float dz = st.lastPosition.z - in.creatorPosition.z;
            test = 2.0f <= dy * dy + dz * dz + dx * dx; // 0x858CA0
        }
        if (test) {
            if (st.hasCollided) {
                r.remove = true;
            } else {
                r.testedLineOfSight = true;
                r.remove = !in.lineOfSightClear;
            }
        }
    }
    st.lastPosition = st.position;
    return r;
}

} // namespace sa::projectile

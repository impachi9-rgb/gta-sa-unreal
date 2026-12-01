#include "ThrowProjectile.h"

#include "AnimBlendClump.h"

// CTaskSimpleThrowProjectile and the thrown part of CWeapon::FireProjectile, from the gta_sa.exe
// 1.0 US disassembly. Float operations are x87 ones at 24-bit precision, so float arithmetic in
// the exe's order gives the same results.
namespace sa {

namespace {

constexpr std::int32_t kGrenade = 16, kTeargas = 17, kMolotov = 18, kSatchel = 39;

struct ThrowFinishCallback {
    ThrowProjectileTask* task;
    void operator()(AnimBlendAssociation&) const { task->FinishAnim(); }
};

bool NonZero(const Vector3& v) { return v.x != 0.0f || v.y != 0.0f || v.z != 0.0f; } // CVector::operator!= (0x509760)

} // namespace

bool IsThrowCallback(const AnimBlendAssociation& association) {
    return association.callback && association.callback.target<ThrowFinishCallback>() != nullptr;
}

ThrowProjectileTask::ThrowProjectileTask(std::int32_t targetEntity, const Vector3& targetPosition, std::uint32_t nowMs)
    : target(targetEntity), position(targetPosition), startTime(nowMs) {}

ThrowProjectileTask::~ThrowProjectileTask() {
    // The destructor (0x61F700) gives the clip back the default callback.
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

void ThrowProjectileTask::FinishAnim() {
    anim = nullptr;
    if (!finished) {
        finished = true;
    } else {
        aborting = true;
    }
}

bool ThrowProjectileTask::ControlThrow(bool release, std::int32_t newTarget, const Vector3* newPosition, std::uint32_t nowMs) {
    if (aborting) {
        return true;
    }
    if (release && !started) {
        startTime = nowMs - startTime;
        started = true;
    }
    if (newTarget != -1) {
        target = newTarget;
    }
    if (newPosition) {
        position = *newPosition;
    }
    return false;
}

bool ThrowProjectileTask::MakeAbortable(std::int32_t priority, bool damageEventStopsThrow) {
    if (priority == 2) {
        if (anim) {
            anim->SetFinishCallback(nullptr);
            anim->blendDelta = -1000.0f;
            anim = nullptr;
            return true;
        }
    } else if (damageEventStopsThrow) {
        if (anim) {
            anim->SetFinishCallback(nullptr);
            anim->blendDelta = -4.0f;
            anim = nullptr;
        }
        aborting = true;
    }
    return true;
}

void ThrowProjectileTask::StartAnim(ThrowPed& ped, const AnimManager& anims, const WeaponInfoTable& weapons,
                                    ThrowProjectileHost& host) {
    const WeaponInfo* info = weapons.Get(ped.weapons.Active().type);
    const std::int32_t group = info ? info->animGroup : 0;
    if (!finished) {
        anim = anims.BlendAnimation(ped.clump, group, throw_anim::Start, 16.0f);
    } else {
        // The underarm clip for a target farther than 10 m (100 squared, 0x858628), or before
        // the button is up (but not for the satchel); the overarm one otherwise.
        bool underarm = false;
        Vector3 t{};
        if (target != -1 && host.TargetPosition(target, t)) {
            const float dx = t.x - ped.position.x, dy = t.y - ped.position.y, dz = t.z - ped.position.z;
            underarm = !(dx * dx + dy * dy + dz * dz <= 100.0f);
        }
        if (!underarm) {
            if (NonZero(position)) {
                const float dx = position.x - ped.position.x;
                const float dy = position.y - ped.position.y;
                const float dz = position.z - ped.position.z;
                underarm = 100.0f < dx * dx + dy * dy + dz * dz;
            }
            if (!underarm && !started && ped.weapons.Active().type != kSatchel) {
                underarm = true;
            }
        }
        anim = anims.BlendAnimation(ped.clump, group, underarm ? throw_anim::ThrowUnder : throw_anim::Throw, 1000.0f);
    }
    if (anim) {
        anim->SetFinishCallback(ThrowFinishCallback{this});
    }
}

bool ThrowProjectileTask::ProcessPed(ThrowPed& ped, const AnimManager& anims, const WeaponInfoTable& weapons,
                                     std::uint32_t nowMs, ThrowProjectileHost& host) {
    const WeaponInfo* info = weapons.Get(ped.weapons.Active().type);
    if (aborting || !info || !info->Has(kWeaponFlagThrow)) {
        return true;
    }
    if (!anim) {
        StartAnim(ped, anims, weapons, host);
        return false;
    }
    if (anim->animId != throw_anim::Throw && anim->animId != throw_anim::ThrowUnder) {
        return false;
    }
    const float fire = anim->animId == throw_anim::ThrowUnder ? info->animLoop2Fire : info->animLoopFire;
    if (!(fire < anim->currentTime) || !(anim->currentTime - anim->timeStep <= fire) || !anim->HasFlag(kAnimPlaying)) {
        return false;
    }
    if (ped.isPlayer) {
        if (!started) {
            startTime = nowMs - startTime;
        }
        if (static_cast<std::int32_t>(startTime) > 533) {
            startTime = 533;
        }
        ped.weapons.attackButtonCounter = static_cast<float>(static_cast<std::int32_t>(startTime)) * 0.05f;
    }
    if (target != -1) {
        host.TargetPosition(target, position);
    }
    const Vector3 point = host.RightHandPoint(info->fireOffset);
    host.Fire(point, NonZero(position) ? &position : nullptr);
    return false;
}

PlayerThrowOutputs ProcessPlayerThrow(PedWeapons& weapons, bool sprinting, std::unique_ptr<ThrowProjectileTask>& task,
                                      const PlayerThrowInputs& in) {
    PlayerThrowOutputs out;
    if (!in.padWeapon) {
        // 0x685BE0: the button is up, the throw goes.
        if (task) {
            task->ControlThrow(true, -1, nullptr, in.nowMs);
            out.released = true;
        }
        return out;
    }
    if (sprinting || weapons.chosenWeapon != weapons.activeSlot) {
        return out;
    }
    if (!task && !in.otherSecondaryTask && in.padWeaponJustDown) {
        task = std::make_unique<ThrowProjectileTask>(-1, Vector3{}, in.nowMs);
        out.created = true;
        return out;
    }
    if (!task && in.otherSecondaryTask) {
        out.abortOther = true;
        return out;
    }
    if (task) {
        task->ControlThrow(in.padWeaponJustDown, -1, nullptr, in.nowMs);
    }
    return out;
}

ThrownFireResult FireThrownProjectile(std::int32_t type, const Vector3& p, const Vector3& f, Vector3& origin, float force,
                                      ThrownFireWorld& world) {
    ThrownFireResult r;
    // 0x7413C9: the muzzle at least 0.3 m in front of the ped.
    {
        const float dz = origin.z - p.z, dy = origin.y - p.y, dx = origin.x - p.x;
        const float ahead = (dy * f.y + dz * f.z) + dx * f.x;
        if (ahead < 0.3f) {
            const float k = 0.3f - ahead;
            origin.x = k * f.x + origin.x;
            origin.y = k * f.y + origin.y;
            origin.z = k * f.z + origin.z;
        }
    }
    Vector3 to = origin;
    if (origin.z - p.z > 0.0f) {
        to.x = f.x * 0.6f + to.x;
        to.y = to.y + f.y * 0.6f;
        to.z = to.z + f.z * 0.6f;
    }
    const float dz = origin.z - p.z, dy = origin.y - p.y, dx = origin.x - p.x;
    const float along = (dz * f.z + dy * f.y) + dx * f.x;
    Vector3 from{origin.x - along * f.x, origin.y - along * f.y, origin.z - along * f.z};
    r.lineFrom = from;
    r.lineTo = to;
    if (world.LineOfSightClear(from, to)) {
        r.kind = ThrownFireResult::Kind::Added;
        r.position = origin;
        r.force = force;
        return r;
    }
    if (type == kGrenade || type == kSatchel) {
        // Dropped behind the ped when nobody stands there (0x74196B).
        const Vector3 drop{p.x - f.x, p.y - f.y, (p.z - f.z) - 0.4f};
        r.sphereTested = true;
        if (!world.SphereHitsPed(drop, 0.3f)) {
            r.kind = ThrownFireResult::Kind::Added;
            r.position = drop;
            r.force = 0.0f;
            return r;
        }
    }
    // RemoveNotAdd: an explosion for the grenade, the satchel and the molotov, nothing for gas.
    r.kind = ThrownFireResult::Kind::RemoveNotAdd;
    r.position = origin;
    return r;
}

std::int32_t RemoveNotAddExplosion(std::int32_t weapon) {
    switch (weapon) {
    case kGrenade: case kSatchel: return 0;   // EXPLOSION_GRENADE
    case kMolotov: return 1;                  // EXPLOSION_MOLOTOV
    case 19: case 20: return 2;               // EXPLOSION_ROCKET
    default: return -1;
    }
}

std::int32_t RemoveProjectileExplosion(std::int32_t weapon) {
    switch (weapon) {
    case kGrenade: return 0;
    case kMolotov: return 1;                  // and AudioEngine.ReportObjectDestruction
    default: return -1;                       // tear gas and the satchel just go
    }
}

} // namespace sa

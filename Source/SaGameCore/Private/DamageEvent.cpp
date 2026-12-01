// CWeapon::GenerateDamageEvent (0x73A530) from the gta_sa.exe 1.0 US disassembly.
#include "DamageEvent.h"

namespace sa {
namespace {

constexpr std::int32_t kTaskSimpleDead = 0xDA;
constexpr std::int32_t kTaskStealthKill = 0x403;   // compared with the creator's active task
constexpr std::int32_t kTaskInVehicleIgnored = 0x3FE; // the victim's active task in a vehicle
constexpr std::int32_t kSilencedPistol = 0x17;
constexpr std::uint32_t kAnimFront = 0x800;
constexpr std::int32_t kAnimFloorHit = 0x24, kAnimFloorHitF = 0x27;
constexpr std::int32_t kAnimShotPartialFirst = 0x1C, kAnimShotPartialLast = 0x1F;
constexpr std::int32_t kAnimNone = 0xBF, kAnimNoEvent = 0xC0;

bool SourceIsPed(DamageSource s) { return s == DamageSource::Ped || s == DamageSource::Self; }

}

GenerateDamageEventResult GenerateDamageEvent(const GenerateDamageEventInputs& in, PedDamageEvent& event,
                                              GenerateDamageEventHost& host) {
    GenerateDamageEventResult result;
    result.returned = true; // 0x73A56C: mov byte [esp+0x27], 1
    // CEventDamage::Constructor (0x4AD830)(creator, time, weapon, piece, direction, false, bInVehicle):
    // the clip fields 0, 191, 8, 1; +0x25 = bInVehicle << 3, then |= 8.
    event = PedDamageEvent{};
    event.source = in.source;
    event.sourceType = in.sourceType;
    event.startTime = in.timeInMilliseconds;
    event.weapon = in.weapon;
    event.piece = in.piece;
    event.direction = in.direction;
    result.pedInVehicle = true;
    const float damage = static_cast<float>(in.damage); // fild dword [esp+0x78]

    // 0x73A5B1: a dead body (health <= 0) with blood and kicking allowed, in TASK_SIMPLE_DEAD.
    if (host.Health() <= 0.0f && host.Blood() && host.KickingWhenDown() && host.SimplestActiveTaskType() != -1 &&
        host.SimplestActiveTaskType() == kTaskSimpleDead) {
        host.KickBody(host.HasFirstAssociation(kAnimFront) ? kAnimFloorHitF : kAnimFloorHit);
        return result;
    }
    if (!host.IsAlive()) {
        return result;
    }
    if (!host.AffectsPed(event)) {
        result.returned = false;
        return result;
    }
    if (in.sourceIsFocusPlayer) {
        host.ReportCrime();
    }
    host.ComputeDamageResponse(event, damage);

    // 0x73A6EE: the clip of a melee weapon's (or any damage-only type's) damage, or of a fall
    // onto an object, for a ped on foot.
    if ((in.weaponFireMelee || (in.weapon == weapon_type::Fall && in.sourceType == DamageSource::Object)) &&
        !in.victimInVehicle) {
        host.ComputeAnim(event, host.Health() <= 0.0f);
        const std::int32_t id = event.animId;
        if (id >= kAnimShotPartialFirst && id <= kAnimShotPartialLast) {
            host.StartPartialAnim(event.animGroup, id, event.animBlend, event.animSpeed);
            event.animAdded = true;
        } else if (id == kAnimNone) {
        } else if (id == kAnimNoEvent) {
            result.returned = false; // 0x73A7E8: the event is still added
        } else {
            host.BlendAnim(event.animGroup, id, event.animBlend, event.animSpeed);
            event.animAdded = true;
        }
    }

    // 0x73A7ED: the stealth bit for a ped creator in a stealth kill, or a silenced pistol's shot.
    if (in.source >= 0 && SourceIsPed(in.sourceType)) {
        const std::int32_t task = host.SourceActiveTaskType();
        event.stealthMode = task == kTaskStealthKill || in.weapon == kSilencedPistol;
    }

    // 0x73A83C: a living ped in a vehicle in task 0x3FE gets no event.
    if (in.victimInVehicle && host.Health() > 0.0f && host.ActiveTaskType() != -1 &&
        host.ActiveTaskType() == kTaskInVehicleIgnored) {
        return result;
    }
    host.AddEvent(event);
    result.eventAdded = true;
    return result;
}

}

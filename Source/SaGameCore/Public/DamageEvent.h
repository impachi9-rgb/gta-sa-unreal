#pragma once

#include "PedDamage.h"
#include "SaCoreExport.h"

#include <cstdint>

// CWeapon::GenerateDamageEvent (0x73A530) from the gta_sa.exe 1.0 US disassembly (gta-reversed is
// the map of names; where it differs the exe is followed, see docs/notes/ped-damage.ru.md): the
// damage a weapon, a blow or the world does to a ped. It builds the calculator and the CEventDamage,
// kicks a dead body, asks AffectsPed, reports the crime, computes the response, chooses the hit or
// death clip of a melee or object-fall damage, and adds the event to the victim's event group. The
// ped, its clump and its tasks belong to the host, which answers the queries and carries out the
// calls in the order the exe makes them.
namespace sa {

struct GenerateDamageEventInputs {
    std::int32_t source{-1};                  // the creator entity, -1 for none
    DamageSource sourceType{DamageSource::None};
    bool sourceIsFocusPlayer{};               // creator == FindPlayerPed(-1)
    std::int32_t weapon{};
    std::int32_t damage{};                    // damageFactor (an int, converted with fild)
    std::int32_t piece{ped_piece::Torso};
    std::uint8_t direction{};
    std::uint32_t timeInMilliseconds{};       // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    bool victimInVehicle{};                   // CPed +0x46C bit 8 (bInVehicle)
    // CWeaponInfo::GetWeaponInfo(weapon, 1)->m_nWeaponFire == WEAPON_FIRE_MELEE (0). The exe does
    // not check that the type is a weapon: the damage-only types (fall, explosion, cars) have a row
    // left at melee by CWeaponInfo::Initialise.
    bool weaponFireMelee{};
};

// The victim, its clump and tasks, and the systems the code calls.
class GenerateDamageEventHost {
public:
    virtual ~GenerateDamageEventHost() = default;
    virtual float Health() = 0;                          // CPed::m_fHealth (+0x540), read each time
    virtual bool Blood() = 0;                            // CLocalisation::Blood (0x56D230)
    virtual bool KickingWhenDown() = 0;                  // CLocalisation::KickingWhenDown (0x56D270)
    // GetSimplestActiveTask()->GetTaskType() (0x6819D0), -1 without a task.
    virtual std::int32_t SimplestActiveTaskType() = 0;
    // GetActiveTask()->GetTaskType() (0x681720) of the victim, -1 without a task.
    virtual std::int32_t ActiveTaskType() = 0;
    // The creator ped's GetActiveTask()->GetTaskType(), -1 without a task.
    virtual std::int32_t SourceActiveTaskType() = 0;
    virtual bool HasFirstAssociation(std::uint32_t flags) = 0; // RpAnimBlendClumpGetFirstAssociation
    virtual bool IsAlive() = 0;                          // CPed::IsAlive (0x5E0170)
    // The dead body's kick: CAnimManager::BlendAnimation(clump, 0, animId, 8.0); if it made one,
    // SetCurrentTime(0) and flags = (flags & ~8) | 1.
    virtual void KickBody(std::int32_t animId) = 0;
    virtual bool AffectsPed(const PedDamageEvent& event) = 0;  // CEventDamage::AffectsPed (0x4B35A0)
    virtual void ReportCrime() = 0;                      // CCrime::ReportCrime(2, victim, creator)
    // new CPedDamageResponseCalculator(creator, float(damage), weapon, piece, false) and
    // ComputeDamageResponse(victim, event.response, true) (0x4B5AC0).
    virtual void ComputeDamageResponse(PedDamageEvent& event, float damage) = 0;
    // CEventDamage::ComputeDeathAnim / ComputeDamageAnim(victim, true): writes the event's clip.
    virtual void ComputeAnim(PedDamageEvent& event, bool death) = 0;
    // Clips 28..31 (the partial shot clips): RpAnimBlendClumpGetAssociation, else AddAnimation,
    // then blendAmount 0, blendDelta, speed and SetCurrentTime(0).
    virtual void StartPartialAnim(std::int32_t group, std::int32_t animId, float blendDelta, float speed) = 0;
    // Any other clip: CAnimManager::BlendAnimation(clump, group, animId, blend), then its speed.
    virtual void BlendAnim(std::int32_t group, std::int32_t animId, float blendDelta, float speed) = 0;
    // CEventGroup::Add(event, false) (0x4AB420) on the victim's event group.
    virtual void AddEvent(const PedDamageEvent& event) = 0;
};

// What the CEventDamage of 0x4AD830 holds besides PedDamageEvent: the +0x25 bits.
struct GenerateDamageEventResult {
    bool returned{};        // the function's result
    bool pedInVehicle{};    // +0x25 bit 3 (the constructor sets it in any case)
    bool eventAdded{};
};

SA_CORE_API GenerateDamageEventResult GenerateDamageEvent(const GenerateDamageEventInputs& in, PedDamageEvent& event,
                                                          GenerateDamageEventHost& host);

}

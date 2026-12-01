#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

// The animation a damaged ped plays, as gta_sa.exe 1.0 US chooses it:
// CEventDamage::ComputeDeathAnim (0x4B3A60) for a ped with no health left and
// CEventDamage::ComputeDamageAnim (0x4B3FC0) otherwise. docs/notes/weapons.ru.md has the details.
namespace sa {

// The CEventDamage fields the two functions read and write.
struct DamageAnimEvent {
    std::int32_t weapon{};               // +0x1C
    std::int32_t piece{3};               // +0x20 ePedPieceTypes
    std::uint8_t direction{};            // +0x24 (0 front, 1 left, 2 back, 3 right)
    bool fallDown{};                     // +0x25 bit 1 (m_bFallDown)
    std::int32_t animGroup{};            // +0x28
    std::int32_t animId{-1};             // +0x2C
    float animBlend{8.0f};               // +0x30
    float animSpeed{1.0f};               // +0x34
    float damageHealth{}, damageArmour{}; // m_damageResponse +0x38, +0x3C
    bool forceDeath{};                   // m_damageResponse +0x41
};

// The damaged ped.
struct DamageAnimPed {
    Vector3 position{};
    float headZ{};                       // GetBonePosition(BONE_HEAD).z
    float health{};
    bool isPlayer{};
    bool inVehicle{};                    // bInVehicle (+0x46C bit 8)
    bool hasVehicle{};                   // m_pVehicle
    bool isStanding{};                   // bIsStanding (+0x46C bit 0); the force clears bits 0 and 1
    bool isDucking{};                    // +0x46C bit 26
    bool submergedInWater{};             // CPhysical flags +0x40 bit 8
    bool upperBodyDamageAnimsOnly{};     // +0x478 bit 2
    bool attached{};                     // m_pAttachedTo
    std::int32_t moveState{};            // m_nMoveState (+0x534)
    std::int32_t pedState{};             // m_nPedState (+0x530; 0x32 driving)
    // CTaskManager::GetSimplestActiveTask type (-1 none: 0xCF fall, 0xCD get up), and whether
    // the active task exists and agrees to CTask::MakeAbortable(ped, URGENT, event).
    std::int32_t simplestTaskType{-1};
    bool hasActiveTask{};
    bool activeTaskAbortable{true};
    bool frontAnim{};                    // RpAnimBlendClumpGetFirstAssociation(clump, 0x800)
    std::uint32_t hitAnimDelayTimer{};   // CPlayerPedData +0x28 (players)
    std::int32_t currentDamageEventAnim{-1}; // the event handler's current CEventDamage's anim (if any)
};

// The source entity.
struct DamageAnimSource {
    bool present{};
    bool isPed{};
    bool isObject{};
    Vector3 position{};
    bool hasPlayerData{};
    bool adrenaline{};                   // CPlayerPedData +0x34 bit 1
    // CPedIntelligence::GetTaskFighting: present, m_nComboSet (+0x24), m_nCurrentMove (+0x25),
    // IsComboSet, IsHitComboSet and GetComboAnimGroupID (from CTaskSimpleFight::m_aComboData).
    bool fighting{};
    std::int8_t comboSet{}, currentMove{};
    bool comboSetFlag{}, hitComboSetFlag{};
    std::int32_t comboAnimGroup{};
    // GetTaskUseGun (only without a fight task): present and its last command (+0x10, 5 pistol whip).
    bool usingGun{};
    std::uint8_t gunCommand{};
};

struct DamageAnimWorld {
    std::uint32_t timeInMilliseconds{};
    bool megaPunchCheat{};
    float fatAndMuscleModifier{1.0f};    // CStats::GetFatAndMuscleModifier(4)
    std::int32_t firstComboAnimGroup{};  // CTaskSimpleFight::m_aComboData[0] group (0xC170D0)
    // GetWeaponInfo(weapon, STD): m_nWeaponFire and m_nDamage.
    std::int32_t weaponFire{};
    std::int16_t weaponDamage{};
    std::function<std::int32_t()> rand;
};

struct DamageAnimResult {
    bool forceApplied{};                 // ApplyMoveForce(force), bIsStanding / bWasStanding cleared
    Vector3 force{};
    bool hitAnimTimerSet{};
    std::uint32_t hitAnimDelayTimer{};
};

// ComputeAnim: the death animation when the ped's health is gone, the damage one otherwise.
SA_CORE_API DamageAnimResult ComputeDeathAnim(DamageAnimEvent& event, const DamageAnimPed& ped,
                                              const DamageAnimSource& source, bool makeAbortable,
                                              const DamageAnimWorld& world);
SA_CORE_API DamageAnimResult ComputeDamageAnim(DamageAnimEvent& event, const DamageAnimPed& ped,
                                               const DamageAnimSource& source, bool makeAbortable,
                                               const DamageAnimWorld& world);

}

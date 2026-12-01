#pragma once

#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

// Damage to a ped, ported from the gta_sa.exe 1.0 US disassembly (gta-reversed afbc26d7 served as
// the map of names): CEventDamage::AffectsPed (0x4B35A0) and
// CPedDamageResponseCalculator::ComputeDamageResponse (0x4B5AC0) with AccountForPedDamageStats
// (0x4AD430), AccountForPedArmour (0x4AD550), ComputeWillForceDeath (0x4AD610) and
// ComputeWillKillPed (0x4B3210). The source is a building or object the ped fell onto, none, the
// ped itself (CPlayerPed::HandlePlayerBreath drowns the player with
// CWeapon::GenerateDamageEvent(this, this, WEAPON_DROWNING, ...)), or another ped (a shot or a
// blow, PedDamageAttacker). The events built with m_bAddToEventGroup false (the silenced pistol
// and stealth kill checks of AffectsPed) are not ported. docs/notes/ped-damage.ru.md has the
// details.
namespace sa {

// eWeaponType values the world's damage uses.
namespace weapon_type {
inline constexpr std::int32_t Unarmed = 0, BrassKnuckle = 1, Parachute = 0x2E, LastWeapon = 0x2F,
    RammedByCar = 0x31, RunOverByCar = 0x32, Explosion = 0x33, Drowning = 0x35, Fall = 0x36;
}

// ePedPieceTypes.
namespace ped_piece {
inline constexpr std::int32_t Torso = 3;
}

// CEntity::m_nType of the damage source (+0x36 & 7): none, a building, an object, or the damaged
// ped itself (type 3), another ped, or a vehicle (type 2: CPed::KillPedWithCar, CarHitsPed.h).
enum class DamageSource : std::uint8_t { None = 0, Building = 1, Vehicle = 2, Self = 3, Object = 4, Ped = 5 };

// Another ped as the source (DamageSource::Ped): what the code reads from it.
struct PedDamageAttacker {
    bool isPlayer{};                 // CPed::IsPlayer
    std::int32_t pedType{};          // m_nPedType (8 GANG2)
    bool isFocusPlayer{};            // == FindPlayerPed()
    bool isFocusPlayerVehicle{};     // == FindPlayerVehicle() (never for a ped; kept for the compare)
    // CPedGroups::IsInPlayersGroup? (0x601D10)(victim, attacker), for a player victim.
    bool victimInAttackersPlayerGroup{};
    // A GANG2 attacker of the focus player: its CTaskComplexKillPedOnFoot (task 1000, found with
    // CTaskManager::FindActiveTaskByType 0x681740) targets the victim.
    bool killTaskTargetsVictim{};
    // CPedIntelligence::GetTaskFighting: present, its +0x24 (the move, 11 a finishing blow) and
    // +0x25 (the hit, 2 a ground kick).
    bool fighting{};
    std::uint8_t fightMove{}, fightHit{};
    std::int32_t targetBone{};       // CPlayerPedData +0x70 (a player attacker)
    bool freeAiming{};               // CPlayerPedData::m_bFreeAiming
};

// CPedDamageResponse (CEventDamage +0x38).
struct PedDamageResponse {
    float damageHealth{};
    float damageArmour{};
    bool healthZero{};
    bool forceDeath{};
    bool damageCalculated{};
    bool checkIfAffectsPed{};
    float TotalDamage() const { return damageHealth + damageArmour; }
};

// The CEventDamage the code reads (0x4AD830 builds it; m_bAddToEventGroup is the constructor's true).
struct PedDamageEvent {
    std::int32_t source{-1};                 // CollisionWorld entity, -1 for none
    DamageSource sourceType{DamageSource::None};
    std::uint32_t startTime{};               // m_nStartTime
    std::int32_t weapon{weapon_type::Fall};
    std::int32_t piece{ped_piece::Torso};
    std::uint8_t direction{};
    // m_nAnimGroup (+0x28), m_nAnimID (+0x2C, 191 none), m_fAnimBlend (+0x30) and m_fAnimSpeed
    // (+0x34) as the constructor leaves them; CPed::KillPedWithCar chooses the knock-down clip.
    std::int32_t animGroup{};
    std::int32_t animId{191};
    float animBlend{8.0f};
    float animSpeed{1.0f};
    bool fallDown{};                       // CEventDamage +0x25 bit 1, ComputeDamageAnim
    bool animAdded{};                      // +0x25 bit 2 (m_bAnimAdded, CWeapon::GenerateDamageEvent)
    bool stealthMode{};                    // +0x25 bit 4 (GenerateDamageEvent)
    PedDamageResponse response;
};

// What the code reads outside the ped's own fields, and the CPlayerInfo fields it writes.
struct PedDamageWorld {
    // FindPlayerPed() (CWorld::Players[PlayerInFocus].m_pPed): this ped, another ped, or none.
    enum class PlayerPed : std::uint8_t { Self, Other, None };
    PlayerPed playerPed{PlayerPed::Self};
    bool canBeDamaged{true};         // CPlayerPedData::m_bCanBeDamaged of the focus player
    bool fireProof{};                // CPlayerInfo::m_bFireProof
    bool infiniteHealthCheat{};      // CCheat::m_aCheatsActive[CHEAT_INFINITE_HEALTH] (0x96916D)
    bool megaPunchCheat{};           // CHEAT_MEGA_PUNCH (0x969173)
    bool attached{};                 // CPed::m_pAttachedTo != nullptr
    bool hasJetPack{};               // CPedIntelligence::GetTaskJetPack() != nullptr
    // CWeaponInfo::GetWeaponInfo(weapon, STD)->m_nWeaponFire == WEAPON_FIRE_INSTANT_HIT. The
    // damage-only types have no weapon.dat row, so CWeaponInfo::Initialise leaves it melee (0).
    bool instantHitWeapon{};
    float defendWeakness{1.0f};      // m_pStats->m_fDefendWeakness of a ped that is not a player
    // A ped source (Self): CPedGroups::AreInSameGroup(ped, source) (0x5F7F40), and
    // m_nCreatedBy == PED_MISSION (+0x484 == 2) of the damaged ped.
    bool sourceInSameGroup{true};
    bool createdByMission{};
    // DamageSource::Ped: the attacker, the victim's bInVehicle with a vehicle, rand() (the forced
    // deaths) and CLocalisation's knock-down flag (0x56D2C0, explosives).
    PedDamageAttacker attacker;
    bool inVehicle{};
    std::function<std::int32_t()> rand;
    bool knockDownPeds{true};
    bool shootLimbs{true};           // CLocalisation::ShootLimbs (0x56D280): true in the US build
    std::uint32_t timeInMilliseconds{};
    // Written as the exe writes CPlayerInfo when the ped is the focus player.
    std::uint32_t lastTimeArmourLost{};
    std::uint32_t lastTimeEnergyLost{};
    std::uint32_t havocCaused{};
    // CPed::Say context the exe would play (0x158 pain high, 0x159 pain low, 0x165 drowning), -1 none.
    std::int32_t said{-1};
    bool annoyed{};                  // CPlayerPed::AnnoyPlayerPed(false) was called
    bool groupResponds{};            // CPlayerPed::MakeGroupRespondToPlayerTakingDamage (0x60A110) was called
    bool playerGroupReport{};        // the attacking player's group (0x5F6A10 on 0xC09928 + id * 0x2D4) was told
};

// CEventDamage::AffectsPed (0x4B35A0).
SA_CORE_API bool DamageAffectsPed(const PedPhysicsState& ped, const PedDamageEvent& event, const PedDamageWorld& world);

// new CPedDamageResponseCalculator(source, damage, weapon, piece, calculatorSpeak) (0x4AD3F0), then
// ComputeDamageResponse(ped, event.response, speak) (0x4B5AC0). Writes the ped's health, armour and
// last-damage fields, the response and the world's CPlayerInfo fields.
SA_CORE_API void ComputeDamageResponse(PedPhysicsState& ped, PedDamageEvent& event, float damage,
                                       bool calculatorSpeak, bool speak, PedDamageWorld& world);

}

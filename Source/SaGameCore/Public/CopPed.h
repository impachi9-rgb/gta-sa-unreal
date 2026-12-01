#pragma once

// CCopPed of gta_sa.exe 1.0 US: what a cop of each type is made with, the default cop model, who
// can be arrested, and the arrest itself (CTaskComplexArrestPed's first subtask,
// CTaskSimpleArrestPed). docs/notes/police.ru.md. Per ped; the caller owns the peds.

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

namespace sa { class CrtRandom; }

namespace sa::cop {

// eCopType.
enum class CopType : std::uint32_t { CityCop = 0, LapdM1 = 1, Swat1 = 2, Swat2 = 3, Fbi = 4, Army = 5, CSher = 7 };

// eWeaponType values the cops use.
namespace weapon {
constexpr std::int32_t kNightstick = 3, kPistol = 22, kShotgun = 25, kMicroUzi = 28, kMp5 = 29, kM4 = 31;
}

// CCopPed::CCopPed (0x5DDC60, jump table 0x5DDE5C).
struct CopPedSetup {
    std::int32_t model = -1;           // SetModelIndex
    std::int32_t weapon = -1;          // GiveWeapon(nightstick, 1000, true) for the street cops
    std::int32_t delayedWeapon = -1;   // GiveDelayedWeapon(weapon, 1000)
    std::int32_t currentWeapon = -1;   // SetCurrentWeapon; -1: the street cops' m_nActiveWeaponSlot = 0
    float armour = 0.0f;               // +0x548; the street cops get 0, set explicitly
    bool setArmour = false;
    std::uint8_t shootingRange = 0;    // +0x719 (m_nWeaponShootingRange)
    std::uint8_t accuracy = 0;         // +0x71A (m_nWeaponAccuracy)
    float decisionMakerRadius = 60.0f; // CPedIntelligence +0xC8
    std::int32_t pedsToScan = 8;       // CPedIntelligence +0xC4
};
// `copTypeOrModel` outside the table (6, 8 and up) is a model index the exe sets as it is.
SA_CORE_API CopPedSetup CopPedForType(std::uint32_t copTypeOrModel, std::int32_t defaultCopModel);

// CStreaming::GetDefaultCopModel (0x407C00, body 0x156C9E0): the current level's cop (283 country,
// 280 Los Santos, 281 San Fierro, 282 Las Venturas) when loaded, else the first loaded of those
// four, else -1. currentLevel is CTheZones::m_CurrLevel (0xBA6718).
SA_CORE_API std::int32_t GetDefaultCopModel(std::uint32_t currentLevel, const std::function<bool(std::int32_t)>& loaded);
inline constexpr std::int32_t kDefaultCopModels[5] = {283, 280, 281, 282, 284};  // 0x8A5AA0; 284 bike cop

// The cop type CPopulation::AddPedInCar (0x613A00) gives a law enforcer's occupants: Enforcer SWAT,
// FBI Rancher FBI, Rhino and Barracks army, the police bike LAPDM1, the rest city cops; -1 (not a
// police vehicle).
SA_CORE_API std::int32_t CopTypeForVehicleModelOrNone(std::int32_t model);
inline std::uint32_t CopTypeForVehicleModel(std::int32_t model) {
    const std::int32_t t = CopTypeForVehicleModelOrNone(model);
    return t < 0 ? 0u : static_cast<std::uint32_t>(t);
}

// CPed::CanBeArrested (0x5DF060): not DIE (0x36), DEAD (0x37), ARRESTED (0x3F), ENTER_CAR (0x3B)
// or EXIT_CAR (0x3D).
SA_CORE_API bool CanBeArrested(std::int32_t pedState);

// CTaskComplexArrestPed::CreateFirstSubTask (0x6907A0): the task type the arrest starts with.
struct ArrestTarget {
    bool exists = true;
    bool inVehicle = false;               // +0x46C bit 8
    bool vehicleIsBikeOrQuad = false;     // m_nVehicleClass BIKE or subclass QUAD
    bool vehicleIsBoat = false;
    bool vehicleUpsideDownOrOnSide = false;
};
struct ArrestFirstSubTask {
    std::int32_t taskType = -1;           // 1000 on foot, 703 bike, 722 car, 1003 boat / upside down
    std::int32_t selectWeapon = -1;       // a boat with a melee weapon in hand: shotgun, else pistol
    bool givePistol = false;              // GiveWeapon(pistol, 10) first
};
SA_CORE_API ArrestFirstSubTask CreateArrestFirstSubTask(const ArrestTarget& target, bool copHoldsMelee,
                                                        bool copHasShotgun, bool copHasPistol);

// CTaskSimpleArrestPed (0x68B620): the arresting anim (ARRESTgun, 139, blend 4.0) and its effects.
struct ArrestPedTask {
    bool animStarted = false;             // +0x10: the association exists
    bool finished = false;                // +0xC: FinishAnimArrestPedCB (0x68B7D0) ran
};
struct ArrestPedStep {
    bool givePistol = false;              // a melee weapon in hand: GiveWeapon(pistol, 10), selected
    bool startAnim = false;               // StartAnim (0x68B7E0) ran this step, with:
    bool targetSaysArrested = false;      //   CPed::Say(13) when the target is a player
    bool setTargetArrested = false;       //   PEDSTATE_ARRESTED (0x3F) when CanSetPedState
    bool setArrestingOfficer = false;     //   the player's CPlayerPedData::m_ArrestingOfficer when empty
    bool setCopArrestState = false;       //   the cop's PEDSTATE_ARREST_PLAYER (0x31); target +0x474 |= 0x40
    bool faceTarget = false;              // the anim plays: heading at the target's bone 3, gun pointed
};
// 0x68B8A0. targetIsPlayer: pedType 0/1; officerSlotEmpty: the player's m_ArrestingOfficer is null.
SA_CORE_API ArrestPedStep ProcessArrestPed(ArrestPedTask& task, bool copHoldsMelee, bool copIsCop, bool targetIsPlayer,
                                           bool targetCanSetPedState, bool officerSlotEmpty);
// FinishAnimArrestPedCB (0x68B7D0): the anim was deleted.
inline void FinishAnimArrestPed(ArrestPedTask& task) { task.finished = true; task.animStarted = false; }


// CStreaming::StreamCopModels (0x40A150, body 0x156C100 behind SecuROM; the bike-cop branch is
// obfuscated and follows gta-reversed). Called from CStreaming::LoadInitialPeds (level 1, no
// player yet) and every CStreaming::StreamVehiclesAndPeds (0x40B700) with CTheZones::m_CurrLevel.
struct CopModelStreamingState {
    bool copBikeLoaded = false;            // CStreaming::m_bCopBikeLoaded (0x9654BE)
    std::uint32_t nextCopBikeToggle = 0;   // ms_nTimePassedSinceLastCopBikeStreamedIn (0x9654C0)
};
struct CopModelStreamingInputs {
    std::uint32_t level = 1;        // eLevelName; 0 country side
    std::int32_t currArea = 0;      // CGame::currArea (0xB72914): only 0 streams (CanSeeOutSideFromCurrArea)
    bool hasWanted = false;         // FindPlayerWanted() != nullptr
    std::int32_t wantedLevel = 0;
    bool disableCopBikes = false;   // CStreaming::m_bDisableCopBikes (0x9654BF)
    std::uint32_t timeInMs = 0;     // CTimer::m_snTimeInMilliseconds
};
struct CopModelRequest {
    bool request = false;           // false: the function returned at once (an interior)
    std::uint32_t index = 0;        // index into kDefaultCopModels / kDefaultCopCarModels; 4 bike
    std::int32_t pedModel = -1, carModel = -1;
    // Both of this index loaded: the other indices' cops (unless index 4) and cars are made
    // deletable (SetModelIsDeletable on the model and its TXD).
    bool othersDeletable = false;
};
inline constexpr std::int32_t kDefaultCopCarModels[5] = {599, 596, 597, 598, 523};  // 0x8A5A8C
// random: CGeneral::GetRandomNumberInRange(30000, 50000) for the next cop bike toggle.
SA_CORE_API CopModelRequest StreamCopModels(CopModelStreamingState& state, const CopModelStreamingInputs& in,
                                            CrtRandom& random, const std::function<bool(std::int32_t)>& loaded);

}  // namespace sa::cop

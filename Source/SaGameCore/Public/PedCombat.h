#pragma once

#include "Fight.h"
#include "PedReactions.h"
#include "SaCoreExport.h"
#include "StepRate.h"

#include <cstdint>
#include <functional>
#include <memory>

// How an ordinary ped answers damage in gta_sa.exe 1.0 US and how it then fights on foot: the
// decision CEventGroup::Add gives a CEventDamage, CEventHandler::ComputeDamageResponse (0x4C0170)
// and ComputePersonalityResponseToDamage (0x4BF9B0), IsKillTaskAppropriate (0x4BC3E0), and the
// melee AI under CTaskComplexKillPedOnFoot: CTaskSimpleFightingControl (0x62A0A0, its
// CalcMoveCommand 0x624B50) driving CTaskSimpleFight with its ChooseAttackAI (0x624A40). Read in
// the disassembly; gta-reversed served as the map of names. The tasks are in PedCombatTasks.cpp;
// addresses, what is not ported and the deviations: docs/notes/ped-combat.ru.md.
namespace sa {

namespace ped_task {
inline constexpr std::int32_t NoneQuiet = 251, ComplexUseAttractor = 258, ComplexUseAttractorRun = 261,
    ComplexUseAttractorSprint = 262, ComplexKillPedOnFootMelee = 1001, ComplexKillPedOnFootArmed = 1002,
    ReactToAttack = 1006, SimpleFight = 1016, SimpleFightingControl = 1019, KillPedOnFootStealth = 1028,
    KillCriminal = 1105, SignalAfterKill = 1210, SeekEntity = 907, FleeAnyMeansEvent = 927, Finished = 1302,
    CarFleeScene = 726, KillPedOnFootOrCar = 729, Unknown513 = 513, SimpleNone = 200;
}

// CEventHandler::IsKillTaskAppropriate (0x4BC3E0): a mission ped always fights; another does not
// fight a source that holds a weapon that is no melee weapon while its own is one.
SA_CORE_API bool IsKillTaskAppropriate(bool pedCreatedByMission, bool pedWeaponMelee, bool sourceWeaponMelee);

// What CEventHandler::ComputePersonalityResponseToDamage (0x4BF9B0) reads.
struct PedDamagePersonality {
    std::int32_t taskId{ped_task::None}; // CEventEditableResponse::m_TaskId (+0xE) the decision gave
    PedThreat source;                    // the damaging ped (GetSourceEntity)
    bool sourceIsPlayer{}, sourceWeaponMelee{true};
    std::int32_t sourcePedType{};
    bool createdByMission{}, wantedByPolice{}, pedWeaponMelee{true};
    bool inVehicle{}, hasVehicle{}, vehicleDriver{};
    bool hasDuckTask{};                  // CPedIntelligence::GetTaskDuck(true)
};
// The response, as PedResponse names it (NotPorted with `task` for the exe's tasks the port has
// not). `said` is the CPed::Say context (0xB2 for the flee answers), -1 for none. The duck
// answer takes its rand() (GetRandomNumberInRange(2000, 5000)) like the exe.
SA_CORE_API PedResponse ComputePersonalityResponseToDamage(const PedDamagePersonality& in, CrtRandom& random,
                                                           std::int32_t& said);
// CEventHandler::ComputePedThreatResponse (0x4C19A0) for a CEventAcquaintancePedHate: the same
// inputs (taskId is the event's m_TaskId, source its m_AcquaintancePed). No rand() is taken.
SA_CORE_API PedResponse ComputePedThreatResponse(const PedDamagePersonality& in);

// CPed::GiveWeaponAtStartOfFight (0x5E8AB0): the weapon a ped that is not a mission ped and
// holds no weapon gets when a fight starts (gang members a pistol, the criminal, dealer and
// type 22 peds a knife or a pistol, by the low ten bits of m_nRandomSeed); 0 for none.
SA_CORE_API std::int32_t WeaponAtStartOfFight(bool createdByMission, std::int32_t activeWeapon, std::int32_t pedType,
                                              std::uint16_t randomSeed, bool hasDelayedWeapon);

// CTaskSimpleFightingControl::CalcMoveCommand (0x624B50) for a ped target: the command (3
// forward, 7..10 the hits of the fight's direction table) or -1 (0xFFFF) for none. `attackTimer`
// is the task's +0x1C, moved on by the time step when the target is outside 15 degrees.
struct FightControlTarget {
    bool exists{};
    std::uint8_t type{3};  // CEntity type: 3 ped, 2 vehicle (not ported), else an object
    Vector3 position{};
};
SA_CORE_API std::int16_t FightingControlMoveCommand(const Vector3& pedPosition, float pedCurrentRotation,
                                                    const FightControlTarget& target, float attackRange,
                                                    std::uint32_t& attackTimer, float timeStep, CrtRandom& random,
                                                    const StepRate& rate = {});

// CTaskSimpleFightingControl (0x24 bytes) without its tree: what CTaskSimpleFightingControl::
// ProcessPed (0x62A0A0) decides for one step of the ped's CTaskSimpleFight.
struct FightingControlState {
    float angleRange{};          // +0x10, the constructor's second argument (unused here)
    float attackRange{8.0f};     // +0x14: set to the fight's GetRange each step
    float rateMultiplier{1.0f};  // +0x18
    std::uint32_t attackTimer{}; // +0x1C: when the next attack starts (0: pick a new time)
    std::uint32_t blockTimer{};  // +0x20: how long the block lasts
};
struct FightingControlInputs {
    std::uint8_t shootingRate{40};    // CPed::m_nWeaponShootingRate (+0x719)
    std::uint16_t statFlags{};        // CPedStats +0x30, read as the rate of a random ped at 40
    bool createdByMission{}, isCop{};
    std::uint8_t fightingStyle{4};    // CPed::m_nFightingStyle (+0x72D)
    std::int32_t activeWeapon{};
    bool fightJustCreated{};          // the slot was empty and the fight was made this step
    std::int8_t comboSet{};           // the fight's +0x24 before this step
    float fightRange{1.5f};           // CTaskSimpleFight::GetRange: the combo's range
    std::uint32_t now{};
    float timeStep{1.0f};
    StepRate rate{};                  // not in the exe: docs/notes/sim-rate.ru.md
    Vector3 pedPosition{};
    float pedCurrentRotation{};
    FightControlTarget target;
};
// The command for CTaskSimpleFight::ControlFight. Takes rand() where the exe does.
SA_CORE_API std::int8_t FightingControlCommand(FightingControlState& state, const FightingControlInputs& in,
                                               CrtRandom& random);

// The ped's TASK_SECONDARY_ATTACK as the AI's tasks see it (CTaskManager +0x24 slot 0), kept per
// ped by the host. FightingControl creates and steers the fight; the host runs its ProcessPed
// after the ped's tasks with the fight's services (Fight.h) and refreshes `target` each step.
struct PedCombatAttack {
    std::unique_ptr<FightTask> fight;    // CTaskSimpleFight (1016)
    bool otherAttack{};                  // another secondary attack task (CTaskSimpleUseGun ...): not ported
    // CTaskSimpleFight::MakeAbortable (0x6239F0) through the host's FightPed and FightInputs.
    std::function<bool(FightTask&, std::int32_t priority)> abortFight;
    // CTaskSimpleFight::GetRange (0x61C630) of the host's melee table.
    std::function<float(const FightTask&)> fightRange;
    // The first combo's range (DAT_00C170D4), what the melee task reads without a fight.
    float defaultRange{1.5f};
    // The fight's target entity of this step (the threat's ped), refreshed by the host.
    FightEntity target;
    // The last task of the exe the combat tasks wanted and the port has not (0 none): the host
    // logs it once.
    std::int32_t notPorted{};
    // Outputs for the host's log.
    std::int8_t lastCommand{-1};
    std::uint32_t commands{};
    std::int32_t giveWeapon{};           // GiveWeaponAtStartOfFight: the weapon the host gives, 0 none
};

// What the combat tasks read of the ped besides PedReactionProfile.
struct PedCombatProfile {
    std::uint8_t fightingStyle{4};
    std::int32_t activeWeapon{};         // m_aWeapons[m_nSelectedWepSlot].m_eWeaponType
    bool weaponMelee{true};              // CWeapon::IsTypeMelee of the active weapon
    bool wantedByPolice{};
    bool hasDelayedWeapon{};
};

}

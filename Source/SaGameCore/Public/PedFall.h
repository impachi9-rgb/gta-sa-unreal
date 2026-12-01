#pragma once

#include "KnockOffBike.h"
#include "PedDamage.h"
#include "PedJump.h"
#include "PedReactions.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

// The ped's tasks as CPedIntelligence::Process (0x608260) runs them for falling, from the
// gta_sa.exe 1.0 US disassembly: the in-air part of CEventScanner::ScanForEvents (0x607ECE..
// 0x607F5A, CPedGeometryAnalyser::IsInAir 0x5F1CB0, CEventInAir::AffectsPed 0x4B0C00), the ped's
// CEventGroup and CEventHandler::HandleEvents (0x4C3F10) for CEventInAir, and CTaskManager with the
// two primary slots the fall uses: TASK_PRIMARY_EVENT_RESPONSE_TEMP, where the in-air event puts
// CTaskComplexInAirAndLand(false, false) when a ped leaves the ground without jumping, and
// TASK_PRIMARY_PRIMARY, where PlayerControlZelda puts CTaskComplexJump. Every state lives in the
// instance. Addresses, divergences and the host's call order are in docs/notes/ped-fall.ru.md.
namespace sa {

// The event state, for tests and debugging.
struct PedInAirEventState {
    // The ped's CEventGroup: m_nTimeActive of each event in order (m_bValid is always false).
    std::vector<std::int32_t> group;
    std::vector<bool> damage;      // which of them are CEventDamage
    std::vector<bool> inWater;     // which of them are CEventInWater
    bool currentTempEvent{};       // CEventHandlerHistory's temporary event (a CEventInAir) is set
    // The history's non-temporary event: -1 none, else its type (9 CEventDamage, 0x42 CEventInWater).
    std::int32_t currentNonTempEvent{-1};
    // The history's aborted task: -1 none, 0 .. 3 the tree in that slot, 99 a tree since deleted.
    std::int32_t abortedSlot{-1};
};

class SA_CORE_API PedIntelligence {
public:
    PedIntelligence();
    ~PedIntelligence();
    PedIntelligence(const PedIntelligence&) = delete;
    PedIntelligence& operator=(const PedIntelligence&) = delete;

    // PlayerControlZelda's SetTask(new CTaskComplexJump(forceClimb), TASK_PRIMARY_PRIMARY) (0x681AF0).
    void StartJump(PedJumpContext& context, std::int32_t forceClimb = force_climb::Ok, bool usePlayerLaunchForce = false);

    // CPedIntelligence::Process as far as the fall needs it: the in-air scan (once the time is past
    // nextScanTime), HandleEvents, then ManageTasks of the active slot. Runs where the host's
    // PedIntelligenceHook runs. Afterwards ped.fallFallAnimation tells the landing damage
    // whether FALL_FALL is on the clump.
    void Process(PedJumpContext& context);
    // Process in its two halves, for a host that runs the default task (PlayerOnFoot) where the exe
    // does: ProcessEvents, PlayerOnFoot if !HasActiveTask(), then ManageTasks (without a tree it only
    // updates ped.fallFallAnimation).
    void ProcessEvents(PedJumpContext& context);
    void ManageTasks(PedJumpContext& context);

    // CEventGroup::Add of a CEventDamage from the world (PedDamage.h), after the exe's
    // AffectsPed and ComputeDamageResponse: what CPed::ProcessEntityCollision does after a landing
    // (0x5E2FA7) and CPlayerPed::HandlePlayerBreath after the breath runs out. world is what the
    // event's AffectsPed reads when HandleEvents asks again.
    void AddDamageEvent(const PedDamageEvent& event, const PedDamageWorld& world);
    // The same for damage from a ped (CWeapon::GenerateDamageEvent): the CEventDamage is an
    // editable response, so CEventGroup::Add first asks the decision maker (the three
    // ComputeResponseTaskOfType calls, then ComputeResponseTaskType with event 9), and the event
    // keeps its source. HandleEvents answers it in ComputeDamageResponse with
    // ComputePersonalityResponseToDamage (PedCombat.h). Needs context.reactions for the decision.
    void AddDamageEvent(PedJumpContext& context, const PedDamageEvent& event, const PedDamageWorld& world,
                        PedThreat source);
    // The decision the last damage event from a ped got (m_TaskId), for hosts and tests.
    std::int32_t lastDamageDecision{-1};
    // The landing damage of the frame (context.physics.fallDamage) as CPed::ProcessEntityCollision
    // handles each one (0x5E2F23..0x5E2FAC, 0x5E2FF0..0x5E3071): CEventDamage(the entity landed on,
    // WEAPON_FALL, PED_PIECE_TORSO), AffectsPed, ComputeDamageResponse(speak) with a calculator
    // that does not speak, and AddDamageEvent. Call it after the frame's physics; world.said and the
    // CPlayerInfo fields report what happened.
    void ReceiveLandingDamage(PedJumpContext& context, PedDamageWorld& world);

    // The end of CEventHandler::ComputeKnockOffBikeResponse (0x4B9FF0) for a CEventKnockOffBike
    // (EVENT_KNOCK_OFF_BIKE 8, priority 70, not temporary) the caller has placed and pushed
    // (KnockOffBike.h): RecordCurrentEvent and SetEventResponseTask put the response's task in
    // TASK_PRIMARY_EVENT_RESPONSE_NONTEMP. False when the response has no task.
    bool StartKnockOffBikeResponse(PedJumpContext& context, const KnockOffBikeResponse& response);

    // GetActiveTask()->GetTaskType() for PlayerControlInputs::activeTaskType: the event responses,
    // else the primary task, else the default task PlayerOnFoot.
    std::int32_t ActiveTaskType() const;
    bool HasActiveTask() const { return physical_ || response_ || persistent_ || primary_; }
    // TASK_PRIMARY_PHYSICAL_RESPONSE: CTaskComplexFallAndGetUp of a ped a vehicle knocked down.
    const PedJumpTask* PhysicalTask() const { return physical_.get(); }
    // CTaskManager::GetSimplestActiveTask()->GetTaskType() (0x6819D0), -1 without a task tree.
    std::int32_t SimplestActiveTaskType() const;
    const PedJumpTask* ResponseTask() const { return response_.get(); } // TASK_PRIMARY_EVENT_RESPONSE_TEMP
    const PedJumpTask* PersistentTask() const { return persistent_.get(); } // TASK_PRIMARY_EVENT_RESPONSE_NONTEMP
    const PedJumpTask* PrimaryTask() const { return primary_.get(); }   // TASK_PRIMARY_PRIMARY
    // The ped is dying or dead: CTaskComplexDie holds TASK_PRIMARY_EVENT_RESPONSE_NONTEMP.
    bool Dying() const { return persistent_ && persistent_->Type() == task_type::ComplexDie; }
    PedInAirEventState Events() const;

    // The reactions (PedReactions.h, docs/notes/ped-reactions.ru.md). CEventGroup::Add (0x4AB420)
    // of an event with an editable response: the decision maker gives it a task
    // (CEventEditableResponse::ComputeResponseTaskType 0x4B56C0, after the three
    // ComputeResponseTaskOfType calls that ask about informing the group, informing friends and
    // looking at the source), AffectsPed is asked, and an event with a response joins the group.
    // HandleEvents answers it later (CEventHandler::ComputeEventResponseTask 0x4C3870). Needs
    // context.reactions; returns whether the event was added.
    bool AddReactionEvent(PedJumpContext& context, PedReactionEvent event);
    // CEventHandler::GetCurrentEventType (0x4B8CC0): the temporary event first, -1 for none.
    std::int32_t CurrentEventType() const;
    // The tail of CEventHandler::HandleEvents for an event whose response the caller computed
    // itself (CEventDraggedOutCar, CarJack.h): RecordCurrentEvent and SetEventResponseTask
    // (0x4BC600) with the response's task. False when the response has no ported task.
    bool StartReactionResponse(PedJumpContext& context, const PedReactionEvent& event, const PedResponse& response);
    // What the ped's events read of it besides its physics state.
    PedReactionProfile reaction;
    // The last response CEventHandler computed for a reaction event and the event's type, for
    // hosts and tests; responses counts them (also those without a task).
    PedResponse lastResponse;
    std::int32_t lastResponseEvent{-1};
    std::uint32_t responses{};

    // CEventScanner::m_nNextScanTime (0x605300): the constructor sets it to the creation time plus
    // up to 3 s; ScanForEvents (0x607E50) skips everything until CTimer::m_snTimeInMilliseconds is
    // past it. 0 scans from the first frame.
    std::uint32_t nextScanTime{};
    // CCollisionEventScanner::m_bAlreadyHitByCar (CPedIntelligence +0x260): CPed::KillPedWithCar
    // sets it, the next collision scan skips the vehicle and clears it (CarHitsPed.h).
    bool alreadyHitByCar{};
    // CEventGotKnockedOverByCar (0x4B1B60) that CEventHandler::ComputeDamageResponse adds for a
    // knocked-down ped that is not a player (0x4C0795); its response is not ported.
    std::uint32_t knockedOverByCarEvents{};
    // MakeAbortable(ABORT_PRIORITY_URGENT) of the default task when no tree is active:
    // CTaskSimplePlayerOnFoot agrees unless it has a secondary attack task.
    bool defaultTaskAbortable{true};

private:
    struct Frame;
    bool IsInAir(PedJumpContext& c) const;
    bool AffectsPed(PedJumpContext& c, Frame& f) const;
    void ScanInAir(PedJumpContext& c, Frame& f);
    void HandleEvents(PedJumpContext& c, Frame& f);
    void Respond(PedJumpContext& c);
    void RespondToDamage(PedJumpContext& c, PedDamageEvent& e, PedThreat source = {}, std::int32_t task = 200,
                         const PedDamageWorld* world = nullptr);
    void RespondToDamageByPersonality(PedJumpContext& c, const PedDamageEvent& e, PedThreat source, std::int32_t task);
    void RespondToReaction(PedJumpContext& c, PedReactionEvent e);
    bool ReactionAffectsPed(PedJumpContext& c, const PedReactionEvent& e) const;
    PedJumpTask* ActiveTree() const {
        return physical_   ? physical_.get()
             : response_   ? response_.get()
             : persistent_ ? persistent_.get()
                           : primary_.get();
    }

    // One event of the ped's CEventGroup: CEventInAir (0x21), CEventDamage (9), CEventInWater (0x42)
    // or a reaction event (CEventGunShot, CEventGunAimedAt, CEventPotentialGetRunOver).
    enum class Kind : std::uint8_t { InAir, Damage, InWater, Reaction };
    struct GroupEvent {
        std::int32_t timeActive{};      // m_nTimeActive; kRemoved marks a deleted slot
        Kind kind{Kind::InAir};
        PedDamageEvent event;           // CEventDamage
        PedDamageWorld world;
        float acceleration{};           // CEventInWater::m_acceleration
        PedReactionEvent reaction;      // the reaction events
        PedThreat damageSource;         // CEventDamage::m_pSourceEntity when it is a ped the host names
        std::int32_t damageTask{200};   // CEventEditableResponse::m_TaskId of the CEventDamage
    };
    // An event CEventHandlerHistory keeps a clone of.
    struct HistoryEvent {
        Kind kind{Kind::InAir};
        std::int32_t type{}, priority{};
        PedThreat source;               // GetSourceEntity of a reaction event or a CEventDamage
        bool sourceIsPlayer{};
        std::int32_t weapon{-1};        // CEventDamage::m_weaponType (FUN_004ADBF0 compares it)
    };
    static std::int32_t TypeOf(const GroupEvent& e);
    static std::int32_t PriorityOf(const GroupEvent& e);
    bool TakesPriorityOver(PedJumpContext& c, const GroupEvent& e, const HistoryEvent& other) const;
    HistoryEvent History(PedJumpContext& c, const GroupEvent& e) const;
    void RecordCurrentEvent(const HistoryEvent& e); // 0x4BC4B0
    void ReceiveWaterEvents(PedJumpContext& c);
    void RespondToWater(PedJumpContext& c);
    std::unique_ptr<PedJumpTask> physical_, response_, persistent_, primary_;
    std::uint32_t physicalId_{}, responseId_{}, persistentId_{}, primaryId_{}, nextId_{1};
    std::vector<GroupEvent> group_;
    // CEventHandlerHistory: the current temporary event (a CEventInAir or a
    // CEventPotentialGetRunOver), the current non-temporary one, and the non-temporary one a
    // temporary event put aside (m_StoredEventActive).
    std::optional<HistoryEvent> historyTemp_, historyNonTemp_, historyStored_;
    std::uint32_t aborted_{};           // the id of the recorded aborted tree, 0 for none
};

}

#pragma once

// CPedScriptedTaskRecord::ms_scriptedTasks (0xC0B1E8) in the host (SaScriptTaskRecords.cpp): the
// core's 128 records (ScriptedTaskRecords.h, proven by tests/scripted_task_records_comparison.cpp)
// over the tasks FSaScriptPedHost carries out. GET_SCRIPT_TASK_STATUS reads them.
#include "CoreMinimal.h"

#include "ScriptedTaskRecords.h"

#include <cstdint>

class FSaScriptTaskRecords final : public sa::scriptrecords::Services
{
public:
    // What the host's task state says about a ped (a script ped handle or the player's): its
    // script task is still running, and it runs in the secondary slot.
    struct FRunning
    {
        bool bRunning{};
        bool bSecondary{};
    };
    explicit FSaScriptTaskRecords(TFunction<FRunning(std::int32_t)> InRunning);

    // CRunningScript::GivePedScriptedTask (0x465C20), the CEventScriptCommand branch: the event
    // goes to the ped and a vacant record takes it (Set, 0x608390), stage 0.
    void Given(std::int32_t Handle, std::int32_t Command);
    // CEventHandler::ComputeScriptCommandResponse (0x4BA7C0): the ped took the event and runs its
    // task: the record of the event is associated with the task (0x608520), stage 1.
    void Started(std::int32_t Handle);
    // The script cleared the ped's tasks: no event, no task.
    void Cleared(std::int32_t Handle);
    // The ped is deleted: the references to it in the records become null (CEntity's reference
    // list), so the next Process flushes them.
    void Removed(std::int32_t Handle);
    // CPedScriptedTaskRecord::Process (0x6085E0): at the end of CWorld::Process and in
    // CPedIntelligence::ClearTasks.
    void Process();
    // GET_SCRIPT_TASK_STATUS (case 0x062E): GetStatus(ped, command) (0x608710), 7
    // (MAX_NUM_STAGES) when there is no record.
    std::int32_t Status(std::int32_t Handle, std::int32_t Command) const;

    void CleanPedReference(sa::scriptrecords::Record& Record) override;
    void RegisterPedReference(sa::scriptrecords::Record& Record) override;
    bool HasEvent(const sa::scriptrecords::Record& Record) override;
    sa::scriptrecords::Identity BrainTask(sa::scriptrecords::Identity Ped) override;
    bool HasGroup(sa::scriptrecords::Identity Ped) override;
    sa::scriptrecords::Identity GroupTask(sa::scriptrecords::Identity Ped) override;
    sa::scriptrecords::Identity ActiveTask(sa::scriptrecords::Identity Ped) override;
    std::array<sa::scriptrecords::Identity, 5> PrimaryTasks(sa::scriptrecords::Identity Ped) override;
    bool HasSecondaryTask(sa::scriptrecords::Identity Ped, sa::scriptrecords::Identity Task) override;

private:
    // The ped's CEventScriptCommand waiting in its event group and the task it made.
    struct FPedTask
    {
        sa::scriptrecords::Identity Event{};
        sa::scriptrecords::Identity Task{};
    };
    static sa::scriptrecords::Identity Id(std::int32_t Handle) { return static_cast<sa::scriptrecords::Identity>(Handle); }
    sa::scriptrecords::Identity RunningTask(sa::scriptrecords::Identity Ped, bool bSecondary);

    TFunction<FRunning(std::int32_t)> Running;
    sa::scriptrecords::Records Records; // stays at this address: the host object is on the heap
    TMap<sa::scriptrecords::Identity, FPedTask> Peds;
    sa::scriptrecords::Identity NextEvent{};
    sa::scriptrecords::Identity NextTask{};
    bool bFullLogged{};
    bool bLog{}; // -SaTaskRecordLog: every record's stage as it changes
};

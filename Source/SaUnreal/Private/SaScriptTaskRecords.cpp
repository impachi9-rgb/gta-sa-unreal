// CPedScriptedTaskRecord in the host (docs/notes/scripted-task-records.ru.md, ADR 0206): the core
// keeps the 128 records and their stages; this file is the ped side the records ask about. A
// script task given to a ped is a CEventScriptCommand until the ped takes it
// (FSaScriptPedHost::RunTask's first step, the player's StartPlayerTask), then a task in its
// primary slot (the secondary slot for TASK_PLAY_ANIM_SECONDARY) while the host carries it out.
// Identities are the script ped handles (the player's is FSaScriptWorld::kPlayerPed) and two
// counters for the events and tasks; none is a pointer.
//
// Not modelled: the group branch of GivePedScriptedTask (CPedGroupIntelligence::
// SetScriptCommandTask, stage 4) and the attractor brains' CScriptedBrainTaskStore (stage 5): the
// host gives every script task through the event, so HasGroup and BrainTask answer none.
//
// -SaTaskRecordLog logs each record as it is set, takes its task and changes stage or goes.
#include "SaScriptTaskRecords.h"

#include "SaScenarioSequence.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptTaskRecords, Log, All);

FSaScriptTaskRecords::FSaScriptTaskRecords(TFunction<FRunning(std::int32_t)> InRunning) : Running(MoveTemp(InRunning))
{
    // CPedScriptedTaskRecordData's constructor for every record (0x608330): vacant, stage 3.
    for (sa::scriptrecords::Record& Record : Records.entries)
    {
        Record.Construct();
    }
    bLog = SaRunParam(TEXT("SaTaskRecordLog"));
}

void FSaScriptTaskRecords::Given(std::int32_t Handle, std::int32_t Command)
{
    // CPedIntelligence::AddEvent: the ped's event group holds the new CEventScriptCommand.
    if (++NextEvent == 0)
    {
        ++NextEvent;
    }
    FPedTask& Ped = Peds.FindOrAdd(Id(Handle));
    Ped.Event = NextEvent;
    Ped.Task = 0; // the event replaces whatever the ped ran (the host's Give does the same)
    const std::int32_t Slot = Records.GetVacantSlot();
    if (Slot < 0)
    {
        // The executable writes ms_scriptedTasks[-1] (before the array): not repeated here.
        if (!bFullLogged)
        {
            bFullLogged = true;
            UE_LOG(LogSaScriptTaskRecords, Warning,
                TEXT("Scripted task records: all 128 records are in use; task 0x%04X of ped %d has no record (logged once)."),
                Command, Handle);
        }
        return;
    }
    Records.entries[Slot].SetEvent(Id(Handle), Command, Ped.Event, *this);
    if (bLog)
    {
        UE_LOG(LogSaScriptTaskRecords, Display, TEXT("Scripted task records: ped %d task 0x%04X: record %d, stage 0 (event)."),
            Handle, Command, Slot);
    }
}

void FSaScriptTaskRecords::Started(std::int32_t Handle)
{
    FPedTask* Ped = Peds.Find(Id(Handle));
    if (Ped == nullptr || Ped->Event == 0)
    {
        return; // the next task of a running sequence: the same CTaskComplexUseSequence
    }
    if (++NextTask == 0)
    {
        ++NextTask;
    }
    // ComputeScriptCommandResponse: GetRecordAssociatedWithEvent, then AssociateWithTask.
    const std::int32_t Index = Records.GetRecordAssociatedWithEvent(Ped->Event);
    Ped->Event = 0;
    Ped->Task = NextTask;
    if (Index >= 0)
    {
        Records.entries[Index].AssociateWithTask(Ped->Task);
        if (bLog)
        {
            UE_LOG(LogSaScriptTaskRecords, Display, TEXT("Scripted task records: ped %d task 0x%04X: record %d, stage 1 (task)."),
                Handle, Records.entries[Index].command, Index);
        }
    }
}

void FSaScriptTaskRecords::Cleared(std::int32_t Handle)
{
    if (FPedTask* Ped = Peds.Find(Id(Handle)))
    {
        *Ped = {};
    }
}

void FSaScriptTaskRecords::Removed(std::int32_t Handle)
{
    Peds.Remove(Id(Handle));
    for (sa::scriptrecords::Record& Record : Records.entries)
    {
        if (Record.ped == Id(Handle))
        {
            Record.ped = 0;
        }
    }
}

void FSaScriptTaskRecords::Process()
{
    if (!bLog)
    {
        Records.Process(*this);
        return;
    }
    const std::array<sa::scriptrecords::Record, sa::scriptrecords::Records::kCount> Before = Records.entries;
    Records.Process(*this);
    for (int32 Index = 0; Index < sa::scriptrecords::Records::kCount; ++Index)
    {
        const sa::scriptrecords::Record& Old = Before[Index];
        const sa::scriptrecords::Record& New = Records.entries[Index];
        if (Old.Vacant() || (Old.stage == New.stage && !New.Vacant()))
        {
            continue;
        }
        if (New.Vacant())
        {
            UE_LOG(LogSaScriptTaskRecords, Display, TEXT("Scripted task records: ped %u task 0x%04X: record %d flushed (stage %d)."),
                Old.ped, Old.command, Index, Old.stage);
        }
        else
        {
            UE_LOG(LogSaScriptTaskRecords, Display, TEXT("Scripted task records: ped %u task 0x%04X: record %d, stage %d -> %d."),
                New.ped, New.command, Index, Old.stage, New.stage);
        }
    }
}

std::int32_t FSaScriptTaskRecords::Status(std::int32_t Handle, std::int32_t Command) const
{
    // A handle of no ped is CPools::GetPedPool().GetAt's null, which matches records whose ped
    // is null (GetStatus compares pointers).
    const std::int32_t Stage = Records.GetStatus(Id(Handle), Command);
    return Stage == -1 ? 7 : Stage;
}

void FSaScriptTaskRecords::CleanPedReference(sa::scriptrecords::Record&)
{
    // CEntity::CleanUpOldReference: the host nulls the field in Removed instead of keeping a list.
}

void FSaScriptTaskRecords::RegisterPedReference(sa::scriptrecords::Record&) {}

bool FSaScriptTaskRecords::HasEvent(const sa::scriptrecords::Record& Record)
{
    // CEventGroup::HasEvent: the ped's script command event still waits to be taken.
    const FPedTask* Ped = Peds.Find(Record.ped);
    return Ped != nullptr && Ped->Event != 0 && Ped->Event == Record.event;
}

sa::scriptrecords::Identity FSaScriptTaskRecords::BrainTask(sa::scriptrecords::Identity)
{
    return 0;
}

bool FSaScriptTaskRecords::HasGroup(sa::scriptrecords::Identity)
{
    return false;
}

sa::scriptrecords::Identity FSaScriptTaskRecords::GroupTask(sa::scriptrecords::Identity)
{
    return 0;
}

sa::scriptrecords::Identity FSaScriptTaskRecords::RunningTask(sa::scriptrecords::Identity PedId, bool bSecondary)
{
    const FPedTask* Ped = Peds.Find(PedId);
    if (Ped == nullptr || Ped->Task == 0)
    {
        return 0;
    }
    const FRunning State = Running(static_cast<std::int32_t>(PedId));
    if (!State.bRunning)
    {
        return 0; // the task ended (CTaskManager let it go)
    }
    return State.bSecondary == bSecondary ? Ped->Task : 0;
}

sa::scriptrecords::Identity FSaScriptTaskRecords::ActiveTask(sa::scriptrecords::Identity Ped)
{
    // CTaskManager::GetActiveTask: the script task in TASK_PRIMARY_PRIMARY, nothing above it.
    return RunningTask(Ped, false);
}

std::array<sa::scriptrecords::Identity, 5> FSaScriptTaskRecords::PrimaryTasks(sa::scriptrecords::Identity Ped)
{
    // m_aPrimaryTasks: physical response, event response temp and non-temp, primary, default.
    return {0, 0, 0, RunningTask(Ped, false), 0};
}

bool FSaScriptTaskRecords::HasSecondaryTask(sa::scriptrecords::Identity Ped, sa::scriptrecords::Identity Task)
{
    return Task != 0 && RunningTask(Ped, true) == Task;
}

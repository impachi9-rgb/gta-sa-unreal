// The player's scripted tasks of the vending machines (bug 305, docs/notes/vending-arcade.ru.md):
// vending_machine.scm gives CJ a sequence of TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM (VEND_USE),
// then TASK_PICK_UP_OBJECT twice (VEND_USE_PT2, VEND_DRINK2_P) for a drink or
// TASK_PLAY_ANIM_SECONDARY (VEND_EAT_P) for a snack, and gives him 30 health once
// GET_SCRIPT_TASK_STATUS of PERFORM_SEQUENCE_TASK is 7. The tasks follow gta_sa.exe 1.0 US:
// 0x0804 is a CTaskComplexSequence of CTaskComplexGoToPointAndStandStill (walk, radius 0.5,
// 0x473514) and CTaskSimpleSlideToCoord (ProcessPed 0x66C4E0) with its named clip;
// TASK_PICK_UP_OBJECT is CTaskSimplePickUpEntity, whose clip CTaskSimpleHoldEntity::StartAnim
// (0x692FF0) blends at 4.0 and whose task ends with the clip (FinishAnimHoldEntityCB 0x691740).
#include "SaScriptEntities.h"
#include "SaScriptTaskRecords.h"

#include "SaBootstrapGameMode.h"
#include "SaScriptWorld.h"

#include "AnimManager.h"
#include "AnimManagerMoveAnims.h"
#include "PlayerControl.h"
#include "ScriptNamedAnim.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptPlayerTasks, Log, All);

namespace
{

bool CarriedOut(sa::ScriptTaskKind Kind)
{
    return Kind == sa::ScriptTaskKind::SlideToCoordAndPlayAnim || Kind == sa::ScriptTaskKind::PickUpObject ||
        Kind == sa::ScriptTaskKind::PlayAnimSecondary;
}

constexpr std::uint32_t kNoEnd = 0xFFFFFFFFu;

}

bool FSaScriptPedHost::GivePlayerTask(const sa::ScriptPedTask& Task)
{
    if (!CarriedOut(Task.kind))
    {
        return false;
    }
    // CRunningScript::GivePedScriptedTask: the new task replaces the running one.
    EndPlayerTaskClip();
    PlayerTasks.Give(Task, Mode.Timer.State().timeInMilliseconds);
    bPlayerTaskStarted = false;
    PlayerTaskPhase = 0;
    RecordGiven(FSaScriptWorld::kPlayerPed, Task.command);
    return true;
}

void FSaScriptPedHost::PlayerPerformSequence(const sa::ScriptTaskSequences::Sequence& Sequence)
{
    EndPlayerTaskClip();
    PlayerTasks.GiveSequence(Sequence, Mode.Timer.State().timeInMilliseconds);
    bPlayerTaskStarted = false;
    PlayerTaskPhase = 0;
    RecordGiven(FSaScriptWorld::kPlayerPed, 0x0618); // CTaskComplexUseSequence of PERFORM_SEQUENCE_TASK
    UE_LOG(LogSaScriptPlayerTasks, Display, TEXT("Scripts: the player performs a sequence of %d task(s)."),
        static_cast<int32>(Sequence.tasks.size()));
}

void FSaScriptPedHost::PlayerClearTasks()
{
    EndPlayerTaskClip();
    PlayerTasks.Clear();
    bPlayerTaskStarted = false;
    PlayerTaskPhase = 0;
}

bool FSaScriptPedHost::PlayerTaskControlsPed() const
{
    const sa::ScriptPedTask* Task = PlayerTasks.Current();
    if (!Task)
    {
        return false;
    }
    // The walk of CTaskComplexGoToPointAndStandStill replaces the on-foot control instead.
    return !(Task->kind == sa::ScriptTaskKind::SlideToCoordAndPlayAnim && PlayerTaskPhase == 0);
}

const sa::AnimBlendHierarchy* FSaScriptPedHost::PlayerTaskClip(const sa::ScriptPedTask& Task)
{
    // The tasks request a block that is not loaded; the host reads it at once.
    RequestAnimation(Task.block);
    const sa::AnimBlock* Block = Mode.PedAnims.GetAnimationBlock(Task.block);
    const sa::AnimBlendHierarchy* Hierarchy =
        Block && Block->loaded ? Mode.PedAnims.GetAnimation(Task.anim, *Block) : nullptr;
    if (!Hierarchy)
    {
        LogOnce(FString::Printf(TEXT("the player's task clip %hs of block %hs: no such clip."), Task.anim.c_str(),
            Task.block.c_str()));
    }
    return Hierarchy;
}

void FSaScriptPedHost::StartPlayerTask()
{
    const sa::ScriptPedTask& Task = *PlayerTasks.Current();
    bPlayerTaskStarted = true;
    TaskRecords->Started(FSaScriptWorld::kPlayerPed); // the player takes his CEventScriptCommand
    bPlayerTaskAnimDone = false;
    if (Task.kind == sa::ScriptTaskKind::SlideToCoordAndPlayAnim)
    {
        // CTaskComplexGoToPointAndStandStill(4, point, 0.5, 2.0, 0, 0): CTaskSimpleGoToPoint
        // (walk, radius 0.5, no slow-down, no overshoot), then CTaskSimpleStandStill(1).
        PlayerTaskPhase = 0;
        PlayerWalk = sa::GoToPointTask::Make(sa::PedMoveState::Walk, Task.point, 0.5f, false, false);
        return;
    }
    sa::ScriptAnimParams Params;
    Params.command = Task.command;
    Params.loop = Task.loop;
    Params.lockX = Task.lockX;
    Params.lockY = Task.lockY;
    Params.lockFinal = Task.lockFinal;
    Params.time = Task.milliseconds;
    const std::uint16_t Flags = Task.kind == sa::ScriptTaskKind::PickUpObject
        ? sa::PickUpEntityAnimFlags(Task.milliseconds)
        : sa::PlayAnimScriptFlags(Params);
    if (Task.kind == sa::ScriptTaskKind::PickUpObject)
    {
        // CTaskSimplePickUpEntity with no object ends at once in the exe (m_bEntityDropped,
        // 0x693D3C); the port has no script objects, so CJ plays the clip as if he held it.
        LogOnce(TEXT("TASK_PICK_UP_OBJECT for the player: the object (CREATE_OBJECT, CTaskSimpleHoldEntity's attach to the bone) is not ported; the clip plays alone."));
    }
    if (Task.kind == sa::ScriptTaskKind::PlayAnimSecondary && Task.milliseconds > 0)
    {
        LogOnce(TEXT("the time of the player's TASK_PLAY_ANIM_SECONDARY is not ported: the clip plays without it."));
    }
    const float Delta = Task.kind == sa::ScriptTaskKind::PickUpObject ? 4.0f : Task.blendDelta;
    const sa::AnimBlendHierarchy* Hierarchy = PlayerTaskClip(Task);
    if (!Hierarchy)
    {
        bPlayerTaskAnimDone = true;
        return;
    }
    sa::AnimBlendAssociation* Association = Mode.PedAnims.BlendAnimation(Mode.PedClump, *Hierarchy, Flags, Delta);
    PlayerTaskAnim = Hierarchy;
    bPlayerTaskAnimHoldsLast = Task.lockFinal;
    if (Association)
    {
        const uint32 Token = ++PlayerTaskToken;
        Association->SetFinishCallback([this, Token](sa::AnimBlendAssociation&) {
            if (Token == PlayerTaskToken)
            {
                bPlayerTaskAnimDone = true;
            }
        });
    }
    UE_LOG(LogSaScriptPlayerTasks, Display, TEXT("Scripts: the player's task 0x%04X plays %hs of %hs (flags 0x%04X)."),
        Task.command, Task.anim.c_str(), Task.block.c_str(), Flags);
}

void FSaScriptPedHost::EndPlayerTaskClip()
{
    ++PlayerTaskToken;
    const sa::ScriptPedTask* Task = PlayerTasks.Current();
    if (PlayerTaskAnim && Task && Task->kind != sa::ScriptTaskKind::PickUpObject)
    {
        // ~CTaskSimpleAnim (0x61A6F0) of CTaskSimpleRunNamedAnim / CTaskSimpleSlideToCoord.
        for (sa::AnimBlendAssociation& Association : Mode.PedClump.associations)
        {
            if (Association.hierarchy == PlayerTaskAnim)
            {
                sa::ReleaseNamedAnim(Association, bPlayerTaskAnimHoldsLast);
                break;
            }
        }
    }
    // FinishAnimHoldEntityCB lets the pick-up clip go on its own (it removes itself, 0x8).
    PlayerTaskAnim = nullptr;
}

bool FSaScriptPedHost::PlayerTaskWalk(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out)
{
    const sa::ScriptPedTask* Task = PlayerTasks.Current();
    if (!Task || Task->kind != sa::ScriptTaskKind::SlideToCoordAndPlayAnim || PlayerTaskPhase != 0)
    {
        return false;
    }
    if (!bPlayerTaskStarted)
    {
        StartPlayerTask();
    }
    // CTaskSimpleGoToPoint::ProcessPed for the player, as the walks to a car door and an entry.
    sa::GoToPointPed Ped;
    Ped.position = Mode.PedPhysics.matrix.position;
    Ped.moveSpeedX = Mode.PedPhysics.moveSpeed.x;
    Ped.moveSpeedY = Mode.PedPhysics.moveSpeed.y;
    sa::AnimManagerMoveAnims MoveAnims(Mode.PedAnims, Mode.PedClump, Mode.PedPlayer, In.statsHeadingChangeRate);
    if (sa::ProcessPlayerGoToPoint(Mode.PedPlayer, PlayerWalk, Ped, Mode.PedPad, In, MoveAnims, Out))
    {
        // The walk is over: CTaskSimpleStandStill(1 ms) is not modelled (it ends on its first
        // frame), and CTaskSimpleSlideToCoord starts with its stand-still frame.
        PlayerTaskPhase = 1;
        PlayerSlideFlags = 1 | 2;
        PlayerSlideEnd = kNoEnd;
        bPlayerTaskAnimDone = false;
        sa::ScriptAnimParams Params;
        Params.loop = Task->loop;
        Params.lockX = Task->lockX;
        Params.lockY = Task->lockY;
        Params.lockFinal = Task->lockFinal;
        Params.time = Task->milliseconds;
        // CTaskSimpleRunNamedAnim::ProcessPed starts the clip on the task's first frame.
        if (const sa::AnimBlendHierarchy* Hierarchy = PlayerTaskClip(*Task))
        {
            const std::uint16_t Flags = sa::SlideToCoordAnimFlags(Params);
            sa::AnimBlendAssociation* Association =
                Mode.PedAnims.BlendAnimation(Mode.PedClump, *Hierarchy, Flags, Task->blendDelta);
            PlayerTaskAnim = Hierarchy;
            bPlayerTaskAnimHoldsLast = Task->lockFinal;
            if (Association)
            {
                const uint32 Token = ++PlayerTaskToken;
                Association->SetFinishCallback([this, Token](sa::AnimBlendAssociation&) {
                    if (Token == PlayerTaskToken)
                    {
                        bPlayerTaskAnimDone = true;
                    }
                });
            }
            UE_LOG(LogSaScriptPlayerTasks, Display,
                TEXT("Scripts: the player slides to %.2f %.2f %.2f playing %hs of %hs (flags 0x%04X)."), Task->point.x,
                Task->point.y, Task->point.z, Task->anim.c_str(), Task->block.c_str(), Flags);
        }
        else
        {
            bPlayerTaskAnimDone = true;
        }
    }
    return true;
}

void FSaScriptPedHost::PlayerTaskStep()
{
    const sa::ScriptPedTask* Task = PlayerTasks.Current();
    if (!Task)
    {
        return;
    }
    const std::uint32_t Now = Mode.Timer.State().timeInMilliseconds;
    if (!CarriedOut(Task->kind))
    {
        // A task of the sequence the player does not carry out: it ends at once.
        LogOnce(FString::Printf(TEXT("the player's scripted task 0x%04X in a sequence is not carried out."), Task->command));
        TaskRecords->Started(FSaScriptWorld::kPlayerPed); // taken, and over at once
        PlayerTasks.Finish(Now);
        bPlayerTaskStarted = false;
        PlayerTaskPhase = 0;
        return;
    }
    if (!bPlayerTaskStarted)
    {
        StartPlayerTask();
    }
    bool bFinished = false;
    if (Task->kind == sa::ScriptTaskKind::SlideToCoordAndPlayAnim)
    {
        if (PlayerTaskPhase == 0)
        {
            return; // walking (PlayerTaskWalk)
        }
        // CTaskSimpleSlideToCoord::ProcessPed (0x66C4E0).
        const bool bAnimDone = (PlayerSlideFlags & 2) == 0 || bPlayerTaskAnimDone;
        if (PlayerSlideEnd == kNoEnd)
        {
            if ((PlayerSlideFlags & 2) == 0)
            {
                PlayerSlideEnd = Now + 2000;
            }
            else if (bAnimDone)
            {
                PlayerSlideEnd = Now + 500;
            }
        }
        sa::PlayerPedState& Control = Mode.PedPlayer.State();
        if (PlayerSlideFlags & 1)
        {
            // CTaskSimpleStandStill::ProcessPed of one frame, then m_fAimingRotation = heading.
            Control.moveState = sa::PedMoveState::Still;
            Control.aimingRotation = Task->angle;
            PlayerSlideFlags &= ~1;
        }
        const sa::Matrix& M = Mode.PedPhysics.matrix;
        const float Dx = M.position.x - Task->point.x;
        const float Dy = M.position.y - Task->point.y;
        const float DistanceSq = Dx * Dx + Dy * Dy;
        const float Limit = 0.05f * 0.05f; // 0x86FD10 squared
        if (DistanceSq < Limit)
        {
            Mode.PedClump.movement.x = 0.f;
            Mode.PedClump.movement.y = 0.f;
        }
        else
        {
            // m_vecAnimMovingShiftLocal: the way to the point times the speed, in the ped's frame.
            const float Sx = (Task->point.x - M.position.x) * Task->speed;
            const float Sy = (Task->point.y - M.position.y) * Task->speed;
            const float Sz = (Task->point.z - M.position.z) * Task->speed;
            Mode.PedClump.movement.x = Sz * M.right.z + Sy * M.right.y + Sx * M.right.x;
            Mode.PedClump.movement.y = Sz * M.forward.z + Sy * M.forward.y + Sx * M.forward.x;
        }
        if (PlayerSlideEnd < Now)
        {
            bFinished = true;
        }
        else if (bAnimDone && DistanceSq < Limit &&
                 std::fabs(sa::LimitRadianAngle(Control.currentRotation - Control.aimingRotation)) < 0.1f) // 0x86FD14
        {
            bFinished = true;
        }
    }
    else
    {
        // CTaskSimplePickUpEntity: FinishAnimHoldEntityCB drops the entity and ProcessPed ends the
        // task; CTaskSimpleRunNamedAnim: m_bIsFinished at the clip's end.
        bFinished = bPlayerTaskAnimDone;
    }
    if (bFinished)
    {
        EndPlayerTaskClip();
        PlayerTasks.Finish(Now);
        bPlayerTaskStarted = false;
        PlayerTaskPhase = 0;
        if (!PlayerTasks.Current())
        {
            UE_LOG(LogSaScriptPlayerTasks, Display, TEXT("Scripts: the player's scripted task is over (time %u)."), Now);
        }
    }
}

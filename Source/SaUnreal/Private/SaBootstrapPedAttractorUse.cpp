// The use of seat, step and shelter attractors by ambient peds (docs/notes/ped-attractor-use.ru.md):
// the population put a ped made at such an attractor at its slot (InstantAttractorArrival); here its
// CTaskComplexUseAttractor runs on the ped's clump: CTaskComplexUseAttractor::CreateFirstSubTask
// (0x6385D0) gives a seat or step CTaskComplexSitDownThenIdleThenStandUp (sa::PedSitSequence, with
// CTaskSimpleSitDown and CTaskSimpleStandUp) and a shelter CTaskComplexWaitForDryWeather
// (sa::PedDryWeatherWait, CWeather::Rain); when it ends, CTaskComplexUseAttractor::CreateNextSubTask
// (0x632730) broadcasts the departure (Population::LeaveAttractor) and the wander takes the ped on.
// -SaNoAttractorUse leaves such peds standing at the attractor until the wander moves them (the
// port before). Peds of the other attractor types keep that behaviour (Population logs it once).
// The sequence's reference on the "attractors" animation block (ControlSubTask 0x631730 takes it,
// the destructor 0x6314A0 drops it; ADR 0221) is counted here: the host keeps every block
// resident, so a released reference never unloads it (logged once).
//
// CTaskComplexWaitForBus (QT_BUS_STOP, PedWaitingTasks) is not run: the stop attractor's queue
// placement, CTaskSimpleWaitForBus (0x632AA0) and an ambient ped's CTaskComplexEnterCarAsPassenger
// are not ported (docs/notes/ped-attractor-use.ru.md); Population logs the stop's peds once.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Misc/Parse.h"

#include "AnimBlendClump.h"
#include "AnimManager.h"
#include "PedAttractorUse.h"
#include "PlayerControl.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPedAttractorUse, Log, All);

struct FSaPedAttractorUse
{
    TUniquePtr<sa::PedSitSequence> Sit;
    TUniquePtr<sa::PedDryWeatherWait> Dry;
    sa::PedSitSequence::Stage LoggedStage{sa::PedSitSequence::Stage::StandStill};
};

namespace {

bool HasClips(const sa::AnimManager& Anims, std::int32_t Group, std::int32_t First, std::int32_t Last)
{
    for (std::int32_t Id = First; Id <= Last; ++Id)
    {
        if (!Anims.GetAnimAssociation(Group, Id))
        {
            return false;
        }
    }
    return true;
}

}

bool ASaBootstrapGameMode::StepAmbientPedAttractorUse(sa::PopulationPed& Ped, bool bInterrupted)
{
    if (!Ped.usingAttractor || !Streamed)
    {
        return false;
    }
    static const bool bOff = FParse::Param(SaCommandLine(), TEXT("SaNoAttractorUse"));
    if (bOff)
    {
        static bool bLogged = false;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaPedAttractorUse, Display, TEXT("Attractor use: off (-SaNoAttractorUse); peds at seats and "
                "shelters stand at the attractor and wander on."));
        }
        return false;
    }
    FPedAttractorUseStats& Stats = PedAttractorUseStats;
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id);
    if (!Found)
    {
        // No clump (its model's mesh was not read): nothing to play the use on.
        if (Stats.NoClump++ == 0)
        {
            UE_LOG(LogSaPedAttractorUse, Warning, TEXT("Attractor use: ped %d has no clump; it leaves the attractor "
                "and wanders (logged once)."), Ped.id);
        }
        Streamed->PedPopulation.LeaveAttractor(Ped.id, Random);
        return false;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    const auto Release = [&](bool bAborted)
    {
        if (Ambient.AttractorUse)
        {
            (Ambient.AttractorUse->Sit ? Stats.Sitting : Stats.Sheltering) -= 1;
            if (bAborted && Ambient.AttractorUse->Sit)
            {
                // A response task over the use: MakeAbortable(ABORT_PRIORITY_IMMEDIATE).
                Ambient.AttractorUse->Sit->AbortImmediately();
            }
        }
        Ambient.AttractorUse.reset();
        // CTaskComplexUseAttractor::CreateNextSubTask (0x632730): BroadcastDeparture.
        Streamed->PedPopulation.LeaveAttractor(Ped.id, Random);
        (bAborted ? Stats.Aborted : Stats.Finished) += 1;
    };
    if (bInterrupted)
    {
        // The exe's event response replaces the primary task; the port's ped leaves the attractor
        // (docs/notes/ped-attractor-use.ru.md, deviations).
        Release(true);
        return false;
    }
    if (!Ambient.AttractorUse)
    {
        // CTaskComplexUseAttractor::CreateFirstSubTask (0x6385D0).
        Ambient.AttractorUse = std::make_shared<FSaPedAttractorUse>();
        FSaPedAttractorUse& Use = *Ambient.AttractorUse;
        if (Ped.attractorType == sa::attractor_type::kShelter)
        {
            Use.Dry = MakeUnique<sa::PedDryWeatherWait>();
            ++Stats.Sheltered;
            Stats.MaxShelteredAtOnce = FMath::Max(Stats.MaxShelteredAtOnce, ++Stats.Sheltering);
        }
        else
        {
            const bool bStep = Ped.attractorType == sa::attractor_type::kStep;
            // The seat clips are in the "ped" block; a step's are checked once the block is in.
            if (!bStep && !HasClips(PedAnims, 0, sa::attractor_use::kSeatIdleAnim - 2, sa::attractor_use::kSeatIdleAnim))
            {
                if (Stats.NoClips++ == 0)
                {
                    UE_LOG(LogSaPedAttractorUse, Warning, TEXT("Attractor use: the ped block has no SEAT_down/up/idle; "
                        "peds at seats wander on (logged once)."));
                }
                Ambient.AttractorUse.reset();
                Streamed->PedPopulation.LeaveAttractor(Ped.id, Random);
                return false;
            }
            // bUseAttractorInstantly is still set: the ped sits at once (CreateNextSubTask 0x637DB0).
            Use.Sit = MakeUnique<sa::PedSitSequence>(sa::AttractorSitDuration(Random), bStep, true);
            ++Stats.Seated;
            Stats.MaxSittingAtOnce = FMath::Max(Stats.MaxSittingAtOnce, ++Stats.Sitting);
            if (Stats.Seated <= 3)
            {
                UE_LOG(LogSaPedAttractorUse, Display, TEXT("Attractor use: ped %d sits on a %s at %.2f, %.2f, %.2f for %d ms."),
                    Ped.id, bStep ? TEXT("step") : TEXT("seat"), Ped.position.x, Ped.position.y, Ped.position.z,
                    Use.Sit->duration());
            }
        }
    }
    FSaPedAttractorUse& Use = *Ambient.AttractorUse;
    const int32 MotionGroup = Streamed->PedModelAnimGroups.FindRef(Ped.model);
    // CTaskSimpleStandStill's idle: CAnimManager::BlendAnimation(m_motionAnimGroup, ANIM_STD_IDLE).
    const auto BlendIdle = [this, &Ambient, MotionGroup](float Delta)
    {
        if (!PedAnims.BlendAnimation(Ambient.Clump, MotionGroup, sa::move_anim::Idle, Delta))
        {
            PedAnims.BlendAnimation(Ambient.Clump, sa::move_anim::GroupDefault, sa::move_anim::Idle, Delta);
        }
        Ambient.bWalking = false;
    };
    bool bDone = false;
    if (Use.Dry)
    {
        bDone = Use.Dry->Process(Now, GameWeather.State().rain, BlendIdle);
    }
    else
    {
        sa::PedSitServices Services;
        // The clips were checked: the seat's above, the step's before the block counts as referenced.
        Services.blend = [this, &Ambient](std::int32_t Group, std::int32_t Anim, float Delta) -> sa::AnimBlendAssociation&
        {
            return *PedAnims.BlendAnimation(Ambient.Clump, Group, Anim, Delta);
        };
        Services.blendIdle = BlendIdle;
        // CAnimManager::AddAnimBlockRef as animsReferenced turns true; the release runs from the
        // sequence's destructor (CAnimManager::RemoveAnimBlockRef).
        Services.retainAttractorsBlock = [Refs = Stats.AttractorsBlock]() -> std::function<void()>
        {
            ++Refs->Leases;
            Refs->MaxHeld = FMath::Max(Refs->MaxHeld, ++Refs->Held);
            static TSaPerRun<bool> Logged(false);
            if (!Logged.Get())
            {
                Logged.Get() = true;
                UE_LOG(LogSaPedAttractorUse, Display, TEXT("Attractor use: the sitting sequence references the attractors "
                    "block; the host keeps blocks resident, so dropping the last reference does not unload it (logged once)."));
            }
            return [Refs]() { --Refs->Held; };
        };
        Services.attractorsBlockLoaded = [this, &Stats]()
        {
            const sa::AnimBlock* Block = PedAnims.GetAnimationBlock("attractors");
            if (!Block || !Block->loaded)
            {
                // CStreaming::RequestAnimations(STRFLAG_FORCE_LOAD): read now, counted next pass.
                LoadVehicleEntryAnimations(sa::attractor_use::kAttractorsGroup);
                return false;
            }
            if (!HasClips(PedAnims, sa::attractor_use::kAttractorsGroup, sa::attractor_use::kStepIdleAnim - 2,
                    sa::attractor_use::kStepIdleAnim))
            {
                if (Stats.NoClips++ == 0)
                {
                    UE_LOG(LogSaPedAttractorUse, Warning, TEXT("Attractor use: the attractors block has no "
                        "SEATSTEP_down/up/idle; peds at steps stand (logged once)."));
                }
                return false;
            }
            return true;
        };
        bDone = Use.Sit->Process(Now, Services, Random);
        if (Use.Sit->stage() != Use.LoggedStage && Stats.Seated <= 3)
        {
            Use.LoggedStage = Use.Sit->stage();
            static const TCHAR* const Names[] = {TEXT("stand still"), TEXT("sit down"), TEXT("sit idle"), TEXT("stand up"),
                TEXT("finished")};
            // GetTaskType (0x631490): TASK_COMPLEX_SIT_DOWN_THEN_IDLE_THEN_STAND_UP.
            UE_LOG(LogSaPedAttractorUse, Display, TEXT("Attractor use: ped %d %s (task %d)."), Ped.id,
                Names[static_cast<int32>(Use.LoggedStage)], Use.Sit->GetTaskType());
        }
    }
    if (bDone)
    {
        Release(false);
        return false;
    }
    return true;
}

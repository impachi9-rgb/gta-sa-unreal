// Presentation boundary for CTaskSimpleDuck. Task transitions and gun cancellation live
// in SaGameCore, read from the 1.0 US executable (docs/notes/duck.ru.md).
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaDuck, Log, All);

class FSaPedDuckHost final : public sa::DuckHost
{
public:
    explicit FSaPedDuckHost(ASaBootstrapGameMode& InMode) : Mode(InMode)
    {
    }
    void ClearGunAnimation() override
    {
        Mode.ClearPedGunAnimation();
    }
    std::uint32_t Random() override
    {
        return Mode.Random.Next();
    }

private:
    ASaBootstrapGameMode& Mode;
};

sa::UseGunPed ASaBootstrapGameMode::PedTaskView()
{
    sa::UseGunPed Ped{PedPhysics, PedWeaponSlots, PedIkState, PedClump};
    Ped.animGroup = PedAnimGroup;
    Ped.weaponSkill = PedWeaponOwner(PedWeaponSlots.Active().type).skill;
    Ped.swimmingMoveState = PedSwimMoveState;
    Ped.moveBlendRatio = PedPlayer.State().moveBlendRatio;
    Ped.lookPitch = PedLookPitch;
    return Ped;
}

sa::DuckInputs ASaBootstrapGameMode::PedDuckInputs() const
{
    sa::DuckInputs In;
    In.anims = &PedAnims;
    In.weapons = &WeaponTable;
    In.timeStep = Timer.State().timeStep;
    In.timeMs = Timer.State().timeInMilliseconds;
    In.secondaryDuck = PedDuckTask.get();
    return In;
}

void ASaBootstrapGameMode::InitPedDuck()
{
    PedDuckTask.reset();
    PedDuckPressTimes.Reset();
    PedDuckPressIndex = 0;
    PedDuckStartMs = Timer.State().timeInMilliseconds;
    PedHadShot = false;
    FString Times;
    if (FParse::Value(SaCommandLine(), TEXT("SaPedDuckAt="), Times, false))
    {
        TArray<FString> Parts;
        Times.ParseIntoArray(Parts, TEXT(","), true);
        for (const FString& Part : Parts)
        {
            double Seconds = 0;
            if (LexTryParseString(Seconds, *Part) && FMath::IsFinite(Seconds) && Seconds >= 0)
            {
                PedDuckPressTimes.Add(Seconds);
            }
            else
            {
                UE_LOG(LogSaDuck, Error, TEXT("Duck: invalid -SaPedDuckAt entry '%s'."), *Part);
            }
        }
        PedDuckPressTimes.Sort();
    }
}

void ASaBootstrapGameMode::PedDuckPad(sa::ControllerState& Pad)
{
    const double Seconds = static_cast<double>(Timer.State().timeInMilliseconds - PedDuckStartMs) * .001;
    while (PedDuckPressTimes.IsValidIndex(PedDuckPressIndex) && PedDuckPressTimes[PedDuckPressIndex] <= Seconds)
    {
        Pad.shockButtonL = 255;
        // Outside UE_LOG: a Shipping build compiles the log call away with its arguments.
        const double Scheduled = PedDuckPressTimes[PedDuckPressIndex++];
        UE_LOG(LogSaDuck, Display, TEXT("Duck: C time=%u scheduled=%.3f."), Timer.State().timeInMilliseconds, Scheduled);
    }
}

void ASaBootstrapGameMode::ControlPedDuck(bool Start, bool Ducked)
{
    sa::PlayerPedState& Control = PedPlayer.State();
    PedPhysics.moveState = static_cast<std::int32_t>(Control.moveState);
    PedPhysics.aimingRotation = Control.aimingRotation;
    sa::UseGunPed Ped = PedTaskView();
    FSaPedDuckHost Host(*this);
    const sa::DuckInputs In = PedDuckInputs();
    if (Ducked)
    {
        sa::PlayerControlDucked(Ped, PedDuckTask, PedGunTask.get(), PedPad, PedControlInputs(), In, Host);
    }
    else if (Start)
    {
        sa::SetSecondaryDuck(Ped, PedDuckTask, In, Host);
        UE_LOG(LogSaDuck, Display, TEXT("Duck: start time=%u."), In.timeMs);
    }
    Control.moveBlendRatio = Ped.moveBlendRatio;
    Control.moveState = static_cast<sa::PedMoveState>(PedPhysics.moveState);
    Control.aimingRotation = PedPhysics.aimingRotation;
    PedSwimMoveState = Ped.swimmingMoveState;
}

void ASaBootstrapGameMode::ProcessPedDuckTask()
{
    if (!PedDuckTask)
    {
        return;
    }
    const bool WasDucking = (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0;
    sa::UseGunPed Ped = PedTaskView();
    FSaPedDuckHost Host(*this);
    const sa::DuckInputs In = PedDuckInputs();
    UE_LOG(LogSaDuck, VeryVerbose,
           TEXT("Duck: frame time=%u flag=%d finished=%d aborting=%d idle=%d blend=%.4f delta=%.4f."), In.timeMs,
           Ped.Ducking(), PedDuckTask->finished, PedDuckTask->aborting,
           PedDuckTask->duckAnim ? PedDuckTask->duckAnim->animId : -1,
           PedDuckTask->duckAnim ? PedDuckTask->duckAnim->blendAmount : -1.f,
           PedDuckTask->duckAnim ? PedDuckTask->duckAnim->blendDelta : 0.f);
    if (PedDuckTask->ProcessPed(Ped, In, Host))
    {
        PedDuckTask.reset();
        UE_LOG(LogSaDuck, Display, TEXT("Duck: task ends time=%u."), In.timeMs);
    }
    const bool IsDucking = Ped.Ducking();
    if (IsDucking != WasDucking)
    {
        UE_LOG(LogSaDuck, Display, TEXT("Duck: isDucking=%d time=%u."), IsDucking, In.timeMs);
    }
    PedPlayer.State().moveBlendRatio = Ped.moveBlendRatio;
    PedSwimMoveState = Ped.swimmingMoveState;
}

void ASaBootstrapGameMode::AbortPedDuck()
{
    if (PedDuckTask)
    {
        sa::UseGunPed Ped = PedTaskView();
        FSaPedDuckHost Host(*this);
        PedDuckTask->MakeAbortable(Ped, PedDuckInputs(), Host, 2);
        PedDuckTask.reset();
    }
}

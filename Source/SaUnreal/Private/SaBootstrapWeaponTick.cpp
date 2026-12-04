// The weapon tick rate (docs/notes/weapon-tick-rate.ru.md, docs/adr/0223-weapon-tick-rate.ru.md):
// while CJ is on foot with a gun, his step (UpdatePed: the control, the gun task, CWeapon::Update,
// the animations, the collision) runs as sub-steps of exactly 1/weaponHz s inside the fixed step,
// with CTimer's values of the executable at that frame rate (sa::WeaponSubStepClock); the aim
// walk (ControlGunMove and SetMoveAnim) runs on the sub-steps that close a frame of 1/moveHz s.
// Not in the executable: a deviation, on by default, -SaWeaponTickExe switches it off.
#include "SaBootstrapGameMode.h"

#include "SaScenarioSequence.h"
#include "SaVehicleSession.h"

#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaWeaponTick, Log, All);

void ASaBootstrapGameMode::ReadWeaponTickOptions(const TCHAR* CommandLine)
{
    // -SaWeaponTickExe: the executable's behaviour at the fixed step (one ped step per step).
    // -SaWeaponTickHz=<n>: the sub-steps per second (500; whole milliseconds: 100, 125, 200, 250,
    // 500, 1000). -SaAimMoveHz=<n>: the aim walk's frames per second (100). -SaAimMoveSamp=0:
    // ControlGunMove's step without SA-MP's factor of three (the stock executable, which cannot
    // aim-walk above ~35 FPS).
    sa::WeaponTickConfig Config;
    Config.enabled = !FParse::Param(CommandLine, TEXT("SaWeaponTickExe"));
    FParse::Value(CommandLine, TEXT("SaWeaponTickHz="), Config.weaponHz);
    FParse::Value(CommandLine, TEXT("SaAimMoveHz="), Config.moveHz);
    int32 Samp = 1;
    FParse::Value(CommandLine, TEXT("SaAimMoveSamp="), Samp);
    Config.sampGunMove = Samp != 0;
    const int32 AskedWeapon = Config.weaponHz, AskedMove = Config.moveHz;
    WeaponTick = sa::NormalisedWeaponTick(Config);
    // Sub-steps slower than the fixed step would leave steps without a ped step.
    if (WeaponTick.enabled && WeaponTick.weaponHz < SimHz)
    {
        UE_LOG(LogSaWeaponTick, Warning, TEXT("Weapon tick: %d Hz is below the %d Hz step, off."), WeaponTick.weaponHz, SimHz);
        WeaponTick.enabled = false;
    }
    if (WeaponTick.weaponHz != AskedWeapon || WeaponTick.moveHz != AskedMove)
    {
        UE_LOG(LogSaWeaponTick, Display, TEXT("Weapon tick: asked %d / %d Hz, using %d / %d Hz (whole-millisecond frames)."),
            AskedWeapon, AskedMove, WeaponTick.weaponHz, WeaponTick.moveHz);
    }
    UE_LOG(LogSaWeaponTick, Display, TEXT("Weapon tick: %s, sub-steps %d Hz (time step %.4f), aim walk %d Hz (%.4f)%s."),
        WeaponTick.enabled ? TEXT("on") : TEXT("off (-SaWeaponTickExe: the executable at the fixed step)"),
        WeaponTick.weaponHz, sa::ExeRateTimeStep(WeaponTick.weaponHz), WeaponTick.moveHz, sa::ExeRateTimeStep(WeaponTick.moveHz),
        WeaponTick.sampGunMove ? TEXT(", SA-MP's ControlGunMove step") : TEXT(", the stock ControlGunMove step"));
    bWeaponTicking = false;
    WeaponTickCostSeconds = 0.0;
    WeaponTickCostSteps = WeaponTickSubSteps = 0;
    WeaponTickLogMs = 0;
}

bool ASaBootstrapGameMode::WeaponTickWanted() const
{
    if (!WeaponTick.enabled || !PedActor || !PedIntelligence || !WeaponsLoaded || PlayerInVehicle || TraceReplaying())
    {
        return false;
    }
    // Getting into or out of a car runs at the fixed step, as does a recorded frame of the original.
    if (VehicleSession && VehicleSession->CarTask != ESaCarTask::None)
    {
        return false;
    }
    const sa::TimerState& T = Timer.State();
    if (T.userPause || T.codePause || T.timeScale != 1.0f || PedIntelligence->Dying())
    {
        return false;
    }
    // A gun in hand or its task still running (a fist or a melee weapon is not a gun).
    if (PedGunTask)
    {
        return true;
    }
    const sa::WeaponInfo* Info = WeaponTable.Get(PedWeaponSlots.Active().type);
    return Info && Info->fire != sa::WeaponFire::Melee;
}

void ASaBootstrapGameMode::StepPlayerOnFoot()
{
    const bool Wanted = WeaponTickWanted();
    if (!Wanted)
    {
        if (bWeaponTicking)
        {
            UE_LOG(LogSaWeaponTick, Display, TEXT("Weapon tick: back to the %d Hz step at %u ms."), SimHz, Timer.State().timeInMilliseconds);
        }
        bWeaponTicking = false;
        const double Start = FPlatformTime::Seconds();
        UpdatePed();
        LogWeaponTickCost(FPlatformTime::Seconds() - Start, 1);
        return;
    }
    const sa::TimerState Step = Timer.State();
    if (!bWeaponTicking)
    {
        // The step that begins sub-stepping starts where the last one ended.
        WeaponTickClock.Reset(Step.previousTimeInMilliseconds);
        bWeaponTicking = true;
        UE_LOG(LogSaWeaponTick, Display, TEXT("Weapon tick: %d Hz sub-steps from %u ms."), WeaponTick.weaponHz,
            Step.previousTimeInMilliseconds);
    }
    // The 30 FPS frame's truncated milliseconds the sim-rate sites share out (UpdateStepRate).
    const uint32 OuterFrameMs = Rate.scaled ? Rate.frameMs
        : static_cast<uint32>(static_cast<int32>(Step.timeStep * 0.02f * 1000.0f));
    sa::WeaponSubStep Subs[64];
    const int32 Count = WeaponTickClock.Plan(WeaponTick, Step.timeInMilliseconds, Rate, OuterFrameMs, Subs, UE_ARRAY_COUNT(Subs));
    const sa::StepRate OuterRate = Rate;
    // The pose the drawn frames interpolate from: the end of the last step, not of the last sub-step.
    FPedPose StepStart = PedPoseCurrent;
    const double Start = FPlatformTime::Seconds();
    int32 Ran = 0;
    for (int32 K = 0; K < Count; ++K)
    {
        const sa::WeaponSubStep& Sub = Subs[K];
        // CTimer as the executable has it at weaponHz FPS: the sub-step's clock and time step.
        sa::TimerState& T = Timer.MutableState();
        T.pPreviousTimeInMilliseconds = T.previousTimeInMilliseconds;
        T.previousTimeInMilliseconds = Sub.previousTimeInMilliseconds;
        T.timeInMilliseconds = Sub.timeInMilliseconds;
        T.oldTimeStep = Sub.oldTimeStep;
        T.timeStep = T.timeStepNonClipped = Sub.timeStep;
        Rate = Sub.rate;
        PedSubStep = &Sub;
        UpdatePed();
        PedSubStep = nullptr;
        ++Ran;
        // A car entered, a death: the rest of the step runs at the fixed step from the next one.
        if (K + 1 < Count && !WeaponTickWanted())
        {
            break;
        }
    }
    Timer.MutableState() = Step;
    Rate = OuterRate;
    if (Ran == 0)
    {
        // No sub-step ended in this step (a step shorter than a sub-step): the ped stands.
        PedPosePrevious = PedPoseCurrent;
    }
    else if (StepStart.bValid && PedPosePrevious.bValid && PedPosePrevious.Rotations.Num() == StepStart.Rotations.Num() &&
        FVector::DistSquared(StepStart.Position, PedPoseCurrent.Position) <= 25.0) // SnapshotPed's teleport test
    {
        PedPosePrevious = MoveTemp(StepStart);
    }
    LogWeaponTickCost(FPlatformTime::Seconds() - Start, Ran);
}

void ASaBootstrapGameMode::LogWeaponTickCost(double Seconds, int32 PedSteps)
{
    // -SaWeaponTickLog: once a second of game time, the player's step's cost (to choose the rate).
    WeaponTickCostSeconds += Seconds;
    ++WeaponTickCostSteps;
    WeaponTickSubSteps += static_cast<uint32>(PedSteps);
    const uint32 Now = Timer.State().timeInMilliseconds;
    if (!SaRunParam(TEXT("SaWeaponTickLog")) || Now - WeaponTickLogMs < 1000)
    {
        return;
    }
    const double Steps = FMath::Max(WeaponTickCostSteps, 1u);
    UE_LOG(LogSaWeaponTick, Display,
        TEXT("Weapon tick cost: %s, %u steps, %u ped steps (%.2f a step), %.4f ms a ped step, %.3f ms a step, %.2f ms a second."),
        bWeaponTicking ? TEXT("sub-steps") : TEXT("fixed step"), WeaponTickCostSteps, WeaponTickSubSteps,
        WeaponTickSubSteps / Steps, WeaponTickCostSeconds * 1000.0 / FMath::Max(WeaponTickSubSteps, 1u),
        WeaponTickCostSeconds * 1000.0 / Steps, WeaponTickCostSeconds * 1.0e6 / FMath::Max<double>(Now - WeaponTickLogMs, 1.0));
    WeaponTickLogMs = Now;
    WeaponTickCostSeconds = 0.0;
    WeaponTickCostSteps = WeaponTickSubSteps = 0;
}

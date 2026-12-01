// The player's mobile phone (bug 267, docs/notes/mobile-phone.ru.md): script command 0x0729
// TASK_USE_MOBILE_PHONE gives CJ CTaskComplexUseMobilePhone (sa::MobilePhoneTask) as his
// scripted primary task, and stops it. While it runs, it is CJ's active task: its
// ControlSubTask calls PlayerControlZelda of the default CTaskSimplePlayerOnFoot itself, so CJ
// walks (no sprint, no jump, no duck) while ProcessPlayerWeapon does not run.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "AnimManagerMoveAnims.h"

#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPhone, Log, All);

void ASaBootstrapGameMode::PlayerUseMobilePhone(bool bStart)
{
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    if (bStart)
    {
        // 0x46DA4D: CRunningScript::GivePedScriptedTask(new CTaskComplexUseMobilePhone(-1)); a
        // task already there is aborted for it.
        if (PedPhoneTask)
        {
            sa::MobilePhonePed Ped = PhonePed();
            PedPhoneTask->MakeAbortable(Ped, 2, -1, Now);
        }
        PedPhoneTask = std::make_unique<sa::MobilePhoneTask>(-1);
        UE_LOG(LogSaPhone, Display, TEXT("Phone: the player takes the phone (TASK_USE_MOBILE_PHONE)."));
        return;
    }
    // 0x46DAB8: the primary task of type 0x640, if CJ has it, is stopped.
    if (PedPhoneTask)
    {
        sa::MobilePhonePed Ped = PhonePed();
        PedPhoneTask->Stop(Ped, Now);
        UE_LOG(LogSaPhone, Display, TEXT("Phone: the player puts the call down."));
    }
}

sa::MobilePhonePed ASaBootstrapGameMode::PhonePed()
{
    sa::MobilePhonePed Ped{PedClump, PedWeaponSlots, WeaponTable, PedAnims};
    Ped.animGroup = PedAnimGroup;
    Ped.isPlayer = true;
    PedPhoneData.timeCanRun = PedPlayer.State().timeCanRun;
    Ped.player = &PedPhoneData;
    Ped.flagsSet = bPedPhoneFlags;
    return Ped;
}

void ASaBootstrapGameMode::StepPedPhone(sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out)
{
    if (!EnsurePedAnimGroup(0))
    {
        return;
    }
    sa::MobilePhonePed Ped = PhonePed();
    sa::MobilePhoneStep Step;
    const bool bHadPhone = PedWeaponSlots.weaponObject && PedWeaponSlots.weaponModel == sa::mobile_phone::kCellphoneModel;
    const bool bDone = PedPhoneTask->Step(Ped, Timer.State().timeInMilliseconds, In.timeStep, Step);
    bPedPhoneFlags = Ped.flagsSet;
    PedPlayer.State().timeCanRun = PedPhoneData.timeCanRun;
    if (Step.clearWeaponTarget)
    {
        PedMouseTarget.ped = -1; // CPlayerPed::ClearWeaponTarget (0x609C80)
    }
    if (Step.clearPlayerWeaponMode)
    {
        PedFirstPersonMode = 0; // CCamera::ClearPlayerWeaponMode (0x50AB10)
    }
    if (Step.standStill)
    {
        PedPlayer.State().moveState = sa::PedMoveState::Still; // CTaskSimpleStandStill::ProcessPed once
    }
    // AddWeaponModel runs on every step past 0.85 s of PHONE_in; the log names the change only.
    if ((Step.phoneModelAdded && !bHadPhone) || Step.phoneModelRemoved)
    {
        UE_LOG(LogSaPhone, Display, TEXT("Phone: the phone %s the hand."), Step.phoneModelAdded ? TEXT("in") : TEXT("out of"));
    }
    if (Step.playerControl)
    {
        // 0x634E80: PlayerControlZelda(ped, true) with m_bPlayerSprintDisabled set around it.
        PedPlayer.State().moveState = sa::PedMoveState::Still;
        const bool bSprint = PedPlayer.State().sprintDisabled;
        PedPlayer.State().sprintDisabled = true;
        In.avoidJumpingAndDucking = true;
        {
            sa::AnimManagerMoveAnims MoveAnims(PedAnims, PedClump, PedPlayer, In.statsHeadingChangeRate);
            PedPlayer.PlayerControlZelda(PedPad, In, MoveAnims, Out);
        }
        PedPlayer.State().sprintDisabled = bSprint;
        PedPhoneData.sprintDisabled = false;
    }
    if (bDone)
    {
        PedPhoneTask.reset();
        UE_LOG(LogSaPhone, Display, TEXT("Phone: the phone task ends."));
    }
}

// CPlayerPed::ProcessControl (0x60EA90), after the weapon switch: m_bDontAllowWeaponChange lasts while the target button
// is held, the step after the task set it.
void ASaBootstrapGameMode::ReleasePhoneWeaponLock()
{
    if (PedPhoneData.dontAllowWeaponChange && !PedPad.GetTarget())
    {
        PedPhoneData.dontAllowWeaponChange = false;
    }
}

// -SaPhoneCall=<start>,<stop>: TASK_USE_MOBILE_PHONE 1 and 0 on the player at those seconds of
// the game's clock, for unattended checks (docs/bootstrap.md).
void ASaBootstrapGameMode::PhoneCommandLine()
{
    if (!bPhoneCallParsed)
    {
        bPhoneCallParsed = true;
        FString Value;
        if (FParse::Value(SaCommandLine(), TEXT("SaPhoneCall="), Value, false)) // the comma does not end the value
        {
            FString A, B;
            if (Value.Split(TEXT(","), &A, &B))
            {
                PhoneCallStart = FCString::Atod(*A);
                PhoneCallStop = FCString::Atod(*B);
            }
        }
    }
    const double Seconds = Timer.State().timeInMilliseconds / 1000.0;
    if (PhoneCallStart >= 0.0 && Seconds >= PhoneCallStart)
    {
        PhoneCallStart = -1.0;
        PlayerUseMobilePhone(true);
    }
    else if (PhoneCallStart < 0.0 && PhoneCallStop >= 0.0 && Seconds >= PhoneCallStop)
    {
        PhoneCallStop = -1.0;
        PlayerUseMobilePhone(false);
    }
}

// The player's death: CGameLogic::Update's wasted path (GameLogic.h), the "WASTED" big message,
// TheCamera's fade to black and the resurrection at the closest hospital
// (CGameLogic::RestorePlayerStuffDuringResurrection 0x442060). docs/notes/player-death.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "SaCutscene.h"
#include "SaInterface.h"
#include "SaScriptWorld.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPlayerDeath, Log, All);

FSaPlayerDeath& ASaBootstrapGameMode::PlayerDeath()
{
    if (!PlayerDeathState)
    {
        PlayerDeathState = MakeUnique<FSaPlayerDeath>();
        PlayerDeathState->Restart.Initialise();
        FString Drop;
        TArray<FString> Parts;
        if (FParse::Value(SaCommandLine(), TEXT("SaPedDropAt="), Drop, false) && Drop.ParseIntoArray(Parts, TEXT(",")) == 2)
        {
            PlayerDeathState->DropAtSeconds = FCString::Atof(*Parts[0]);
            PlayerDeathState->DropMetres = FCString::Atof(*Parts[1]);
        }
        FString Warp;
        TArray<FString> Groups;
        if (FParse::Value(SaCommandLine(), TEXT("SaPedWarpAt="), Warp, false))
        {
            Warp.ParseIntoArray(Groups, TEXT(";"));
        }
        for (const FString& Group : Groups)
        {
            if (Group.ParseIntoArray(Parts, TEXT(",")) != 5)
            {
                UE_LOG(LogSaPlayerDeath, Warning, TEXT("-SaPedWarpAt: '%s' is not <seconds>,x,y,z,heading; skipped."), *Group);
                continue;
            }
            FSaPlayerDeath::FWarp& Entry = PlayerDeathState->Warps.AddDefaulted_GetRef();
            Entry.AtSeconds = FCString::Atof(*Parts[0]);
            for (int32 Index = 0; Index < 4; ++Index)
            {
                Entry.To[Index] = FCString::Atof(*Parts[Index + 1]);
            }
        }
        PlayerDeathState->Warps.StableSort([](const FSaPlayerDeath::FWarp& A, const FSaPlayerDeath::FWarp& B) { return A.AtSeconds < B.AtSeconds; });
        FParse::Value(SaCommandLine(), TEXT("SaArrestAt="), PlayerDeathState->ArrestAtSeconds);
    }
    return *PlayerDeathState;
}

void ASaBootstrapGameMode::StepGameLogic()
{
    FSaPlayerDeath& Death = PlayerDeath();
    const sa::TimerState& Time = Timer.State();
    // CEventDeath's response, CTaskSimpleDead::ProcessPed (0x630600), sets PEDSTATE_DEAD on its
    // first run, the step after the event.
    if (Death.DeathEventPending && PedPhysics.pedState == 0x36)
    {
        PedPhysics.pedState = 0x37;
        PedPhysics.health = 0.f;
        UE_LOG(LogSaPlayerDeath, Display, TEXT("Death: CTaskSimpleDead, PEDSTATE_DEAD at %u ms."), Time.timeInMilliseconds);
    }
    Death.DeathEventPending = false;
    if (Death.DropAtSeconds >= 0.f && Time.timeInMilliseconds >= static_cast<uint32>(Death.DropAtSeconds * 1000.f) &&
        !PlayerInVehicle)
    {
        Death.DropAtSeconds = -1.f;
        PedPhysics.matrix.position.z += Death.DropMetres;
        PedPhysics.moveSpeed = {};
        UE_LOG(LogSaPlayerDeath, Display, TEXT("Death: -SaPedDropAt lifts the player %.1f m to %.2f %.2f %.2f."), Death.DropMetres,
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
    }
    if (!Death.Warps.IsEmpty() && Death.Warps[0].AtSeconds >= 0.f &&
        Time.timeInMilliseconds >= static_cast<uint32>(Death.Warps[0].AtSeconds * 1000.f) && !PlayerInVehicle)
    {
        const FSaPlayerDeath::FWarp Warp = Death.Warps[0];
        Death.Warps.RemoveAt(0);
        ScriptTeleportPed({Warp.To[0], Warp.To[1], Warp.To[2]}, false);
        ScriptSetPedHeading(FMath::DegreesToRadians(Warp.To[3]));
        UE_LOG(LogSaPlayerDeath, Display, TEXT("-SaPedWarpAt puts the player at %.2f %.2f %.2f heading %.1f at %u ms."),
            Warp.To[0], Warp.To[1], Warp.To[2], Warp.To[3], Time.timeInMilliseconds);
    }
    if (Death.ArrestAtSeconds >= 0.f && Time.timeInMilliseconds >= static_cast<uint32>(Death.ArrestAtSeconds * 1000.f))
    {
        Death.ArrestAtSeconds = -1.f;
        PedPhysics.pedState = 0x3F; // PEDSTATE_ARRESTED
        UE_LOG(LogSaPlayerDeath, Display, TEXT("Busted: -SaArrestAt sets PEDSTATE_ARRESTED at %u ms."), Time.timeInMilliseconds);
    }
    // CCamera::ProcessFade (0x50B5D0) before CGameLogic::Update in CGame::Process.
    Death.Fader.Process(Time.timeStep);

    sa::GameLogicInputs In;
    In.timeInMilliseconds = Time.timeInMilliseconds;
    In.previousTimeInMilliseconds = Time.previousTimeInMilliseconds;
    In.cutsceneProcessing = CutscenePlayer && CutscenePlayer->IsProcessing();
    In.pedState = PedPhysics.pedState;
    In.dyingStuck = false; // CTaskSimpleDie's stuck test (bIsDyingStuck) is not ported
    In.cameraFading = Death.Fader.fading;
    In.onMission = ScriptHost.GetVm() && ScriptHost.GetVm()->IsPlayerOnAMission();
    In.wantedLevel = PlayerWantedLevel();
    if (Death.Logic.BustedAudioRollNeeded(In))
    {
        // CGeneral::GetRandomNumberInRange(0, 4) (0x407180).
        In.randomRoll = static_cast<std::int32_t>(static_cast<float>(Random.Next()) * 3.0517578e-05f * 4.f);
    }
    const sa::GameLogicActions Actions = Death.Logic.Update(In, Death.Restart);
    if (Actions.killPlayer)
    {
        // CPlayerInfo::KillPlayer (0x56E580): the "DEAD" text ("WASTED") for 4 s in style 2 and
        // STAT_NUMBER_OF_WASTED and CGangWars::EndGangWar(false) (0x56E5C3). CDarkel::ResetOnPlayerDeath
        // has nothing to reset in the port.
        const sa::ui::GxtChar* Text = Interface ? Interface->GetText("DEAD") : nullptr;
        Death.BigMessages.AddBigMessage(Text, 4000, 2, Time.timeInMilliseconds);
        IncrementPlayerStat(0x87, 1.f);
        GangWarsPlayerWastedOrBusted();
        UE_LOG(LogSaPlayerDeath, Display, TEXT("Death: wasted at %.2f %.2f %.2f, %u ms."), PedPhysics.matrix.position.x,
            PedPhysics.matrix.position.y, PedPhysics.matrix.position.z, Time.timeInMilliseconds);
    }
    if (Actions.arrestPlayer)
    {
        // CPlayerInfo::ArrestPlayer (0x56E5D0): STAT 0x85 and CGangWars::EndGangWar(false);
        // CDarkel::ResetOnPlayerDeath has nothing to reset. CPed::Say(15) is not ported.
        IncrementPlayerStat(0x85, 1.f);
        GangWarsPlayerWastedOrBusted();
        // The first player's "BUSTED" comes from CCam::ProcessArrestCamOne (0x518705); the arrest
        // camera is not ported, so the text is added here as that camera would (5 s, style 2).
        const sa::ui::GxtChar* Text = Interface ? Interface->GetText("BUSTED") : nullptr;
        Death.BigMessages.AddBigMessage(Text, 5000, 2, Time.timeInMilliseconds);
        if (!Death.ArrestCameraLogged)
        {
            Death.ArrestCameraLogged = true;
            UE_LOG(LogSaPlayerDeath, Warning, TEXT("Busted: the arrest camera (CCam::ProcessArrestCamOne) is not ported; "
                "the BUSTED text is shown without it."));
        }
        UE_LOG(LogSaPlayerDeath, Display, TEXT("Busted at %.2f %.2f %.2f, %u ms, wanted level %d."), PedPhysics.matrix.position.x,
            PedPhysics.matrix.position.y, PedPhysics.matrix.position.z, Time.timeInMilliseconds, In.wantedLevel);
    }
    if (Actions.fadeToBlack)
    {
        Death.Fader.Start(2.f, true);
        UE_LOG(LogSaPlayerDeath, Display, TEXT("Death: fade to black at %u ms."), Time.timeInMilliseconds);
    }
    if (Actions.resurrect)
    {
        ResurrectPlayer(Actions.punishPlayer);
    }
    if (Actions.resurrectAtPolice)
    {
        ResurrectPlayer(Actions.arrestClearWeapons, Actions.arrestFine, true);
    }
    if (Actions.fadeBack)
    {
        Death.Fader.Start(3.f, false);
    }
    // CMessages::Process's big messages, then CMessages::Display copies the front ones to CHud.
    Death.BigMessages.Process(Time.timeInMilliseconds);
    if (Interface)
    {
        Interface->BustedWastedMessage.Reset();
        if (const sa::ui::GxtChar* Wasted = Death.BigMessages.Current(2))
        {
            int32 Length = 0;
            while (Wasted[Length])
            {
                ++Length;
            }
            Interface->BustedWastedMessage.Append(Wasted, Length + 1);
        }
        // TheCamera's fade and widescreen are one; the cutscene manager keeps its own copy while
        // a cutscene is processed, so the darker of the two is drawn.
        const bool CutsceneProcessing = CutscenePlayer && CutscenePlayer->IsProcessing();
        Interface->Cutscene.Fade = FMath::Max<uint8>(CutsceneProcessing ? Interface->Cutscene.Fade : 0, Death.Fader.value);
    }
}

void ASaBootstrapGameMode::ResurrectPlayer(bool PunishPlayer, int32 Fine, bool AtPolice)
{
    FSaPlayerDeath& Death = PlayerDeath();
    const uint32 Now = Timer.State().timeInMilliseconds;
    if (PunishPlayer)
    {
        // m_nMoney = max(m_nMoney - fine, 0) when positive (100 after a death, 100..1500 after an
        // arrest), CPed::ClearWeapons.
        const std::int32_t Money = CurrentMoney();
        if (Money > 0)
        {
            const std::int32_t After = FMath::Max(Money - Fine, 0);
            if (ScriptWorld)
            {
                ScriptWorld->PlayerMoney() = After;
            }
            else if (Cheats)
            {
                Cheats->AddMoney(After - Money);
            }
        }
        PedWeaponSlots.ClearWeapons(WeaponTable);
    }
    if (PlayerInVehicle && !Death.InVehicleLogged)
    {
        // The port's player dies on foot only (in-car death is not ported); the vehicle half of
        // ResetForResurrectionAndFadeOut is not needed yet.
        Death.InVehicleLogged = true;
        UE_LOG(LogSaPlayerDeath, Warning, TEXT("Death: the player is in a vehicle; leaving it on resurrection is not ported."));
    }
    // CMessages::ClearMessages and CHud::SetHelpMessage(null): the brief, big and help texts.
    Death.BigMessages.Clear();
    if (Interface)
    {
        Interface->Help.SetHelpMessage(nullptr, true, false, false, Interface->HelpBlockers);
    }
    // FindClosestHospitalRestartPoint from the player's position (an interior's entry is not
    // ported: the player is outside).
    sa::Restart::World World;
    if (Streamed)
    {
        World.levelFromPosition = [this](const sa::Vector3& P) {
            return static_cast<std::int32_t>(Streamed->PopZones.GetLevelFromPosition(P));
        };
    }
    World.cityUnlocked = PlayerStats.GetStatValue(0xB5);
    sa::Vector3 Position = PedPhysics.matrix.position;
    float Heading = 0.f;
    const bool Found = AtPolice
        ? Death.Restart.FindClosestPoliceRestartPoint(PedPhysics.matrix.position, Position, Heading, World)
        : Death.Restart.FindClosestHospitalRestartPoint(PedPhysics.matrix.position, Position, Heading, World);
    if (!Found &&
        !Death.NoRestartPointLogged)
    {
        // No hospital (no scripts, or none unlocked): the exe would read its uninitialised stack;
        // the port keeps the player where he lies.
        Death.NoRestartPointLogged = true;
        if (AtPolice)
        {
            UE_LOG(LogSaPlayerDeath, Warning, TEXT("Busted: no police restart point; the player stays where he was."));
        }
        else
        {
            UE_LOG(LogSaPlayerDeath, Warning, TEXT("Death: no hospital restart point; the player stays where he died."));
        }
    }
    // PassTime(12 * 60): the clock, STAT_DAYS_PASSED (CPickups::PassTime is not ported).
    {
        const sa::ClockState& C = Clock.State();
        const sa::PassTimeResult Passed = sa::PassTime(720, C.hours, C.minutes, C.weekday);
        for (std::uint32_t I = 0; I < Passed.days; ++I)
        {
            IncrementPlayerStat(0x86, 1.f);
        }
        Clock.SetTime(Passed.hours, Passed.minutes, Passed.weekDay, Now);
    }
    // CGameLogic::ResetStuffUponResurrection (0x442A86): the population's start generation runs
    // again 10 frames later (CPopulation::GeneratePedsAtStartOfGame).
    if (Streamed)
    {
        Streamed->PedPopulation.SetGenerationCountdown(10);
    }
    // RestorePlayerStuffDuringResurrection (0x442060).
    if (PedPhysics.health <= 0.f)
    {
        // 0x442060: CStats::UpdateStatsOnRespawn (0x55CFC0) when the health is <= 0; the max
        // health it raises reaches the player through CPlayerInfo::Process's modifier 9 later.
        SyncPlayerStatsInputs();
        PlayerStats.UpdateStatsOnRespawn();
    }
    PedPhysics.armour = 0.f;
    PedPhysics.health = PedPhysics.maxHealth; // m_nMaxHealth of CPlayerInfo (the ped's here)
    PedPhysics.deathTime = 0;
    PedPlayer.State().timeCanRun = PlayerStats.GetFatAndMuscleModifier(7); // ResetSprintEnergy
    if (WantedState)
    {
        sa::WantedInitialise(WantedState->Wanted); // CWanted::Reset
    }
    // CPlayerPed::SetInitialState: the tasks flushed, PEDSTATE_IDLE; RestartNonPartialAnims and
    // the idle move anim.
    AbortPedDuck();
    AbortPedGun();
    AbortPedFight();
    AbortPedThrow();
    PedIntelligence = MakeUnique<sa::PedIntelligence>();
    PedPhysics.pedState = 1;
    PedPhysics.moveState = 1;
    PedPhysics.pedFlags[3] &= ~0x20u; // bKeepTasksAfterCleanUp
    PedPlayer.State().moveState = sa::PedMoveState::Still;
    PedClump.associations.clear();
    PedAnims.AddAnimation(PedClump, PedAnimGroup, sa::move_anim::Idle);
    // Teleport(posn + (0, 0, 1)); the heading in radians.
    PedPhysics.matrix.position = {Position.x, Position.y, Position.z + 1.f};
    PedPhysics.moveSpeed = {};
    PedPhysics.turnSpeed = {};
    ScriptSetPedHeading(Heading * 0.017453292f);
    // CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString and RestoreWithJumpCut: the drawn
    // ped and camera jump.
    PedPosePrevious.bValid = false;
    PedPoseCurrent.bValid = false;
    CameraSetBehindPlayer(TEXT("resurrection"));     // 0x4422EF
    CameraRestoreWithJumpCut(TEXT("resurrection"));  // 0x4422F9
    if (Interface)
    {
        Interface->bResetWastedText = true; // CHud::ResetWastedText
    }
    // 0x44236B: CClothes::RebuildPlayerIfNeeded for CJ's own model (the special-model branch,
    // SetTextureAndModel + RebuildPlayer, has no special player model in the host).
    RebuildCjBodyIfNeeded(TEXT("resurrection"));
    UE_LOG(LogSaPlayerDeath, Display, TEXT("Death: resurrected at %.2f %.2f %.2f heading %.1f, health %.1f, clock %02u:%02u."),
        PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z, Heading,
        PedPhysics.health, Clock.State().hours, Clock.State().minutes);
}

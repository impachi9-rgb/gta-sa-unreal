#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SaAudio.h"
#include "SaCheats.h"
#include "SaCutscene.h"
#include "SaInterface.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"
#include "ScriptWorldMission.h"
#include "ScriptWorldShops.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaStats, Log, All);

void ASaBootstrapGameMode::InitPlayerStats() {
    PlayerStats.report = [this](const sa::StatsMessageEvent &Event) {
        if (Interface) {
            PrepareHelpBox();
            if (!Event.textKey.empty())
                Interface->Help.SetHelpMessage(Interface->GetText(Event.textKey.c_str()), Event.quickMessage, false,
                                               Event.addToBrief, Interface->HelpBlockers);
            else
                Interface->Help.SetHelpMessageStatUpdate(Event.increase, Event.id, Event.difference,
                                                         Event.maximum, Interface->HelpBlockers);
        }
        UE_LOG(LogSaStats, Display, TEXT("Stats: help %hs stat=%u increase=%d difference=%.4f maximum=%.1f."),
               Event.textKey.c_str(), Event.id, Event.increase, Event.difference, Event.maximum);
    };
    PlayerStats.Init();
    // CStats::Init writes only the current CTimer clock, before the new game's first frame.
    Timer.MutableState().timeInMilliseconds = 0;
    FString ContentRoot;
    if (FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot)) {
        const auto Load = [&](const TCHAR *Name, bool Reactions) {
            TArray<uint8> Bytes;
            const FString Path = FPaths::Combine(ContentRoot, TEXT("data"), Name);
            if (!FFileHelper::LoadFileToArray(Bytes, *Path)) {
                UE_LOG(LogSaStats, Error, TEXT("Stats: cannot read %s."), *Path);
                return;
            }
            const std::string_view Text(reinterpret_cast<const char *>(Bytes.GetData()), Bytes.Num());
            std::string Error;
            const bool Loaded = Reactions ? PlayerStats.LoadActionReactionStats(Text, &Error)
                                          : PlayerStats.LoadStatUpdateConditions(Text, &Error);
            if (!Loaded)
                UE_LOG(LogSaStats, Error, TEXT("Stats: %s: %hs."), Name, Error.c_str());
        };
        Load(TEXT("ar_stats.dat"), true);
        Load(TEXT("statdisp.dat"), false);
    }
    // -SaStat=<id>:<value>[,<id>:<value>...]: stats a new game does not have, for example the
    // weapon skills 69..79 of a trace recorded with another save (docs/bootstrap.md).
    FString StatList;
    if (FParse::Value(SaCommandLine(), TEXT("SaStat="), StatList, false)) {
        TArray<FString> Items;
        StatList.ParseIntoArray(Items, TEXT(","));
        for (const FString &Item : Items) {
            FString Id, Value;
            if (Item.Split(TEXT(":"), &Id, &Value) && Id.IsNumeric()) {
                PlayerStats.SetStatValue(static_cast<std::uint16_t>(FCString::Atoi(*Id)), FCString::Atof(*Value));
            } else {
                UE_LOG(LogSaStats, Error, TEXT("Stats: -SaStat item '%s' is not <id>:<value>."), *Item);
            }
        }
    }
    // -SaHungerHours=<n>: CPlayerInfo::m_nNumHoursDidntEat of the new game, for unattended checks
    // of WorkOutEnergyFromHunger (more than 48 shows NOTEAT at the next game hour).
    int32 HungerHours = 0;
    if (FParse::Value(SaCommandLine(), TEXT("SaHungerHours="), HungerHours)) {
        PlayerStats.player.hunger = static_cast<std::int16_t>(HungerHours);
        UE_LOG(LogSaStats, Display, TEXT("Stats: %d hours without food (-SaHungerHours)."), HungerHours);
    }
    LogPlayerStats(TEXT("init"));
}

void ASaBootstrapGameMode::SyncPlayerStatsInputs() {
    // CStats::UpdateStatsWhen* run once a frame and truncate its milliseconds: with sim-rate once
    // per 30 FPS frame with that frame's time step (docs/notes/sim-rate.ru.md; HighFpsFixes
    // skillProgress, fatCounter).
    PlayerStats.timeStep = Rate.scaled ? Timer.State().timeStep / Rate.frames : Timer.State().timeStep;
    PlayerStats.controlsDisabled = PedPad.disableStatsDisplay;
    PlayerStats.wideScreen = Interface && Interface->Cutscene.WideScreen;
    PlayerStats.menuInUse = Interface && Interface->MenuActive();
    PlayerStats.helpDisplayed = Interface && Interface->Help.HelpMessageDisplayed();
    PlayerStats.player.exists = PedActor != nullptr;
    PlayerStats.player.health = PedPhysics.health;
    PlayerStats.player.maxHealth = static_cast<std::uint8_t>(FMath::Clamp(PedPhysics.maxHealth, 0.f, 255.f));
    PlayerStats.player.money = ScriptWorld ? ScriptWorld->Money() : PickupState ? PickupState->Money : 0;
    PlayerStats.player.cheated = Cheats && Cheats->HasPlayerCheated();
}

void ASaBootstrapGameMode::ApplyPlayerStats(bool HealthChanged) {
    if (PedActor) {
        PedPhysics.maxHealth = PlayerStats.GetFatAndMuscleModifier(9);
        if (HealthChanged)
            PedPhysics.health = PlayerStats.player.health;
    }
}

float ASaBootstrapGameMode::HelpBoxStatValue(std::uint16_t Id) {
    // CHud::DrawHelpText (0x58BD86): stat 0x150 is the player group's member count without its
    // leader (CPedGroupMembership::CountMembersExcludingLeader, 0x5F6AA0), any other stat its value.
    if (Id == 0x150) {
        sa::scm::ScriptMissionSystems *Missions = ScriptWorld ? ScriptWorld->MissionSystems() : nullptr;
        return Missions && Missions->playerGroup >= 0
                   ? static_cast<float>(Missions->groups.CountMembersExcludingLeader(Missions->playerGroup))
                   : 0.f;
    }
    return PlayerStats.GetStatValue(Id);
}

void ASaBootstrapGameMode::TickStatMessageOption() {
    // -SaStatMessage=<id>:<+|->:<amount>[:<seconds>] (checks only): one
    // CStats::DisplayScriptStatUpdateMessage that many seconds into the run, for a frame of the
    // stat update box (bug 327).
    static TSaPerRunOnce<FString> OptionOnce;
    const FString Option = OptionOnce.Get([] {
        FString Value;
        FParse::Value(SaCommandLine(), TEXT("SaStatMessage="), Value);
        return Value;
    });
    if (Option.IsEmpty() || StatMessageOptionDone)
        return;
    TArray<FString> Parts;
    Option.ParseIntoArray(Parts, TEXT(":"));
    if (Parts.Num() < 3) {
        UE_LOG(LogSaStats, Error, TEXT("Stats: -SaStatMessage='%s' is not <id>:<+|->:<amount>[:<seconds>]."), *Option);
        StatMessageOptionDone = true;
        return;
    }
    const double Seconds = Parts.Num() > 3 ? FCString::Atod(*Parts[3]) : 0.0;
    if (ElapsedMilliseconds < Seconds * 1000.0)
        return;
    StatMessageOptionDone = true;
    SyncPlayerStatsInputs();
    const auto Id = static_cast<std::uint16_t>(FCString::Atoi(*Parts[0]));
    PlayerStats.DisplayScriptStatUpdateMessage(Parts[1] != TEXT("-"), Id, FCString::Atof(*Parts[2]));
    UE_LOG(LogSaStats, Display, TEXT("Stats: -SaStatMessage stat %u %s%s, value %.3f."), Id, *Parts[1], *Parts[2],
           HelpBoxStatValue(Id));
}

void ASaBootstrapGameMode::IncrementPlayerStat(std::int32_t Stat, float Amount) {
    SyncPlayerStatsInputs();
    PlayerStats.IncrementStat(static_cast<std::uint16_t>(Stat), Amount);
    ApplyPlayerStats(true);
}

void ASaBootstrapGameMode::SetPlayerStat(std::int32_t Stat, float Value) {
    SyncPlayerStatsInputs();
    const auto Id = static_cast<std::uint16_t>(Stat);
    const float Previous = PlayerStats.GetStatValue(Id);
    PlayerStats.SetStatValue(Id, Value);
    ApplyPlayerStats();
    UE_LOG(LogSaStats, Display, TEXT("Stats: set %d %.4f -> %.4f time=%u."), Stat, Previous,
           PlayerStats.GetStatValue(Id), Timer.State().timeInMilliseconds);
}

void ASaBootstrapGameMode::StepPlayerStats() {
    SyncPlayerStatsInputs();
    // CPlayerInfo::Process 0x5700F0: WorkOutEnergyFromHunger once a 30 FPS frame, before the
    // vehicle stats (0x571xxx). The clock's hour drives it; eating (CStats::IncrementStat of
    // calories) clears the hours.
    if (Rate.Tick()) {
        sa::HungerInputs Hunger;
        Hunger.neverHungry = CheatActive(sa::cheat::NeverGetHungry);
        Hunger.controlsDisabled = PedPad.disablePlayerControls != 0;
        const sa::scm::ScriptShops *ShopWorld = ScriptShops();
        Hunger.menuInUse = ShopWorld && ShopWorld->menus.NumMenusInUse() != 0;
        Hunger.wideScreen = Interface && Interface->Cutscene.WideScreen;
        Hunger.cutsceneRunning = CutscenePlayer && CutscenePlayer->IsRunning();
        // No co-op game, remote-control vehicle or attachment of the player exists in the host.
        Hunger.pedExists = PedActor != nullptr;
        Hunger.clockHours = Clock.State().hours;
        const float Health = PlayerStats.player.health;
        const std::int16_t Hours = PlayerStats.player.hunger;
        const sa::HungerResult Result = PlayerStats.WorkOutEnergyFromHunger(Hunger);
        if (Result.rumble) {
            // CPed::Say(CTX_GLOBAL_STOMACH_RUMBLE 0x151) and CPad::StartShake(400, 110, 0).
            if (Audio)
                Audio->PlayerSay(0x151);
            static bool bShakeLogged = false;
            if (!bShakeLogged) {
                bShakeLogged = true;
                UE_LOG(LogSaStats, Display, TEXT("Stats: not ported: CPad::StartShake of the hunger rumble."));
            }
        }
        if (PlayerStats.player.hunger != Hours || Result.rumble)
            UE_LOG(LogSaStats, Display, TEXT("Stats: hunger hours=%d hour=%u rumble=%d fat=%.3f muscle=%.3f health=%.3f."),
                   PlayerStats.player.hunger, Hunger.clockHours, Result.rumble, PlayerStats.GetStatValue(21),
                   PlayerStats.GetStatValue(23), PlayerStats.player.health);
        ApplyPlayerStats(PlayerStats.player.health != Health);
    }
    if (Vehicle && PlayerInVehicle && Rate.Tick()) {
        const auto &State = Vehicle->Physics();
        sa::StatsVehicle Input;
        Input.velocity = State.moveSpeed;
        Input.gasPedal = State.gasPedal;
        Input.upZ = State.matrix.up.z;
        // CPlane/CHeli retain the CAutomobile base type 0 at +590.
        Input.vehicleType = Vehicle->Model().IsBike  ? 9
                            : Vehicle->Model().Boat  ? 5
                            : Vehicle->Model().Train ? 6
                                                     : 0;
        Input.wheelsOnGround = State.numContactWheels;
        Input.onGround = State.numContactWheels != 0;
        if (Vehicle->Model().IsBike && Vehicle->Model().Bike.bmx)
            PlayerStats.UpdateStatsWhenCycling((State.bike.flags & 0x20) != 0, Input);
        else if ((State.moveSpeed.x * State.moveSpeed.x + State.moveSpeed.y * State.moveSpeed.y) +
                     State.moveSpeed.z * State.moveSpeed.z >
                 0.f) {
            // CPlayerInfo::Process 0x571344..0x57149A: moving vehicles, with boats excluded.
            if (Vehicle->Model().Plane || Vehicle->Model().Heli)
                PlayerStats.UpdateStatsWhenFlying(Input);
            else if (Vehicle->Model().IsBike)
                PlayerStats.UpdateStatsWhenOnMotorBike(Input);
            else if (!Vehicle->Model().Boat)
                PlayerStats.UpdateStatsWhenDriving(Input);
        }
    }
    // The native readers apply MAXRESPECT / MAXSEXAPPEAL after deriving their values.
    // Territory ownership/tag-percentage queries and nearby-car appeal are explicit host inputs.
    PlayerStats.UpdateRespectStat(false, CheatActive(sa::cheat::MaxRespect), 0.f, 0);
    PlayerStats.UpdateSexAppealStat(CheatActive(sa::cheat::MaxSexAppeal), 0.f);
    ApplyPlayerStats();
}

void ASaBootstrapGameMode::RebuildCjBodyIfNeeded(const TCHAR *Caller) {
    // 0x5A8390: CStats fat/muscle against the player's CPedClothesDesc m_fFatStat/m_fMuscleStat
    // (float ==, so a NaN always rebuilds), then CClothes::RebuildPlayer(player, false).
    const sa::PedClothesDesc *Desc = PlayerClothesDesc();
    if (!Desc)
        return;
    const float Fat = PlayerStats.GetStatValue(21), Muscle = PlayerStats.GetStatValue(23);
    if (Fat == Desc->fatStat && Muscle == Desc->muscleStat)
        return;
    UE_LOG(LogSaStats, Display, TEXT("Stats: %s: CClothes::RebuildPlayerIfNeeded fat %.3f -> %.3f muscle %.3f -> %.3f."),
           Caller, Desc->fatStat, Fat, Desc->muscleStat, Muscle);
    RebuildCjBody();
}

void ASaBootstrapGameMode::LogPlayerStats(const TCHAR *What) const {
    FString Skills;
    for (int Id = 69; Id <= 79; ++Id)
        Skills +=
            FString::Printf(TEXT(" %d=%.3f"), Id, PlayerStats.GetStatValue(static_cast<std::uint16_t>(Id)));
    UE_LOG(LogSaStats, Display,
           TEXT("Stats: %s%s stamina=%.3f fat=%.3f muscle=%.3f maxHealth=%.3f lung=%.3f cheated=%.0f."), What,
           *Skills, PlayerStats.GetStatValue(22), PlayerStats.GetStatValue(21), PlayerStats.GetStatValue(23),
           PlayerStats.GetStatValue(24), PlayerStats.GetStatValue(225), PlayerStats.GetStatValue(137));
}

// The game mode's CGangWars (GangWars.h, docs/notes/gang-wars.ru.md): the war state, the
// territories' colours on the radar, the messages, blips and stats of a war. The attack waves
// and the defending group (their peds, cars and pickups) are not ported: their calls log once
// and report that nothing was created.
#include "SaBootstrapGameMode.h"

#include "GangWars.h"
#include "SaInterface.h"
#include "SaScenarioSequence.h"
#include "SaScriptHost.h"
#include "ScriptVm.h"

#include "Misc/Parse.h"


DEFINE_LOG_CATEGORY_STATIC(LogSaGangWars, Log, All);

namespace {

// Logs a call of the executable that the port does not make, once per run.
void LogUnported(const TCHAR* What)
{
    static TSaPerRun<TSet<FString>> Seen;
    if (!Seen->Contains(What))
    {
        Seen->Add(What);
        UE_LOG(LogSaGangWars, Warning, TEXT("Gang wars: %s is not ported."), What);
    }
}

}

class FSaGangWarsWorld final : public sa::GangWarsWorld
{
public:
    FSaGangWarsWorld(ASaBootstrapGameMode& InMode, const sa::Vector3& InPlayer, bool bInHeliOrPlane)
        : Mode(InMode), Player(InPlayer), bHeliOrPlane(bInHeliOrPlane) {}

    bool IsPlayerOnAMission() override
    {
        return Mode.ScriptHost.GetVm() && Mode.ScriptHost.GetVm()->IsPlayerOnAMission();
    }
    // The second player's game (CGameLogic::IsCoopGameGoingOn) is not part of the port.
    bool IsCoopGameGoingOn() override { return false; }
    sa::Vector3 PlayerCoors() override { return Player; }
    bool PlayerInHeliOrPlane() override { return bHeliOrPlane; }
    bool CreateAttackWave(std::int32_t WarFerocity, std::int32_t Wave) override
    {
        LogUnported(TEXT("CGangWars::CreateAttackWave (0x444810)"));
        UE_LOG(LogSaGangWars, Verbose, TEXT("Gang wars: attack wave %d of ferocity %d."), Wave, WarFerocity);
        return false;
    }
    bool CreateDefendingGroup() override
    {
        LogUnported(TEXT("CGangWars::CreateDefendingGroup (0x4453D0)"));
        return false;
    }
    // No ped of the port is part of an attack wave, so the wave is overcome.
    bool AttackWaveOvercome() override { return sa::GangWarsAttackWaveOvercome({}, Player); }
    std::uint32_t ReleasePedsInAttackWave(bool, bool) override { return 0; }
    void ReleaseCarsInAttackWave() override {}
    void ClearTheStreets() override { LogUnported(TEXT("CGangWars::ClearTheStreets (0x4444B0)")); }
    void TellGangMembersTo(bool) override { LogUnported(TEXT("CGangWars::TellGangMembersTo (0x444530)")); }
    void CheerVictory(std::int32_t) override { LogUnported(TEXT("CGangWars::CheerVictory (0x444040)")); }
    void AddMessage(const char* Text, const char* Brief) override
    {
        UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: %hs."), Text);
        if (Mode.ScriptWorld)
        {
            Mode.ScriptWorld->AddMessageQ(Text, 4500, 1, true);
            Mode.ScriptWorld->AddToPreviousBrief(Brief);
        }
    }
    void SetHelpMessage(const char* Text) override
    {
        if (Mode.Interface)
        {
            Mode.PrepareHelpBox();
            Mode.Interface->Help.SetHelpMessage(Mode.Interface->GetText(Text), true, false, true, Mode.Interface->HelpBlockers);
        }
    }
    void IncrementStat(std::uint16_t Stat, float Value) override { Mode.IncrementPlayerStat(Stat, Value); }
    void DecrementStat(std::uint16_t Stat, float Value) override
    {
        Mode.SyncPlayerStatsInputs();
        Mode.PlayerStats.DecrementStat(Stat, Value);
        Mode.ApplyPlayerStats();
    }
    void SetStatValue(std::uint16_t Stat, float Value) override
    {
        Mode.SyncPlayerStatsInputs();
        Mode.PlayerStats.SetStatValue(Stat, Value);
        Mode.ApplyPlayerStats();
    }
    float GetStatValue(std::uint16_t Stat) override { return Mode.PlayerStats.GetStatValue(Stat); }
    std::int32_t SetCoordBlip(const sa::Vector3& Point, std::uint32_t Colour) override
    {
        return Mode.Interface ? Mode.Interface->RadarState().SetCoordBlip(sa::ui::kBlipCoord, {Point.x, Point.y, Point.z}, Colour,
                                                                           sa::ui::kBlipDisplayBlipOnly)
                              : 0;
    }
    void SetBlipSprite(std::int32_t Blip, std::int32_t Sprite) override
    {
        if (Mode.Interface) Mode.Interface->RadarState().SetBlipSprite(Blip, Sprite);
    }
    void ChangeBlipDisplay(std::int32_t Blip, std::int32_t Display) override
    {
        if (Mode.Interface) Mode.Interface->RadarState().ChangeBlipDisplay(Blip, static_cast<std::uint8_t>(Display));
    }
    void ClearBlip(std::int32_t Blip) override
    {
        if (Mode.Interface) Mode.Interface->RadarState().ClearBlip(Blip);
    }
    void StreamZoneModelsGangs(const sa::Vector3&) override
    {
        LogUnported(TEXT("CStreaming::StreamZoneModels_Gangs for a gang war (0x446F28)"));
    }

private:
    ASaBootstrapGameMode& Mode;
    sa::Vector3 Player;
    bool bHeliOrPlane{};
};

// CGame::Process's CGangWars::Update (0x53C122) on the simulation step, after CPopCycle::Update.
void ASaBootstrapGameMode::UpdateGangWars(const sa::Vector3& PlayerCoors, bool bHeliOrPlane)
{
    if (!Streamed || !Streamed->bPopulationZonesLoaded)
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    sa::GangWarsFrame Frame;
    Frame.timeInMilliseconds = Time.timeInMilliseconds;
    Frame.previousTimeInMilliseconds = Time.previousTimeInMilliseconds;
    Frame.timeStep = Time.timeStep;
    Frame.frameCounter = Time.frameCounter;
    Frame.cutsceneProcessing = CutscenePlayer && CutscenePlayer->IsProcessing();
    Frame.currArea = CurrArea;
    Frame.weatherRegion = static_cast<std::int16_t>(GameWeather.State().weatherRegion);
    GangWarsPlayer = PlayerCoors;
    FSaGangWarsWorld World(*this, PlayerCoors, bHeliOrPlane);
    ApplyGangWarsTestOptions(World);
    const std::int32_t Before = Streamed->GangWars.State().state, Before2 = Streamed->GangWars.State().state2;
    Streamed->GangWars.Update(Streamed->PopZones, World, Random, Frame);
    const sa::GangWarsState& State = Streamed->GangWars.State();
    if (State.state != Before || State.state2 != Before2)
    {
        UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: state %d -> %d, attack %d -> %d (zone info %d, gang %d, provocation %.2f)."),
            Before, State.state, Before2, State.state2, State.zoneInfoToFightOver, State.gang1, State.provocation);
    
    }
    // How many territories DrawRadarGangOverlay has, when it changes (checks of the colours).
    static TSaPerRun<int32> LastTerritories(-1);
    const int32 Territories = static_cast<int32>(Streamed->GangWars.RadarGangAreas(Streamed->PopZones, Frame.timeInMilliseconds, true).size());
    if (Territories != LastTerritories)
    {
        LastTerritories = Territories;
        UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: %d territories on the radar."), Territories);
    }
}

// Options for unattended checks (docs/bootstrap.md), applied on the first steps after the zones
// load: -SaGangWarsActive is SET_GANG_WARS_ACTIVE 1; -SaGangWarsZone=LABEL:gang:strength[;...] is
// SET_ZONE_GANG_STRENGTH; -SaGangWarsAttackAt=ms sets TimeTillNextAttack to 0 once (an attack on
// a Grove zone without the 11 to 27 minutes' wait); -SaGangWarsProvokeAt=ms registers three kills
// of PED_TYPE_GANG1 (CDarkel, which would register them, is not ported).
void ASaBootstrapGameMode::ApplyGangWarsTestOptions(FSaGangWarsWorld& World)
{
    struct FOptions
    {
        bool bApplied{}, bAttackDone{}, bProvokeDone{};
    };
    static TSaPerRun<FOptions> Options;
    sa::GangWars& Wars = Streamed->GangWars;
    const std::uint32_t Now = Timer.State().timeInMilliseconds;
    if (!Options->bApplied)
    {
        Options->bApplied = true;
        FString ZoneList;
        if (FParse::Value(SaCommandLine(), TEXT("SaGangWarsZone="), ZoneList, false))
        {
            TArray<FString> Entries;
            ZoneList.ParseIntoArray(Entries, TEXT(";"));
            for (const FString& Entry : Entries)
            {
                TArray<FString> Parts;
                Entry.ParseIntoArray(Parts, TEXT(":"));
                if (Parts.Num() == 3)
                {
                    const bool bSet = Streamed->PopZones.SetZoneGangStrength(TCHAR_TO_UTF8(*Parts[0].ToUpper()),
                        static_cast<unsigned>(FCString::Atoi(*Parts[1])), static_cast<std::uint8_t>(FCString::Atoi(*Parts[2])));
                    UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: zone %s gang %s strength %s%s."), *Parts[0], *Parts[1], *Parts[2],
                        bSet ? TEXT("") : TEXT(" (no such zone)"));
                }
            }
        }
        if (FParse::Param(SaCommandLine(), TEXT("SaGangWarsActive")))
        {
            Wars.SetGangWarsActive(Streamed->PopZones, World, Random, true);
            UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: active (-SaGangWarsActive)."));
        }
    }
    std::uint32_t At = 0;
    if (!Options->bAttackDone && FParse::Value(SaCommandLine(), TEXT("SaGangWarsAttackAt="), At) && Now >= At)
    {
        Options->bAttackDone = true;
        Wars.State().timeTillNextAttack = 0.0f;
        UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: the next attack is due (-SaGangWarsAttackAt)."));
    }
    if (!Options->bProvokeDone && FParse::Value(SaCommandLine(), TEXT("SaGangWarsProvokeAt="), At) && Now >= At)
    {
        Options->bProvokeDone = true;
        for (int32 Kill = 0; Kill < 3; ++Kill)
        {
            Wars.AddKillToProvocation(Streamed->PopZones, 7, World.IsPlayerOnAMission());
        }
        UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: provocation %.2f (-SaGangWarsProvokeAt)."), Wars.State().provocation);
    }
}

// The territories DrawRadarGangOverlay draws this frame. The map legend's gang-area switch
// (FrontEndMenuManager +0x49) is not ported: on.
void ASaBootstrapGameMode::GangRadarAreas(std::vector<sa::ui::RadarArea>& Areas) const
{
    Areas.clear();
    if (!Streamed || !Streamed->bPopulationZonesLoaded)
    {
        return;
    }
    const bool bMenu = Interface && Interface->MenuActive();
    const std::uint32_t Time = bMenu ? Timer.State().timeInMillisecondsPauseMode : Timer.State().timeInMilliseconds;
    for (const sa::GangTerritory& Zone : Streamed->GangWars.RadarGangAreas(Streamed->PopZones, Time, true))
    {
        Areas.push_back({Zone.minX, Zone.minY, Zone.maxX, Zone.maxY,
                         {Zone.colour.red, Zone.colour.green, Zone.colour.blue, Zone.colour.alpha}});
    }
}

// CDarkel::RegisterKillByPlayer's CGangWars::AddKillToProvocation (0x43DEE9): not while the
// player is in a vehicle (CPed flag bInVehicle, +0x46C & 0x100). CDarkel is not ported, so no
// caller registers the player's kills yet.
void ASaBootstrapGameMode::GangWarsKill(std::int32_t PedType, bool bPlayerInVehicle)
{
    if (!Streamed || bPlayerInVehicle)
    {
        return;
    }
    const bool bOnMission = ScriptHost.GetVm() && ScriptHost.GetVm()->IsPlayerOnAMission();
    Streamed->GangWars.AddKillToProvocation(Streamed->PopZones, PedType, bOnMission);
}

// CPlayerInfo::KillPlayer (0x56E5C3) and ArrestPlayer (0x56E5FE): CGangWars::EndGangWar(false).
void ASaBootstrapGameMode::GangWarsPlayerWastedOrBusted()
{
    if (!Streamed || !Streamed->bPopulationZonesLoaded)
    {
        return;
    }
    FSaGangWarsWorld World(*this, GangWarsPlayer, false);
    Streamed->GangWars.EndGangWar(Streamed->PopZones, World, Random, false);
}

// The scripts' CGangWars commands (ScriptCommandsMap.cpp).
void ASaBootstrapGameMode::ScriptGangWars(EGangWarsCommand Command, std::int32_t Value, std::string_view Zone)
{
    if (!Streamed)
    {
        return;
    }
    sa::GangWars& Wars = Streamed->GangWars;
    sa::TheZones& PopZones = Streamed->PopZones;
    FSaGangWarsWorld World(*this, GangWarsPlayer, false);
    switch (Command)
    {
    case EGangWarsCommand::SetActive:
        Wars.SetGangWarsActive(PopZones, World, Random, Value != 0);
        UE_LOG(LogSaGangWars, Display, TEXT("Gang wars: %s by the scripts."), Value ? TEXT("active") : TEXT("inactive"));
        if (Value)
        {
            LogUnported(TEXT("CDarkel::RegisterKillByPlayer (the kills that provoke a war)"));
        }
        break;
    case EGangWarsCommand::CanTriggerOnMission:
        Wars.State().canTriggerGangWarWhenOnAMission = Value != 0;
        break;
    case EGangWarsCommand::TrainingMission:
        Wars.State().trainingMission = Value != 0;
        break;
    case EGangWarsCommand::TrainingZone:
    {
        // 0x475222: the info zone of the label's navigation zone (FindZoneByLabel, type 2).
        const std::int16_t Index = PopZones.FindZoneByLabel(Zone);
        const sa::Zone* Found = Index < 0 ? nullptr : PopZones.GetNavigationZone(static_cast<unsigned>(Index));
        Wars.State().zoneInfoForTraining = Found ? Found->infoIndex : 0;
        break;
    }
    case EGangWarsCommand::SpecificZone:
        Wars.SetSpecificZoneToTriggerGangWar(PopZones, PopZones.FindZoneByLabel(Zone));
        break;
    case EGangWarsCommand::ClearSpecificZones:
        Wars.ClearSpecificZonesToTriggerGangWar(PopZones);
        break;
    }
}

// The 0x468560 part of CMissionCleanup::Process: a training mission ends, the trigger switch is
// off and the specific zones are cleared.
void ASaBootstrapGameMode::GangWarsMissionCleanup()
{
    if (!Streamed)
    {
        return;
    }
    sa::GangWars& Wars = Streamed->GangWars;
    if (Wars.State().trainingMission)
    {
        Wars.State().trainingMission = false;
        Wars.FillZonesWithGangColours(Streamed->PopZones, !Wars.State().gangWarsActive);
    }
    Wars.State().canTriggerGangWarWhenOnAMission = false;
    Wars.ClearSpecificZonesToTriggerGangWar(Streamed->PopZones);
}

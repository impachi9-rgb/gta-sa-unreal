#include "SaScriptWorld.h"
#include "SaScriptOddJobs.h"
#include "SaScriptAirborne.h"
#include "SaScenarioSequence.h"

#include "SaBootstrapGameMode.h"
#include "SaCutscene.h"
#include "SaInterface.h"
#include "SaScriptEntities.h"
#include "SaBootstrapUpsideDownCars.h"
#include "SaScriptStuckCars.h"
#include "SaAudio.h"
#include "SaVehicle.h"
#include "SaVehicleUpgrades.h"

#include "CarAIMission.h"
#include "GameClock.h"
#include "GameTimer.h"
#include "PedFall.h"
#include "PedJump.h"
#include "ScriptCarCommands.h"
#include "ScriptVm.h"
#include "Train.h"
#include "VehicleRecordingScript.h"
#include "Weather.h"

#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include <cmath>
#include <cstring>

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptWorld, Log, All);

namespace {

// A command whose system is not ported yet: an error every time, with the command's name.
void NotPorted(const TCHAR* What)
{
    UE_LOG(LogSaScriptWorld, Error, TEXT("Scripts: %s is not ported yet."), What);
}

FVector ToUnreal(const sa::Vector3& Origin, const sa::Vector3& P)
{
    return FVector((P.x - Origin.x) * 100.0, -(P.y - Origin.y) * 100.0, (P.z - Origin.z) * 100.0);
}

float Distance2D(const sa::Vector3& A, const sa::Vector3& B)
{
    return std::hypot(A.x - B.x, A.y - B.y);
}

// CREATE_CHAR / SET_CHAR_COORDINATES for a script ped: a z of -100 or less is the ground under
// x, y (CWorld::FindGroundZForCoord), and the centre is
// GetDistanceFromCentreOfMassToBaseOfModel (1 m, -boxMin.z of the peds' colModel) above it.
sa::Vector3 PedCentre(ASaBootstrapGameMode& Mode, const sa::scm::Vec3& At)
{
    return FSaScriptPedHost::PedCentre(Mode, {At.x, At.y, At.z});
}

// CRunningScript::LocateCharCommand's box test: |dx| < rx and |dy| < ry (and |dz| < rz in 3D).
bool InBox(const sa::Vector3& P, const sa::scm::Vec3& At, const sa::scm::Vec3& Radius, bool ThreeD)
{
    return std::fabs(P.x - At.x) < Radius.x && std::fabs(P.y - At.y) < Radius.y &&
        (!ThreeD || std::fabs(P.z - At.z) < Radius.z);
}

// CTheScripts::CleanUpThisVehicle (0x486670 -> 0x1565CA0) after the recording's playback has
// stopped (0x45A280): a mission car becomes random (CVehicle::SetVehicleCreatedBy(1),
// 0x6D5D70) and leaves the vehicles of interest; CCarCtrl may remove it from then on (bug 270).
// bIsLocked, bDontApplySpeed and bDisableCollisionForce, which the function clears, are not
// kept by the host.
void CleanUpThisVehicle(FScriptEntities& Entities, ASaBootstrapGameMode& Mode, std::int32_t Car)
{
    FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    if (!Found || Found->Released || Found->Train)
    {
        return;
    }
    Found->Released = true;
    if (Found->Actor)
    {
        Mode.ReleaseScriptCar(Found->Actor);
    }
}

}


class FSaScriptWorld::FGame : public sa::scm::ScriptGame
{
public:
    FGame(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities, FSaScriptPedHost& InPeds)
        : Mode(InMode), Entities(InEntities), PedHost(InPeds)
    {
    }

    // GET_CLOSEST_CAR_NODE (case 0x47FBDE): z <= -100 is the ground's (CWorld::FindGroundZForCoord);
    // FindNodeClosestToCoors(position, car, 999999.88, switched-off nodes too, not only marked,
    // not boats, interiors searched), then FindNodeCoorsForScript. The port's CPathFind has no
    // interior areas (0x40..0x47); their nodes are not searched.
    bool GetClosestCarNode(sa::scm::Vec3 At, sa::scm::Vec3& Node) override
    {
        if (!Mode.Streamed)
        {
            UE_LOG(LogSaScriptWorld, Warning, TEXT("Scripts: GET_CLOSEST_CAR_NODE without the streamed world's paths."));
            return false;
        }
        sa::Vector3 P{At.x, At.y, At.z};
        if (P.z <= -100.f)
        {
            P.z = Mode.Collision.FindGroundZForCoord(P.x, P.y);
        }
        sa::PathClosestOptions Options;
        Options.type = sa::PathType::Vehicle;
        Options.maxDistance = 999999.875f;
        Options.avoidSwitchedOff = false;
        const sa::PathFind& Paths = Mode.Streamed->Paths;
        const sa::PathScriptResult Result = Paths.FindNodeCoorsForScript(Paths.FindNodeClosestToCoors(P, Options));
        Node = {Result.position.x, Result.position.y, Result.position.z};
        return Result.found;
    }

    // GET_PERCENTAGE_TAGGED_IN_AREA / SET_TAG_STATUS_IN_AREA (cases 0x0702, 0x0703 of 0x496E00):
    // CTagManager over the rectangle of the two corners; a non-zero status is alpha 255.
    std::int32_t GetPercentageTaggedInArea(float X1, float Y1, float X2, float Y2) override
    {
        return Mode.Tags().GetPercentageTaggedInArea(sa::ScriptTagRect(X1, Y1, X2, Y2));
    }
    void SetTagStatusInArea(float X1, float Y1, float X2, float Y2, int Alpha) override
    {
        Mode.Tags().SetAlphaInArea(sa::ScriptTagRect(X1, Y1, X2, Y2), Alpha != 0 ? 0xFF : 0);
    }
    // GET_NEAREST_TAG_POSITION (0x07A6): CTagManager::GetNearestTag's entity position. With no
    // tags the exe reads before the array; the port answers the origin and logs it.
    sa::scm::Vec3 GetNearestTagPosition(sa::scm::Vec3 At) override
    {
        sa::TagManager& Tags = Mode.Tags();
        const std::int32_t Index = Tags.GetNearestTag(At.x, At.y);
        if (Index < 0)
        {
            UE_LOG(LogSaScriptWorld, Warning, TEXT("Scripts: GET_NEAREST_TAG_POSITION without tags."));
            return {};
        }
        const sa::Vector3& P = Tags.tags[static_cast<std::size_t>(Index)].position;
        return {P.x, P.y, P.z};
    }

    void IncrementStat(int Stat,float Value) override { Mode.IncrementPlayerStat(Stat,Value); }
    void SetIntStat(int Stat,std::int32_t Value) override { Mode.SetPlayerStat(Stat,static_cast<float>(Value)); }
    void SetFloatStat(int Stat,float Value) override { Mode.SetPlayerStat(Stat,Value); }
    std::int32_t GetIntStat(int Stat) override { return static_cast<std::int32_t>(Mode.PlayerStats.GetStatValue(static_cast<std::uint16_t>(Stat))); }
    float GetProgressPercentage() override { return Mode.PlayerStats.GetPercentageProgress(); }
    void ShowUpdateStats(bool On) override { Mode.PlayerStats.showUpdates=On; }
    // 0x0623/0x0624/0x0625/0x0626 and the stat commands of the shops: CStats::
    // DisplayScriptStatUpdateMessage (0x55B980), the stat update box.
    void DisplayScriptStatUpdateMessage(bool Increased,int Stat,float Value) override
    {
        Mode.SyncPlayerStatsInputs();
        Mode.PlayerStats.DisplayScriptStatUpdateMessage(Increased,static_cast<std::uint16_t>(Stat),Value);
    }
    void SetProgressTotal(int Total) override { Mode.SetPlayerStat(1,static_cast<float>(Total)); }
    void SetTotalNumberOfMissions(int Count) override { Mode.SetPlayerStat(148,static_cast<float>(Count)); }
    void SetMissionRespectTotal(int Total) override { Mode.SetPlayerStat(228,static_cast<float>(Total)); }
    void RegisterMissionPassed(std::string_view Label) override
    {
        // Script case 0x480D75: the label, missions passed, killed-since-checkpoint and reset.
        Mode.PlayerStats.lastMission.fill(0);
        std::copy_n(Label.begin(),std::min<std::size_t>(Label.size(),8),Mode.PlayerStats.lastMission.begin());
        Mode.IncrementPlayerStat(147,1.f);
        Mode.IncrementPlayerStat(177,Mode.PlayerStats.GetStatValue(176));
        Mode.SetPlayerStat(176,0.f);
    }
    // CClock::SetGameClock(hours, minutes, 0).
    void SetTimeOfDay(int Hours, int Minutes) override
    {
        Mode.Clock.SetTime(static_cast<std::uint8_t>(Hours), static_cast<std::uint8_t>(Minutes), 0,
            Mode.Timer.State().timeInMilliseconds);
    }
    // GET_TIME_OF_DAY: CClock::ms_nGameClockHours / ms_nGameClockMinutes.
    void GetTimeOfDay(int& Hours, int& Minutes) override
    {
        Hours = Mode.Clock.State().hours;
        Minutes = Mode.Clock.State().minutes;
    }
    int GetCurrentDayOfWeek() override { return Mode.Clock.State().weekday; }
    // ADD_HOSPITAL_RESTART / ADD_POLICE_RESTART / OVERRIDE_NEXT_RESTART: CRestart (GameLogic.h).
    void AddHospitalRestart(sa::scm::Vec3 Position, float Heading, int Town) override
    {
        Mode.PlayerDeath().Restart.AddHospitalRestartPoint({Position.x, Position.y, Position.z}, Heading, Town);
    }
    void AddPoliceRestart(sa::scm::Vec3 Position, float Heading, int Town) override
    {
        Mode.PlayerDeath().Restart.AddPoliceRestartPoint({Position.x, Position.y, Position.z}, Heading, Town);
    }
    void OverrideNextRestart(sa::scm::Vec3 Position, float Heading) override
    {
        Mode.PlayerDeath().Restart.OverrideNextRestart({Position.x, Position.y, Position.z}, Heading);
    }
    // The zone population commands (gta-reversed ZoneCommands.cpp): the info zone of the label
    // takes the value, CTheZones::InitZonesPopulationSettings resets them all. CPopCycle and
    // CStreaming read them from the zones (UpdatePopulation).
    void InitZonePopulationSettings() override { if (Mode.Streamed) Mode.Streamed->PopZones.InitZonesPopulationSettings(); }
    void SetZonePopulationType(std::string_view Zone, int Type) override
    {
        if (Mode.Streamed) Mode.Streamed->PopZones.SetZonePopulationType(Zone, static_cast<std::uint8_t>(Type));
    }
    void SetZoneDealerStrength(std::string_view Zone, int Strength) override
    {
        if (Mode.Streamed) Mode.Streamed->PopZones.SetZoneDealerStrength(Zone, static_cast<std::uint8_t>(Strength));
    }
    void SetZoneGangStrength(std::string_view Zone, int Gang, int Strength) override
    {
        if (Mode.Streamed) Mode.Streamed->PopZones.SetZoneGangStrength(Zone, static_cast<unsigned>(Gang), static_cast<std::uint8_t>(Strength));
    }
    // CGangWars (SaBootstrapGangWars.cpp).
    bool IsGangWarFightingGoingOn() override { return Mode.GangWarFightingGoingOn(); }
    bool IsGangWarGoingOn() override { return Mode.GangWarGoingOn(); }
    void SetGangWarsActive(bool Active) override { Mode.ScriptGangWars(EGangWarsCommand::SetActive, Active ? 1 : 0, {}); }
    void SetCanTriggerGangWarWhenOnAMission(bool On) override
    {
        Mode.ScriptGangWars(EGangWarsCommand::CanTriggerOnMission, On ? 1 : 0, {});
    }
    void SetGangWarsTrainingMission(bool On) override { Mode.ScriptGangWars(EGangWarsCommand::TrainingMission, On ? 1 : 0, {}); }
    void SetZoneForGangWarsTraining(std::string_view Zone) override { Mode.ScriptGangWars(EGangWarsCommand::TrainingZone, 0, Zone); }
    void SetSpecificZoneToTriggerGangWar(std::string_view Zone) override
    {
        Mode.ScriptGangWars(EGangWarsCommand::SpecificZone, 0, Zone);
    }
    void ClearSpecificZonesToTriggerGangWar() override { Mode.ScriptGangWars(EGangWarsCommand::ClearSpecificZones, 0, {}); }
    void SetZonePopulationRace(std::string_view Zone, int Races) override
    {
        if (Mode.Streamed) Mode.Streamed->PopZones.SetZonePopulationRace(Zone, static_cast<std::uint8_t>(Races));
    }
    void SetZoneNoCops(std::string_view Zone, bool On) override
    {
        if (Mode.Streamed) Mode.Streamed->PopZones.SetZoneNoCops(Zone, On);
    }
    void ForceWeatherNow(int WeatherType) override { Mode.GameWeather.ForceWeatherNow(static_cast<std::int16_t>(WeatherType)); }
    void ReleaseWeather() override { Mode.GameWeather.ReleaseWeather(); }
    // FORCE_WEATHER: CWeather::ForceWeather, the weather from the next change on.
    void ForceWeather(int WeatherType) override { Mode.GameWeather.ForceWeather(static_cast<std::int16_t>(WeatherType)); }
    // The VM suspends the timer around the mission read; the read is synchronous here.
    void SuspendTimer(bool) override {}
    // script.img is read at start: a streamed script main.scm lists is loaded when its file was
    // found; STREAM_SCRIPT has nothing to load.
    void RequestStreamedScript(int) override {}
    bool HasStreamedScriptLoaded(int Index) override { return Vm && Vm->HasStreamedScript(Index); }
    // The level's models are read when the level loads (the converted content is local); a ped
    // model's cooked mesh is read in the background (FSaScriptPedHost), the others are loaded at
    // once, as CStreaming::LoadAllRequestedModels would make them.
    void RequestModel(int Model) override { PedHost.RequestModel(Model); }
    bool HasModelLoaded(int Model) override { return PedHost.HasModelLoaded(Model); }
    void MarkModelAsNoLongerNeeded(int) override {}
    void LoadAllModelsNow() override {}
    void LoadSpecialCharacter(int Slot, std::string_view Name) override { PedHost.LoadSpecialCharacter(Slot, Name); }
    bool HasSpecialCharacterLoaded(int Slot) override { return PedHost.HasSpecialCharacterLoaded(Slot); }
    void UnloadSpecialCharacter(int) override {}
    void RequestAnimation(std::string_view Block) override { PedHost.RequestAnimation(Block); }
    bool HasAnimationLoaded(std::string_view Block) override { return PedHost.HasAnimationLoaded(Block); }
    void RemoveAnimation(std::string_view) override {}
    // CStreaming::LoadScene at the position in the streamed world (WorldStream); a level loaded
    // whole (the baked crops) has nothing more to read.
    void LoadScene(sa::scm::Vec3 Position) override { Mode.ScriptLoadScene({Position.x, Position.y, Position.z}); }
    void LoadSceneInDirection(sa::scm::Vec3 Position, float) override
    {
        Mode.ScriptLoadScene({Position.x, Position.y, Position.z});
    }
    void RequestCollision(float, float) override {}
    // CVehicleRecording (sa::VehicleRecordingScript): carrecNNN.rrr of content/recordings is
    // read on the step after the request (StepCarRecordings).
    void RequestCarRecording(int Recording) override
    {
        Recordings().RequestCarRecording(Recording);
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: REQUEST_CAR_RECORDING %d."), Recording);
    }
    bool HasCarRecordingBeenLoaded(int Recording) override { return Recordings().HasCarRecordingBeenLoaded(Recording); }
    // CRadar's blips live in the interface's sa::ui::Radar (docs/notes/radar-blips.ru.md). The
    // arguments are those of the executable's command cases: entity blips (0x47CEBF..) are
    // SetEntityBlip(type, handle, colour, BLIP_DISPLAY_BOTH) and ChangeBlipScale(3); coordinate
    // blips take the ground under x, y when z <= -100 (CWorld::FindGroundZForCoord).
    std::int32_t AddBlipForCar(std::int32_t Car, std::int32_t) override { return EntityBlip(sa::ui::kBlipCar, Car, 0); }
    std::int32_t AddBlipForChar(std::int32_t Ped, std::int32_t) override { return EntityBlip(sa::ui::kBlipChar, Ped, 1); }
    std::int32_t AddBlipForObject(std::int32_t Object, std::int32_t) override
    {
        return EntityBlip(sa::ui::kBlipObject, Object, 6);
    }
    std::int32_t AddBlipForPickup(std::int32_t Pickup, std::int32_t) override
    {
        return EntityBlip(sa::ui::kBlipPickup, Pickup, 6);
    }
    std::int32_t AddBlipForCoord(sa::scm::Vec3 At, std::int32_t) override
    {
        // 0x018A: SetCoordBlip(BLIP_COORD, at, 5, BLIP_DISPLAY_BOTH), ChangeBlipScale(3).
        sa::ui::Radar* RadarState = RadarBlips();
        if (!RadarState)
        {
            return NewBlip();
        }
        const std::int32_t Blip = RadarState->SetCoordBlip(sa::ui::kBlipCoord, Ground(At), 5, sa::ui::kBlipDisplayBoth);
        RadarState->ChangeBlipScale(Blip, 3);
        LogBlip(Blip, TEXT("coord"));
        return Blip;
    }
    // 0x02A7 / 0x02A8: SetCoordBlip(contact ? BLIP_CONTACT_POINT : BLIP_COORD, at, contact ? 2 : 5,
    // BLIP_DISPLAY_BOTH), SetBlipSprite(sprite); 0x0570 / 0x04CE the same with SetShortRangeCoordBlip.
    std::int32_t AddSpriteBlipForCoord(sa::scm::Vec3 At, int Sprite, bool Contact, std::int32_t) override
    {
        return SpriteBlip(At, Sprite, Contact, false);
    }
    std::int32_t AddShortRangeSpriteBlipForCoord(sa::scm::Vec3 At, int Sprite, bool Contact, std::int32_t) override
    {
        return SpriteBlip(At, Sprite, Contact, true);
    }
    void RemoveBlip(std::int32_t Blip) override
    {
        Blips.Remove(Blip);
        if (sa::ui::Radar* RadarState = RadarBlips())
        {
            RadarState->ClearBlip(Blip);
        }
        UE_LOG(LogSaScriptWorld, Display, TEXT("Radar: blip %08X removed."), static_cast<uint32>(Blip));
    }
    bool DoesBlipExist(std::int32_t Blip) override
    {
        const sa::ui::Radar* RadarState = RadarBlips();
        return RadarState ? RadarState->GetActualBlipArrayIndex(Blip) != -1 : Blips.Contains(Blip);
    }
    void ChangeBlipDisplay(std::int32_t Blip, int Display) override
    {
        if (sa::ui::Radar* RadarState = RadarBlips())
        {
            RadarState->ChangeBlipDisplay(Blip, static_cast<std::uint8_t>(Display));
        }
    }
    void ChangeBlipColour(std::int32_t Blip, int Colour) override
    {
        if (sa::ui::Radar* RadarState = RadarBlips())
        {
            RadarState->ChangeBlipColour(Blip, static_cast<std::uint32_t>(Colour));
        }
    }
    void ChangeBlipScale(std::int32_t Blip, int Scale) override
    {
        if (sa::ui::Radar* RadarState = RadarBlips())
        {
            RadarState->ChangeBlipScale(Blip, Scale);
        }
    }
    void SetBlipAsFriendly(std::int32_t Blip, bool On) override
    {
        if (sa::ui::Radar* RadarState = RadarBlips())
        {
            RadarState->SetBlipFriendly(Blip, On);
        }
    }
    void RemoveCarRecording(int Recording) override { Recordings().RemoveCarRecording(Recording); }
    // CMissionCleanup::Process: CTheScripts::CleanUpThisVehicle for each mission car (its playback
    // stops, it becomes random and CCarCtrl may remove it, bug 270). The peds stay as the
    // mission left them (the executable makes them random; not ported).
    void MissionCleanup(const std::vector<sa::scm::MissionCleanupEntry>& Entries) override
    {
        // 0x4685C3, 0x4685CD: the ped and car densities go back to 1.
        Mode.PedDensityMultiplier = 1.f;
        Mode.CarDensityMultiplier = 1.f;
        // 0x4685B9..0x468601: the gang wars' training mission, trigger switch and specific zones.
        Mode.GangWarsMissionCleanup();
        for (const sa::scm::MissionCleanupEntry& Entry : Entries)
        {
            if (Entry.type == 1)
            {
                Recordings().CleanUpVehicle(Entry.handle);
                CleanUpThisVehicle(Entities, Mode, Entry.handle);
            }
        }
    }
    void ReleaseMissionEntity(int, std::int32_t) override {}
    // SWITCH_RANDOM_TRAINS (CTrain::DisableRandomTrains(!on)): CTrain::DoTrainGenerationAndRemoval
    // runs while they are on.
    void SwitchRandomTrains(bool On) override
    {
        if (Mode.Trains)
        {
            Mode.Trains->bRandomTrains = On;
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: SWITCH_RANDOM_TRAINS %d."), On ? 1 : 0);
        }
    }
    // SET_AREA_VISIBLE (0x04BB): CGame::currArea, which the streamed world draws and streams.
    void SetAreaVisible(int Area) override { Mode.ScriptSetArea(Area); }
    // SWITCH_ENTRY_EXIT (0x07FB): bEnableAccess of the named markers (SaBootstrapInteriors.cpp).
    void SwitchEntryExit(std::string_view Name, bool On) override { Mode.ScriptSwitchEntryExit(std::string(Name), On); }

    // Population control (bugs 222/225, docs/notes/population-control.ru.md).
    // SET_PED_DENSITY_MULTIPLIER (0x03DE) / SET_CAR_DENSITY_MULTIPLIER (0x01EB): the globals
    // CPopulation::AddToPopulation and CCarCtrl::GenerateOneRandomCar read.
    void SetPedDensityMultiplier(float Multiplier) override { Mode.PedDensityMultiplier = Multiplier; }
    void SetCarDensityMultiplier(float Multiplier) override { Mode.CarDensityMultiplier = Multiplier; }
    // CLEAR_AREA (0x0395) and CLEAR_AREA_OF_CARS (0x03BA, corners sorted by the command).
    void ClearArea(sa::scm::Vec3 Position, float Radius, bool) override
    {
        Mode.ScriptClearArea({Position.x, Position.y, Position.z}, Radius);
    }
    void ClearAreaOfCars(sa::scm::Vec3 Min, sa::scm::Vec3 Max) override
    {
        Mode.ScriptClearAreaOfCars({Min.x, Min.y, Min.z}, {Max.x, Max.y, Max.z});
    }
    // SWITCH_ROADS_ON/OFF (0x01E7/0x01E8): CPathFind::SwitchRoadsOffInArea(box, off, cars, false).
    void SwitchRoadsOn(sa::scm::Vec3 A, sa::scm::Vec3 B) override { SwitchRoads(A, B, false, true, false); }
    void SwitchRoadsOff(sa::scm::Vec3 A, sa::scm::Vec3 B) override { SwitchRoads(A, B, true, true, false); }
    // SWITCH_PED_ROADS_ON/OFF (0x022A/0x022B) and SWITCH_PED_ROADS_BACK_TO_ORIGINAL (0x091E):
    // CPathFind::SwitchPedRoadsOffInArea.
    void SwitchPedRoads(sa::scm::Vec3 A, sa::scm::Vec3 B, int Mode_) override
    {
        SwitchRoads(A, B, Mode_ == 1, false, Mode_ == 2);
    }
    void SwitchRoads(const sa::scm::Vec3& A, const sa::scm::Vec3& B, bool Off, bool Cars, bool Original)
    {
        if (!Mode.Streamed)
        {
            return;
        }
        const sa::PathRoadSwitch Box = sa::ScriptRoadSwitch({A.x, A.y, A.z}, {B.x, B.y, B.z}, Off, Cars);
        if (Cars)
        {
            Mode.Streamed->Paths.SwitchRoadsOffInArea(Box, Original);
        }
        else
        {
            Mode.Streamed->Paths.SwitchPedRoadsOffInArea(Box, Original);
        }
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: %s roads %s in %.1f..%.1f %.1f..%.1f %.1f..%.1f."),
            Cars ? TEXT("car") : TEXT("ped"), Original ? TEXT("back to original") : Off ? TEXT("off") : TEXT("on"),
            Box.minX, Box.maxX, Box.minY, Box.maxY, Box.minZ, Box.maxZ);
    }
    int GetAreaVisible() override { return Mode.ScriptArea(); }
    // IS_BUTTON_PRESSED: CRunningScript::GetPadState (0x485B10) of CPad::GetPad(pad); the port
    // has pad 0 only (the devices' NewState, also without player control), pad 1 reads as released.
    int GetPadState(int Pad, int Button) override
    {
        return Pad == 0 ? sa::ScriptPadState(Mode.ScriptPadState, Button) : 0;
    }
    float GetGroundZFor3DCoord(sa::scm::Vec3 Position) override
    {
        return Mode.Collision.FindGroundZFor3DCoord({Position.x, Position.y, Position.z});
    }
    // CPickups (SaBootstrapPickups.cpp): the handles are the pool's.
    std::int32_t CreatePickup(int Model, int Type, sa::scm::Vec3 Position, int Ammo, std::int32_t) override
    {
        return Mode.ScriptCreatePickup(Model, Type, {Position.x, Position.y, Position.z}, static_cast<std::uint32_t>(Ammo), 0,
            nullptr);
    }
    std::int32_t CreatePropertyPickup(sa::scm::Vec3 Position, int Price, std::string_view Message, bool ForSale,
        std::int32_t) override
    {
        const std::string Label(Message);
        return Mode.ScriptCreateSpecialPickup(ForSale ? 3 : 2, {Position.x, Position.y, Position.z}, Price, 0, Label.c_str());
    }
    std::int32_t CreateCollectablePickup(int Kind, sa::scm::Vec3 Position) override
    {
        // snapshot 0, horseshoe 1, oyster 2. The case (0x4778AA) first counts the total:
        // CStats::IncrementStat(STAT_TOTAL_SNAPSHOTS 0xE8 / HORSESHOES 0xF2 / OYSTERS 0xF4, 1).
        Mode.IncrementPlayerStat(Kind == 0 ? 0xE8 : Kind == 1 ? 0xF2 : 0xF4, 1.f);
        return Mode.ScriptCreateSpecialPickup(4 + Kind, {Position.x, Position.y, Position.z}, 0, 0, nullptr);
    }
    std::int32_t CreateMoneyPickup(sa::scm::Vec3 Position, int Amount, bool Permanent, std::int32_t) override
    {
        return Mode.ScriptCreateSpecialPickup(0, {Position.x, Position.y, Position.z}, Amount, Permanent ? 1 : 0, nullptr);
    }
    std::int32_t CreateProtectionPickup(sa::scm::Vec3 Position, int Limit, int MoneyPerDay, std::int32_t) override
    {
        return Mode.ScriptCreateSpecialPickup(1, {Position.x, Position.y, Position.z}, Limit, MoneyPerDay, nullptr);
    }
    bool HasPickupBeenCollected(std::int32_t Pickup) override { return Mode.ScriptPickupCollected(Pickup); }
    void RemovePickup(std::int32_t Pickup) override { Mode.ScriptRemovePickup(Pickup); }
    sa::scm::Vec3 GetPickupCoordinates(std::int32_t Pickup) override
    {
        const sa::Vector3 At = Mode.ScriptPickupCoordinates(Pickup);
        return {At.x, At.y, At.z};
    }
    void UpdatePickupMoneyPerDay(std::int32_t Pickup, std::uint16_t Money) override
    {
        Mode.ScriptPickupMoneyPerDay(Pickup, Money);
    }

    const sa::scm::ScriptVm* Vm{};
    std::function<sa::VehicleRecordingScript()> Recordings;

private:
    sa::ui::Radar* RadarBlips() const { return Mode.Interface ? &Mode.Interface->RadarState() : nullptr; }
    sa::ui::Vec3 Ground(sa::scm::Vec3 At) const
    {
        // The command cases' z <= -100 test, then CWorld::FindGroundZForCoord (0x569660).
        return {At.x, At.y, At.z <= -100.f ? Mode.Collision.FindGroundZForCoord(At.x, At.y) : At.z};
    }
    void LogBlip(std::int32_t Blip, const TCHAR* What) const
    {
        const sa::ui::Radar* RadarState = RadarBlips();
        const std::int32_t Index = RadarState ? RadarState->GetActualBlipArrayIndex(Blip) : -1;
        if (Index < 0)
        {
            UE_LOG(LogSaScriptWorld, Warning, TEXT("Radar: no free trace for a %s blip."), What);
            return;
        }
        const sa::ui::RadarTrace& T = RadarState->Traces()[Index];
        UE_LOG(LogSaScriptWorld, Display, TEXT("Radar: %s blip %08X sprite %d at (%.1f, %.1f, %.1f) handle %d."), What,
            static_cast<uint32>(Blip), static_cast<int32>(T.sprite), T.position.x, T.position.y, T.position.z, T.entityHandle);
    }
    std::int32_t EntityBlip(std::uint8_t Type, std::int32_t Handle, std::uint32_t Colour)
    {
        sa::ui::Radar* RadarState = RadarBlips();
        if (!RadarState)
        {
            return NewBlip();
        }
        const std::int32_t Blip = RadarState->SetEntityBlip(Type, Handle, Colour, sa::ui::kBlipDisplayBoth);
        RadarState->ChangeBlipScale(Blip, 3);
        static const TCHAR* const Names[] = {TEXT("none"), TEXT("car"), TEXT("char"), TEXT("object"), TEXT("coord"),
                                             TEXT("contact"), TEXT("searchlight"), TEXT("pickup"), TEXT("airstrip")};
        LogBlip(Blip, Names[Type]);
        return Blip;
    }
    std::int32_t SpriteBlip(sa::scm::Vec3 At, int Sprite, bool Contact, bool ShortRange)
    {
        sa::ui::Radar* RadarState = RadarBlips();
        if (!RadarState)
        {
            return NewBlip();
        }
        const std::uint8_t Type = Contact ? sa::ui::kBlipContactPoint : sa::ui::kBlipCoord;
        const std::uint32_t Colour = Contact ? 2 : 5;
        const std::int32_t Blip = ShortRange
            ? RadarState->SetShortRangeCoordBlip(Type, Ground(At), Colour, sa::ui::kBlipDisplayBoth)
            : RadarState->SetCoordBlip(Type, Ground(At), Colour, sa::ui::kBlipDisplayBoth);
        RadarState->SetBlipSprite(Blip, Sprite);
        LogBlip(Blip, ShortRange ? (Contact ? TEXT("short-range contact") : TEXT("short-range sprite"))
                                 : (Contact ? TEXT("contact") : TEXT("sprite")));
        return Blip;
    }
    // Without the interface (no content) the blips are only handles.
    std::int32_t NewBlip()
    {
        const std::int32_t Blip = (NextBlip++ << 16) | 1;
        Blips.Add(Blip);
        return Blip;
    }

    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
    FSaScriptPedHost& PedHost;
    TSet<std::int32_t> Blips;
    std::int32_t NextBlip{1};
};

class FSaScriptWorld::FPlayers : public sa::scm::ScriptPlayers
{
public:
    explicit FPlayers(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    // BUILD_PLAYER_MODEL: CClothes::RebuildPlayer of the local player from its clothes.
    void BuildPlayerModel(int Player) override
    {
        if (Player == 0)
        {
            Mode.RebuildCjBody();
        }
    }

    // CPlayerPed::SetupPlayerPed with the CREATE_PLAYER teleport: a z of -100 or less is the
    // ground under x, y.
    void CreatePlayer(int Player, sa::scm::Vec3 Position) override
    {
        if (Player != 0)
        {
            return;
        }
        Mode.ScriptTeleportPed({Position.x, Position.y, Position.z}, Position.z <= -100.f);
        Created = true;
    }
    std::int32_t GetPlayerChar(int Player) override { return Player == 0 ? FSaScriptWorld::kPlayerPed : -1; }
    std::int32_t GetPlayerGroup(int Player) override { return Player; }
    // CPlayerInfo::m_nPlayerState == PLAYERSTATE_PLAYING: alive.
    bool IsPlayerPlaying(int Player) override { return Player == 0 && Created && !Mode.PedDead(); }
    void SetPlayerControl(int Player, bool On) override
    {
        if (Player == 0)
        {
            Control = On;
        }
    }
    bool IsPlayerControlOn(int Player) override { return Player == 0 && Control; }
    bool CanPlayerStartMission(int Player) override { return IsPlayerPlaying(Player) && Control; }
    void MakeSafeForCutscene(int Player) override
    {
        if (Player == 0)
        {
            Control = false;
        }
    }
    // FindPlayerWanted()->m_nWantedLevel (CLEAR_WANTED_LEVEL is ScriptMissionSystems').
    int GetWantedLevel(int Player) override { return Player == 0 ? Mode.PlayerWantedLevel() : 0; }
    void ClearWantedLevel(int Player) override
    {
        if (Player == 0)
        {
            Mode.ScriptSetWantedLevel(0, false);
        }
    }
    void SetNeverGetsTired(int, bool) override {}
    // IS_PLAYER_WEARING (case 0x48C7D7): the player's CPedClothesDesc texture key of the part
    // equals CKeyGen::GetUppercaseKey of the label. A part past the 18 texture slots reads past
    // the array in the exe; the port answers false.
    bool IsWearing(int Player, int BodyPart, std::string_view Texture) override
    {
        const sa::PedClothesDesc* Desc = Player == 0 ? Mode.PlayerClothesDesc() : nullptr;
        if (!Desc || BodyPart < 0 || BodyPart >= static_cast<int>(Desc->textureKeys.size()))
        {
            return false;
        }
        return Desc->textureKeys[static_cast<std::size_t>(BodyPart)] == sa::UppercaseKey(Texture);
    }
    void AddScore(int Player, std::int32_t Amount) override
    {
        if (Player == 0)
        {
            Money += Amount;
        }
    }

    bool Control{true};
    bool Created{};
    std::int32_t Money{};

private:
    ASaBootstrapGameMode& Mode;
};

// -SaStoryPilot (docs/notes/story.ru.md): a test player for off-screen story runs, not a game
// system. A mission script that keeps asking the same question about the player for a while is
// answered by doing it: IS_CHAR_IN_CAR / IS_CHAR_SITTING_IN_CAR false for 3 s puts the player
// beside that car and presses the enter button (the game's own enter-car task seats him);
// a LOCATE_CHAR_* that stays false for 5 s, while no car is wanted and the pad reaches the
// player, moves the player (or his vehicle) to the centre of the smallest such area. A player
// in a script's car more than kDriveDistance from the area is driven there by the car's AI
// instead (TASK_CAR_DRIVE_TO_COORD, mode 0, style 2), so that what the mission does on the way
// (INTRO1's Ballas escort, bug 257) happens; the move follows only when the drive is over and
// the area is still asked for. Each move is logged ("Story pilot: ...") so a run shows what
// was skipped.
class FSaScriptWorld::FStoryPilot
{
public:
    explicit FStoryPilot(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    // Only a mission script's questions count: the other threads poll the player's position
    // all the time (triggers, gyms, the airport).
    const sa::scm::ScriptVm* Vm{};
    bool AskedByMission() const
    {
        const sa::scm::RunningScript* Script = Vm ? Vm->CurrentScript() : nullptr;
        return Script && Script->isMission;
    }

    void WantCar(std::int32_t Car, const sa::Vector3& Position)
    {
        FWanted& W = Cars.FindOrAdd(Car);
        W.First = W.Last == 0 ? Now() : W.First;
        W.Last = Now();
        W.Position = Position;
    }
    void WantArea(sa::scm::Vec3 At, sa::scm::Vec3 Radius, bool ThreeD, int Means)
    {
        const uint32 Key = HashCombine(HashCombine(GetTypeHash(At.x), GetTypeHash(At.y)),
            HashCombine(GetTypeHash(Radius.x), GetTypeHash(Means)));
        FArea& A = Areas.FindOrAdd(Key);
        A.First = A.Last == 0 ? Now() : A.First;
        A.Last = Now();
        A.At = {At.x, At.y, At.z};
        A.Radius = FMath::Min(Radius.x, Radius.y);
        A.ThreeD = ThreeD;
        A.Means = Means;
    }
    // Set by FSaScriptWorld: gives the player TASK_CAR_DRIVE_TO_COORD in his script car (false
    // without one) and tells whether that driving task still runs.
    TFunction<bool(const sa::Vector3&)> DriveTo;
    TFunction<bool()> Driving;
    static constexpr float kDriveDistance = 60.f;

    void Step(bool PlayerControl)
    {
        const uint32 T = Now();
        HoldVehicle();
        // A question asked in no step for 0.5 s is no longer asked.
        for (auto It = Cars.CreateIterator(); It; ++It)
        {
            if (T - It.Value().Last > 500)
            {
                It.RemoveCurrent();
            }
        }
        for (auto It = Areas.CreateIterator(); It; ++It)
        {
            if (T - It.Value().Last > 500)
            {
                It.RemoveCurrent();
            }
        }
        if (T - LastAction < 3000)
        {
            return;
        }
        for (TPair<std::int32_t, FWanted>& Pair : Cars)
        {
            if (T - Pair.Value.First >= 3000 && !Mode.PlayerInVehicle)
            {
                const sa::Vector3& C = Pair.Value.Position;
                Mode.ScriptTeleportPed({C.x + 1.5f, C.y, C.z}, false);
                Mode.ScriptPilotEnterPress = true;
                LastAction = T;
                UE_LOG(LogSaScriptWorld, Display, TEXT("Story pilot: enters car %d at %.1f %.1f %.1f."), Pair.Key, C.x, C.y, C.z);
                return;
            }
        }
        if (!Cars.IsEmpty() || !PlayerControl)
        {
            return;
        }
        const FArea* Best = nullptr;
        for (const TPair<uint32, FArea>& Pair : Areas)
        {
            if (T - Pair.Value.First >= 5000 && (!Best || Pair.Value.Radius < Best->Radius))
            {
                Best = &Pair.Value;
            }
        }
        if (!Best)
        {
            return;
        }
        if (Driving && Driving())
        {
            return;
        }
        if (Mode.PlayerInVehicle && Mode.Vehicle && DriveTo &&
            !Driven.ContainsByPredicate([Best](const sa::Vector3& V) { return V.x == Best->At.x && V.y == Best->At.y && V.z == Best->At.z; }))
        {
            const sa::Vector3& P = Mode.Vehicle->Physics().matrix.position;
            const float Distance = FMath::Sqrt(FMath::Square(Best->At.x - P.x) + FMath::Square(Best->At.y - P.y));
            if (Distance > kDriveDistance && DriveTo(Best->At))
            {
                Driven.Add(Best->At);
                LastAction = T;
                UE_LOG(LogSaScriptWorld, Display, TEXT("Story pilot: drives the player's vehicle to %.1f %.1f %.1f (%.0f m, locate radius %.1f)."),
                    Best->At.x, Best->At.y, Best->At.z, Distance, Best->Radius);
                return;
            }
        }
        LastAction = T;
        bool Found = false;
        const float Probe = Best->ThreeD ? Best->At.z + 2.f : 1000.f;
        const float Ground = Mode.Collision.FindGroundZFor3DCoord({Best->At.x, Best->At.y, Probe}, &Found);
        const float Z = Found ? Ground : Best->At.z;
        if (Mode.PlayerInVehicle && Mode.Vehicle)
        {
            sa::VehiclePhysicsState& State = Mode.Vehicle->Physics();
            State.matrix.position = {Best->At.x, Best->At.y, Z - State.collision.boxMin.z};
            State.moveSpeed = {};
            State.turnSpeed = {};
            Mode.Vehicle->UpdateVisual();
            // Without the ground there yet the car would fall through the world (bug 303): it is
            // held where it was put until the collision under it streams in, as the scripts' cars
            // wait (m_bIsStaticWaitingForCollision).
            if (!Found)
            {
                Held = Mode.Vehicle;
                HeldAt = State.matrix.position;
            }
        }
        else
        {
            Mode.ScriptTeleportPed({Best->At.x, Best->At.y, Z}, false);
        }
        UE_LOG(LogSaScriptWorld, Display, TEXT("Story pilot: moves the player%s to %.1f %.1f %.1f (locate radius %.1f, means %d)."),
            Mode.PlayerInVehicle ? TEXT("'s vehicle") : TEXT(""), Best->At.x, Best->At.y, Z, Best->Radius, Best->Means);
    }

private:
    struct FWanted
    {
        uint32 First{};
        uint32 Last{};
        sa::Vector3 Position{};
    };
    struct FArea
    {
        uint32 First{};
        uint32 Last{};
        sa::Vector3 At{};
        float Radius{};
        bool ThreeD{};
        int Means{};
    };
    uint32 Now() const { return FMath::Max<uint32>(Mode.Timer.State().timeInMilliseconds, 1u); }

    void HoldVehicle()
    {
        ASaVehicle* Car = Held.Get();
        if (!Car || Car != Mode.Vehicle || !Mode.PlayerInVehicle)
        {
            Held.Reset();
            return;
        }
        sa::VehiclePhysicsState& State = Car->Physics();
        bool Found = false;
        const float Ground = Mode.Collision.FindGroundZFor3DCoord({HeldAt.x, HeldAt.y, 1000.f}, &Found);
        if (Found)
        {
            State.matrix.position = {HeldAt.x, HeldAt.y, Ground - State.collision.boxMin.z};
            UE_LOG(LogSaScriptWorld, Display, TEXT("Story pilot: the collision under the player's vehicle is in at %.1f %.1f %.1f."),
                HeldAt.x, HeldAt.y, Ground);
            Held.Reset();
        }
        else
        {
            State.matrix.position = HeldAt;
        }
        State.moveSpeed = {};
        State.turnSpeed = {};
        Car->UpdateVisual();
    }

    ASaBootstrapGameMode& Mode;
    TWeakObjectPtr<ASaVehicle> Held;
    sa::Vector3 HeldAt{};
    TMap<std::int32_t, FWanted> Cars;
    TMap<uint32, FArea> Areas;
    TArray<sa::Vector3> Driven; // the areas the player was driven to once
    uint32 LastAction{};
};

class FSaScriptWorld::FPeds : public sa::scm::ScriptPeds
{
public:
    FPeds(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities, FSaScriptPedHost& InHost)
        : Mode(InMode), Entities(InEntities), Host(InHost)
    {
    }

    bool IsDead(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return Mode.PedDead();
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        return !Found || !Found->Alive;
    }
    // DOES_CHAR_EXIST: the handle names a ped in the pool, dead or alive.
    bool Exists(std::int32_t Ped) override
    {
        return Ped == FSaScriptWorld::kPlayerPed || Entities.Peds.Contains(Ped);
    }
    void SetHeading(std::int32_t Ped, float Heading) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            Mode.ScriptSetPedHeading(FMath::DegreesToRadians(Heading));
        }
        else if (FScriptEntities::FPed* Found = Entities.Peds.Find(Ped))
        {
            Found->Heading = Heading;
        }
    }
    sa::scm::Vec3 GetCoordinates(std::int32_t Ped) override
    {
        const sa::Vector3 P = Position(Ped);
        return {P.x, P.y, P.z};
    }
    void SetCoordinates(std::int32_t Ped, sa::scm::Vec3 At) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            Mode.ScriptTeleportPed({At.x, At.y, At.z}, At.z <= -100.f);
        }
        else if (FScriptEntities::FPed* Found = Entities.Peds.Find(Ped))
        {
            // CRunningScript::SetCharCoordinates: a ped in a car would move the car; the port
            // takes it out of the car to the point.
            Found->Position = PedCentre(Mode, At);
            Found->Car = -1;
            Found->Seat = -1;
            Host.Placed(Ped);
        }
    }
    float GetHealth(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return Mode.PedHealth();
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        return Found ? Found->Health : 0.f;
    }
    // CRunningScript::LocateCharCommand: mode 0 any means, 1 on foot, 2 in a car, 3..5 the
    // same and stopped (CPed::IsStopped is not ported: the speed under 0.01 m per 1/50 s).
    bool Locate(std::int32_t Ped, sa::scm::Vec3 At, sa::scm::Vec3 Radius, bool ThreeD, int Modeflag, bool Highlight) override
    {
        if (Highlight)
        {
            // CRunningScript::LocateCharCommand (0x48704F): CTheScripts::HighlightImportantArea
            // over x - rx .. x + rx, y - ry .. y + ry at z (2D: -100, the ground). The executable's
            // marker id is the script's address and IP; the area's own bits stand for it here.
            const uint32 Id = HashCombine(HashCombine(GetTypeHash(At.x), GetTypeHash(At.y)),
                HashCombine(GetTypeHash(Radius.x), GetTypeHash(Radius.y))) | 1u;
            Mode.HighlightScriptArea(Id, At.x - Radius.x, At.y - Radius.y, At.x + Radius.x, At.y + Radius.y,
                ThreeD ? At.z : -100.0f);
        }
        const bool InCar = InAnyCar(Ped);
        const int Means = Modeflag % 3;
        if ((Means == 1 && InCar) || (Means == 2 && !InCar))
        {
            return false;
        }
        if (Modeflag >= 3 && Ped == FSaScriptWorld::kPlayerPed)
        {
            const sa::Vector3& Speed = Mode.PedPhysics.moveSpeed;
            if (std::sqrt(Speed.x * Speed.x + Speed.y * Speed.y + Speed.z * Speed.z) >= 0.01f)
            {
                return false;
            }
        }
        const bool Inside = InBox(Position(Ped), At, Radius, ThreeD);
        if (!Inside && Pilot && Ped == FSaScriptWorld::kPlayerPed && Pilot->AskedByMission())
        {
            Pilot->WantArea(At, Radius, ThreeD, Means);
        }
        return Inside;
    }
    bool LocateChar(std::int32_t Ped, std::int32_t Other, sa::scm::Vec3 Radius, bool ThreeD, int Modeflag, bool) override
    {
        const sa::Vector3 O = Position(Other);
        return Locate(Ped, {O.x, O.y, O.z}, Radius, ThreeD, Modeflag, false);
    }
    bool LocateCar(std::int32_t Ped, std::int32_t Car, sa::scm::Vec3 Radius, bool ThreeD, int Modeflag, bool) override
    {
        const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        if (!Found)
        {
            return false;
        }
        return Locate(Ped, {Found->Position.x, Found->Position.y, Found->Position.z}, Radius, ThreeD, Modeflag, false);
    }
    bool IsInArea2D(std::int32_t Ped, float X1, float Y1, float X2, float Y2, bool) override
    {
        const sa::Vector3 P = Position(Ped);
        return P.x >= FMath::Min(X1, X2) && P.x <= FMath::Max(X1, X2) && P.y >= FMath::Min(Y1, Y2) &&
            P.y <= FMath::Max(Y1, Y2);
    }
    bool IsInArea3D(std::int32_t Ped, sa::scm::Vec3 A, sa::scm::Vec3 B, bool) override
    {
        const sa::Vector3 P = Position(Ped);
        return IsInArea2D(Ped, A.x, A.y, B.x, B.y, false) && P.z >= FMath::Min(A.z, B.z) && P.z <= FMath::Max(A.z, B.z);
    }
    bool IsInVehicleKind(std::int32_t Ped, int Kind) override { return Kind == 0 && InAnyCar(Ped); }
    bool IsOnFoot(std::int32_t Ped) override { return !InAnyCar(Ped); }
    // IS_CHAR_IN_MODEL (0x00DD): the ped is in a vehicle of that model.
    bool IsInModel(std::int32_t Ped, int Model) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return Mode.PlayerInVehicle && Mode.Vehicle && Mode.Vehicle->Physics().modelId == Model;
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        const FScriptEntities::FCar* Car = Found ? Entities.Cars.Find(Found->Car) : nullptr;
        return Car && Car->Model == Model;
    }
    bool IsRespondingToEvent(std::int32_t Ped, std::int32_t Event) override
    {
        return Host.IsRespondingToEvent(Ped, Event);
    }
    // IS_CHAR_SWIMMING (0x0965): CPedIntelligence::GetTaskSwim. Only the player swims here.
    bool IsSwimming(std::int32_t Ped) override
    {
        if (Ped != FSaScriptWorld::kPlayerPed)
        {
            return false;
        }
        sa::PedJumpTask::SwimState Swim;
        const auto* Tree = Mode.PedIntelligence ? Mode.PedIntelligence->PersistentTask() : nullptr;
        return Tree && Tree->Swim(Swim);
    }
    // IS_CHAR_IN_CAR (0x00DB): ped.bInVehicle && ped.m_pVehicle == car. The player's vehicle is
    // the game mode's; it is the script car whose actor it is.
    bool IsInCar(std::int32_t Ped, std::int32_t Car) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            // CPed::bInVehicle and m_pVehicle == the car: the player rides the script car's actor
            // (INTRO waits for this on its BMX before it ends and removes the bike's blip, bug 223).
            const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
            const bool In = Car != -1 && ((Mode.PlayerInVehicle && Found && Found->Actor && Found->Actor == Mode.Vehicle.Get()) || PlayerCar() == Car);
            if (!In && Pilot && Pilot->AskedByMission() && Found && Found->Actor)
            {
                Pilot->WantCar(Car, Found->Position);
            }
            return In;
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        return Found && Found->Car == Car;
    }
    bool IsSittingInCar(std::int32_t Ped, std::int32_t Car) override { return IsInCar(Ped, Car); }
    std::int32_t GetCarCharIsIn(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return PlayerCar();
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        return Found ? Found->Car : -1;
    }
    // IS_CHAR_ON_ANY_BIKE (0x047A): in a vehicle whose m_nVehicleSubType is a bike or a BMX.
    bool IsOnAnyBike(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            if (!Mode.PlayerInVehicle || !Mode.Vehicle)
            {
                return false;
            }
            const sa::VehicleKind Kind = Mode.Vehicle->Physics().kind;
            return Kind == sa::VehicleKind::Bike || Kind == sa::VehicleKind::Bmx;
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        const FScriptEntities::FCar* Car = Found ? Entities.Cars.Find(Found->Car) : nullptr;
        return Car && (Car->Type == TEXT("bike") || Car->Type == TEXT("bmx"));
    }
    // GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS (0x04C4): ped->GetMatrix() * offset. A script ped's
    // matrix here is its heading about z at its position; the player's is its own matrix.
    sa::scm::Vec3 GetOffsetInWorldCoords(std::int32_t Ped, sa::scm::Vec3 Offset) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            // In a vehicle the exe's ped matrix is its seat's; the port's ped matrix is not moved
            // with the vehicle, so the vehicle's own matrix stands for it.
            const sa::Matrix& M = Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->Physics().matrix : Mode.PedPhysics.matrix;
            const sa::Vector3 W = sa::TransformPoint(M, {Offset.x, Offset.y, Offset.z});
            return {W.x, W.y, W.z};
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        if (!Found)
        {
            return {};
        }
        const float H = FMath::DegreesToRadians(Found->Heading);
        const float C = std::cos(H);
        const float S = std::sin(H);
        const sa::Vector3 P = Position(Ped);
        return {P.x + C * Offset.x - S * Offset.y, P.y + S * Offset.x + C * Offset.y, P.z + Offset.z};
    }
    // CREATE_CHAR (case 0x46754F): the ped stands at the point facing north.
    std::int32_t Create(int PedType, int Model, sa::scm::Vec3 At, bool) override
    {
        FScriptEntities::FPed Ped;
        Ped.PedType = PedType;
        Ped.Model = Model;
        Ped.Position = PedCentre(Mode, At);
        const std::int32_t Handle = Entities.AddPed(Ped);
        Host.Created(Handle);
        return Handle;
    }
    // CREATE_CHAR_INSIDE_CAR: the driver; CREATE_CHAR_AS_PASSENGER: the seat, -1 the first free.
    // CREATE_RANDOM_CHAR (case 0x48332A): the executable's model when no loaded civilian is
    // found (model 7, its ped type CIVMALE). CPopulation::ChooseCivilianOccupation for the
    // script is not ported.
    std::int32_t CreateRandom(sa::scm::Vec3 At, bool Mission) override
    {
        NotPortedOnce(TEXT("CREATE_RANDOM_CHAR's CPopulation::ChooseCivilianOccupation (the fallback model 7)"));
        return Create(4, 7, At, Mission);
    }
    std::int32_t CreateInsideCar(std::int32_t Car, int PedType, int Model, bool) override
    {
        return InCar(Car, PedType, Model, -1);
    }
    // CREATE_RANDOM_CHAR_AS_DRIVER (0x0560) and CREATE_RANDOM_CHAR_AS_PASSENGER (0x0561): the
    // executable's CPopulation::AddPedInCar (0x613A00) picks the occupant; as CREATE_RANDOM_CHAR
    // above, the port takes model 7 (CIVMALE) until that choice is ported.
    std::int32_t CreateRandomAsDriver(std::int32_t Car, bool) override
    {
        NotPortedOnce(TEXT("CREATE_RANDOM_CHAR_AS_DRIVER/PASSENGER's CPopulation::AddPedInCar occupant choice (model 7)"));
        return InCar(Car, 4, 7, -1);
    }
    std::int32_t CreateRandomAsPassenger(std::int32_t Car, int Seat, bool) override
    {
        NotPortedOnce(TEXT("CREATE_RANDOM_CHAR_AS_DRIVER/PASSENGER's CPopulation::AddPedInCar occupant choice (model 7)"));
        return InCar(Car, 4, 7, Seat < 0 ? FreeSeat(Car) : Seat);
    }
    std::int32_t CreateAsPassenger(std::int32_t Car, int PedType, int Model, int Seat, bool) override
    {
        return InCar(Car, PedType, Model, Seat < 0 ? FreeSeat(Car) : Seat);
    }
    void Delete(std::int32_t Ped) override
    {
        Host.Removed(Ped);
        Entities.Peds.Remove(Ped);
        Areas.Remove(Ped);
        CurrentWeapons.Remove(Ped);
    }
    void RemoveElegantly(std::int32_t Ped) override { Delete(Ped); }
    void MarkAsNoLongerNeeded(std::int32_t) override {}
    void SetHealth(std::int32_t Ped, int Health) override
    {
        // SET_CHAR_HEALTH (case 0x47E87D): 0 gives the ped CTaskComplexDie; a player's health is
        // min(CPlayerInfo::m_nMaxHealth, value) (0x47E945), m_nMaxHealth being the byte of the
        // ped's maximum health in the port (as the pickups and the save read it).
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            if (Health == 0)
            {
                static TSaPerRun<bool> bLogged;
                if (!bLogged)
                {
                    bLogged = true;
                    UE_LOG(LogSaScriptWorld, Warning, TEXT("Script: SET_CHAR_HEALTH 0 on the player (CTaskComplexDie by CEventScriptCommand) is not ported."));
                }
                return;
            }
            const std::int32_t MaxHealth = static_cast<std::uint8_t>(FMath::Clamp(Mode.PedPhysics.maxHealth, 0.f, 255.f));
            Mode.PedPhysics.health = static_cast<float>(Health < MaxHealth ? Health : MaxHealth);
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: SET_CHAR_HEALTH of the player to %d (max %d)."), Health, MaxHealth);
            return;
        }
        if (FScriptEntities::FPed* Found = Entities.Peds.Find(Ped))
        {
            Found->Health = static_cast<float>(Health);
        }
    }
    void Set(std::int32_t Ped, Setting What, std::int32_t Value) override
    {
        // The flags CCarEnterExit reads when the player takes the ped's car (SaBootstrapCarJack.cpp).
        if (FScriptEntities::FPed* Found = Entities.Peds.Find(Ped))
        {
            if (What == Setting::CantBeDraggedOut)
            {
                Found->DontDragMeOutCar = Value != 0;
            }
            else if (What == Setting::StayInCarWhenJacked)
            {
                Found->StayInCarOnJack = Value != 0;
            }
            else if (What == Setting::DecisionMaker)
            {
                Found->ScriptDecisionMaker = true;
            }
            else if (What == Setting::Accuracy)
            {
                Found->WeaponAccuracy = static_cast<std::uint8_t>(Value); // +0x71A, a byte (0x48069E)
            }
            else if (What == Setting::WeaponSkill)
            {
                Found->WeaponSkill = static_cast<std::uint8_t>(Value);    // +0x72C, a byte
            }
        }
        // SET_CHAR_AREA_VISIBLE (0x0860): CEntity::m_nAreaCode of a script ped, for 0x09E8.
        if (What == Setting::AreaVisible && Ped != FSaScriptWorld::kPlayerPed)
        {
            Areas.Add(Ped, Value);
        }
    }
    // GET_CHAR_AREA_VISIBLE (0x09E8): CEntity::m_nAreaCode. The host keeps the player's area as
    // CGame::currArea (an entry/exit sets both, as CEntryExit::TransitionFinished does); a
    // script ped is in area 0 until SET_CHAR_AREA_VISIBLE.
    int GetAreaVisible(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return Mode.ScriptArea();
        }
        const int* Area = Areas.Find(Ped);
        return Area ? *Area : 0;
    }
    void SetAnimGroup(std::int32_t, std::string_view) override {}
    void ClearTasks(std::int32_t Ped) override { Host.ClearTasks(Ped); }
    void ClearTasksImmediately(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            Mode.ScriptPlayerEnterCar.Reset();
            Mode.ScriptSetPlayerOutOfVehicle(); // CTaskSimpleCarDrive::MakeAbortable, immediate
        }
        Host.ClearTasks(Ped);
    }
    void ClearLookAt(std::int32_t) override {}
    bool IsPlayingAnim(std::int32_t Ped, std::string_view Anim) override { return Host.IsPlayingAnim(Ped, Anim); }
    float GetAnimCurrentTime(std::int32_t Ped, std::string_view Anim) override
    {
        return FMath::Max(Host.AnimCurrentTime(Ped, Anim), 0.f);
    }
    // WARP_CHAR_INTO_CAR / ..._AS_PASSENGER and WARP_CHAR_FROM_CAR_TO_COORD for a script ped:
    // in the seat (or out at the point) at once.
    void WarpIntoCar(std::int32_t Ped, std::int32_t Car) override { Warp(Ped, Car, -1); }
    void WarpIntoCarAsPassenger(std::int32_t Ped, std::int32_t Car, int Seat) override
    {
        Warp(Ped, Car, Seat < 0 ? FreeSeat(Car) : Seat);
    }
    void WarpFromCarToCoord(std::int32_t Ped, sa::scm::Vec3 At) override
    {
        if (FScriptEntities::FPed* Found = Entities.Peds.Find(Ped))
        {
            Found->Car = -1;
            Found->Seat = -1;
            Found->Position = PedCentre(Mode, At);
            Host.Placed(Ped);
        }
        else if (Ped == FSaScriptWorld::kPlayerPed)
        {
            NotPortedOnce(TEXT("WARP_CHAR_FROM_CAR_TO_COORD for the player (the player's car seat)"));
        }
    }
    // The weapons a script gives (CPed::GiveWeapon) as the script sees them: owned until
    // removed. The player's are CJ's own slots (PedWeapons): GIVE_WEAPON_TO_CHAR puts the weapon
    // in its slot as CPed::GiveWeapon (0x5E6080) does; what else the case does with the current
    // weapon is not read yet and is logged.
    void GiveWeapon(std::int32_t Ped, int Weapon, int Ammo) override
    {
        // The case 0x47D307 (sa::PedWeapons::ScriptGiveWeapon): the player chooses the slot (his
        // weapon switch makes the change), a script ped makes it current.
        const bool Valid = Mode.WeaponsLoaded && Weapon > 0 && Weapon < sa::weapon::LastWeapon && Mode.WeaponTable.Get(Weapon) &&
            Mode.WeaponTable.Get(Weapon)->slot >= 0;
        if (Ped == FSaScriptWorld::kPlayerPed && Valid)
        {
            Mode.PedWeaponSlots.ScriptGiveWeapon(Mode.WeaponTable, Weapon, static_cast<std::uint32_t>(Ammo),
                Mode.PedWeaponOwner(Weapon), true, false);
        }
        else if (FScriptEntities::FPed* Found = Valid ? Entities.Peds.Find(Ped) : nullptr)
        {
            Found->Weapons.ScriptGiveWeapon(Mode.WeaponTable, Weapon, static_cast<std::uint32_t>(Ammo),
                ScriptPedWeaponOwner(*Found, Weapon), false, Found->Car != -1);
        }
        Weapons.FindOrAdd(Ped).Add(Weapon);
    }
    // CWeapon's owner for a script ped: CPed::GetWeaponSkill (0x5E3B60) of a ped that is no
    // player is 3 for a cop's pistol, else m_nWeaponSkill, for the types 22..32 only.
    static std::int32_t ScriptPedWeaponSkill(const FScriptEntities::FPed& Ped, std::int32_t Type)
    {
        if (Type > 0x15 && Type < 0x21)
        {
            return Type == 0x16 && Ped.PedType == 6 ? 3 : Ped.WeaponSkill;
        }
        return 1;
    }
    static sa::WeaponOwner ScriptPedWeaponOwner(const FScriptEntities::FPed& Ped, std::int32_t Type)
    {
        sa::WeaponOwner Owner;
        Owner.present = true;
        Owner.skill = ScriptPedWeaponSkill(Ped, Type);
        Owner.pedType = Ped.PedType;
        Owner.inVehicle = Ped.Car != -1;
        return Owner;
    }
    // HAS_CHAR_GOT_WEAPON: a slot of the ped holds that type (CPed::m_aWeapons).
    bool HasGotWeapon(std::int32_t Ped, int Weapon) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed && Mode.WeaponsLoaded)
        {
            for (const sa::Weapon& Slot : Mode.PedWeaponSlots.slots)
            {
                if (Slot.type == Weapon)
                {
                    return true;
                }
            }
            return false;
        }
        const TSet<int>* Owned = Weapons.Find(Ped);
        return Owned && Owned->Contains(Weapon);
    }
    void RemoveWeapon(std::int32_t Ped, int Weapon) override
    {
        if (TSet<int>* Owned = Weapons.Find(Ped))
        {
            Owned->Remove(Weapon);
        }
        if (FScriptEntities::FPed* Found = Mode.WeaponsLoaded ? Entities.Peds.Find(Ped) : nullptr)
        {
            Found->Weapons.ClearWeapon(Mode.WeaponTable, Weapon); // CPed::ClearWeapon
        }
    }
    void RemoveAllWeapons(std::int32_t Ped) override
    {
        Weapons.Remove(Ped);
        if (FScriptEntities::FPed* Found = Mode.WeaponsLoaded ? Entities.Peds.Find(Ped) : nullptr)
        {
            Found->Weapons.ClearWeapons(Mode.WeaponTable); // CPed::ClearWeapons
        }
    }
    // The case 0x47D4A8 (sa::PedWeapons::ScriptSetCurrentWeapon).
    void SetCurrentWeapon(std::int32_t Ped, int Weapon) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            if (Mode.WeaponsLoaded)
            {
                Mode.PedWeaponSlots.ScriptSetCurrentWeapon(Mode.WeaponTable, Weapon, true);
            }
            return;
        }
        CurrentWeapons.Add(Ped, Weapon);
        if (FScriptEntities::FPed* Found = Mode.WeaponsLoaded ? Entities.Peds.Find(Ped) : nullptr)
        {
            Found->Weapons.ScriptSetCurrentWeapon(Mode.WeaponTable, Weapon, false);
        }
    }
    // IS_CURRENT_CHAR_WEAPON: the player's active slot; a script ped's last SET_CURRENT_CHAR_WEAPON
    // (unarmed until then).
    int GetCurrentWeapon(std::int32_t Ped) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return Mode.PedWeaponSlots.Active().type;
        }
        const int* Weapon = CurrentWeapons.Find(Ped);
        return Weapon ? *Weapon : 0;
    }
    bool IsWeaponTypeMelee(int Type) override
    {
        const sa::WeaponInfo* Info = Mode.WeaponsLoaded ? Mode.WeaponTable.Get(Type) : nullptr;
        return Info && Info->fire == sa::WeaponFire::Melee;
    }

private:
    sa::Vector3 Position(std::int32_t Ped) const
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            // CRunningScript::LocateCharCommand (0x486D80) and the other ped commands: a ped in a
            // vehicle (m_nPedFlags & 0x100 with m_pVehicle) stands where the vehicle is.
            return Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->Physics().matrix.position
                                                         : Mode.PedPhysics.matrix.position;
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        if (!Found)
        {
            return {};
        }
        if (const FScriptEntities::FCar* Car = Entities.Cars.Find(Found->Car))
        {
            return Car->Position;
        }
        return Found->Position;
    }
    // The script car the player sits in, -1 on foot or in a car no script made.
    std::int32_t PlayerCar() const
    {
        if (!Mode.PlayerInVehicle || !Mode.Vehicle)
        {
            return -1;
        }
        for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities.Cars)
        {
            if (Pair.Value.Actor == Mode.Vehicle.Get())
            {
                return Pair.Key;
            }
        }
        return -1;
    }
    bool InAnyCar(std::int32_t Ped) const
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            return Mode.PlayerInVehicle;
        }
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        return Found && Found->Car != -1;
    }
    int FreeSeat(std::int32_t Car) const
    {
        for (int Seat = 0;; ++Seat)
        {
            bool Used = false;
            for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
            {
                Used = Used || (Pair.Value.Car == Car && Pair.Value.Seat == Seat);
            }
            if (!Used)
            {
                return Seat;
            }
        }
    }
    std::int32_t InCar(std::int32_t Car, int PedType, int Model, int Seat)
    {
        FScriptEntities::FPed Ped;
        Ped.PedType = PedType;
        Ped.Model = Model;
        Ped.Car = Car;
        Ped.Seat = Seat;
        if (const FScriptEntities::FCar* Found = Entities.Cars.Find(Car))
        {
            Ped.Position = Found->Position;
            Ped.Heading = Found->Heading;
        }
        const std::int32_t Handle = Entities.AddPed(Ped);
        Host.Created(Handle);
        return Handle;
    }
    void Warp(std::int32_t Ped, std::int32_t Car, int Seat)
    {
        if (FScriptEntities::FPed* Found = Entities.Peds.Find(Ped))
        {
            Found->Car = Car;
            Found->Seat = Seat;
            Host.Placed(Ped);
        }
        else if (Ped == FSaScriptWorld::kPlayerPed)
        {
            NotPortedOnce(TEXT("WARP_CHAR_INTO_CAR for the player (the player's car seat)"));
        }
    }
    void NotPortedOnce(const TCHAR* What)
    {
        if (!Logged.Contains(What))
        {
            Logged.Add(What);
            NotPorted(What);
        }
    }

    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
    FSaScriptPedHost& Host;
    TMap<std::int32_t, TSet<int>> Weapons;
    TMap<std::int32_t, int> Areas;
    TMap<std::int32_t, int> CurrentWeapons;
    TSet<FString> Logged;

public:
    FSaScriptWorld::FStoryPilot* Pilot{};
};

class FSaScriptWorld::FVehicles : public sa::scm::ScriptVehicles
{
public:
    FVehicles(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities) : Mode(InMode), Entities(InEntities) {}

    // CCarCtrl::CreateCarForScript: an automobile, bike or BMX from content/vehicles/<name>.glb
    // parked on the ground at the point (a z of -100 or less is the ground under x, y). The
    // other vehicle classes have no actor in the host yet: the car exists as a script entity
    // and the gap is logged.
    std::int32_t Create(int Model, sa::scm::Vec3 At, bool) override
    {
        FScriptEntities::FCar Car;
        Car.Model = Model;
        Car.Position = {At.x, At.y, At.z};
        Car.Pilot = sa::CarAIMission::NewAutoPilot(Mode.Timer.State().timeInMilliseconds);
        const TPair<FString, FString>* Info = Entities.VehicleModels.Find(Model);
        Car.Name = Info ? Info->Key : FString();
        Car.Type = Info ? Info->Value : FString();
        const std::int32_t Handle = (Entities.NextCar++ << 8) | 2;
        if (!Info || (Info->Value != TEXT("car") && Info->Value != TEXT("bike") && Info->Value != TEXT("bmx") &&
            Info->Value != TEXT("quad")))
        {
            NotPorted(*FString::Printf(TEXT("CREATE_CAR of model %d (%s, %s)"), Model, Info ? *Info->Key : TEXT("unknown"),
                Info ? *Info->Value : TEXT("?")));
        }
        else
        {
            Car.Actor = Mode.ScriptSpawnCar(Car.Name, Car.Position, At.z <= -100.f);
        }
        Entities.Cars.Add(Handle, Car);
        return Handle;
    }
    bool Exists(std::int32_t Car) override { return Entities.Cars.Contains(Car); }
    bool IsDead(std::int32_t Car) override
    {
        const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        return !Found || !Found->Alive;
    }
    void Delete(std::int32_t Car) override
    {
        if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car))
        {
            if (Found->Train)
            {
                return; // a train goes with DELETE_MISSION_TRAINS
            }
            StopRecording(Car);
            if (Found->Actor)
            {
                Found->Actor->Destroy();
            }
            Entities.Cars.Remove(Car);
        }
    }
    // MARK_CAR_AS_NO_LONGER_NEEDED (0x01C3): CTheScripts::CleanUpThisVehicle (0x486670).
    void MarkAsNoLongerNeeded(std::int32_t Car) override
    {
        const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        if (!Found || Found->Released || Found->Train)
        {
            return;
        }
        StopRecording(Car);
        CleanUpThisVehicle(Entities, Mode, Car);
    }
    sa::scm::Vec3 GetCoordinates(std::int32_t Car) override
    {
        const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        return Found ? sa::scm::Vec3{Found->Position.x, Found->Position.y, Found->Position.z} : sa::scm::Vec3{};
    }
    void SetCoordinates(std::int32_t Car, sa::scm::Vec3 At) override { Place(Car, &At, nullptr); }
    void SetHeading(std::int32_t Car, float Heading) override { Place(Car, nullptr, &Heading); }
    bool Locate(std::int32_t Car, sa::scm::Vec3 At, sa::scm::Vec3 Radius, bool ThreeD, bool) override
    {
        const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        return Found && InBox(Found->Position, At, Radius, ThreeD);
    }
    int GetCreatedBy(std::int32_t Car) override { return Entities.Cars.Contains(Car) ? 2 : 0; }
    // A parked car stands on its wheels; the dynamics of a script car are not run.
    bool IsOnAllWheels(std::int32_t Car) override { return Entities.Cars.Contains(Car); }
    // CUpsideDownCarCheck::UpdateTimers' question (SaBootstrapUpsideDownCars.cpp).
    std::optional<bool> IsCarUpsideDown(std::int32_t Car) override { return SaScriptCarUpsideDown(Entities, Car); }
    // CTheScripts::StuckCars' world (SaScriptStuckCars.cpp).
    sa::StuckCarServices* StuckCarWorld() override { return StuckWorld; }
    sa::StuckCarServices* StuckWorld{};
    bool IsInWater(std::int32_t) override { return false; }
    // SET_CAR_HEALTH (CVehicle::m_fHealth = (float)health) is kept for GET_CAR_HEALTH and
    // IS_CAR_HEALTH_GREATER; the other switches have no system here yet.
    void Set(std::int32_t Car, Setting What, std::int32_t Value) override
    {
        if (What == Setting::Health)
        {
            if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car))
            {
                Found->Health = static_cast<float>(Value);
            }
        }
        else if (What == Setting::StraightLineDistance)
        {
            // CAutoPilot::m_nStraightLineDistance (+0x3DD), a byte.
            if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car))
            {
                Found->Pilot.straightLineDistance = static_cast<std::uint8_t>(Value);
            }
        }
    }
    float GetHealth(std::int32_t Car) override
    {
        const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        return Found ? Found->Health : 0.f;
    }
    // CHANGE_CAR_COLOUR (case 0x47EA97): m_nPrimaryColor and m_nSecondaryColor, bytes.
    void ChangeColour(std::int32_t Car, int Colour1, int Colour2) override
    {
        if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car); Found && Found->Actor && !Found->Train)
        {
            Found->Actor->SetPaint(Colour1, Colour2);
        }
    }
    // SET_CAR_FORWARD_SPEED (case 0x48B900, sa::scriptcar::SetForwardSpeed).
    void SetForwardSpeed(std::int32_t Car, float Speed) override
    {
        if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car); Found && Found->Actor && !Found->Train)
        {
            sa::scriptcar::SetForwardSpeed(Found->Actor->Physics(), Speed);
        }
    }
    void CloseAllDoors(std::int32_t) override {}
    // TURN_CAR_TO_FACE_COORD (case 0x4844B8, sa::scriptcar::TurnToFaceCoordHeading).
    void TurnToFaceCoord(std::int32_t Car, float X, float Y) override
    {
        FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        if (!Found || !Found->Actor || Found->Train)
        {
            return;
        }
        const float Heading = sa::scriptcar::TurnToFaceCoordHeading(Found->Actor->Physics().matrix.position, X, Y);
        Found->Heading = FMath::RadiansToDegrees(Heading);
        Mode.ScriptPlaceCar(*Found->Actor, nullptr, Heading);
    }
    // FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION (case 0x48DC3F, sa::scriptcar::FreezePosition):
    // the car's physics keeps no speed (bDontApplySpeed) and no collision force; a mission
    // script's freeze also makes it wait for collision (m_bIsStaticWaitingForCollision), the
    // host's ScriptCarsWaitingForCollision, which holds its step until the ground under it is in
    // the collision world. A car frozen under the ground (INTRO1 parks the Ballas car 50 m down)
    // waits there.
    void FreezePositionAndDontLoadCollision(std::int32_t Car, bool On, bool MissionScript) override
    {
        FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        if (!Found || !Found->Actor || Found->Train)
        {
            return;
        }
        if (sa::scriptcar::FreezePosition(Found->Actor->Physics(), On, MissionScript))
        {
            Mode.ScriptCarsWaitingForCollision.Add(Found->Actor);
        }
    }
    // CVehicleRecording through sa::VehicleRecordingScript: the commands' cases call
    // StartPlaybackRecordedCar with the AI and loop arguments of each (0x05EB: neither).
    void StartPlayback(std::int32_t Car, int Recording) override
    {
        Recordings().StartPlayback(Car, Recording);
        const TUniquePtr<sa::VehicleRecordingCar>* Recorded = Entities.RecordingCars.Find(Car);
        const bool Started = Recorded && (*Recorded)->recordingId >= 0;
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: START_PLAYBACK_RECORDED_CAR %d on car %d%s."), Recording, Car,
            Started ? TEXT("") : TEXT(" did not start (no drawn car, not loaded or no free playback)"));
    }
    void StopPlayback(std::int32_t Car) override { Recordings().StopPlayback(Car); }
    bool IsPlaybackGoingOn(std::int32_t Car) override { return Recordings().IsPlaybackGoingOn(Car); }
    void SetPlaybackSpeed(std::int32_t Car, float Speed) override { Recordings().SetPlaybackSpeed(Car, Speed); }
    // CREATE_MISSION_TRAIN (case 0x497F85): CTrain::CreateMissionTrain(position, direction != 0,
    // type, &train, nullptr, -1, -1, true); the engine is the handle.
    std::int32_t CreateMissionTrain(int Type, sa::scm::Vec3 At, bool Direction) override
    {
        if (!Mode.Trains)
        {
            NotPorted(*FString::Printf(TEXT("CREATE_MISSION_TRAIN type %d without the train tracks (CTrain)"), Type));
            return -1;
        }
        sa::TrainWorld World = Mode.TrainWorld();
        sa::Train* Engine = nullptr;
        Mode.Trains->Core.CreateMissionTrain({At.x, At.y, At.z}, Direction, static_cast<std::uint32_t>(Type), &Engine, nullptr, -1,
            -1, true, World);
        if (!Engine)
        {
            return -1;
        }
        FScriptEntities::FCar Car;
        Car.Model = Engine->modelId;
        Car.Train = Engine;
        Car.Position = Engine->matrix.position;
        for (const FSaTrainCar& Entry : Mode.Trains->Cars)
        {
            Car.Actor = Entry.Train == Engine ? Entry.Actor.Get() : Car.Actor;
        }
        const std::int32_t Handle = (Entities.NextCar++ << 8) | 2;
        Entities.Cars.Add(Handle, Car);
        UE_LOG(LogSaScriptWorld, Display,
            TEXT("Scripts: CREATE_MISSION_TRAIN type %d -> car %d at %.2f %.2f %.2f (track %d, %d carriages)."), Type, Handle,
            Engine->matrix.position.x, Engine->matrix.position.y, Engine->matrix.position.z, static_cast<int32>(Engine->trackId),
            static_cast<int32>(sa::Trains::FindNumCarriagesPulled(*Engine)) + 1);
        return Handle;
    }
    // DELETE_MISSION_TRAINS (CTrain::RemoveMissionTrains).
    void DeleteMissionTrains() override
    {
        if (!Mode.Trains)
        {
            return;
        }
        sa::TrainWorld World = Mode.TrainWorld();
        Mode.Trains->Core.RemoveMissionTrains(World);
        for (auto It = Entities.Cars.CreateIterator(); It; ++It)
        {
            if (It.Value().Train)
            {
                It.RemoveCurrent();
            }
        }
    }
    // SET_TRAIN_SPEED / SET_TRAIN_CRUISE_SPEED (cases 0x498025, 0x49805A).
    void SetTrainSpeed(std::int32_t Train, float Speed) override
    {
        if (const FScriptEntities::FCar* Found = Entities.Cars.Find(Train); Found && Found->Train)
        {
            sa::Trains::SetTrainSpeed(*Found->Train, Speed);
        }
    }
    void SetTrainCruiseSpeed(std::int32_t Train, float Speed) override
    {
        if (const FScriptEntities::FCar* Found = Entities.Cars.Find(Train); Found && Found->Train)
        {
            sa::Trains::SetTrainCruiseSpeed(*Found->Train, Speed);
        }
    }

    // The script world's CVehicleRecording view: a script car's recording state lives with the
    // car (Entities.RecordingCars); a car without an actor has none.
    sa::VehicleRecordingScript Recordings()
    {
        return sa::VehicleRecordingScript(*Mode.CarRecordings, [this](std::int32_t Handle) -> sa::VehicleRecordingCar* {
            FScriptEntities::FCar* Car = Entities.Cars.Find(Handle);
            if (!Car || !Car->Actor || Car->Train)
            {
                return nullptr;
            }
            TUniquePtr<sa::VehicleRecordingCar>& Recorded = Entities.RecordingCars.FindOrAdd(Handle);
            if (!Recorded)
            {
                Recorded = MakeUnique<sa::VehicleRecordingCar>();
                Recorded->physics = &Car->Actor->Physics();
                // CVehicle::m_nVehicleType: 9 a bike, 10 a BMX, 0 an automobile.
                Recorded->vehicleType = Car->Type == TEXT("bike") ? 9 : Car->Type == TEXT("bmx") ? 10 : 0;
            }
            return Recorded.Get();
        });
    }
    void StopRecording(std::int32_t Car)
    {
        if (TUniquePtr<sa::VehicleRecordingCar>* Recorded = Entities.RecordingCars.Find(Car))
        {
            if ((*Recorded)->recordingId >= 0)
            {
                Mode.CarRecordings->StopPlaybackRecordedCar(Recorded->Get());
            }
            Entities.RecordingCars.Remove(Car);
        }
    }

private:
    void Place(std::int32_t Car, const sa::scm::Vec3* At, const float* Heading)
    {
        FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
        if (!Found || Found->Train)
        {
            return;
        }
        if (At)
        {
            Found->Position = {At->x, At->y, At->z};
        }
        if (Heading)
        {
            Found->Heading = *Heading;
        }
        if (Found->Actor)
        {
            if (At)
            {
                Mode.ScriptSetCarCoordinates(*Found->Actor, {At->x, At->y, At->z});
                Found->Position = Found->Actor->Physics().matrix.position;
            }
            else
            {
                Mode.ScriptPlaceCar(*Found->Actor, nullptr, FMath::DegreesToRadians(Found->Heading));
            }
        }
    }

    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
};

// Ped tasks: each command's task goes to the script ped (FSaScriptPedHost, sa::ScriptPedTask)
// or, with a ped handle of -1, to the open sequence. The tasks the host does not carry out
// (driving, combat, chats) are given as NotCarriedOut: their record ends after one step.
class FSaScriptWorld::FTasks : public sa::scm::ScriptTasks
{
public:
    FTasks(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities, FSaScriptPedHost& InHost)
        : Mode(InMode), Entities(InEntities), Host(InHost)
    {
    }

    void ToggleDuck(std::int32_t Ped, bool) override { Unported(Ped, 0x04EB); }
    // TASK_USE_MOBILE_PHONE (0x46DA35): the player's CTaskComplexUseMobilePhone (SaBootstrapPhone.cpp);
    // a script ped's is not carried out.
    void UseMobilePhone(std::int32_t Ped, bool Start) override
    {
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            Mode.PlayerUseMobilePhone(Start);
            return;
        }
        Unported(Ped, 0x0729);
    }
    void StandStill(std::int32_t Ped, int Milliseconds) override
    {
        sa::ScriptPedTask Task = Make(0x05BA, sa::ScriptTaskKind::StandStill);
        Task.milliseconds = Milliseconds < 0 ? -1 : Milliseconds;
        Host.Give(Ped, Task);
    }
    void EnterCarAsPassenger(std::int32_t Ped, std::int32_t Car, int Milliseconds, int Seat) override
    {
        sa::ScriptPedTask Task = Make(0x05CA, sa::ScriptTaskKind::EnterCarAsPassenger);
        Task.target = Car;
        Task.seat = Seat;
        Task.milliseconds = Milliseconds < 0 ? -1 : Milliseconds;
        Host.Give(Ped, Task);
    }
    void EnterCarAsDriver(std::int32_t Ped, std::int32_t Car, int Milliseconds) override
    {
        sa::ScriptPedTask Task = Make(0x05CB, sa::ScriptTaskKind::EnterCarAsDriver);
        Task.target = Car;
        Task.milliseconds = Milliseconds < 0 ? -1 : Milliseconds;
        Host.Give(Ped, Task);
    }
    void LeaveCar(std::int32_t Ped, std::int32_t Car) override
    {
        sa::ScriptPedTask Task = Make(0x05CD, sa::ScriptTaskKind::LeaveCar);
        Task.target = Car;
        Host.Give(Ped, Task);
    }
    void LeaveCarImmediately(std::int32_t Ped, std::int32_t Car) override
    {
        sa::ScriptPedTask Task = Make(0x0622, sa::ScriptTaskKind::LeaveCarImmediately);
        Task.target = Car;
        Host.Give(Ped, Task);
    }
    void LeaveAnyCar(std::int32_t Ped) override { Host.Give(Ped, Make(0x0633, sa::ScriptTaskKind::LeaveCar)); }
    // TASK_CAR_DRIVE_TO_COORD (0x490649): CTaskComplexDriveToPoint(car, point, speed, mode, model,
    // -1.0f, style); z <= -100 is the ground under x, y. The car to create when the ped has none
    // (model) is not ported.
    void CarDriveToCoord(std::int32_t Ped, std::int32_t Car, sa::scm::Vec3 At, float Speed, int DriveMode, int, int Style) override
    {
        sa::ScriptPedTask Task = Make(0x05D1, sa::ScriptTaskKind::CarDriveToCoord);
        Task.target = Car;
        Task.point = {At.x, At.y, At.z <= -100.f ? Mode.Collision.FindGroundZForCoord(At.x, At.y) : At.z};
        Task.speed = Speed;
        Task.mode = DriveMode;
        Task.drivingStyle = Style;
        Host.Give(Ped, Task);
    }
    void CarDriveWander(std::int32_t Ped, std::int32_t, float, int) override { Unported(Ped, 0x05D2); }
    // TASK_CAR_MISSION (0x498101): CTaskComplexCarDriveMission(car, target car, mission, style, speed).
    void CarMission(std::int32_t Ped, std::int32_t Car, std::int32_t Target, int Mission, float Speed, int Style) override
    {
        sa::ScriptPedTask Task = Make(0x06E1, sa::ScriptTaskKind::CarMission);
        Task.target = Car;
        Task.secondTarget = Target;
        Task.carMission = Mission;
        Task.speed = Speed;
        Task.drivingStyle = Style;
        Host.Give(Ped, Task);
    }
    void GoStraightToCoord(std::int32_t Ped, sa::scm::Vec3 At, int MoveState, int Milliseconds) override
    {
        Host.Give(Ped, sa::GoStraightToCoordTask({At.x, At.y, At.z}, MoveState, Milliseconds));
    }
    // TASK_GO_TO_COORD_ANY_MEANS: on foot to the point (taking a car on the way is not ported).
    void GoToCoordAnyMeans(std::int32_t Ped, sa::scm::Vec3 At, int MoveState, std::int32_t) override
    {
        sa::ScriptPedTask Task = Make(0x0603, sa::ScriptTaskKind::GoToPoint);
        Task.point = {At.x, At.y, At.z};
        Task.moveState = MoveState;
        Task.radius = 0.5f;
        Host.Give(Ped, Task);
    }
    // FLUSH_ROUTE / EXTEND_ROUTE: CPointRoute (8 points) that TASK_FOLLOW_POINT_ROUTE copies.
    void FlushRoute() override { Route.clear(); }
    void ExtendRoute(sa::scm::Vec3 Point) override
    {
        if (Route.size() < 8)
        {
            Route.push_back({Point.x, Point.y, Point.z});
        }
    }
    void FollowPointRoute(std::int32_t Ped, int MoveState, int) override
    {
        sa::ScriptPedTask Task = Make(0x05D8, sa::ScriptTaskKind::FollowRoute);
        Task.moveState = MoveState;
        Task.route = Route;
        Task.radius = 0.5f;
        Host.Give(Ped, Task);
    }
    void KillCharOnFoot(std::int32_t Ped, std::int32_t) override { Unported(Ped, 0x05E2); }
    void KillCharOnFootWhileDucking(std::int32_t Ped, std::int32_t, int, int, int) override { Unported(Ped, 0x0634); }
    void TurnCharToFaceChar(std::int32_t Ped, std::int32_t Other) override
    {
        sa::ScriptPedTask Task = Make(0x0639, sa::ScriptTaskKind::TurnToFaceChar);
        Task.target = Other;
        Host.Give(Ped, Task);
    }
    void ShootAtCoord(std::int32_t Ped, sa::scm::Vec3, int) override { Unported(Ped, 0x0668); }
    void DiveAndGetUp(std::int32_t Ped, float, float, int) override { Unported(Ped, 0x0673); }
    void DriveBy(std::int32_t Ped, std::int32_t TargetPed, std::int32_t TargetCar, sa::scm::Vec3 At, float Radius,
        int Style, bool RightSide, int FireRate) override
    {
        // TASK_DRIVE_BY (0x46D3B0): CTaskSimpleGangDriveBy(the car, else the ped, &point, radius,
        // fire rate, style, right side) with m_bFromScriptCommand, unless the ped's task is a gang
        // drive-by at that target already. The player's runs (SaBootstrapDriveBy.cpp); a script
        // ped's is its scripted task (FSaScriptPedHost::RunTask), which the host does not carry
        // out yet (docs/notes/car-ai-missions.ru.md).
        if (Ped != FSaScriptWorld::kPlayerPed)
        {
            const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
            const sa::ScriptPedTask* RunningTask = Found ? Found->Tasks.Current() : nullptr;
            if (RunningTask && RunningTask->kind == sa::ScriptTaskKind::DriveBy && RunningTask->target == TargetPed &&
                RunningTask->secondTarget == TargetCar)
            {
                return;
            }
            sa::ScriptPedTask Task = Make(0x0713, sa::ScriptTaskKind::DriveBy);
            Task.target = TargetPed;
            Task.secondTarget = TargetCar;
            Task.point = {At.x, At.y, At.z};
            Task.radius = Radius;
            Task.driveByStyle = Style;
            Task.rightSideOnly = RightSide;
            Task.fireRate = FireRate;
            Host.Give(Ped, Task);
            return;
        }
        const std::int32_t Target = TargetCar >= 0 ? TargetCar : TargetPed >= 0 ? TargetPed : -1;
        if (Mode.PlayerGangDriveBy && Mode.PlayerGangDriveBy->target == Target)
        {
            return;
        }
        static TSaPerRun<bool> bTargetLogged;
        if (Target >= 0 && !bTargetLogged)
        {
            bTargetLogged = true;
            UE_LOG(LogSaScriptWorld, Warning, TEXT("Script: TASK_DRIVE_BY's target entity for the player is not ported (the player aims with the camera)."));
        }
        const sa::Vector3 Point{At.x, At.y, At.z};
        sa::GangDriveByTask Task = sa::MakeGangDriveBy(Target, &Point, Radius, static_cast<std::int8_t>(FireRate),
            static_cast<sa::DriveByStyle>(static_cast<std::int8_t>(Style)), RightSide);
        Task.fromScriptCommand = true;
        Mode.StartPlayerGangDriveBy(Task, TEXT("TASK_DRIVE_BY"));
    }
    void PlayAnim(std::int32_t Ped, std::string_view Anim, std::string_view Block, float Delta, bool Loop, bool LockX,
        bool LockY, bool LockFinal, int Milliseconds, bool NonInterruptable) override
    {
        sa::ScriptPedTask Task = Make(NonInterruptable ? 0x0812 : 0x0605, sa::ScriptTaskKind::PlayAnim);
        Task.anim = std::string(Anim);
        Task.block = std::string(Block);
        Task.blendDelta = Delta;
        Task.loop = Loop;
        Task.lockX = LockX;
        Task.lockY = LockY;
        Task.lockFinal = LockFinal;
        Task.milliseconds = Milliseconds > 0 ? Milliseconds : -1;
        Host.Give(Ped, Task);
    }
    // TASK_PICK_UP_OBJECT (CRunningScript::ScriptTaskPickUpObject 0x156B440): the player's
    // CTaskSimplePickUpEntity plays its clip (SaScriptPlayerTasks.cpp); the object is not held.
    void PickUpObject(std::int32_t Ped, std::int32_t Object, sa::scm::Vec3 Offset, int Bone, int, std::string_view Anim,
        std::string_view Block, int Time) override
    {
        sa::ScriptPedTask Task = Make(0x070A, sa::ScriptTaskKind::PickUpObject);
        Task.target = Object;
        Task.point = {Offset.x, Offset.y, Offset.z};
        Task.mode = Bone;
        Task.anim = std::string(Anim);
        Task.block = std::string(Block);
        Task.blendDelta = 4.0f;
        Task.milliseconds = Time;
        if (Ped != -1 && Ped != FSaScriptWorld::kPlayerPed)
        {
            Unported(Ped, 0x070A);
            return;
        }
        Host.Give(Ped, Task);
    }
    // OPEN_SEQUENCE_TASK: a slot of CTaskSequences behind a unique handle
    // (CTheScripts::GetNewUniqueScriptThingIndex: a use count in the high 16 bits).
    std::int32_t OpenSequence(std::int32_t, bool) override
    {
        const std::int32_t Slot = Host.Sequences.Open();
        return Slot < 0 ? -1 : (++NextSequence << 16) | Slot;
    }
    void CloseSequence(std::int32_t Sequence) override { Host.Sequences.Close(Sequence & 0xFFFF); }
    void ClearSequence(std::int32_t Sequence) override { Host.Sequences.Clear(Sequence & 0xFFFF); }
    void SetSequenceToRepeat(std::int32_t Sequence, bool Repeat) override { Host.Sequences.SetRepeat(Sequence & 0xFFFF, Repeat); }
    void PerformSequence(std::int32_t Ped, std::int32_t Sequence) override
    {
        const sa::ScriptTaskSequences::Sequence* Found = Host.Sequences.Find(Sequence & 0xFFFF);
        if (Found && Ped == FSaScriptWorld::kPlayerPed)
        {
            Host.ClearTasks(Ped);
            Host.PlayerPerformSequence(*Found); // SaScriptPlayerTasks.cpp
            return;
        }
        FScriptEntities::FPed* Target = Entities.Peds.Find(Ped);
        if (!Found || !Target)
        {
            return;
        }
        Host.ClearTasks(Ped);
        Target->Tasks.GiveSequence(*Found, Mode.Timer.State().timeInMilliseconds);
        Target->TaskStarted = false;
        Host.RecordGiven(Ped, 0x0618); // CTaskComplexUseSequence
    }
    int GetScriptTaskStatus(std::int32_t Ped, int Command) override
    {
        // CPedScriptedTaskRecord::GetStatus(ped, command) (0x608710) over the records
        // (SaScriptTaskRecords.cpp); 7 without one.
        return Host.TaskStatus(Ped, Command);
    }
    int GetSequenceProgress(std::int32_t Ped) override
    {
        const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
        return Found ? Found->Tasks.SequenceProgress() : -1;
    }
    void WanderStandard(std::int32_t Ped) override { Host.Give(Ped, Make(0x05DE, sa::ScriptTaskKind::Wander)); }
    void ChatWithChar(std::int32_t Ped, std::int32_t, bool, int) override { Unported(Ped, 0x0677); }
    void GotoCharOffset(std::int32_t Ped, std::int32_t Target, int Milliseconds, float Radius, float Angle) override
    {
        sa::ScriptPedTask Task = Make(0x06A8, sa::ScriptTaskKind::GotoCharOffset);
        Task.target = Target;
        Task.milliseconds = Milliseconds < 0 ? -1 : Milliseconds;
        Task.radius = Radius;
        Task.angle = Angle;
        Host.Give(Ped, Task);
    }
    void WarpCharIntoCarAsDriver(std::int32_t Ped, std::int32_t Car) override
    {
        sa::ScriptPedTask Task = Make(0x072A, sa::ScriptTaskKind::WarpIntoCarAsDriver);
        Task.target = Car;
        Host.Give(Ped, Task);
    }

private:
    static sa::ScriptPedTask Make(std::int32_t Command, sa::ScriptTaskKind Kind)
    {
        sa::ScriptPedTask Task;
        Task.command = Command;
        Task.kind = Kind;
        return Task;
    }
    void Unported(std::int32_t Ped, std::int32_t Command) { Host.Give(Ped, Make(Command, sa::ScriptTaskKind::NotCarriedOut)); }

    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
    FSaScriptPedHost& Host;
    std::vector<sa::Vector3> Route;
    std::int32_t NextSequence{};
};

class FSaScriptWorld::FCamera : public sa::scm::ScriptCamera
{
public:
    FCamera(ASaBootstrapGameMode& InMode) : Fader(InMode.PlayerDeath().Fader), Mode(InMode) {}

    // DO_FADE: TheCamera.Fade(seconds, direction); direction 1 is FADE_OUT (eFadeFlag), the
    // fade alpha going down to the picture, 0 is FADE_IN, up to the fade colour.
    void Fade(float Seconds, int Direction) override
    {
        Fader.Start(Seconds, Direction == 0);
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: DO_FADE %.2f s %s."), Seconds,
            Direction == 0 ? TEXT("to the fade colour") : TEXT("to the picture"));
    }
    bool GetFading() override { return Fader.fading; }
    void SetFadingColour(int, int, int) override {}
    void SwitchWidescreen(bool On) override { WideScreen = On; }
    // 0x0373 SET_CAMERA_BEHIND_PLAYER (0x483320): CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString.
    void SetCameraBehindPlayer() override { Mode.CameraSetBehindPlayer(TEXT("SET_CAMERA_BEHIND_PLAYER")); }
    // SET_FIXED_CAMERA_POSITION (CCamera::SetCamPositionForFixedMode): the position; the
    // rotation arguments are not used by the executable either.
    void SetFixedPosition(sa::scm::Vec3 Position, sa::scm::Vec3) override
    {
        Fixed = {Position.x, Position.y, Position.z};
        HasFixed = true;
    }
    // POINT_CAMERA_AT_POINT (TakeControlNoEntity): the fixed camera looks at the point.
    void PointAtPoint(sa::scm::Vec3 Position, int) override
    {
        LookAt = {Position.x, Position.y, Position.z};
        HasLookAt = true;
    }
    void Restore() override { Reset(); }
    // 0x02EB RESTORE_CAMERA_JUMPCUT (0x4807A3): CCamera::RestoreWithJumpCut.
    void RestoreJumpCut() override
    {
        Reset();
        Mode.CameraRestoreWithJumpCut(TEXT("RESTORE_CAMERA_JUMPCUT"));
    }
    void SetNearClip(float) override {}
    // CCamera::VectorMoveLinear / VectorTrackLinear: the position or the look-at point moves
    // from the first to the second point over ms (with the sine ease 0x50D350 / 0x50D430).
    void VectorMove(sa::scm::Vec3 From, sa::scm::Vec3 To, int Milliseconds, bool Ease) override
    {
        Move = {{From.x, From.y, From.z}, {To.x, To.y, To.z}, Mode.Timer.State().timeInMilliseconds,
            static_cast<std::uint32_t>(FMath::Max(Milliseconds, 0)), Ease, true};
    }
    void VectorTrack(sa::scm::Vec3 From, sa::scm::Vec3 To, int Milliseconds, bool Ease) override
    {
        Track = {{From.x, From.y, From.z}, {To.x, To.y, To.z}, Mode.Timer.State().timeInMilliseconds,
            static_cast<std::uint32_t>(FMath::Max(Milliseconds, 0)), Ease, true};
    }
    void ResetNewScriptables() override
    {
        Move.Active = false;
        Track.Active = false;
    }
    void PersistTrack(bool) override {}
    void PersistPos(bool) override {}

    bool View(FVector& Location, FRotator& Rotation, float& Fov) const
    {
        const std::uint32_t Now = Mode.Timer.State().timeInMilliseconds;
        sa::Vector3 Position = Fixed;
        sa::Vector3 Target = LookAt;
        bool HasPosition = HasFixed, HasTarget = HasLookAt;
        if (Move.Active)
        {
            Position = Move.At(Now);
            HasPosition = true;
        }
        if (Track.Active)
        {
            Target = Track.At(Now);
            HasTarget = true;
        }
        if (!HasPosition || !HasTarget)
        {
            return false;
        }
        Location = ToUnreal(Mode.GtaOrigin, Position);
        const FVector Direction = ToUnreal(Mode.GtaOrigin, Target) - Location;
        Rotation = Direction.IsNearlyZero() ? FRotator::ZeroRotator : Direction.Rotation();
        Fov = 70.f;
        return true;
    }

    // TheCamera's fade: the game mode's (CGameLogic fades it too) and processed on its step.
    sa::CameraFade& Fader;
    bool WideScreen{};

private:
    struct FLinear
    {
        sa::Vector3 From{}, To{};
        std::uint32_t Start{}, Duration{};
        bool Ease{}, Active{};
        sa::Vector3 At(std::uint32_t Now) const
        {
            float Ratio = Duration == 0 ? 1.f : FMath::Clamp(static_cast<float>(Now - Start) / static_cast<float>(Duration), 0.f, 1.f);
            if (Ease)
            {
                Ratio = (std::sin(FMath::DegreesToRadians(270.f - Ratio * 180.f)) + 1.f) * 0.5f;
            }
            return {From.x + (To.x - From.x) * Ratio, From.y + (To.y - From.y) * Ratio, From.z + (To.z - From.z) * Ratio};
        }
    };
    void Reset()
    {
        HasFixed = HasLookAt = false;
        Move.Active = Track.Active = false;
    }

    ASaBootstrapGameMode& Mode;
    sa::Vector3 Fixed{}, LookAt{};
    bool HasFixed{}, HasLookAt{};
    FLinear Move, Track;
};

class FSaScriptWorld::FText : public sa::scm::ScriptText
{
public:
    explicit FText(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    // CText::LoadMissionText.
    void LoadMissionText(std::string_view Table) override
    {
        FString Error;
        if (Mode.Interface && !Mode.Interface->LoadMissionText(std::string(Table).c_str(), Error))
        {
            UE_LOG(LogSaScriptWorld, Error, TEXT("Scripts: mission text %hs: %s"), std::string(Table).c_str(), *Error);
        }
    }
    // PRINT_NOW / PRINT (CMessages::AddMessageJump / AddMessage): the brief message the HUD
    // shows; the list keeps only the message at its front, so PRINT jumps the queue as well.
    void Print(std::string_view Key, int Milliseconds, int Flag, bool, bool AddToPreviousBriefs) override
    {
        const std::uint8_t* String = Get(Key);
        if (String)
        {
            Messages.AddMessageJump(String, static_cast<std::uint32_t>(FMath::Max(Milliseconds, 0)),
                static_cast<std::uint16_t>(Flag), Mode.Timer.State().timeInMilliseconds);
            // CMessages::AddMessageJump (0x69F291) adds the brief to the history at once; a
            // queued PRINT is added when it reaches the front (0x69F1D0, Process 0x69EFAB), which
            // here is at once as well, since the list keeps only its front message.
            if (AddToPreviousBriefs && Mode.Interface)
            {
                Mode.Interface->Briefs.Add(String);
            }
        }
    }
    void ClearPrints() override { Messages.ClearMessages(); }
    // PRINT_BIG, PRINT_WITH_NUMBER_BIG, CLEAR_THIS_PRINT_BIG_NOW: the executable's cases pass the
    // script's style minus one (0x4680AE, 0x47DA4F, 0x47B89C); out-of-range styles are ignored.
    void PrintBig(std::string_view Key, int Milliseconds, int Style) override
    {
        const std::uint16_t Index = static_cast<std::uint16_t>(Style - 1);
        if (const std::uint8_t* String = Get(Key))
        {
            Mode.Missions().ScriptBig.AddBigMessage(String, static_cast<std::uint32_t>(Milliseconds), Index,
                Mode.Timer.State().timeInMilliseconds);
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: PRINT_BIG %hs, %d ms, style %d."), std::string(Key).c_str(),
                Milliseconds, Style);
        }
    }
    void PrintWithNumberBig(std::string_view Key, std::int32_t Number, int Milliseconds, int Style) override
    {
        const std::uint16_t Index = static_cast<std::uint16_t>(Style - 1);
        if (const std::uint8_t* String = Get(Key))
        {
            Mode.Missions().ScriptBig.AddBigMessageWithNumber(String, static_cast<std::uint32_t>(Milliseconds), Index,
                {Number, -1, -1, -1, -1, -1}, Mode.Timer.State().timeInMilliseconds);
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: PRINT_WITH_NUMBER_BIG %hs %d, %d ms, style %d."),
                std::string(Key).c_str(), Number, Milliseconds, Style);
        }
    }
    void ClearThisPrintBigNow(int Style) override
    {
        const std::uint16_t Index = static_cast<std::uint16_t>(Style - 1);
        sa::ui::BigMessages& Big = Mode.Missions().ScriptBig;
        if (const sa::ui::GxtChar* Front = Big.Current(Index))
        {
            const std::vector<sa::ui::GxtChar> Copy(Front, Front + std::char_traits<char>::length(reinterpret_cast<const char*>(Front)) + 1);
            Big.ClearThisBigPrint(Copy.data(), Mode.Timer.State().timeInMilliseconds);
        }
        if (Mode.Interface && Index < Mode.Interface->BigHud.text.size())
        {
            Mode.Interface->BigHud.inUse[Index] = 0.0f;
            Mode.Interface->BigHud.text[Index][0] = 0;
        }
    }
    // CLEAR_THIS_BIG_PRINT (case 0x4853AC): CMessages::ClearThisBigPrint of the label's text.
    void ClearThisBigPrint(std::string_view Key) override
    {
        if (const std::uint8_t* String = Get(Key))
        {
            Mode.Missions().ScriptBig.ClearThisBigPrint(reinterpret_cast<const sa::ui::GxtChar*>(String),
                Mode.Timer.State().timeInMilliseconds);
        }
    }
    void ClearThisPrint(std::string_view Key) override
    {
        const std::uint8_t* String = Get(Key);
        const std::vector<std::uint8_t>& Current = Messages.Current();
        if (String && !Current.empty() && std::memcmp(Current.data(), String, Current.size()) == 0)
        {
            Messages.ClearMessages();
        }
    }

    void PrintHelp(std::string_view Key) override { Help(Key,false); }
    void PrintHelpForever(std::string_view Key) override { Help(Key,true); }
    // FLASH_HUD_OBJECT (0x48567E): the value goes to CHud::m_ItemToFlash as a word.
    void FlashHudObject(int Item) override
    {
        if (Mode.Interface)
        {
            Mode.Interface->ItemToFlash = static_cast<int16>(Item);
        }
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: FLASH_HUD_OBJECT %d."), Item);
    }
    void ClearHelp() override
    {
        Mode.PrepareHelpBox();
        if (Mode.Interface) Mode.Interface->Help.SetHelpMessage(nullptr,true,false,false,Mode.Interface->HelpBlockers);
    }
    void PrintHelpWithNumber(std::string_view Key,std::int32_t Number,bool Permanent) override
    {
        if (Mode.Interface) {
            Mode.PrepareHelpBox();
            Mode.Interface->Help.SetHelpMessageWithNumber(Get(Key),Number,false,Permanent,Mode.Interface->HelpBlockers);
        }
    }
    bool IsHelpDisplayed() override { return Mode.Interface && Mode.Interface->Help.HelpMessageDisplayed(); }
    bool IsThisHelpDisplayed(std::string_view Key) override
    {
        return Mode.Interface && Mode.Interface->Help.IsThisHelpMessageDisplayed(Get(Key));
    }
    void SetHelpBoxSize(int Width) override { if (Mode.Interface) Mode.Interface->HelpBoxWidth=float(Width); }
    void AddHelpToBriefHistory(std::string_view Key) override
    {
        if(Mode.Interface && Mode.Interface->Help.addPreviousBrief) Mode.Interface->Help.addPreviousBrief(Get(Key));
    }

    sa::BriefMessages Messages;

private:
    void Help(std::string_view Key,bool Permanent)
    {
        if (Mode.Interface) {
            Mode.PrepareHelpBox();
            Mode.Interface->Help.SetHelpMessage(Get(Key),false,Permanent,false,Mode.Interface->HelpBlockers);
        }
    }
    const std::uint8_t* Get(std::string_view Key) const
    {
        if (!Mode.Interface)
        {
            return nullptr;
        }
        return reinterpret_cast<const std::uint8_t*>(Mode.Interface->GetText(std::string(Key).c_str()));
    }

    ASaBootstrapGameMode& Mode;
};

class FSaScriptWorld::FCutscenes : public sa::scm::ScriptCutscenes
{
public:
    explicit FCutscenes(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    void Load(std::string_view Name) override { Mode.ScriptLoadCutscene(UTF8_TO_TCHAR(std::string(Name).c_str())); }
    bool HasLoaded() override { return Mode.CutscenePlayer && Mode.CutscenePlayer->HasLoaded(); }
    void Start() override
    {
        if (Mode.CutscenePlayer)
        {
            Mode.CutscenePlayer->StartCutscene();
        }
    }
    bool HasFinished() override { return !Mode.CutscenePlayer || Mode.CutscenePlayer->HasFinished(); }
    bool WasSkipped() override { return Mode.CutscenePlayer && Mode.CutscenePlayer->WasSkipped(); }
    void Clear() override { Mode.ScriptClearCutscene(); }

private:
    ASaBootstrapGameMode& Mode;
};

// Mission audio and beat tracks. The beat track is CAudioEngine's (PRELOAD_BEAT_TRACK 0x507F40,
// GET_BEAT_TRACK_STATUS 0x507170, PLAY_BEAT_TRACK 0x507180, STOP_BEAT_TRACK 0x5071A0 with wait,
// cases 0x4777E6..0x47783D). The mission audio slots are CAEScriptAudioEntity's in the core
// (sa::AudioScriptEntity, bank slots 26..29); the cases pass (uint8)(slot) - 1 (0x4851B2).
// Without the audio engine (-SaNoAudio) a slot reports loaded and finished.
class FSaScriptWorld::FAudio : public sa::scm::ScriptAudio
{
public:
    explicit FAudio(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    // 0x03CF LOAD_MISSION_AUDIO: CAudioEngine::PreloadMissionAudio (0x507290).
    void LoadMissionAudio(int Slot, int Sound) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->Script().PreloadMissionAudio(sa::MissionAudioSlotFromScript(Slot), Sound);
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: LOAD_MISSION_AUDIO %d %d."), Slot, Sound);
            return;
        }
        LogOnce(LoggedMission, *FString::Printf(TEXT("LOAD_MISSION_AUDIO %d %d without the audio engine (-SaNoAudio)"), Slot, Sound));
    }
    // 0x03D0: GetMissionAudioLoadingStatus == 1.
    bool HasMissionAudioLoaded(int Slot) override
    {
        sa::AudioEngine* Engine = Core();
        return !Engine || Engine->Script().GetMissionAudioLoadingStatus(sa::MissionAudioSlotFromScript(Slot)) == 1;
    }
    // 0x03D1: PlayLoadedMissionAudio.
    void PlayMissionAudio(int Slot) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->Script().PlayLoadedMissionAudio(sa::MissionAudioSlotFromScript(Slot));
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: PLAY_MISSION_AUDIO %d (event %d)."), Slot,
                Engine->Script().GetMissionAudioEvent(sa::MissionAudioSlotFromScript(Slot)));
        }
    }
    // 0x03D2: IsMissionAudioSampleFinished.
    bool HasMissionAudioFinished(int Slot) override
    {
        sa::AudioEngine* Engine = Core();
        return !Engine || Engine->Script().IsMissionAudioSampleFinished(sa::MissionAudioSlotFromScript(Slot));
    }
    // 0x040D: ClearMissionAudio.
    void ClearMissionAudio(int Slot) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->Script().ClearMissionAudio(sa::MissionAudioSlotFromScript(Slot));
        }
    }
    // 0x0949 ATTACH_MISSION_AUDIO_TO_CHAR: AttachMissionAudioToPhysical with the ped.
    void AttachMissionAudioToChar(int Slot, std::int32_t Ped) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->Script().AttachMissionAudioToEntity(sa::MissionAudioSlotFromScript(Slot), Ped);
        }
    }
    // 0x03D7 SET_MISSION_AUDIO_POSITION (ScriptCommandsInteriors.cpp).
    void SetMissionAudioPosition(int Slot, sa::scm::Vec3 Position) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->Script().SetMissionAudioPosition(sa::MissionAudioSlotFromScript(Slot), {Position.x, Position.y, Position.z});
        }
    }
    // 0x0394 PLAY_MISSION_PASSED_TUNE (case 0x4842AF): tune 1 or 2 is beat track 11 or 12, played
    // as the mission complete track (the radio comes back when it ends, CAudioEngine::Service).
    void PlayMissionPassedTune(int Tune) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            if (Engine->PlayMissionPassedTune(Tune))
            {
                UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: PLAY_MISSION_PASSED_TUNE %d."), Tune);
            }
            return;
        }
        LogOnce(LoggedBeat, *FString::Printf(TEXT("PLAY_MISSION_PASSED_TUNE %d without the audio engine (-SaNoAudio)"), Tune));
    }
    // 0x041E SET_RADIO_CHANNEL (case 0x489B74): CAudioEngine::RetuneRadio with the channel + 1.
    void SetRadioChannel(int Channel) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            if (Engine->SetRadioChannelFromScript(Channel))
            {
                UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: SET_RADIO_CHANNEL %d."), Channel);
            }
        }
    }
    void PreloadBeatTrack(int Track) override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->PreloadBeatTrack(static_cast<std::int16_t>(Track));
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: PRELOAD_BEAT_TRACK %d."), Track);
            return;
        }
        LogOnce(LoggedBeat, *FString::Printf(TEXT("PRELOAD_BEAT_TRACK %d without the audio engine (-SaNoAudio)"), Track));
        BeatStatus = 2;
    }
    int GetBeatTrackStatus() override
    {
        // MOVSX of CAECutsceneTrackManager::GetCutsceneTrackStatus.
        return Core() ? static_cast<int>(static_cast<std::int8_t>(Core()->GetCutsceneTrackStatus())) : BeatStatus;
    }
    void PlayBeatTrack() override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->PlayPreloadedBeatTrack(false);
            return;
        }
        BeatStatus = 3;
    }
    void StopBeatTrack() override
    {
        if (sa::AudioEngine* Engine = Core())
        {
            Engine->StopCutsceneTrack(true);
            return;
        }
        BeatStatus = 0;
    }

private:
    sa::AudioEngine* Core() const { return Mode.Audio ? &Mode.Audio->Core() : nullptr; }
    void LogOnce(bool& Logged, const TCHAR* What)
    {
        if (!Logged)
        {
            Logged = true;
            NotPorted(What);
        }
    }
    ASaBootstrapGameMode& Mode;
    int BeatStatus{};
    bool LoggedMission{}, LoggedBeat{};
};

// What CRadar::DrawEntityBlip reads of a blip's entity (CPools::GetAt, CPickups), as this
// frame draws it: cars by their drawn matrix, peds by their position (a ped in a car answers
// with the car, as m_pVehicle), the player by the drawn pose or vehicle, pickups by GetPosn.
// Script objects are not hosted: their blips are not drawn.
class FSaScriptWorld::FRadarWorld : public sa::ui::RadarWorld
{
public:
    FRadarWorld(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities) : Mode(InMode), Entities(InEntities) {}

    bool Entity(std::uint8_t Type, std::int32_t Handle, sa::ui::Vec3& Position, float& Heading) const override
    {
        // CPlaceable::GetHeading: atan2(-forward.x, forward.y).
        const auto FromMatrix = [&](const sa::Matrix& M)
        {
            Position = {M.position.x, M.position.y, M.position.z};
            Heading = std::atan2(-M.forward.x, M.forward.y);
            return true;
        };
        const auto FromCar = [&](std::int32_t Car)
        {
            const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
            if (!Found)
            {
                return false;
            }
            if (Found->Actor)
            {
                return FromMatrix(Found->Actor->DrawnMatrix(Mode.InterfaceAlpha));
            }
            Position = {Found->Position.x, Found->Position.y, Found->Position.z};
            Heading = FMath::DegreesToRadians(Found->Heading);
            return true;
        };
        switch (Type)
        {
        case sa::ui::kBlipCar:
            return FromCar(Handle);
        case sa::ui::kBlipChar:
            if (Handle == kPlayerPed)
            {
                if (Mode.Vehicle && Mode.PlayerInVehicle)
                {
                    return FromMatrix(Mode.Vehicle->DrawnMatrix(Mode.InterfaceAlpha));
                }
                Position = {Mode.DrawnPedPosition.x, Mode.DrawnPedPosition.y, Mode.DrawnPedPosition.z};
                Heading = Mode.DrawnPedHeading;
                return true;
            }
            if (const FScriptEntities::FPed* Ped = Entities.Peds.Find(Handle))
            {
                if (Ped->Car >= 0 && FromCar(Ped->Car))
                {
                    return true;
                }
                Position = {Ped->Position.x, Ped->Position.y, Ped->Position.z};
                Heading = FMath::DegreesToRadians(Ped->Heading);
                return true;
            }
            return false;
        case sa::ui::kBlipPickup:
        {
            const std::int32_t Index = Mode.PickupState ? Mode.PickupState->Pool.GetActualPickupIndex(Handle) : -1;
            if (Index < 0)
            {
                return false;
            }
            const sa::Vector3 At = Mode.PickupState->Pool.pickups[Index].Position();
            Position = {At.x, At.y, At.z};
            Heading = 0.f;
            return true;
        }
        default:
            if (!bObjectLogged)
            {
                bObjectLogged = true;
                UE_LOG(LogSaScriptWorld, Warning, TEXT("Radar: object blips are not drawn (script objects are not hosted)."));
            }
            return false;
        }
    }

    bool ZoneUnlocked(float X, float Y) const override
    {
        return !Mode.Interface || Mode.Interface->ZoneUnlocked(X, Y);
    }

private:
    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
    mutable bool bObjectLogged{};
};

const sa::ui::RadarWorld* FSaScriptWorld::RadarWorld() const
{
    return Radar.get();
}

bool FSaScriptWorld::CarBlipShape(std::int32_t Handle, std::int32_t& Model, float& BoxMaxZ) const
{
    const FScriptEntities::FCar* Car = Entities->Cars.Find(Handle);
    if (!Car || !Car->Actor)
    {
        return false;
    }
    Model = Car->Model;
    BoxMaxZ = Car->Actor->Physics().collision.boxMax.z;
    return true;
}

// The ped groups (core state in ScriptMissionSystems) and the wanted commands on the player's
// CWanted. Script peds are all created by missions (PED_MISSION). The group tasks
// (CTaskComplexBeInGroup, the follow and formation tasks) are not ported: members stand where
// they are (docs/notes/ped-groups.ru.md).
class FSaScriptWorld::FMissions : public sa::scm::ScriptMissionSystems
{
public:
    explicit FMissions(ASaBootstrapGameMode& InMode) : Mode(InMode) {}
    void SetWantedLevel(int Player, std::int32_t Level) override
    {
        if (Player == 0)
        {
            Mode.ScriptSetWantedLevel(Level, false);
        }
    }
    void SetWantedLevelNoDrop(int Player, std::int32_t Level) override
    {
        if (Player == 0)
        {
            Mode.ScriptSetWantedLevel(Level, true);
        }
    }
    void SetWantedMultiplier(float Multiplier) override
    {
        Mode.ScriptSetWantedLevel(Mode.PlayerWantedLevel(), true); // makes sure CWanted exists
        Mode.WantedState->Wanted.multiplier = Multiplier;
    }
    std::int32_t GetMaxWantedLevel() override
    {
        return Mode.WantedState ? Mode.WantedState->Limits.maximumWantedLevel : sa::WantedLimits{}.maximumWantedLevel;
    }
    // Script peds are PED_MISSION; an ambient follower (a handle below -1) is a random ped.
    bool CreatedByMission(std::int32_t Ped) override { return Ped >= -1; }
    // The group of a ped once, for following a mission in the log.
    void LogGroups()
    {
        for (int Index = 0; Index < sa::PedGroups::kGroups; ++Index)
        {
            const sa::PedGroups::Group& G = groups.groups[Index];
            const FString Now = G.active ? FString::Printf(TEXT("leader %d, followers %d %d %d %d %d %d %d"), G.members[7],
                G.members[0], G.members[1], G.members[2], G.members[3], G.members[4], G.members[5], G.members[6]) : FString();
            if (Now != Logged[Index])
            {
                Logged[Index] = Now;
                UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: group %d %s."), Index,
                    Now.IsEmpty() ? TEXT("removed") : *Now);
                if (!Now.IsEmpty() && !bLoggedTasks && G.members[0] != -1)
                {
                    bLoggedTasks = true;
                    UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: not ported: the group tasks "
                        "(CTaskComplexBeInGroup, CTaskComplexFollowLeaderInFormation, group attack): members stand."));
                }
            }
        }
    }

private:
    ASaBootstrapGameMode& Mode;
    FString Logged[sa::PedGroups::kGroups];
    bool bLoggedTasks{};
};

sa::scm::ScriptMissionSystems* FSaScriptWorld::MissionSystems() const
{
    return Missions.get();
}

FSaScriptWorld::FSaScriptWorld(ASaBootstrapGameMode& InMode) : Mode(InMode)
{
    Entities = std::make_unique<FScriptEntities>();
    PedHost = std::make_unique<FSaScriptPedHost>(Mode, *Entities);
    // vehicles.ide: id, model name, txd, type, ... in the cars section.
    FString ContentRoot;
    FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot);
    TArray<FString> Lines;
    if (FFileHelper::LoadFileToStringArray(Lines, *FPaths::Combine(ContentRoot, TEXT("maps"), TEXT("VEHICLES.IDE"))))
    {
        for (const FString& Line : Lines)
        {
            TArray<FString> Parts;
            Line.ParseIntoArray(Parts, TEXT(","));
            if (Parts.Num() >= 4 && FChar::IsDigit(Parts[0].TrimStart()[0]))
            {
                Entities->VehicleModels.Add(FCString::Atoi(*Parts[0].TrimStartAndEnd()),
                    {Parts[1].TrimStartAndEnd().ToLower(), Parts[3].TrimStartAndEnd().ToLower()});
            }
        }
    }
    // CVehicleRecording's files (content/recordings), when no test vehicle loaded them.
    if (!Mode.CarRecordings)
    {
        Mode.LoadCarRecordings(ContentRoot);
    }
    Game = std::make_unique<FGame>(Mode, *Entities, *PedHost);
    Players = std::make_unique<FPlayers>(Mode);
    Peds = std::make_unique<FPeds>(Mode, *Entities, *PedHost);
    if (FParse::Param(SaCommandLine(), TEXT("SaStoryPilot")))
    {
        Pilot = std::make_unique<FStoryPilot>(Mode);
        Peds->Pilot = Pilot.get();
        Pilot->DriveTo = [this](const sa::Vector3& At)
        {
            for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
            {
                if (Pair.Value.Actor && Pair.Value.Alive && Pair.Value.Actor == Mode.Vehicle.Get())
                {
                    sa::ScriptPedTask Task;
                    Task.command = 0x05D1;
                    Task.kind = sa::ScriptTaskKind::CarDriveToCoord;
                    Task.target = Pair.Key;
                    Task.point = At;
                    Task.speed = 16.f;  // the INTRO1 gang's BMX speed
                    Task.mode = 0;
                    Task.drivingStyle = 2;
                    PedHost->Give(FSaScriptWorld::kPlayerPed, Task);
                    return PedHost->PlayerDriveCar() == Pair.Key;
                }
            }
            return false;
        };
        Pilot->Driving = [this] { return PedHost->PlayerDriveCar() >= 0; };
    }
    Vehicles = std::make_unique<FVehicles>(Mode, *Entities);
    StuckCars = std::make_unique<FStuckCars>(*this);
    Vehicles->StuckWorld = StuckCars.get();
    Game->Recordings = [this] { return Vehicles->Recordings(); };
    Tasks = std::make_unique<FTasks>(Mode, *Entities, *PedHost);
    Camera = std::make_unique<FCamera>(Mode);
    Text = std::make_unique<FText>(Mode);
    Cutscenes = std::make_unique<FCutscenes>(Mode);
    Audio = std::make_unique<FAudio>(Mode);
    // ATTACH_MISSION_AUDIO_TO_CHAR follows the ped: CAEScriptAudioEntity::UpdateParameters reads
    // the ped's position through its handle.
    if (Mode.Audio)
    {
        Mode.Audio->Core().SetScriptEntityPositions([this](std::int32_t Handle) -> std::optional<sa::Vector3> {
            if (!Peds || !Peds->Exists(Handle))
            {
                return std::nullopt;
            }
            const sa::scm::Vec3 P = Peds->GetCoordinates(Handle);
            return sa::Vector3{P.x, P.y, P.z};
        });
    }
    Radar = std::make_unique<FRadarWorld>(Mode, *Entities);
    Missions = std::make_unique<FMissions>(Mode);

    OddJobs = std::make_unique<FSaOddJobs>(Mode, *Entities);
    Airborne = std::make_unique<FSaScriptAirborne>(Mode);
    VehicleMods = SaMakeScriptVehicleMods(Mode, [this](std::int32_t Handle) -> ASaVehicle* {
        const FScriptEntities::FCar* Car = Entities->Cars.Find(Handle);
        return Car ? Car->Actor : nullptr;
    });
    const auto Sink = [](std::string_view Line) {
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: %s"), UTF8_TO_TCHAR(std::string(Line).c_str()));
    };
    for (sa::scm::ScriptWorldBase* Base : std::initializer_list<sa::scm::ScriptWorldBase*>{Game.get(), Players.get(),
             Peds.get(), Vehicles.get(), Tasks.get(), Camera.get(), Text.get(), Cutscenes.get(), Audio.get(),
             Missions.get(), OddJobs.get(), Airborne.get()})
    {
        Base->sink = Sink;
    }
}

FSaScriptWorld::~FSaScriptWorld()
{
    // The playbacks point at the script cars' recording state: they stop with the world.
    for (TPair<std::int32_t, TUniquePtr<sa::VehicleRecordingCar>>& Pair : Entities->RecordingCars)
    {
        if (Pair.Value->recordingId >= 0 && Mode.CarRecordings)
        {
            Mode.CarRecordings->StopPlaybackRecordedCar(Pair.Value.Get());
        }
    }
    Entities->RecordingCars.Reset();
    PedHost.reset();
}

sa::scm::ScriptWorld FSaScriptWorld::Interfaces()
{
    sa::scm::ScriptWorld World;
    World.game = Game.get();
    World.players = Players.get();
    World.peds = Peds.get();
    World.vehicles = Vehicles.get();
    World.tasks = Tasks.get();
    World.camera = Camera.get();
    World.text = Text.get();
    World.cutscenes = Cutscenes.get();
    World.audio = Audio.get();
    World.missions = Missions.get();

    World.oddJobs = OddJobs.get();
    World.airborne = Airborne.get();
    World.vehicleMods = VehicleMods.get();
    return World;
}

void FSaScriptWorld::SetVm(sa::scm::ScriptVm* Vm)
{
    Game->Vm = Vm;
    LaunchVm = Vm;
    if (Pilot)
    {
        Pilot->Vm = Vm;
    }
    FString Launch;
    if (FParse::Value(SaCommandLine(), TEXT("SaLaunchMission="), Launch))
    {
        FString Id, At;
        if (!Launch.Split(TEXT("@"), &Id, &At))
        {
            Id = Launch;
        }
        LaunchMission = FCString::Atoi(*Id);
        LaunchAt = static_cast<uint32>(FCString::Atoi(*At));
    }
}

void FSaScriptWorld::Step()
{
    StepCarJackTestCar();
    StepUpsideDownCars();
    StepStuckCars();
    OddJobs->Step(LaunchVm);
    if (Pilot)
    {
        Pilot->Step(Players->Control);
    }
    // The test launch: the trigger threads set $1636 (the "a mission is starting" flag of the
    // original main.scm) before LOAD_AND_LAUNCH_MISSION_INTERNAL; this does the same once no
    // mission runs.
    if (LaunchMission >= 0 && LaunchVm && Mode.Timer.State().timeInMilliseconds >= LaunchAt &&
        !LaunchVm->alreadyRunningAMissionScript && LaunchMission < static_cast<int32>(LaunchVm->numberOfMissionScripts))
    {
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: test launch of mission %d at %u ms."), LaunchMission,
            Mode.Timer.State().timeInMilliseconds);
        LaunchVm->SetGlobal(1636, 1);
        LaunchVm->LoadAndLaunchMission(LaunchMission);
        LaunchMission = -1;
    }
    // The script threads that start and end, in the log (missions and their helpers).
    if (const sa::scm::ScriptVm* Vm = Game->Vm)
    {
        TSet<FString> Now;
        for (int Index = Vm->activeScripts; Index >= 0; Index = Vm->scripts[Index].next)
        {
            Now.Add(UTF8_TO_TCHAR(Vm->scripts[Index].Name().c_str()));
        }
        for (const FString& Name : Now)
        {
            if (!Running.Contains(Name))
            {
                UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: %s starts at %u ms."), *Name, Mode.Timer.State().timeInMilliseconds);
            }
        }
        for (const FString& Name : Running)
        {
            if (!Now.Contains(Name))
            {
                UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: %s ends at %u ms."), *Name, Mode.Timer.State().timeInMilliseconds);
            }
        }
        Running = MoveTemp(Now);
        // The scripts' sprites and text this step (ScriptDrawing.h).
        const sa::scm::ScriptDrawing& Drawing = Vm->drawing;
        int32 Rectangles = 0, Sprites = 0;
        for (const sa::scm::IntroRectangle& Rectangle : Drawing.rectangles)
        {
            Rectangles += Rectangle.type != 0 ? 1 : 0;
            Sprites += Rectangle.type == 4 || Rectangle.type == 5 ? 1 : 0;
        }
        const bool bDrawing = Rectangles > 0 || Drawing.numberOfLines > 0;
        if (bDrawing != bScriptDrawingLogged)
        {
            bScriptDrawingLogged = bDrawing;
            if (bDrawing)
            {
                UE_LOG(LogSaScriptWorld, Display,
                    TEXT("Script drawing: %d rectangles (%d sprites) and %d text lines, dictionary %hs (%u ms)."), Rectangles,
                    Sprites, static_cast<int32>(Drawing.numberOfLines),
                    Drawing.dictionary.empty() ? "none" : Drawing.dictionary.c_str(), Mode.Timer.State().timeInMilliseconds);
            }
            else
            {
                UE_LOG(LogSaScriptWorld, Display, TEXT("Script drawing: none (%u ms)."), Mode.Timer.State().timeInMilliseconds);
            }
        }
        // Every 10 s of game time: where the mission script stands (its address in the mission
        // block), for following a mission in an offscreen run.
        const uint32 Time = Mode.Timer.State().timeInMilliseconds;
        if (Time / 10000 != LastPositionLog)
        {
            LastPositionLog = Time / 10000;
            for (int Index = Vm->activeScripts; Index >= 0; Index = Vm->scripts[Index].next)
            {
                if (Vm->scripts[Index].isMission)
                {
                    UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: mission %hs at %06X (%u ms)."),
                        Vm->scripts[Index].Name().c_str(), Vm->scripts[Index].ip, Time);
                }
            }
        }
        // -SaScriptWatch=name[,name...] (checks only): every second of game time, where these
        // scripts stand (any script, also streamed ones), for following one in an offscreen run.
        static const TArray<FString> Watched = [] {
            FString List;
            TArray<FString> Names;
            if (FParse::Value(SaCommandLine(), TEXT("SaScriptWatch="), List, false))
            {
                List.ParseIntoArray(Names, TEXT(","));
            }
            return Names;
        }();
        if (Watched.Num() > 0 && Time / 1000 != LastWatchLog)
        {
            LastWatchLog = Time / 1000;
            for (int Index = Vm->activeScripts; Index >= 0; Index = Vm->scripts[Index].next)
            {
                const FString Name = UTF8_TO_TCHAR(Vm->scripts[Index].Name().c_str());
                if (Watched.ContainsByPredicate([&](const FString& W) { return W.Equals(Name, ESearchCase::IgnoreCase); }))
                {
                    UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: watch %s at %06X (%u ms)."), *Name,
                        Vm->scripts[Index].ip, Time);
                }
            }
        }
    }
    // CMessages::Process on the step's clock; CCamera::ProcessFade is the game mode's
    // (StepGameLogic).
    Text->Messages.Process(Mode.Timer.State().timeInMilliseconds);
    // The cars CVehicleRecording put in their frames this step (StepCarRecordings, before the
    // scripts): CAutomobile::PreRender turns the wheels and the frames are kept for drawing; a
    // recorded car's ProcessControl is not ported (as for the test car).
    for (TPair<std::int32_t, TUniquePtr<sa::VehicleRecordingCar>>& Pair : Entities->RecordingCars)
    {
        FScriptEntities::FCar* Car = Entities->Cars.Find(Pair.Key);
        if (!Car || !Car->Actor || (Pair.Value->recordingId < 0 && !RecordedCars.Contains(Pair.Key)))
        {
            continue;
        }
        Pair.Value->renderScorched = (Car->Actor->Physics().physicalFlags & 0x20000000u) != 0;
        if (Mode.RecordedCarsStepped.Contains(Car->Actor))
        {
            Car->Actor->FinishStep(); // its ProcessControl ran this step: PreRender on the restored frame
        }
        else
        {
            Car->Actor->PhysicsWorld()->PreRender(Car->Actor->Physics());
        }
        Car->Actor->SnapshotVisual();
        const sa::VehiclePhysicsState& Recorded = Car->Actor->Physics();
        if (Car->Actor->Model().IsBike && Pair.Value->recordingId >= 0 && Mode.Timer.State().frameCounter % 30 == 0)
        {
            // Bug 241: the recorded bike's frame, lean and rider as drawn (once a second).
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: recorded bike %d at %.2f %.2f %.2f: up.z %.3f, right.z %.3f, lean %.3f, "
                "stepped %d, driver %d."), Pair.Key, Recorded.matrix.position.x, Recorded.matrix.position.y,
                Recorded.matrix.position.z, Recorded.matrix.up.z, Recorded.matrix.right.z, Recorded.bike.leanAngle,
                Mode.RecordedCarsStepped.Contains(Car->Actor) ? 1 : 0, CarHasScriptDriver(Car->Actor) ? 1 : 0);
        }
        if (Pair.Value->recordingId < 0)
        {
            RecordedCars.Remove(Pair.Key); // stopped: drawn where it stands from now on
            Car->Actor->UpdateVisual();
            UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: car %d's recording ended at %.2f %.2f %.2f."), Pair.Key,
                Car->Actor->Physics().matrix.position.x, Car->Actor->Physics().matrix.position.y,
                Car->Actor->Physics().matrix.position.z);
        }
        else
        {
            RecordedCars.Add(Pair.Key);
        }
    }
    // Keep the script cars' positions and headings for the locate commands and their peds.
    for (TPair<std::int32_t, FScriptEntities::FCar>& Car : Entities->Cars)
    {
        if (Car.Value.Train)
        {
            Car.Value.Position = Car.Value.Train->matrix.position;
        }
        else if (Car.Value.Actor)
        {
            Car.Value.Position = Car.Value.Actor->Physics().matrix.position;
            const sa::Vector3& Forward = Car.Value.Actor->Physics().matrix.forward;
            Car.Value.Heading = FMath::RadiansToDegrees(std::atan2(-Forward.x, Forward.y));
        }
    }
    // CPlayerPed::SetupPlayerPed gives the player its group; a deleted ped leaves every group
    // (CEntity::CleanUpOldReference).
    if (Players->Created && Missions->playerGroup < 0)
    {
        Missions->SetUpPlayerGroup(kPlayerPed);
    }
    for (sa::PedGroups::Group& Group : Missions->groups.groups)
    {
        for (std::int32_t& Member : Group.members)
        {
            // An ambient follower (AmbientGroupHandle, SaBootstrapPlayerGroup.cpp) stays while its
            // ped does; a script ped while the scripts keep it.
            const bool Exists = Member < -1 ? Mode.IsPlayerGroupFollower(ASaBootstrapGameMode::PopulationOfGroupHandle(Member)) : Entities->Peds.Contains(Member);
            if (Member != -1 && Member != kPlayerPed && !Exists)
            {
                Member = -1;
            }
        }
    }
    Missions->LogGroups();
    // The peds' tasks, animations and drawn poses.
    PedHost->Step();
    if (!Mode.Interface)
    {
        return;
    }
    // TheCamera's fade and widescreen are one; the cutscene manager keeps its own copy while
    // a cutscene is processed, so the darker of the two and either border is drawn. The brief
    // message is the script's, else the cutscene's subtitle.
    FSaInterface::FCutsceneOverlay& Overlay = Mode.Interface->Cutscene;
    const bool CutsceneProcessing = Mode.CutscenePlayer && Mode.CutscenePlayer->IsProcessing();
    // Overlay.Fade: TheCamera's fade is combined with the cutscene's after CCamera::ProcessFade
    // (ASaBootstrapGameMode::StepGameLogic).
    Overlay.WideScreen = (CutsceneProcessing && Overlay.WideScreen) || Camera->WideScreen;
    const std::vector<std::uint8_t>& Message = Text->Messages.Current();
    if (!Message.empty() && Message[0] != 0)
    {
        Overlay.Message = TArray<uint8>(Message.data(), static_cast<int32>(Message.size()));
    }
    else if (!CutsceneProcessing)
    {
        Overlay.Message.Reset();
    }
}

void FSaScriptWorld::Draw(float Alpha)
{
    // The recorded cars between the last two steps (as DrawTrains does for the carriages).
    for (const std::int32_t Handle : RecordedCars)
    {
        if (const FScriptEntities::FCar* Car = Entities->Cars.Find(Handle); Car && Car->Actor)
        {
            Car->Actor->DrawVisual(Alpha);
        }
    }
}

bool FSaScriptWorld::PlayerControl() const
{
    return Players->Control;
}

std::int32_t FSaScriptWorld::Money() const
{
    return Players->Money;
}

std::int32_t& FSaScriptWorld::PlayerMoney()
{
    return Players->Money;
}

void FSaScriptWorld::PlayerLoaded()
{
    Players->Created = true;
}

void FSaScriptWorld::AddMoney(std::int32_t Amount)
{
    Players->AddScore(0, Amount);
}

void FSaScriptWorld::AddMessageQ(const char* Key, std::uint32_t Time, std::uint16_t Flag, bool bAddToBrief)
{
    if (!Mode.Interface)
    {
        return;
    }
    const auto* String = reinterpret_cast<const std::uint8_t*>(Mode.Interface->GetText(Key));
    if (Text->Messages.AddMessageQ(String, Time, Flag, Mode.Timer.State().timeInMilliseconds) && bAddToBrief &&
        Mode.Interface->Help.addPreviousBrief)
    {
        Mode.Interface->Help.addPreviousBrief(Mode.Interface->GetText(Key));
    }
}

void FSaScriptWorld::AddToPreviousBrief(const char* Key)
{
    if (Mode.Interface && Mode.Interface->Help.addPreviousBrief)
    {
        Mode.Interface->Help.addPreviousBrief(Mode.Interface->GetText(Key));
    }
}

bool FSaScriptWorld::WideScreen() const
{
    return Camera->WideScreen;
}

bool FSaScriptWorld::CameraView(FVector& Location, FRotator& Rotation, float& Fov) const
{
    return Camera->View(Location, Rotation, Fov);
}

void FSaScriptWorld::StepCarJackTestCar()
{
    // -SaScriptJackCarAt=ms:x,y,heading[,passenger[,driveby]] (checks only, not in the
    // executable): at that CTimer time, CREATE_CAR GREENWOO with CREATE_CHAR_INSIDE_CAR BALLAS1
    // (and CREATE_CHAR_AS_PASSENGER BALLAS2 in seat 0), as a mission script makes them. With
    // driveby the passenger gets what INTRO1 gives its Ballas (bug 319): GIVE_WEAPON_TO_CHAR 28
    // 30000, SET_CHAR_ACCURACY 25 and TASK_DRIVE_BY at the player (all directions, rate 40).
    if (!bJackTestParsed)
    {
        bJackTestParsed = true;
        FString Option, At, Where;
        TArray<FString> Parts;
        if (FParse::Value(SaCommandLine(), TEXT("SaScriptJackCarAt="), Option, false) && Option.Split(TEXT(":"), &At, &Where) &&
            Where.ParseIntoArray(Parts, TEXT(",")) >= 3)
        {
            bJackTestDone = false;
            JackTestAt = static_cast<uint32>(FCString::Atoi(*At));
            JackTestPosition = {FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), -100.f};
            JackTestHeading = FCString::Atof(*Parts[2]);
            bJackTestPassenger = Parts.Num() >= 4 && Parts[3].TrimStartAndEnd() == TEXT("passenger");
            bJackTestDriveBy = bJackTestPassenger && Parts.Num() >= 5 && Parts[4].TrimStartAndEnd() == TEXT("driveby");
        }
    }
    if (bJackTestDone || Mode.Timer.State().timeInMilliseconds < JackTestAt)
    {
        return;
    }
    // The model indices main.scm itself passes (CREATE_CAR / CREATE_CHAR take numbers): the
    // name tables of the streamer hold map models only.
    constexpr int CarModel = 492; // GREENWOO
    constexpr int Driver = 102;   // BALLAS1
    constexpr int Passenger = 103; // BALLAS2
    PedHost->RequestModel(Driver);
    PedHost->RequestModel(Passenger);
    if (!PedHost->HasModelLoaded(Driver) || !PedHost->HasModelLoaded(Passenger))
    {
        return;
    }
    bJackTestDone = true;
    constexpr int kPedTypeGang1 = 7; // PEDTYPE_GANG1, the Ballas
    const std::int32_t Car = Vehicles->Create(CarModel, {JackTestPosition.x, JackTestPosition.y, JackTestPosition.z}, true);
    Vehicles->SetHeading(Car, JackTestHeading);
    const std::int32_t DriverPed = Peds->CreateInsideCar(Car, kPedTypeGang1, Driver, true);
    const std::int32_t PassengerPed = bJackTestPassenger ? Peds->CreateAsPassenger(Car, kPedTypeGang1, Passenger, 0, true) : 0;
    UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: -SaScriptJackCarAt: car %d at %.1f, %.1f heading %.0f, driver %d, passenger %d."),
        Car, JackTestPosition.x, JackTestPosition.y, JackTestHeading, DriverPed, PassengerPed);
    if (bJackTestDriveBy && PassengerPed > 0)
    {
        constexpr int MicroUzi = 28;
        Peds->GiveWeapon(PassengerPed, MicroUzi, 30000);
        Peds->Set(PassengerPed, sa::scm::ScriptPeds::Setting::Accuracy, 25);
        Tasks->DriveBy(PassengerPed, kPlayerPed, -1, sa::scm::Vec3{0.f, 0.f, 0.f}, 5000.f, 0, false, 40);
        UE_LOG(LogSaScriptWorld, Display, TEXT("Scripts: -SaScriptJackCarAt: passenger %d drives by at the player."), PassengerPed);
    }
}

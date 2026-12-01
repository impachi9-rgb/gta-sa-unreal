#pragma once

#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace sa::scm {

// Clock, weather, stats, streaming, zones, map features, blips and game flow.
class SA_CORE_API ScriptGame : public ScriptWorldBase {
public:
    virtual void SuspendTimer(bool suspend);                        // CTimer::Suspend/Resume
    virtual void ClearSkip(bool afterMission);                      // CGameLogic::ClearSkip
    // CMissionCleanup::Process for the entries the mission registered; the VM empties the list.
    virtual void MissionCleanup(const std::vector<MissionCleanupEntry>& entries);
    // The entity part of CMissionCleanup::RemoveEntityFromList (0x4654B0): a vehicle, ped or
    // object that carries the mission flag (0x40000) loses it and goes back on the moving list.
    virtual void ReleaseMissionEntity(int type, std::int32_t handle);
    virtual void IncrementStat(int stat, float value);              // CStats::IncrementStat
    virtual void SetIntStat(int stat, std::int32_t value);          // CStats::SetStatValue
    virtual void SetFloatStat(int stat, float value);
    virtual std::int32_t GetIntStat(int stat);                      // CStats::GetStatValue
    virtual float GetProgressPercentage();                          // CStats::GetPercentageProgress
    virtual void ShowUpdateStats(bool on);                          // CStats::bShowUpdateStats
    virtual void RegisterMissionPassed(std::string_view label);
    virtual void SetTotalNumberOfMissions(int count);               // CStats::TotalNumberOfMissions...
    virtual void SetProgressTotal(int total);                       // CStats::SetStatValue(PROGRESS_TOTAL)
    virtual void SetMissionRespectTotal(int total);
    virtual void SetTimeOfDay(int hours, int minutes);              // CClock::SetGameClock
    virtual void GetTimeOfDay(int& hours, int& minutes);            // CClock::ms_nGameClockHours/Minutes
    virtual void SetMaxWantedLevel(int level);                      // CWanted::SetMaximumWantedLevel
    virtual void RequestCollision(float x, float y);                // CStreaming::SetLoadVehiclesInLoadScene...
    virtual void LoadScene(Vec3 position);                          // CStreaming::LoadScene
    virtual void RequestIpl(std::string_view name);                 // CIplStore::RequestIplAndIgnore
    virtual void SetRelationship(int type, int pedType, int otherPedType);
    virtual void AddHospitalRestart(Vec3 position, float heading, int town);
    virtual void AddPoliceRestart(Vec3 position, float heading, int town);
    virtual void SwitchRoadsOff(Vec3 min, Vec3 max);                // ThePaths.SwitchRoadsOffInArea
    virtual void SwitchWorldProcessing(bool on);                    // CWorld processing flags
    virtual void SetLaRiots(bool on);
    virtual void DisplayTimerBars(bool on);
    virtual void DisplayZoneNames(bool on);
    virtual void InitZonePopulationSettings();
    virtual void SetZonePopulationType(std::string_view zone, int type);
    virtual void SetZoneDealerStrength(std::string_view zone, int strength);
    virtual void SetZoneGangStrength(std::string_view zone, int gang, int strength);
    virtual void SetZonePopulationRace(std::string_view zone, int race);
    virtual void SetZoneNoCops(std::string_view zone, bool on);
    virtual std::int32_t FindNumberTagsTagged();
    // Car generators (CTheCarGenerators); the handle is the generator index.
    virtual std::int32_t CreateCarGenerator(Vec3 position, float heading, int model, int colour1, int colour2,
        bool forceSpawn, int alarm, int doorLock, int minDelay, int maxDelay, std::string_view plate);
    virtual void SwitchCarGenerator(std::int32_t handle, int count);
    virtual void SetHasBeenOwnedForCarGenerator(std::int32_t handle, bool owned);
    // Pickups (CPickups); handles as the executable makes them. `previous` is the value the
    // output variable holds before the command (the executable peeks it and passes it to
    // CPickups::GetActualPickupIndex and the like).
    virtual std::int32_t CreatePickup(int model, int type, Vec3 position, int ammo, std::int32_t previous);
    virtual std::int32_t CreatePropertyPickup(Vec3 position, int price, std::string_view message, bool forSale,
        std::int32_t previous);
    virtual std::int32_t CreateCollectablePickup(int kind, Vec3 position); // snapshot 0, horseshoe 1, oyster 2
    // CREATE_MONEY_PICKUP, CREATE_PROTECTION_PICKUP, GET_PICKUP_COORDINATES, UPDATE_PICKUP_MONEY_PER_DAY
    // (ScriptCommandsPickups.cpp).
    virtual std::int32_t CreateMoneyPickup(Vec3 position, int amount, bool permanent, std::int32_t previous);
    virtual std::int32_t CreateProtectionPickup(Vec3 position, int limit, int moneyPerDay, std::int32_t previous);
    virtual Vec3 GetPickupCoordinates(std::int32_t pickup);
    virtual void UpdatePickupMoneyPerDay(std::int32_t pickup, std::uint16_t money);
    // Radar blips (CRadar).
    virtual std::int32_t AddShortRangeSpriteBlipForCoord(Vec3 position, int sprite, bool contactPoint,
        std::int32_t previous);
    virtual void ChangeBlipDisplay(std::int32_t blip, int display);
    // Garages, entries and exits, stunt jumps, set pieces.
    virtual void DeactivateGarage(std::string_view garage);
    virtual void ChangeGarageType(std::string_view garage, int type);
    virtual void SwitchEntryExit(std::string_view name, bool on);
    virtual void SetClosestEntryExitFlag(float x, float y, float radius, int flag, bool on);
    virtual void AddStuntJump(Vec3 startMin, Vec3 startMax, Vec3 landMin, Vec3 landMax, Vec3 camera, int reward);
    virtual void AddSetPiece(int type, float x1, float y1, float x2, float y2, float x3, float y3, float x4,
        float y4, float x5, float y5, float x6, float y6);
    // Streamed scripts (CStreamedScripts); the brains are ScriptBrains (ScriptVm::brains).
    // Animations attached to a model (CTheScripts::AddToListOfSpecialAnimGroupsAttachedToCharModels).
    virtual void AttachAnimsToModel(int model, std::string_view ifp);
    virtual void MarkStreamedScriptAsNoLongerNeeded(int streamedScript); // CStreaming
    virtual void ForceWeatherNow(int weather);                      // CWeather::ForceWeatherNow
    virtual void ReleaseWeather();
    virtual bool HasPickupBeenCollected(std::int32_t pickup);
    virtual void RemovePickup(std::int32_t pickup);
    virtual bool IsGarageOpen(std::string_view garage);
    virtual bool AreAnyCarCheatsActivated();
    virtual void SetAreaVisible(int area);                          // CGame::currArea
    virtual int GetAreaVisible();
    virtual bool DoesBlipExist(std::int32_t blip);
    virtual int GetCurrentDayOfWeek();                              // CClock::ms_nGameClockDays
    virtual int GetCurrentLevel();                                  // CWeather / zones current level (0xBA6718)
    virtual int GetCurrentLanguage();                               // FrontEndMenuManager.m_nLanguage
    // Streaming (CStreaming, CScriptResourceManager).
    virtual void RequestModel(int model);
    virtual bool HasModelLoaded(int model);
    virtual void MarkModelAsNoLongerNeeded(int model);
    virtual void LoadAllModelsNow();                                // CStreaming::LoadAllRequestedModels
    virtual void LoadSpecialCharacter(int slot, std::string_view name);
    virtual bool HasSpecialCharacterLoaded(int slot);
    virtual void UnloadSpecialCharacter(int slot);
    virtual void RequestAnimation(std::string_view block);          // CAnimManager blocks
    virtual bool HasAnimationLoaded(std::string_view block);
    virtual void RemoveAnimation(std::string_view block);
    virtual void RequestCarRecording(int recording);                // CVehicleRecording
    virtual bool HasCarRecordingBeenLoaded(int recording);
    virtual void RemoveCarRecording(int recording);
    virtual void LoadSceneInDirection(Vec3 position, float heading);
    // Radar blips (CRadar); `previous` as for pickups.
    virtual std::int32_t AddBlipForCar(std::int32_t car, std::int32_t previous);
    virtual std::int32_t AddBlipForChar(std::int32_t ped, std::int32_t previous);
    virtual std::int32_t AddBlipForCoord(Vec3 position, std::int32_t previous);
    virtual std::int32_t AddSpriteBlipForCoord(Vec3 position, int sprite, bool contactPoint, std::int32_t previous);
    virtual void RemoveBlip(std::int32_t blip);                     // CRadar::ClearBlip
    virtual void SetBlipAsFriendly(std::int32_t blip, bool on);
    virtual void SetBlipEntryExit(std::int32_t blip, float x, float y, float radius);
    // Areas, population and traffic.
    virtual void ClearArea(Vec3 position, float radius, bool clearParticles); // ClearExcitingStuffFromArea
    // CPathFind::SwitchPedRoadsOffInArea: mode 0 on, 1 off, 2 back to the original state.
    virtual void SwitchPedRoads(Vec3 min, Vec3 max, int mode);
    virtual void SetCarDensityMultiplier(float multiplier);
    virtual void SetPedDensityMultiplier(float multiplier);
    virtual void SwitchRandomTrains(bool on);
    virtual void SuppressCarModel(int model, bool suppress);
    virtual void EnableAmbientCrime(bool on);
    virtual void SetNextDesiredMoveState(int state);
    virtual float GetGroundZFor3DCoord(Vec3 position);              // CWorld::FindGroundZFor3DCoord
    // GET_CLOSEST_CAR_NODE (case 0x47FBDE): CPathFind::FindNodeClosestToCoors for cars, then
    // FindNodeCoorsForScript; false when no node was found (the result is then 0, 0, 0).
    virtual bool GetClosestCarNode(Vec3 position, Vec3& node);
    // CLoadedCarGroup::PickRandomCar: the model and its class.
    virtual void GetRandomCarModelInMemory(bool onlyRoadVehicles, std::int32_t& model, std::int32_t& carClass);
    virtual void ClearExtraColours(bool keepInterior);              // CTimeCycle::StopExtraColour
    virtual void ClearLoadedShop();                                 // CShopping::RemoveLoadedShop
    virtual void CustomPlateForNextCar(int model, std::string_view plate);
    virtual bool IsPs2KeyboardKeyPressed(int key);
    virtual bool AreSubtitlesSwitchedOn();                          // FrontEndMenuManager 0xBA678C
    // Decision makers (CDecisionMakerTypes); the handle as the executable makes it.
    virtual std::int32_t LoadCharDecisionMaker(int type, std::int32_t previous, bool mission);
    virtual std::int32_t CopyCharDecisionMaker(std::int32_t maker, std::int32_t previous, bool mission);
    // 0x065C REMOVE_DECISION_MAKER: CDecisionMakerTypesFileLoader::UnloadDecisionMaker.
    virtual void RemoveCharDecisionMaker(std::int32_t maker);
    // 0x09F2 DOES_DECISION_MAKER_EXIST: CDecisionMakerTypes' slot (script thing type 7) is in use.
    virtual bool DoesDecisionMakerExist(std::int32_t maker);
    // 0x0708 / 0x0709: a char decision maker's response to an event, cleared or added (the
    // response task, its four chances and the in-ped and in-car flags).
    virtual void ClearCharDecisionMakerEventResponse(std::int32_t maker, int event);
    virtual void AddCharDecisionMakerEventResponse(std::int32_t maker, int event, int task, const float chances[4],
        int inPed, int inCar);
    virtual void ChangeBlipColour(std::int32_t blip, int colour);
    virtual std::int32_t AddBlipForSearchlight(std::int32_t searchlight, std::int32_t previous);
    virtual void ChangeBlipScale(std::int32_t blip, int scale);                  // CRadar::ChangeBlipScale
    virtual std::int32_t AddBlipForObject(std::int32_t object, std::int32_t previous);
    virtual std::int32_t AddBlipForPickup(std::int32_t pickup, std::int32_t previous);
    virtual void HideAllFrontendBlips(bool hide);
    virtual void OverrideNextRestart(Vec3 position, float heading); // CRestart::OverrideNextRestart
    virtual void SwitchRubbish(bool on);
    virtual void AddStuckCarCheck(std::int32_t car, float distance, int milliseconds); // CStuckCarCheck
    virtual void SetExtraColours(int colour, bool fade);            // CTimeCycle::StartExtraColour
    virtual void ForceAllVehicleLightsOff(bool on);
    // CTheScripts::AddScriptCheckpoint / RemoveScriptCheckpoint; `previous` peeked.
    virtual std::int32_t CreateCheckpoint(int type, Vec3 position, Vec3 pointTo, float radius, std::int32_t previous);
    virtual void DeleteCheckpoint(std::int32_t checkpoint);
    // Gang tags (CTagManager).
    virtual std::int32_t GetPercentageTaggedInArea(float x1, float y1, float x2, float y2);
    virtual void SetTagStatusInArea(float x1, float y1, float x2, float y2, int alpha);
    virtual Vec3 GetNearestTagPosition(Vec3 position);
    // STREAM_SCRIPT and HAS_STREAMED_SCRIPT_LOADED (CStreaming, the script.img entries).
    virtual void RequestStreamedScript(int streamedScript);
    virtual bool HasStreamedScriptLoaded(int streamedScript);
    virtual void DecrementStat(int stat, float value);               // CStats::DecrementStat
    // CStats::DisplayScriptStatUpdateMessage: the on-screen "stat increased/decreased" line.
    virtual void DisplayScriptStatUpdateMessage(bool increased, int stat, float value);
    virtual bool IsGangWarFightingGoingOn();                         // CGangWars::GangWarFightingGoingOn
    // The other CGangWars commands (GangWars.h).
    virtual void SetGangWarsActive(bool active);                        // CGangWars::SetGangWarsActive
    virtual bool IsGangWarGoingOn();                                    // CGangWars::GangWarGoingOn
    virtual void SetCanTriggerGangWarWhenOnAMission(bool on);           // bCanTriggerGangWarWhenOnAMission
    virtual void SetGangWarsTrainingMission(bool on);                   // bTrainingMission
    virtual void SetZoneForGangWarsTraining(std::string_view zone);     // ZoneInfoForTraining
    virtual void SetSpecificZoneToTriggerGangWar(std::string_view zone); // CGangWars 0x444010
    virtual void ClearSpecificZonesToTriggerGangWar();                  // CGangWars 0x443FF0
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual void SwitchRoadsOn(Vec3 min, Vec3 max);                     // ThePaths.SwitchRoadsOnInArea (SWITCH_ROADS_ON)
    virtual void ClearAreaOfCars(Vec3 min, Vec3 max);                   // CWorld::ClearCarsFromArea, corners sorted
    virtual void ActivateInteriorPeds(bool on);                         // InteriorManager_c::ActivatePeds
    virtual void SetEntryExitPlayerGroupWarping(float x, float y, float radius, bool on); // flag 0x100 of the nearest entry exit
    virtual void SwitchStreaming(bool on);                              // CStreaming::ms_disableStreaming = !on
    virtual void ForceWeather(int weather);                             // CWeather::ForceWeather
    virtual void SetScriptLimitToGangSize(int size);                    // the player group's script size limit
    virtual int GetPadState(int pad, int button);                       // CRunningScript::GetPadState
    virtual bool JustOutOfFrontEnd();                                   // CPad::GetPad(0)->JustOutOfFrontEnd
    // Story pilot runs (ScriptCommandsStorySweet.cpp): byte switches as the executable stores them.
    enum class Switch {
        DontCreateRandomGangMembers, // CPopulation::m_bDontCreateRandomGangMembers (0xC0FCB2)
        DontCreateRandomCops,        // CPopulation::m_bDontCreateRandomCops (0xC0FCB4)
        DisableCopBikes,             // CStreaming::m_bDisableCopBikes (0x9654BF)
        RespraysAreFree,             // CGarages::RespraysAreFree (0x96C009)
    };
    virtual void SetSwitch(Switch which, bool value);
    virtual float FindGroundZForCoord(float x, float y);               // CWorld::FindGroundZForCoord (0x569660)
};

}

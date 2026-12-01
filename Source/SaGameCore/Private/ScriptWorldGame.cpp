// Neutral defaults of the interfaces in ScriptWorldGame.h (each reports itself once).
#include "ScriptWorldGame.h"

namespace sa::scm {

void ScriptGame::SuspendTimer(bool) {
    Unimplemented("Game", "SuspendTimer");
}

void ScriptGame::ClearSkip(bool) {
    Unimplemented("Game", "ClearSkip");
}

void ScriptGame::MissionCleanup(const std::vector<MissionCleanupEntry>&) {
    Unimplemented("Game", "MissionCleanup");
}

void ScriptGame::ReleaseMissionEntity(int, std::int32_t) {
    Unimplemented("Game", "ReleaseMissionEntity");
}

void ScriptGame::IncrementStat(int, float) {
    Unimplemented("Game", "IncrementStat");
}

void ScriptGame::SetIntStat(int, std::int32_t) {
    Unimplemented("Game", "SetIntStat");
}

void ScriptGame::SetFloatStat(int, float) {
    Unimplemented("Game", "SetFloatStat");
}

std::int32_t ScriptGame::GetIntStat(int) {
    Unimplemented("Game", "GetIntStat");
    return {};
}

float ScriptGame::GetProgressPercentage() {
    Unimplemented("Game", "GetProgressPercentage");
    return {};
}

void ScriptGame::ShowUpdateStats(bool) {
    Unimplemented("Game", "ShowUpdateStats");
}

void ScriptGame::RegisterMissionPassed(std::string_view) {
    Unimplemented("Game", "RegisterMissionPassed");
}

void ScriptGame::SetTotalNumberOfMissions(int) {
    Unimplemented("Game", "SetTotalNumberOfMissions");
}

void ScriptGame::SetProgressTotal(int) {
    Unimplemented("Game", "SetProgressTotal");
}

void ScriptGame::SetMissionRespectTotal(int) {
    Unimplemented("Game", "SetMissionRespectTotal");
}

void ScriptGame::GetTimeOfDay(int& hours, int& minutes) {
    Unimplemented("Game", "GetTimeOfDay");
    hours = 0;
    minutes = 0;
}
void ScriptGame::SetTimeOfDay(int, int) {
    Unimplemented("Game", "SetTimeOfDay");
}

void ScriptGame::SetMaxWantedLevel(int) {
    Unimplemented("Game", "SetMaxWantedLevel");
}

void ScriptGame::RequestCollision(float, float) {
    Unimplemented("Game", "RequestCollision");
}

void ScriptGame::LoadScene(Vec3) {
    Unimplemented("Game", "LoadScene");
}

void ScriptGame::RequestIpl(std::string_view) {
    Unimplemented("Game", "RequestIpl");
}

void ScriptGame::SetRelationship(int, int, int) {
    Unimplemented("Game", "SetRelationship");
}

void ScriptGame::AddHospitalRestart(Vec3, float, int) {
    Unimplemented("Game", "AddHospitalRestart");
}

void ScriptGame::AddPoliceRestart(Vec3, float, int) {
    Unimplemented("Game", "AddPoliceRestart");
}

void ScriptGame::SwitchRoadsOff(Vec3, Vec3) {
    Unimplemented("Game", "SwitchRoadsOff");
}

void ScriptGame::SwitchWorldProcessing(bool) {
    Unimplemented("Game", "SwitchWorldProcessing");
}

void ScriptGame::SetLaRiots(bool) {
    Unimplemented("Game", "SetLaRiots");
}

void ScriptGame::DisplayTimerBars(bool) {
    Unimplemented("Game", "DisplayTimerBars");
}

void ScriptGame::DisplayZoneNames(bool) {
    Unimplemented("Game", "DisplayZoneNames");
}

void ScriptGame::InitZonePopulationSettings() {
    Unimplemented("Game", "InitZonePopulationSettings");
}

void ScriptGame::SetZonePopulationType(std::string_view, int) {
    Unimplemented("Game", "SetZonePopulationType");
}

void ScriptGame::SetZoneDealerStrength(std::string_view, int) {
    Unimplemented("Game", "SetZoneDealerStrength");
}

void ScriptGame::SetZoneGangStrength(std::string_view, int, int) {
    Unimplemented("Game", "SetZoneGangStrength");
}

void ScriptGame::SetZonePopulationRace(std::string_view, int) {
    Unimplemented("Game", "SetZonePopulationRace");
}

void ScriptGame::SetZoneNoCops(std::string_view, bool) {
    Unimplemented("Game", "SetZoneNoCops");
}

std::int32_t ScriptGame::FindNumberTagsTagged() {
    Unimplemented("Game", "FindNumberTagsTagged");
    return {};
}

std::int32_t ScriptGame::CreateCarGenerator(Vec3, float, int, int, int, bool, int, int, int, int, std::string_view) {
    Unimplemented("Game", "CreateCarGenerator");
    return {};
}

void ScriptGame::SwitchCarGenerator(std::int32_t, int) {
    Unimplemented("Game", "SwitchCarGenerator");
}

void ScriptGame::SetHasBeenOwnedForCarGenerator(std::int32_t, bool) {
    Unimplemented("Game", "SetHasBeenOwnedForCarGenerator");
}

std::int32_t ScriptGame::CreatePickup(int, int, Vec3, int, std::int32_t) {
    Unimplemented("Game", "CreatePickup");
    return {};
}

std::int32_t ScriptGame::CreatePropertyPickup(Vec3, int, std::string_view, bool, std::int32_t) {
    Unimplemented("Game", "CreatePropertyPickup");
    return {};
}

std::int32_t ScriptGame::CreateCollectablePickup(int, Vec3) {
    Unimplemented("Game", "CreateCollectablePickup");
    return {};
}

std::int32_t ScriptGame::AddShortRangeSpriteBlipForCoord(Vec3, int, bool, std::int32_t) {
    Unimplemented("Game", "AddShortRangeSpriteBlipForCoord");
    return {};
}

void ScriptGame::ChangeBlipDisplay(std::int32_t, int) {
    Unimplemented("Game", "ChangeBlipDisplay");
}

void ScriptGame::DeactivateGarage(std::string_view) {
    Unimplemented("Game", "DeactivateGarage");
}

void ScriptGame::ChangeGarageType(std::string_view, int) {
    Unimplemented("Game", "ChangeGarageType");
}

void ScriptGame::SwitchEntryExit(std::string_view, bool) {
    Unimplemented("Game", "SwitchEntryExit");
}

void ScriptGame::SetClosestEntryExitFlag(float, float, float, int, bool) {
    Unimplemented("Game", "SetClosestEntryExitFlag");
}

void ScriptGame::AddStuntJump(Vec3, Vec3, Vec3, Vec3, Vec3, int) {
    Unimplemented("Game", "AddStuntJump");
}

void ScriptGame::AddSetPiece(int, float, float, float, float, float, float, float, float, float, float, float, float) {
    Unimplemented("Game", "AddSetPiece");
}

void ScriptGame::AttachAnimsToModel(int, std::string_view) {
    Unimplemented("Game", "AttachAnimsToModel");
}

void ScriptGame::MarkStreamedScriptAsNoLongerNeeded(int) {
    Unimplemented("Game", "MarkStreamedScriptAsNoLongerNeeded");
}

void ScriptGame::ForceWeatherNow(int) {
    Unimplemented("Game", "ForceWeatherNow");
}

void ScriptGame::ReleaseWeather() {
    Unimplemented("Game", "ReleaseWeather");
}

bool ScriptGame::HasPickupBeenCollected(std::int32_t) {
    Unimplemented("Game", "HasPickupBeenCollected");
    return false;
}

void ScriptGame::RemovePickup(std::int32_t) {
    Unimplemented("Game", "RemovePickup");
}

bool ScriptGame::IsGarageOpen(std::string_view) {
    Unimplemented("Game", "IsGarageOpen");
    return false;
}

bool ScriptGame::AreAnyCarCheatsActivated() {
    Unimplemented("Game", "AreAnyCarCheatsActivated");
    return false;
}

void ScriptGame::SetAreaVisible(int) {
    Unimplemented("Game", "SetAreaVisible");
}

int ScriptGame::GetAreaVisible() {
    Unimplemented("Game", "GetAreaVisible");
    return {};
}

bool ScriptGame::DoesBlipExist(std::int32_t) {
    Unimplemented("Game", "DoesBlipExist");
    return false;
}

int ScriptGame::GetCurrentDayOfWeek() {
    Unimplemented("Game", "GetCurrentDayOfWeek");
    return {};
}

int ScriptGame::GetCurrentLevel() {
    Unimplemented("Game", "GetCurrentLevel");
    return {};
}

int ScriptGame::GetCurrentLanguage() {
    Unimplemented("Game", "GetCurrentLanguage");
    return {};
}

void ScriptGame::RequestModel(int) {
    Unimplemented("Game", "RequestModel");
}

bool ScriptGame::HasModelLoaded(int) {
    Unimplemented("Game", "HasModelLoaded");
    return false;
}

void ScriptGame::MarkModelAsNoLongerNeeded(int) {
    Unimplemented("Game", "MarkModelAsNoLongerNeeded");
}

void ScriptGame::LoadAllModelsNow() {
    Unimplemented("Game", "LoadAllModelsNow");
}

void ScriptGame::LoadSpecialCharacter(int, std::string_view) {
    Unimplemented("Game", "LoadSpecialCharacter");
}

bool ScriptGame::HasSpecialCharacterLoaded(int) {
    Unimplemented("Game", "HasSpecialCharacterLoaded");
    return false;
}

void ScriptGame::UnloadSpecialCharacter(int) {
    Unimplemented("Game", "UnloadSpecialCharacter");
}

void ScriptGame::RequestAnimation(std::string_view) {
    Unimplemented("Game", "RequestAnimation");
}

bool ScriptGame::HasAnimationLoaded(std::string_view) {
    Unimplemented("Game", "HasAnimationLoaded");
    return false;
}

void ScriptGame::RemoveAnimation(std::string_view) {
    Unimplemented("Game", "RemoveAnimation");
}

void ScriptGame::RequestCarRecording(int) {
    Unimplemented("Game", "RequestCarRecording");
}

bool ScriptGame::HasCarRecordingBeenLoaded(int) {
    Unimplemented("Game", "HasCarRecordingBeenLoaded");
    return false;
}

void ScriptGame::RemoveCarRecording(int) {
    Unimplemented("Game", "RemoveCarRecording");
}

void ScriptGame::LoadSceneInDirection(Vec3, float) {
    Unimplemented("Game", "LoadSceneInDirection");
}

std::int32_t ScriptGame::AddBlipForCar(std::int32_t, std::int32_t) {
    Unimplemented("Game", "AddBlipForCar");
    return {};
}

std::int32_t ScriptGame::AddBlipForChar(std::int32_t, std::int32_t) {
    Unimplemented("Game", "AddBlipForChar");
    return {};
}

std::int32_t ScriptGame::AddBlipForCoord(Vec3, std::int32_t) {
    Unimplemented("Game", "AddBlipForCoord");
    return {};
}

std::int32_t ScriptGame::AddSpriteBlipForCoord(Vec3, int, bool, std::int32_t) {
    Unimplemented("Game", "AddSpriteBlipForCoord");
    return {};
}

void ScriptGame::RemoveBlip(std::int32_t) {
    Unimplemented("Game", "RemoveBlip");
}

void ScriptGame::SetBlipAsFriendly(std::int32_t, bool) {
    Unimplemented("Game", "SetBlipAsFriendly");
}

void ScriptGame::SetBlipEntryExit(std::int32_t, float, float, float) {
    Unimplemented("Game", "SetBlipEntryExit");
}

void ScriptGame::ClearArea(Vec3, float, bool) {
    Unimplemented("Game", "ClearArea");
}

void ScriptGame::SwitchPedRoads(Vec3, Vec3, int) {
    Unimplemented("Game", "SwitchPedRoads");
}

void ScriptGame::SetCarDensityMultiplier(float) {
    Unimplemented("Game", "SetCarDensityMultiplier");
}

void ScriptGame::SetPedDensityMultiplier(float) {
    Unimplemented("Game", "SetPedDensityMultiplier");
}

void ScriptGame::SwitchRandomTrains(bool) {
    Unimplemented("Game", "SwitchRandomTrains");
}

void ScriptGame::SuppressCarModel(int, bool) {
    Unimplemented("Game", "SuppressCarModel");
}

void ScriptGame::EnableAmbientCrime(bool) {
    Unimplemented("Game", "EnableAmbientCrime");
}

void ScriptGame::SetNextDesiredMoveState(int) {
    Unimplemented("Game", "SetNextDesiredMoveState");
}

float ScriptGame::GetGroundZFor3DCoord(Vec3) {
    Unimplemented("Game", "GetGroundZFor3DCoord");
    return {};
}

bool ScriptGame::GetClosestCarNode(Vec3, Vec3& node) {
    Unimplemented("Game", "GetClosestCarNode");
    node = {};
    return false;
}

void ScriptGame::GetRandomCarModelInMemory(bool, std::int32_t&, std::int32_t&) {
    Unimplemented("Game", "GetRandomCarModelInMemory");
}

void ScriptGame::ClearExtraColours(bool) {
    Unimplemented("Game", "ClearExtraColours");
}

void ScriptGame::ClearLoadedShop() {
    Unimplemented("Game", "ClearLoadedShop");
}

void ScriptGame::CustomPlateForNextCar(int, std::string_view) {
    Unimplemented("Game", "CustomPlateForNextCar");
}

bool ScriptGame::IsPs2KeyboardKeyPressed(int) {
    Unimplemented("Game", "IsPs2KeyboardKeyPressed");
    return false;
}

bool ScriptGame::AreSubtitlesSwitchedOn() {
    Unimplemented("Game", "AreSubtitlesSwitchedOn");
    return false;
}

std::int32_t ScriptGame::LoadCharDecisionMaker(int, std::int32_t, bool) {
    Unimplemented("Game", "LoadCharDecisionMaker");
    return {};
}

std::int32_t ScriptGame::CopyCharDecisionMaker(std::int32_t, std::int32_t, bool) {
    Unimplemented("Game", "CopyCharDecisionMaker");
    return {};
}

void ScriptGame::RemoveCharDecisionMaker(std::int32_t) {
    Unimplemented("Game", "RemoveCharDecisionMaker");
}

bool ScriptGame::DoesDecisionMakerExist(std::int32_t) {
    Unimplemented("Game", "DoesDecisionMakerExist");
    return false;
}

void ScriptGame::ClearCharDecisionMakerEventResponse(std::int32_t, int) {
    Unimplemented("Game", "ClearCharDecisionMakerEventResponse");
}

void ScriptGame::AddCharDecisionMakerEventResponse(std::int32_t, int, int, const float[4], int, int) {
    Unimplemented("Game", "AddCharDecisionMakerEventResponse");
}

void ScriptGame::ChangeBlipColour(std::int32_t, int) {
    Unimplemented("Game", "ChangeBlipColour");
}

std::int32_t ScriptGame::AddBlipForSearchlight(std::int32_t, std::int32_t) {
    Unimplemented("Game", "AddBlipForSearchlight");
    return {};
}

void ScriptGame::ChangeBlipScale(std::int32_t, int) {
    Unimplemented("Game", "ChangeBlipScale");
}

std::int32_t ScriptGame::AddBlipForObject(std::int32_t, std::int32_t) {
    Unimplemented("Game", "AddBlipForObject");
    return {};
}

std::int32_t ScriptGame::AddBlipForPickup(std::int32_t, std::int32_t) {
    Unimplemented("Game", "AddBlipForPickup");
    return {};
}

void ScriptGame::HideAllFrontendBlips(bool) {
    Unimplemented("Game", "HideAllFrontendBlips");
}

void ScriptGame::OverrideNextRestart(Vec3, float) {
    Unimplemented("Game", "OverrideNextRestart");
}

void ScriptGame::SwitchRubbish(bool) {
    Unimplemented("Game", "SwitchRubbish");
}

void ScriptGame::AddStuckCarCheck(std::int32_t, float, int) {
    Unimplemented("Game", "AddStuckCarCheck");
}

void ScriptGame::SetExtraColours(int, bool) {
    Unimplemented("Game", "SetExtraColours");
}

void ScriptGame::ForceAllVehicleLightsOff(bool) {
    Unimplemented("Game", "ForceAllVehicleLightsOff");
}

std::int32_t ScriptGame::CreateCheckpoint(int, Vec3, Vec3, float, std::int32_t) {
    Unimplemented("Game", "CreateCheckpoint");
    return {};
}

void ScriptGame::DeleteCheckpoint(std::int32_t) {
    Unimplemented("Game", "DeleteCheckpoint");
}

std::int32_t ScriptGame::GetPercentageTaggedInArea(float, float, float, float) {
    Unimplemented("Game", "GetPercentageTaggedInArea");
    return {};
}

void ScriptGame::SetTagStatusInArea(float, float, float, float, int) {
    Unimplemented("Game", "SetTagStatusInArea");
}

Vec3 ScriptGame::GetNearestTagPosition(Vec3) {
    Unimplemented("Game", "GetNearestTagPosition");
    return {};
}

void ScriptGame::RequestStreamedScript(int) {
    Unimplemented("Game", "RequestStreamedScript");
}

bool ScriptGame::HasStreamedScriptLoaded(int) {
    Unimplemented("Game", "HasStreamedScriptLoaded");
    return false;
}

void ScriptGame::DecrementStat(int, float) {
    Unimplemented("Game", "DecrementStat");
}

void ScriptGame::DisplayScriptStatUpdateMessage(bool, int, float) {
    Unimplemented("Game", "DisplayScriptStatUpdateMessage");
}

bool ScriptGame::IsGangWarFightingGoingOn() {
    Unimplemented("Game", "IsGangWarFightingGoingOn");
    return false;
}

void ScriptGame::SetGangWarsActive(bool) {
    Unimplemented("Game", "SetGangWarsActive");
}

bool ScriptGame::IsGangWarGoingOn() {
    Unimplemented("Game", "IsGangWarGoingOn");
    return false;
}

void ScriptGame::SetCanTriggerGangWarWhenOnAMission(bool) {
    Unimplemented("Game", "SetCanTriggerGangWarWhenOnAMission");
}

void ScriptGame::SetGangWarsTrainingMission(bool) {
    Unimplemented("Game", "SetGangWarsTrainingMission");
}

void ScriptGame::SetZoneForGangWarsTraining(std::string_view) {
    Unimplemented("Game", "SetZoneForGangWarsTraining");
}

void ScriptGame::SetSpecificZoneToTriggerGangWar(std::string_view) {
    Unimplemented("Game", "SetSpecificZoneToTriggerGangWar");
}

void ScriptGame::ClearSpecificZonesToTriggerGangWar() {
    Unimplemented("Game", "ClearSpecificZonesToTriggerGangWar");
}

void ScriptGame::SwitchRoadsOn(Vec3, Vec3) {
    Unimplemented("Game", "SwitchRoadsOn");
}

void ScriptGame::ClearAreaOfCars(Vec3, Vec3) {
    Unimplemented("Game", "ClearAreaOfCars");
}

void ScriptGame::ActivateInteriorPeds(bool) {
    Unimplemented("Game", "ActivateInteriorPeds");
}

void ScriptGame::SetEntryExitPlayerGroupWarping(float, float, float, bool) {
    Unimplemented("Game", "SetEntryExitPlayerGroupWarping");
}

void ScriptGame::SwitchStreaming(bool) {
    Unimplemented("Game", "SwitchStreaming");
}

void ScriptGame::ForceWeather(int) {
    Unimplemented("Game", "ForceWeather");
}

void ScriptGame::SetSwitch(Switch, bool) {
    Unimplemented("Game", "SetSwitch");
}

float ScriptGame::FindGroundZForCoord(float, float) {
    Unimplemented("Game", "FindGroundZForCoord");
    return 0.0f;
}

void ScriptGame::SetScriptLimitToGangSize(int) {
    Unimplemented("Game", "SetScriptLimitToGangSize");
}

int ScriptGame::GetPadState(int, int) {
    Unimplemented("Game", "GetPadState");
    return 0;
}

bool ScriptGame::JustOutOfFrontEnd() {
    Unimplemented("Game", "JustOutOfFrontEnd");
    return false;
}

}

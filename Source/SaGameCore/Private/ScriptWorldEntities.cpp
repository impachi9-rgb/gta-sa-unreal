// Neutral defaults of the interfaces in ScriptWorldEntities.h (each reports itself once).
#include "ScriptWorldEntities.h"

namespace sa::scm {

void ScriptPlayers::CreatePlayer(int, Vec3) {
    Unimplemented("Players", "CreatePlayer");
}

std::int32_t ScriptPlayers::GetPlayerChar(int) {
    Unimplemented("Players", "GetPlayerChar");
    return {};
}

std::int32_t ScriptPlayers::GetPlayerGroup(int) {
    Unimplemented("Players", "GetPlayerGroup");
    return {};
}

bool ScriptPlayers::IsPlayerPlaying(int) {
    Unimplemented("Players", "IsPlayerPlaying");
    return false;
}

void ScriptPlayers::SetPlayerControl(int, bool) {
    Unimplemented("Players", "SetPlayerControl");
}

bool ScriptPlayers::IsPlayerControlOn(int) {
    Unimplemented("Players", "IsPlayerControlOn");
    return false;
}

bool ScriptPlayers::CanPlayerStartMission(int) {
    Unimplemented("Players", "CanPlayerStartMission");
    return false;
}

void ScriptPlayers::BuildPlayerModel(int) {
    Unimplemented("Players", "BuildPlayerModel");
}

void ScriptPlayers::StoreClothesState() {
    Unimplemented("Players", "StoreClothesState");
}

void ScriptPlayers::GivePlayerClothesOutsideShop(int, std::string_view, std::string_view, int) {
    Unimplemented("Players", "GivePlayerClothesOutsideShop");
}

void ScriptPlayers::AddScore(int, std::int32_t) {
    Unimplemented("Players", "AddScore");
}

void ScriptPlayers::ClearWantedLevel(int) {
    Unimplemented("Players", "ClearWantedLevel");
}

void ScriptPlayers::SetNeverGetsTired(int, bool) {
    Unimplemented("Players", "SetNeverGetsTired");
}

void ScriptPlayers::MakeSafeForCutscene(int) {
    Unimplemented("Players", "MakeSafeForCutscene");
}

bool ScriptPlayers::IsWearing(int, int, std::string_view) {
    Unimplemented("Players", "IsWearing");
    return false;
}

void ScriptPlayers::SetFreeHealthCare(int, bool) {
    Unimplemented("Players", "SetFreeHealthCare");
}

void ScriptPlayers::ShutUp(int, bool) {
    Unimplemented("Players", "ShutUp");
}

int ScriptPlayers::GetWantedLevel(int) {
    Unimplemented("Players", "GetWantedLevel");
    return {};
}

bool ScriptPeds::IsDead(std::int32_t) {
    Unimplemented("Peds", "IsDead");
    return false;
}

void ScriptPeds::SetHeading(std::int32_t, float) {
    Unimplemented("Peds", "SetHeading");
}

bool ScriptPeds::Locate(std::int32_t, Vec3, Vec3, bool, int, bool) {
    Unimplemented("Peds", "Locate");
    return false;
}

bool ScriptPeds::IsInArea2D(std::int32_t, float, float, float, float, bool) {
    Unimplemented("Peds", "IsInArea2D");
    return false;
}

bool ScriptPeds::IsInModel(std::int32_t, int) {
    Unimplemented("Peds", "IsInModel");
    return false;
}

bool ScriptPeds::IsInVehicleKind(std::int32_t, int) {
    Unimplemented("Peds", "IsInVehicleKind");
    return false;
}

bool ScriptPeds::HasGotWeapon(std::int32_t, int) {
    Unimplemented("Peds", "HasGotWeapon");
    return false;
}

int ScriptPeds::GetAreaVisible(std::int32_t) {
    Unimplemented("Peds", "GetAreaVisible");
    return {};
}

bool ScriptPeds::LocateChar(std::int32_t, std::int32_t, Vec3, bool, int, bool) {
    Unimplemented("Peds", "LocateChar");
    return false;
}

bool ScriptPeds::LocateCar(std::int32_t, std::int32_t, Vec3, bool, int, bool) {
    Unimplemented("Peds", "LocateCar");
    return false;
}

bool ScriptPeds::LocateObject(std::int32_t, std::int32_t, Vec3, bool, int, bool) {
    Unimplemented("Peds", "LocateObject");
    return false;
}

std::int32_t ScriptPeds::Create(int, int, Vec3, bool) {
    Unimplemented("Peds", "Create");
    return {};
}

std::int32_t ScriptPeds::CreateInsideCar(std::int32_t, int, int, bool) {
    Unimplemented("Peds", "CreateInsideCar");
    return {};
}

std::int32_t ScriptPeds::CreateAsPassenger(std::int32_t, int, int, int, bool) {
    Unimplemented("Peds", "CreateAsPassenger");
    return {};
}

std::int32_t ScriptPeds::CreateRandomAsDriver(std::int32_t, bool) {
    Unimplemented("Peds", "CreateRandomAsDriver");
    return {};
}

std::int32_t ScriptPeds::CreateRandomAsPassenger(std::int32_t, int, bool) {
    Unimplemented("Peds", "CreateRandomAsPassenger");
    return {};
}

std::int32_t ScriptPeds::CreateRandom(Vec3, bool) {
    Unimplemented("Peds", "CreateRandom");
    return {};
}

int ScriptPeds::GetCurrentWeapon(std::int32_t) {
    Unimplemented("Peds", "GetCurrentWeapon");
    return 0;
}

bool ScriptPeds::IsWeaponTypeMelee(int type) {
    Unimplemented("Peds", "IsWeaponTypeMelee");
    return type == 0;
}

void ScriptPeds::Delete(std::int32_t) {
    Unimplemented("Peds", "Delete");
}

void ScriptPeds::RemoveElegantly(std::int32_t) {
    Unimplemented("Peds", "RemoveElegantly");
}

void ScriptPeds::MarkAsNoLongerNeeded(std::int32_t) {
    Unimplemented("Peds", "MarkAsNoLongerNeeded");
}

Vec3 ScriptPeds::GetCoordinates(std::int32_t) {
    Unimplemented("Peds", "GetCoordinates");
    return {};
}

void ScriptPeds::SetCoordinates(std::int32_t, Vec3) {
    Unimplemented("Peds", "SetCoordinates");
}

Vec3 ScriptPeds::GetOffsetInWorldCoords(std::int32_t, Vec3) {
    Unimplemented("Peds", "GetOffsetInWorldCoords");
    return {};
}

float ScriptPeds::GetHealth(std::int32_t) {
    Unimplemented("Peds", "GetHealth");
    return {};
}

void ScriptPeds::SetHealth(std::int32_t, int) {
    Unimplemented("Peds", "SetHealth");
}

void ScriptPeds::SetMaxHealth(std::int32_t, int) {
    Unimplemented("Peds", "SetMaxHealth");
}

std::int32_t ScriptPeds::GetCarCharIsIn(std::int32_t) {
    Unimplemented("Peds", "GetCarCharIsIn");
    return {};
}

bool ScriptPeds::IsInCar(std::int32_t, std::int32_t) {
    Unimplemented("Peds", "IsInCar");
    return false;
}

bool ScriptPeds::IsSittingInCar(std::int32_t, std::int32_t) {
    Unimplemented("Peds", "IsSittingInCar");
    return false;
}

bool ScriptPeds::IsOnAnyBike(std::int32_t) {
    Unimplemented("Peds", "IsOnAnyBike");
    return false;
}

void ScriptPeds::WarpFromCarToCoord(std::int32_t, Vec3) {
    Unimplemented("Peds", "WarpFromCarToCoord");
}

void ScriptPeds::WarpIntoCar(std::int32_t, std::int32_t) {
    Unimplemented("Peds", "WarpIntoCar");
}

void ScriptPeds::WarpIntoCarAsPassenger(std::int32_t, std::int32_t, int) {
    Unimplemented("Peds", "WarpIntoCarAsPassenger");
}

void ScriptPeds::FreezePositionAndDontLoadCollision(std::int32_t, bool) {
    Unimplemented("Peds", "FreezePositionAndDontLoadCollision");
}

void ScriptPeds::GiveWeapon(std::int32_t, int, int) {
    Unimplemented("Peds", "GiveWeapon");
}

void ScriptPeds::SetCurrentWeapon(std::int32_t, int) {
    Unimplemented("Peds", "SetCurrentWeapon");
}

void ScriptPeds::RemoveAllWeapons(std::int32_t) {
    Unimplemented("Peds", "RemoveAllWeapons");
}

void ScriptPeds::RemoveWeapon(std::int32_t, int) {
    Unimplemented("Peds", "RemoveWeapon");
}

void ScriptPeds::HideWeaponForScriptedCutscene(std::int32_t, bool) {
    Unimplemented("Peds", "HideWeaponForScriptedCutscene");
}

void ScriptPeds::Set(std::int32_t, Setting, std::int32_t) {
    Unimplemented("Peds", "Set");
}

void ScriptPeds::SetAnimGroup(std::int32_t, std::string_view) {
    Unimplemented("Peds", "SetAnimGroup");
}

void ScriptPeds::SetRelationship(std::int32_t, int, int) {
    Unimplemented("Peds", "SetRelationship");
}

bool ScriptPeds::IsPlayingAnim(std::int32_t, std::string_view) {
    Unimplemented("Peds", "IsPlayingAnim");
    return false;
}

float ScriptPeds::GetAnimCurrentTime(std::int32_t, std::string_view) {
    Unimplemented("Peds", "GetAnimCurrentTime");
    return {};
}

void ScriptPeds::LookAtChar(std::int32_t, std::int32_t, int) {
    Unimplemented("Peds", "LookAtChar");
}

void ScriptPeds::LookAtVehicle(std::int32_t, std::int32_t, int) {
    Unimplemented("Peds", "LookAtVehicle");
}

void ScriptPeds::LookAtCoord(std::int32_t, Vec3, int) {
    Unimplemented("Peds", "LookAtCoord");
}

void ScriptPeds::ClearLookAt(std::int32_t) {
    Unimplemented("Peds", "ClearLookAt");
}

void ScriptPeds::ClearTasks(std::int32_t) {
    Unimplemented("Peds", "ClearTasks");
}

void ScriptPeds::ClearTasksImmediately(std::int32_t) {
    Unimplemented("Peds", "ClearTasksImmediately");
}

void ScriptPeds::DropObject(std::int32_t, bool) {
    Unimplemented("Peds", "DropObject");
}

std::int32_t ScriptPeds::Say(std::int32_t, int) {
    Unimplemented("Peds", "Say");
    return {};
}

void ScriptPeds::StartFacialTalk(std::int32_t, int) {
    Unimplemented("Peds", "StartFacialTalk");
}

void ScriptPeds::StopFacialTalk(std::int32_t) {
    Unimplemented("Peds", "StopFacialTalk");
}

void ScriptPeds::ShutUpForScriptedSpeech(std::int32_t, bool) {
    Unimplemented("Peds", "ShutUpForScriptedSpeech");
}

void ScriptPeds::SetProofs(std::int32_t, bool, bool, bool, bool, bool) {
    Unimplemented("Peds", "SetProofs");
}

std::int32_t ScriptPeds::GetAmmoInWeapon(std::int32_t, int) {
    Unimplemented("Peds", "GetAmmoInWeapon");
    return {};
}

bool ScriptPeds::IsOnFoot(std::int32_t) {
    Unimplemented("Peds", "IsOnFoot");
    return false;
}

bool ScriptPeds::IsSwimming(std::int32_t) {
    Unimplemented("Peds", "IsSwimming");
    return false;
}

int ScriptVehicles::GetCollidedEntityTypes(std::int32_t, std::uint8_t[6]) {
    Unimplemented("Vehicles", "GetCollidedEntityTypes");
    return -1;
}

Vec3 ScriptVehicles::GetOffsetInWorldCoords(std::int32_t, Vec3) {
    Unimplemented("Vehicles", "GetOffsetInWorldCoords");
    return {};
}

void ScriptVehicles::OpenDoor(std::int32_t, int) {
    Unimplemented("Vehicles", "OpenDoor");
}

void ScriptVehicles::PopPanel(std::int32_t, int, bool) {
    Unimplemented("Vehicles", "PopPanel");
}

void ScriptVehicles::FixPanel(std::int32_t, int) {
    Unimplemented("Vehicles", "FixPanel");
}

void ScriptVehicles::PopBoot(std::int32_t) {
    Unimplemented("Vehicles", "PopBoot");
}

void ScriptTasks::DestroyCar(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "DestroyCar");
}

void ScriptTasks::GoToCoordWhileShooting(std::int32_t, Vec3, int, float, float, std::int32_t) {
    Unimplemented("Tasks", "GoToCoordWhileShooting");
}

void ScriptTasks::WeaponRoll(std::int32_t, int) {
    Unimplemented("Tasks", "WeaponRoll");
}

void ScriptTasks::FleeChar(std::int32_t, std::int32_t, float, int) {
    Unimplemented("Tasks", "FleeChar");
}

void ScriptTasks::CarTempAction(std::int32_t, std::int32_t, int, int) {
    Unimplemented("Tasks", "CarTempAction");
}

void ScriptPlayers::TakeBestStunts(int, std::int32_t stats[6]) {
    Unimplemented("Players", "TakeBestStunts");
    for (int i = 0; i < 6; ++i) {
        stats[i] = 0;
    }
}

void ScriptPlayers::SetEverybodyIgnorePlayer(int, bool) {
    Unimplemented("Players", "SetEverybodyIgnorePlayer");
}

bool ScriptPeds::IsTalking(std::int32_t) {
    Unimplemented("Peds", "IsTalking");
    return false;
}

bool ScriptPeds::HasBeenDamagedByChar(std::int32_t, std::int32_t) {
    Unimplemented("Peds", "HasBeenDamagedByChar");
    return false;
}

bool ScriptPeds::IsRespondingToEvent(std::int32_t, int) {
    Unimplemented("Peds", "IsRespondingToEvent");
    return false;
}

void ScriptPeds::DisableSpeech(std::int32_t, bool) {
    Unimplemented("Peds", "DisableSpeech");
}

void ScriptPeds::EnableSpeech(std::int32_t) {
    Unimplemented("Peds", "EnableSpeech");
}

bool ScriptPeds::IsInArea3D(std::int32_t, Vec3, Vec3, bool) {
    Unimplemented("Peds", "IsInArea3D");
    return false;
}

bool ScriptVehicles::IsDead(std::int32_t) {
    Unimplemented("Vehicles", "IsDead");
    return false;
}

bool ScriptVehicles::Exists(std::int32_t) {
    Unimplemented("Vehicles", "Exists");
    return false;
}

std::int32_t ScriptVehicles::Create(int, Vec3, bool) {
    Unimplemented("Vehicles", "Create");
    return {};
}

void ScriptVehicles::Delete(std::int32_t) {
    Unimplemented("Vehicles", "Delete");
}

void ScriptVehicles::MarkAsNoLongerNeeded(std::int32_t) {
    Unimplemented("Vehicles", "MarkAsNoLongerNeeded");
}

Vec3 ScriptVehicles::GetCoordinates(std::int32_t) {
    Unimplemented("Vehicles", "GetCoordinates");
    return {};
}

void ScriptVehicles::SetCoordinates(std::int32_t, Vec3) {
    Unimplemented("Vehicles", "SetCoordinates");
}

void ScriptVehicles::SetHeading(std::int32_t, float) {
    Unimplemented("Vehicles", "SetHeading");
}

void ScriptVehicles::TurnToFaceCoord(std::int32_t, float, float) {
    Unimplemented("Vehicles", "TurnToFaceCoord");
}

bool ScriptVehicles::Locate(std::int32_t, Vec3, Vec3, bool, bool) {
    Unimplemented("Vehicles", "Locate");
    return false;
}

bool ScriptVehicles::IsInWater(std::int32_t) {
    Unimplemented("Vehicles", "IsInWater");
    return false;
}

bool ScriptVehicles::IsOnScreen(std::int32_t) {
    Unimplemented("Vehicles", "IsOnScreen");
    return false;
}

bool ScriptVehicles::IsWaitingForWorldCollision(std::int32_t) {
    Unimplemented("Vehicles", "IsWaitingForWorldCollision");
    return false;
}

bool ScriptVehicles::IsOnAllWheels(std::int32_t) {
    Unimplemented("Vehicles", "IsOnAllWheels");
    return false;
}

std::optional<bool> ScriptVehicles::IsCarUpsideDown(std::int32_t) {
    Unimplemented("Vehicles", "IsCarUpsideDown");
    return std::nullopt;
}

sa::StuckCarServices* ScriptVehicles::StuckCarWorld() {
    Unimplemented("Vehicles", "StuckCarWorld");
    return nullptr;
}

int ScriptVehicles::GetCreatedBy(std::int32_t) {
    Unimplemented("Vehicles", "GetCreatedBy");
    return {};
}

void ScriptVehicles::SetCreatedBy(std::int32_t, int) {
    Unimplemented("Vehicles", "SetCreatedBy");
}

void ScriptVehicles::RemoveFromInterestingVehicleList(std::int32_t) {
    Unimplemented("Vehicles", "RemoveFromInterestingVehicleList");
}

void ScriptVehicles::ReturnToRandomTraffic(std::int32_t) {
    Unimplemented("Vehicles", "ReturnToRandomTraffic");
}

void ScriptVehicles::Set(std::int32_t, Setting, std::int32_t) {
    Unimplemented("Vehicles", "Set");
}

void ScriptVehicles::ChangeColour(std::int32_t, int, int) {
    Unimplemented("Vehicles", "ChangeColour");
}

void ScriptVehicles::SetForwardSpeed(std::int32_t, float) {
    Unimplemented("Vehicles", "SetForwardSpeed");
}

void ScriptVehicles::CloseAllDoors(std::int32_t) {
    Unimplemented("Vehicles", "CloseAllDoors");
}

void ScriptVehicles::FixDoor(std::int32_t, int) {
    Unimplemented("Vehicles", "FixDoor");
}

void ScriptVehicles::FreezePositionAndDontLoadCollision(std::int32_t, bool, bool) {
    Unimplemented("Vehicles", "FreezePositionAndDontLoadCollision");
}

void ScriptVehicles::ExplodeInCutscene(std::int32_t) {
    Unimplemented("Vehicles", "ExplodeInCutscene");
}

void ScriptVehicles::StartPlayback(std::int32_t, int) {
    Unimplemented("Vehicles", "StartPlayback");
}

void ScriptVehicles::StopPlayback(std::int32_t) {
    Unimplemented("Vehicles", "StopPlayback");
}

bool ScriptVehicles::IsPlaybackGoingOn(std::int32_t) {
    Unimplemented("Vehicles", "IsPlaybackGoingOn");
    return false;
}

void ScriptVehicles::SetPlaybackSpeed(std::int32_t, float) {
    Unimplemented("Vehicles", "SetPlaybackSpeed");
}

std::int32_t ScriptVehicles::CreateMissionTrain(int, Vec3, bool) {
    Unimplemented("Vehicles", "CreateMissionTrain");
    return {};
}

void ScriptVehicles::DeleteMissionTrains() {
    Unimplemented("Vehicles", "DeleteMissionTrains");
}

void ScriptVehicles::SetTrainSpeed(std::int32_t, float) {
    Unimplemented("Vehicles", "SetTrainSpeed");
}

void ScriptVehicles::SetTrainCruiseSpeed(std::int32_t, float) {
    Unimplemented("Vehicles", "SetTrainCruiseSpeed");
}

int ScriptVehicles::GetMaximumNumberOfPassengers(std::int32_t) {
    Unimplemented("Vehicles", "GetMaximumNumberOfPassengers");
    return {};
}

std::int32_t ScriptObjects::Create(int, Vec3, bool) {
    Unimplemented("Objects", "Create");
    return {};
}

float ScriptObjects::GetHeading(std::int32_t) {
    Unimplemented("Objects", "GetHeading");
    return {};
}

void ScriptObjects::SetHeading(std::int32_t, float) {
    Unimplemented("Objects", "SetHeading");
}

Vec3 ScriptObjects::GetCoordinates(std::int32_t) {
    Unimplemented("Objects", "GetCoordinates");
    return {};
}

void ScriptObjects::SetCoordinates(std::int32_t, Vec3) {
    Unimplemented("Objects", "SetCoordinates");
}

Vec3 ScriptObjects::GetOffsetInWorldCoords(std::int32_t, Vec3) {
    Unimplemented("Objects", "GetOffsetInWorldCoords");
    return {};
}

void ScriptObjects::DontRemove(std::int32_t) {
    Unimplemented("Objects", "DontRemove");
}

void ScriptObjects::Rotate(std::int32_t, float, float, bool) {
    Unimplemented("Objects", "Rotate");
}

void ScriptObjects::SetRotation(std::int32_t, Vec3) {
    Unimplemented("Objects", "SetRotation");
}

void ScriptObjects::SetDynamic(std::int32_t, bool) {
    Unimplemented("Objects", "SetDynamic");
}

void ScriptObjects::FreezePosition(std::int32_t, bool) {
    Unimplemented("Objects", "FreezePosition");
}

void ScriptObjects::SetAreaVisible(std::int32_t, int) {
    Unimplemented("Objects", "SetAreaVisible");
}

void ScriptObjects::SetVisible(std::int32_t, bool) {
    Unimplemented("Objects", "SetVisible");
}

void ScriptObjects::SetCollisionDamageEffect(std::int32_t, bool) {
    Unimplemented("Objects", "SetCollisionDamageEffect");
}

void ScriptObjects::SetProofs(std::int32_t, bool, bool, bool, bool, bool) {
    Unimplemented("Objects", "SetProofs");
}

void ScriptObjects::ConnectLods(std::int32_t, std::int32_t) {
    Unimplemented("Objects", "ConnectLods");
}

void ScriptObjects::SetVisibilityOfClosestObjectOfType(Vec3, float, int, bool) {
    Unimplemented("Objects", "SetVisibilityOfClosestObjectOfType");
}

bool ScriptObjects::Exists(std::int32_t) {
    Unimplemented("Objects", "Exists");
    return false;
}

void ScriptObjects::Delete(std::int32_t) {
    Unimplemented("Objects", "Delete");
}

void ScriptObjects::AttachToObject(std::int32_t, std::int32_t, Vec3, Vec3) {
    Unimplemented("Objects", "AttachToObject");
}

bool ScriptObjects::Slide(std::int32_t, Vec3, Vec3, bool) {
    Unimplemented("Objects", "Slide");
    return false;
}

bool ScriptObjects::Locate(std::int32_t, Vec3, Vec3, bool, bool) {
    Unimplemented("Objects", "Locate");
    return false;
}

void ScriptTasks::ToggleDuck(std::int32_t, bool) {
    Unimplemented("Tasks", "ToggleDuck");
}

void ScriptTasks::StandStill(std::int32_t, int) {
    Unimplemented("Tasks", "StandStill");
}

void ScriptTasks::EnterCarAsPassenger(std::int32_t, std::int32_t, int, int) {
    Unimplemented("Tasks", "EnterCarAsPassenger");
}

void ScriptTasks::EnterCarAsDriver(std::int32_t, std::int32_t, int) {
    Unimplemented("Tasks", "EnterCarAsDriver");
}

void ScriptTasks::LeaveCar(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "LeaveCar");
}

void ScriptTasks::LeaveCarImmediately(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "LeaveCarImmediately");
}

void ScriptTasks::LeaveAnyCar(std::int32_t) {
    Unimplemented("Tasks", "LeaveAnyCar");
}

void ScriptTasks::CarDriveToCoord(std::int32_t, std::int32_t, Vec3, float, int, int, int) {
    Unimplemented("Tasks", "CarDriveToCoord");
}

void ScriptTasks::CarDriveWander(std::int32_t, std::int32_t, float, int) {
    Unimplemented("Tasks", "CarDriveWander");
}

void ScriptTasks::CarMission(std::int32_t, std::int32_t, std::int32_t, int, float, int) {
    Unimplemented("Tasks", "CarMission");
}

void ScriptTasks::GoStraightToCoord(std::int32_t, Vec3, int, int) {
    Unimplemented("Tasks", "GoStraightToCoord");
}

void ScriptTasks::GoToCoordAnyMeans(std::int32_t, Vec3, int, std::int32_t) {
    Unimplemented("Tasks", "GoToCoordAnyMeans");
}

void ScriptTasks::FlushRoute() {
    Unimplemented("Tasks", "FlushRoute");
}

void ScriptTasks::ExtendRoute(Vec3) {
    Unimplemented("Tasks", "ExtendRoute");
}

void ScriptTasks::FollowPointRoute(std::int32_t, int, int) {
    Unimplemented("Tasks", "FollowPointRoute");
}

void ScriptTasks::KillCharOnFoot(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "KillCharOnFoot");
}

void ScriptTasks::KillCharOnFootWhileDucking(std::int32_t, std::int32_t, int, int, int) {
    Unimplemented("Tasks", "KillCharOnFootWhileDucking");
}

void ScriptTasks::TurnCharToFaceChar(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "TurnCharToFaceChar");
}

void ScriptTasks::ShootAtCoord(std::int32_t, Vec3, int) {
    Unimplemented("Tasks", "ShootAtCoord");
}

void ScriptTasks::DiveAndGetUp(std::int32_t, float, float, int) {
    Unimplemented("Tasks", "DiveAndGetUp");
}

void ScriptTasks::DriveBy(std::int32_t, std::int32_t, std::int32_t, Vec3, float, int, bool, int) {
    Unimplemented("Tasks", "DriveBy");
}

void ScriptTasks::PlayAnim(std::int32_t, std::string_view, std::string_view, float, bool, bool, bool, bool, int, bool) {
    Unimplemented("Tasks", "PlayAnim");
}

void ScriptTasks::PickUpObject(std::int32_t, std::int32_t, Vec3, int, int, std::string_view, std::string_view, int) {
    Unimplemented("Tasks", "PickUpObject");
}

std::int32_t ScriptTasks::OpenSequence(std::int32_t, bool) {
    Unimplemented("Tasks", "OpenSequence");
    return {};
}

void ScriptTasks::CloseSequence(std::int32_t) {
    Unimplemented("Tasks", "CloseSequence");
}

void ScriptTasks::PerformSequence(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "PerformSequence");
}

void ScriptTasks::ClearSequence(std::int32_t) {
    Unimplemented("Tasks", "ClearSequence");
}

int ScriptTasks::GetScriptTaskStatus(std::int32_t, int) {
    Unimplemented("Tasks", "GetScriptTaskStatus");
    return {};
}

void ScriptTasks::WanderStandard(std::int32_t) {
    Unimplemented("Tasks", "WanderStandard");
}

void ScriptTasks::ChatWithChar(std::int32_t, std::int32_t, bool, int) {
    Unimplemented("Tasks", "ChatWithChar");
}

void ScriptTasks::GotoCharOffset(std::int32_t, std::int32_t, int, float, float) {
    Unimplemented("Tasks", "GotoCharOffset");
}

void ScriptTasks::WarpCharIntoCarAsDriver(std::int32_t, std::int32_t) {
    Unimplemented("Tasks", "WarpCharIntoCarAsDriver");
}

void ScriptTasks::SetSequenceToRepeat(std::int32_t, bool) {
    Unimplemented("Tasks", "SetSequenceToRepeat");
}

int ScriptTasks::GetSequenceProgress(std::int32_t) {
    Unimplemented("Tasks", "GetSequenceProgress");
    return {};
}

void ScriptPlayers::SetDrunkenness(int, int) {
    Unimplemented("Players", "SetDrunkenness");
}

void ScriptPlayers::SetGroupRecruitment(int, bool) {
    Unimplemented("Players", "SetGroupRecruitment");
}

void ScriptPlayers::MakeRoomInGroupForMissionPeds(int) {
    Unimplemented("Players", "MakeRoomInGroupForMissionPeds");
}

void ScriptPlayers::SetGroupToFollowAlways(int, bool) {
    Unimplemented("Players", "SetGroupToFollowAlways");
}

bool ScriptPlayers::IsTargettingObject(int, std::int32_t) {
    Unimplemented("Players", "IsTargettingObject");
    return false;
}

bool ScriptPeds::Exists(std::int32_t) {
    Unimplemented("Peds", "Exists");
    return false;
}

void ScriptPeds::SetGroupMember(std::int32_t, std::int32_t) {
    Unimplemented("Peds", "SetGroupMember");
}

void ScriptPeds::RemoveFromGroup(std::int32_t) {
    Unimplemented("Peds", "RemoveFromGroup");
}

void ScriptPeds::SetHasUsedEntryExit(std::int32_t, float, float, float) {
    Unimplemented("Peds", "SetHasUsedEntryExit");
}

bool ScriptPeds::IsHeadMissing(std::int32_t) {
    Unimplemented("Peds", "IsHeadMissing");
    return false;
}

void ScriptPeds::FreezePosition(std::int32_t, bool) {
    Unimplemented("Peds", "FreezePosition");
}

void ScriptPeds::SetAmmo(std::int32_t, int, int) {
    Unimplemented("Peds", "SetAmmo");
}

float ScriptVehicles::GetHealth(std::int32_t) {
    Unimplemented("Vehicles", "GetHealth");
    return 0.0f;
}

void ScriptVehicles::SetProofs(std::int32_t, bool, bool, bool, bool, bool) {
    Unimplemented("Vehicles", "SetProofs");
}

void ScriptVehicles::FreezePosition(std::int32_t, bool) {
    Unimplemented("Vehicles", "FreezePosition");
}

void ScriptObjects::SetTargettable(std::int32_t, bool) {
    Unimplemented("Objects", "SetTargettable");
}

bool ScriptObjects::HasBeenDamaged(std::int32_t) {
    Unimplemented("Objects", "HasBeenDamaged");
    return false;
}

void ScriptObjects::Break(std::int32_t, bool) {
    Unimplemented("Objects", "Break");
}

void ScriptTasks::LookAbout(std::int32_t, int) {
    Unimplemented("Tasks", "LookAbout");
}

void ScriptTasks::DieNamedAnim(std::int32_t, std::string_view, std::string_view, float, int) {
    Unimplemented("Tasks", "DieNamedAnim");
}

void ScriptTasks::Die(std::int32_t) {
    Unimplemented("Tasks", "Die");
}

void ScriptTasks::SmartFleeChar(std::int32_t, std::int32_t, float, int) {
    Unimplemented("Tasks", "SmartFleeChar");
}

void ScriptTasks::AchieveHeading(std::int32_t, float) {
    Unimplemented("Tasks", "AchieveHeading");
}

void ScriptTasks::LookAtObject(std::int32_t, std::int32_t, int) {
    Unimplemented("Tasks", "LookAtObject");
}

void ScriptTasks::UseMobilePhone(std::int32_t, bool) {
    Unimplemented("Tasks", "UseMobilePhone");
}

}

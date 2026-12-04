// Commands on peds, vehicles, objects and players that the first missions (INTRO, INTRO1,
// INTRO2) reach. Parameter layouts as gta_sa.exe 1.0 US reads them; entities a mission script
// creates go on CTheScripts::MissionCleanUp exactly where the executable's cases put them.
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

constexpr std::uint8_t kCleanupVehicle = 1;
constexpr std::uint8_t kCleanupPed = 2;
constexpr std::uint8_t kCleanupObject = 3;

void Created(ScriptVm& vm, RunningScript& s, std::int32_t handle, std::uint8_t type) {
    Store(vm, s, {handle});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(handle, type);
    }
}

void Released(ScriptVm& vm, RunningScript& s, std::int32_t handle, std::uint8_t type) {
    if (s.usesMissionCleanup) {
        vm.RemoveFromMissionCleanup(handle, type);
    }
}

// 0x009A CREATE_CHAR pedType model x y z -> ped (C5 S1, case 0x46754F).
CMD(CreateChar) {
    vm.CollectParameters(s, 5);
    Created(vm, s, vm.world.peds->Create(I(vm, 0), I(vm, 1), V3(vm, 2), s.usesMissionCleanup), kCleanupPed);
    return R::Continue;
}

// 0x0129 CREATE_CHAR_INSIDE_CAR car pedType model -> ped (C3 S1).
CMD(CreateCharInsideCar) {
    vm.CollectParameters(s, 3);
    Created(vm, s, vm.world.peds->CreateInsideCar(I(vm, 0), I(vm, 1), I(vm, 2), s.usesMissionCleanup), kCleanupPed);
    return R::Continue;
}

// 0x01C8 CREATE_CHAR_AS_PASSENGER car pedType model seat -> ped (C4 S1).
CMD(CreateCharAsPassenger) {
    vm.CollectParameters(s, 4);
    Created(vm, s, vm.world.peds->CreateAsPassenger(I(vm, 0), I(vm, 1), I(vm, 2), I(vm, 3), s.usesMissionCleanup),
        kCleanupPed);
    return R::Continue;
}

// 0x0560 CREATE_RANDOM_CHAR_AS_DRIVER car -> ped (C1 S1).
CMD(CreateRandomCharAsDriver) {
    vm.CollectParameters(s, 1);
    Created(vm, s, vm.world.peds->CreateRandomAsDriver(I(vm, 0), s.usesMissionCleanup), kCleanupPed);
    return R::Continue;
}

// 0x009B DELETE_CHAR, 0x034F REMOVE_CHAR_ELEGANTLY, 0x01C2 MARK_CHAR_AS_NO_LONGER_NEEDED (C1).
CMD(ReleaseChar) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    if (command == 0x009B) {
        vm.world.peds->Delete(ped);
    } else if (command == 0x034F) {
        vm.world.peds->RemoveElegantly(ped);
    } else {
        vm.world.peds->MarkAsNoLongerNeeded(ped);
    }
    Released(vm, s, ped, kCleanupPed);
    return R::Continue;
}

// 0x00A5 CREATE_CAR model x y z -> car (C4 S1): CCarCtrl::CreateCarForScript puts a mission
// script's car on the cleanup list itself.
CMD(CreateCar) {
    vm.CollectParameters(s, 4);
    Created(vm, s, vm.world.vehicles->Create(I(vm, 0), V3(vm, 1), s.usesMissionCleanup), kCleanupVehicle);
    return R::Continue;
}

// 0x00A6 DELETE_CAR, 0x01C3 MARK_CAR_AS_NO_LONGER_NEEDED (C1).
CMD(ReleaseCar) {
    vm.CollectParameters(s, 1);
    if (command == 0x00A6) {
        vm.world.vehicles->Delete(I(vm, 0));
    } else {
        vm.world.vehicles->MarkAsNoLongerNeeded(I(vm, 0));
    }
    Released(vm, s, I(vm, 0), kCleanupVehicle);
    return R::Continue;
}

// 0x0108 DELETE_OBJECT object (C1).
CMD(DeleteObject) {
    vm.CollectParameters(s, 1);
    vm.world.objects->Delete(I(vm, 0));
    Released(vm, s, I(vm, 0), kCleanupObject);
    return R::Continue;
}

// 0x00A0 GET_CHAR_COORDINATES ped -> x y z (C1 S3); 0x00AA GET_CAR_COORDINATES.
CMD(GetCoordinates) {
    vm.CollectParameters(s, 1);
    const Vec3 at = command == 0x00A0 ? vm.world.peds->GetCoordinates(I(vm, 0))
                                      : vm.world.vehicles->GetCoordinates(I(vm, 0));
    Store(vm, s, {Bits(at.x), Bits(at.y), Bits(at.z)});
    return R::Continue;
}

// 0x00A1 SET_CHAR_COORDINATES ped x y z (C4); 0x00AB SET_CAR_COORDINATES.
CMD(SetCoordinates) {
    vm.CollectParameters(s, 4);
    if (command == 0x00A1) {
        vm.world.peds->SetCoordinates(I(vm, 0), V3(vm, 1));
    } else {
        // CCarCtrl::SetCoordsOfScriptCar (0x4342A0) clears the car's stuck flag
        // (CStuckCarCheck::ClearStuckFlagForCar) before it moves the car.
        vm.stuckCars.ClearStuckFlagForCar(I(vm, 0));
        vm.world.vehicles->SetCoordinates(I(vm, 0), V3(vm, 1));
    }
    return R::Continue;
}

// 0x04C4 GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS ped dx dy dz -> x y z (C4 S3).
CMD(GetOffsetFromChar) {
    vm.CollectParameters(s, 4);
    const Vec3 at = vm.world.peds->GetOffsetInWorldCoords(I(vm, 0), V3(vm, 1));
    Store(vm, s, {Bits(at.x), Bits(at.y), Bits(at.z)});
    return R::Continue;
}

// 0x00D9 STORE_CAR_CHAR_IS_IN ped -> car (C1 S1, case 0x46947D). For a mission script a new
// car becomes CTheScripts::StoreVehicleIndex: the previous one, if the command had taken it
// from traffic, goes back to it and off the cleanup list; a random or parked car becomes a
// mission car on the list. The stored index is written either way, so a script without
// mission cleanup gets the last car stored, not the one the ped is in.
CMD(StoreCarCharIsIn) {
    vm.CollectParameters(s, 1);
    ScriptVehicles& cars = *vm.world.vehicles;
    const std::int32_t car = vm.world.peds->GetCarCharIsIn(I(vm, 0));
    if (car != vm.storeVehicleIndex && s.usesMissionCleanup) {
        const std::int32_t old = vm.storeVehicleIndex;
        if (cars.Exists(old)) {
            cars.RemoveFromInterestingVehicleList(old);
            if (cars.GetCreatedBy(old) == 2 && vm.storeVehicleWasRandom) {
                cars.ReturnToRandomTraffic(old);
                vm.RemoveFromMissionCleanup(old, kCleanupVehicle);
            }
        }
        vm.storeVehicleIndex = car;
        switch (cars.GetCreatedBy(car)) {
        case 1:
        case 3:
            cars.SetCreatedBy(car, 2);
            vm.storeVehicleWasRandom = true;
            vm.AddToMissionCleanup(car, kCleanupVehicle);
            break;
        case 2:
        case 4:
            vm.storeVehicleWasRandom = false;
            break;
        default:
            break;
        }
    }
    Store(vm, s, {vm.storeVehicleIndex});
    return R::Continue;
}

// 0x00DB IS_CHAR_IN_CAR ped car, 0x0448 IS_CHAR_SITTING_IN_CAR (C2).
CMD(IsCharInCar) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, command == 0x00DB ? vm.world.peds->IsInCar(I(vm, 0), I(vm, 1))
                                              : vm.world.peds->IsSittingInCar(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x047A IS_CHAR_ON_ANY_BIKE ped (C1).
CMD(IsCharOnAnyBike) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.peds->IsOnAnyBike(I(vm, 0)));
    return R::Continue;
}

// LOCATE_CHAR_*_CHAR (CRunningScript::LocateCharCharCommand): 2D ped other rx ry highlight
// (C5) for 0x00F2..0x00F4, 3D ped other rx ry rz highlight (C6) for 0x0104..0x0106.
CMD(LocateCharChar) {
    const bool threeD = command >= 0x0104;
    vm.CollectParameters(s, threeD ? 6 : 5);
    const Vec3 radius = threeD ? V3(vm, 2) : Vec3{F(vm, 2), F(vm, 3), 0.0f};
    const int mode = command - (threeD ? 0x0104 : 0x00F2);
    vm.UpdateCompareFlag(s, vm.world.peds->LocateChar(I(vm, 0), I(vm, 1), radius, threeD, mode,
        I(vm, threeD ? 5 : 4) != 0));
    return R::Continue;
}

// 0x01AD LOCATE_CAR_2D car x y rx ry highlight (C6), 0x01AF LOCATE_CAR_3D (C8)
// (CRunningScript::LocateCarCommand).
CMD(LocateCar) {
    const bool threeD = command == 0x01AF;
    vm.CollectParameters(s, threeD ? 8 : 6);
    const Vec3 at = threeD ? V3(vm, 1) : Vec3{F(vm, 1), F(vm, 2), 0.0f};
    const Vec3 radius = threeD ? V3(vm, 4) : Vec3{F(vm, 3), F(vm, 4), 0.0f};
    vm.UpdateCompareFlag(s, vm.world.vehicles->Locate(I(vm, 0), at, radius, threeD, I(vm, threeD ? 7 : 5) != 0));
    return R::Continue;
}

// 0x0184 IS_CHAR_HEALTH_GREATER ped health (C2, case 0x47CE23): true only when the ped's
// health is strictly above (float)health; NaN answers false.
CMD(IsCharHealthGreater) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, static_cast<float>(I(vm, 1)) < vm.world.peds->GetHealth(I(vm, 0)));
    return R::Continue;
}

// 0x0223 SET_CHAR_HEALTH ped health, 0x08AF SET_CHAR_MAX_HEALTH (C2).
CMD(SetCharHealth) {
    vm.CollectParameters(s, 2);
    if (command == 0x0223) {
        vm.world.peds->SetHealth(I(vm, 0), I(vm, 1));
    } else {
        vm.world.peds->SetMaxHealth(I(vm, 0), I(vm, 1));
    }
    return R::Continue;
}

// Ped switches with no other effect in the case (C2: ped value).
CMD(SetCharSetting) {
    vm.CollectParameters(s, 2);
    using S = ScriptPeds::Setting;
    S setting{};
    switch (command) {
    case 0x02E2: setting = S::Accuracy; break;
    case 0x0350: setting = S::StayInSamePlace; break;
    case 0x039E: setting = S::CantBeDraggedOut; break;
    case 0x0446: setting = S::SuffersCriticalHits; break;
    case 0x0526: setting = S::StayInCarWhenJacked; break;
    case 0x0568: setting = S::NeverTargetted; break;
    case 0x060B: setting = S::DecisionMaker; break;
    case 0x07DD: setting = S::ShootRate; break;
    case 0x0860: setting = S::AreaVisible; break;
    case 0x08C6: setting = S::CanBeKnockedOffBike; break;
    default: setting = S::GetOutUpsideDownCar; break;
    }
    vm.world.peds->Set(I(vm, 0), setting, I(vm, 1));
    return R::Continue;
}

// Car switches with no other effect in the case (C2: car value).
CMD(SetCarSetting) {
    vm.CollectParameters(s, 2);
    using S = ScriptVehicles::Setting;
    S setting{};
    switch (command) {
    case 0x020A: setting = S::DoorsLocked; break;
    case 0x0224: setting = S::Health; break;
    case 0x03F5: setting = S::CanBeDamaged; break;
    case 0x04E0: setting = S::StraightLineDistance; break;
    case 0x053F: setting = S::CanBurstTyres; break;
    case 0x0587: setting = S::LoadCollision; break;
    case 0x067F: setting = S::ForceLights; break;
    case 0x0852: setting = S::CanBeVisiblyDamaged; break;
    case 0x03AB: setting = S::Strong; break;
    case 0x03ED: setting = S::UpsideDownNotDamaged; break;
    case 0x0840: setting = S::AreaVisible; break;
    default: setting = S::Collision; break;
    }
    vm.world.vehicles->Set(I(vm, 0), setting, I(vm, 1));
    return R::Continue;
}

// 0x01B2 GIVE_WEAPON_TO_CHAR ped weapon ammo (C3).
CMD(GiveWeaponToChar) {
    vm.CollectParameters(s, 3);
    vm.world.peds->GiveWeapon(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x01B9 SET_CURRENT_CHAR_WEAPON, 0x0555 REMOVE_WEAPON_FROM_CHAR, 0x06AB
// HIDE_CHAR_WEAPON_FOR_SCRIPTED_CUTSCENE ped value (C2); 0x048F REMOVE_ALL_CHAR_WEAPONS (C1).
CMD(CharWeapon) {
    vm.CollectParameters(s, command == 0x048F ? 1 : 2);
    ScriptPeds& peds = *vm.world.peds;
    switch (command) {
    case 0x01B9: peds.SetCurrentWeapon(I(vm, 0), I(vm, 1)); break;
    case 0x0555: peds.RemoveWeapon(I(vm, 0), I(vm, 1)); break;
    case 0x06AB: peds.HideWeaponForScriptedCutscene(I(vm, 0), I(vm, 1) != 0); break;
    default: peds.RemoveAllWeapons(I(vm, 0)); break;
    }
    return R::Continue;
}

// 0x0362 WARP_CHAR_FROM_CAR_TO_COORD ped x y z (C4).
CMD(WarpCharFromCarToCoord) {
    vm.CollectParameters(s, 4);
    vm.world.peds->WarpFromCarToCoord(I(vm, 0), V3(vm, 1));
    return R::Continue;
}

// 0x036A WARP_CHAR_INTO_CAR ped car (C2); 0x0430 ..._AS_PASSENGER ped car seat (C3).
CMD(WarpCharIntoCar) {
    if (command == 0x036A) {
        vm.CollectParameters(s, 2);
        vm.world.peds->WarpIntoCar(I(vm, 0), I(vm, 1));
    } else {
        vm.CollectParameters(s, 3);
        vm.world.peds->WarpIntoCarAsPassenger(I(vm, 0), I(vm, 1), I(vm, 2));
    }
    return R::Continue;
}

// 0x0574 FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION, 0x0575 the ped form (C2).
CMD(FreezePosition) {
    vm.CollectParameters(s, 2);
    if (command == 0x0574) {
        // The case also sets m_bIsStaticWaitingForCollision when its script is a mission (+0xC6).
        vm.world.vehicles->FreezePositionAndDontLoadCollision(I(vm, 0), I(vm, 1) != 0, s.isMission);
    } else {
        vm.world.peds->FreezePositionAndDontLoadCollision(I(vm, 0), I(vm, 1) != 0);
    }
    return R::Continue;
}

// 0x0245 SET_ANIM_GROUP_FOR_CHAR ped group (C1 T).
CMD(SetAnimGroupForChar) {
    vm.CollectParameters(s, 1);
    vm.world.peds->SetAnimGroup(I(vm, 0), Label(vm, s));
    return R::Continue;
}

// 0x077A SET_CHAR_RELATIONSHIP ped type pedType (C3).
CMD(SetCharRelationship) {
    vm.CollectParameters(s, 3);
    vm.world.peds->SetRelationship(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x0611 IS_CHAR_PLAYING_ANIM ped anim (C1 T, case 0x4916CA); 0x0613 GET_CHAR_ANIM_CURRENT_TIME
// -> time (C1 T S1, case 0x491794): the name read with 24 bytes; the time is the association's
// m_fCurrentTime / m_pHierarchy->m_fTotalLength, 0 without it.
CMD(CharAnim) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    const std::string anim = LabelOf<24>(vm, s);
    if (command == 0x0611) {
        vm.UpdateCompareFlag(s, vm.world.peds->IsPlayingAnim(ped, anim));
    } else {
        Store(vm, s, {Bits(vm.world.peds->GetAnimCurrentTime(ped, anim))});
    }
    return R::Continue;
}

// 0x05BF TASK_LOOK_AT_CHAR ped other ms, 0x05C0 TASK_LOOK_AT_VEHICLE ped car ms (C3),
// 0x06A9 TASK_LOOK_AT_COORD ped x y z ms (C5), 0x0647 CLEAR_LOOK_AT ped (C1): the IK chain
// manager directly, not a scripted task.
CMD(LookAt) {
    ScriptPeds& peds = *vm.world.peds;
    switch (command) {
    case 0x05BF:
        vm.CollectParameters(s, 3);
        peds.LookAtChar(I(vm, 0), I(vm, 1), I(vm, 2));
        break;
    case 0x05C0:
        vm.CollectParameters(s, 3);
        peds.LookAtVehicle(I(vm, 0), I(vm, 1), I(vm, 2));
        break;
    case 0x06A9:
        vm.CollectParameters(s, 5);
        peds.LookAtCoord(I(vm, 0), V3(vm, 1), I(vm, 4));
        break;
    default:
        vm.CollectParameters(s, 1);
        peds.ClearLookAt(I(vm, 0));
        break;
    }
    return R::Continue;
}

// 0x0687 CLEAR_CHAR_TASKS, 0x0792 CLEAR_CHAR_TASKS_IMMEDIATELY, 0x0968 STOP_CHAR_FACIAL_TALK (C1).
CMD(CharAction) {
    vm.CollectParameters(s, 1);
    switch (command) {
    case 0x0687: vm.world.peds->ClearTasks(I(vm, 0)); break;
    case 0x0792: vm.world.peds->ClearTasksImmediately(I(vm, 0)); break;
    default: vm.world.peds->StopFacialTalk(I(vm, 0)); break;
    }
    return R::Continue;
}

// 0x070B DROP_OBJECT, 0x0967 START_CHAR_FACIAL_TALK, 0x0A09 SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH
// ped value (C2).
CMD(CharValue) {
    vm.CollectParameters(s, 2);
    switch (command) {
    case 0x070B: vm.world.peds->DropObject(I(vm, 0), I(vm, 1) != 0); break;
    case 0x0967: vm.world.peds->StartFacialTalk(I(vm, 0), I(vm, 1)); break;
    default: vm.world.peds->ShutUpForScriptedSpeech(I(vm, 0), I(vm, 1) != 0); break;
    }
    return R::Continue;
}

// 0x0947 SET_CHAR_SAY_CONTEXT ped phrase -> said (C2 S1).
CMD(SetCharSayContext) {
    vm.CollectParameters(s, 2);
    Store(vm, s, {vm.world.peds->Say(I(vm, 0), I(vm, 1))});
    return R::Continue;
}

// Car predicates on one car (C1): 0x0119 IS_CAR_DEAD, 0x02BF IS_CAR_IN_WATER, 0x02CA
// IS_CAR_ON_SCREEN, 0x04F1 IS_CAR_WAITING_FOR_WORLD_COLLISION, 0x060E
// IS_PLAYBACK_GOING_ON_FOR_CAR, 0x09D0 IS_VEHICLE_ON_ALL_WHEELS.
CMD(CarQuery) {
    vm.CollectParameters(s, 1);
    ScriptVehicles& cars = *vm.world.vehicles;
    const std::int32_t car = I(vm, 0);
    bool result = false;
    switch (command) {
    case 0x0119: result = cars.IsDead(car); break;
    case 0x02BF: result = cars.IsInWater(car); break;
    case 0x02CA: result = cars.IsOnScreen(car); break;
    case 0x04F1: result = cars.IsWaitingForWorldCollision(car); break;
    case 0x060E: result = cars.IsPlaybackGoingOn(car); break;
    default: result = cars.IsOnAllWheels(car); break;
    }
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// Car actions on one car (C1): 0x0508 CLOSE_ALL_CAR_DOORS, 0x05EC STOP_PLAYBACK_RECORDED_CAR,
// 0x070C EXPLODE_CAR_IN_CUTSCENE.
CMD(CarAction) {
    vm.CollectParameters(s, 1);
    switch (command) {
    case 0x0508: vm.world.vehicles->CloseAllDoors(I(vm, 0)); break;
    case 0x05EC: vm.world.vehicles->StopPlayback(I(vm, 0)); break;
    default: vm.world.vehicles->ExplodeInCutscene(I(vm, 0)); break;
    }
    return R::Continue;
}

// Car with one value (C2): 0x0175 SET_CAR_HEADING, 0x04BA SET_CAR_FORWARD_SPEED, 0x05EB
// START_PLAYBACK_RECORDED_CAR, 0x068A FIX_CAR_DOOR, 0x06DC SET_TRAIN_SPEED, 0x06DD
// SET_TRAIN_CRUISE_SPEED, 0x06FD SET_PLAYBACK_SPEED.
CMD(CarValue) {
    vm.CollectParameters(s, 2);
    ScriptVehicles& cars = *vm.world.vehicles;
    const std::int32_t car = I(vm, 0);
    switch (command) {
    case 0x0175: cars.SetHeading(car, F(vm, 1)); break;
    case 0x04BA: cars.SetForwardSpeed(car, F(vm, 1)); break;
    case 0x05EB: cars.StartPlayback(car, I(vm, 1)); break;
    case 0x068A: cars.FixDoor(car, I(vm, 1)); break;
    case 0x06DC: cars.SetTrainSpeed(car, F(vm, 1)); break;
    case 0x06DD: cars.SetTrainCruiseSpeed(car, F(vm, 1)); break;
    default: cars.SetPlaybackSpeed(car, F(vm, 1)); break;
    }
    return R::Continue;
}

// 0x0229 CHANGE_CAR_COLOUR car colour1 colour2 (C3); 0x039F TURN_CAR_TO_FACE_COORD car x y (C3).
CMD(CarThree) {
    vm.CollectParameters(s, 3);
    if (command == 0x0229) {
        vm.world.vehicles->ChangeColour(I(vm, 0), I(vm, 1), I(vm, 2));
    } else {
        vm.world.vehicles->TurnToFaceCoord(I(vm, 0), F(vm, 1), F(vm, 2));
    }
    return R::Continue;
}

// 0x06D8 CREATE_MISSION_TRAIN type x y z direction -> train (C5 S1); 0x06D9
// DELETE_MISSION_TRAINS.
CMD(MissionTrain) {
    if (command == 0x06D9) {
        vm.world.vehicles->DeleteMissionTrains();
        return R::Continue;
    }
    vm.CollectParameters(s, 5);
    Store(vm, s, {vm.world.vehicles->CreateMissionTrain(I(vm, 0), V3(vm, 1), I(vm, 4) != 0)});
    return R::Continue;
}

// 0x069A ATTACH_OBJECT_TO_OBJECT object other x y z rx ry rz (C8).
CMD(AttachObjectToObject) {
    vm.CollectParameters(s, 8);
    vm.world.objects->AttachToObject(I(vm, 0), I(vm, 1), V3(vm, 2), V3(vm, 5));
    return R::Continue;
}

// Player commands: 0x0109 ADD_SCORE player amount, 0x0330 SET_PLAYER_NEVER_GETS_TIRED (C2);
// 0x0110 CLEAR_WANTED_LEVEL, 0x03EF MAKE_PLAYER_SAFE_FOR_CUTSCENE player (C1).
CMD(PlayerCommand) {
    ScriptPlayers& players = *vm.world.players;
    switch (command) {
    case 0x0109:
        vm.CollectParameters(s, 2);
        players.AddScore(I(vm, 0), I(vm, 1));
        break;
    case 0x0330:
        vm.CollectParameters(s, 2);
        players.SetNeverGetsTired(I(vm, 0), I(vm, 1) != 0);
        break;
    case 0x0110:
        vm.CollectParameters(s, 1);
        players.ClearWantedLevel(I(vm, 0));
        break;
    default:
        vm.CollectParameters(s, 1);
        players.MakeSafeForCutscene(I(vm, 0));
        break;
    }
    return R::Continue;
}

// 0x0500 IS_PLAYER_WEARING player bodyPart model (C2 T).
CMD(IsPlayerWearing) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, vm.world.players->IsWearing(I(vm, 0), I(vm, 1), Label(vm, s)));
    return R::Continue;
}

#undef CMD

}

void RegisterEntityCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x009A, CreateChar}, {0x009B, ReleaseChar}, {0x00A0, GetCoordinates}, {0x00A1, SetCoordinates},
        {0x00A5, CreateCar}, {0x00A6, ReleaseCar}, {0x00AA, GetCoordinates}, {0x00AB, SetCoordinates},
        {0x00D9, StoreCarCharIsIn}, {0x00DB, IsCharInCar}, {0x00F2, LocateCharChar}, {0x00F3, LocateCharChar},
        {0x00F4, LocateCharChar}, {0x0104, LocateCharChar}, {0x0105, LocateCharChar}, {0x0106, LocateCharChar},
        {0x0108, DeleteObject}, {0x0109, PlayerCommand}, {0x0110, PlayerCommand}, {0x0119, CarQuery},
        {0x0129, CreateCharInsideCar}, {0x0175, CarValue}, {0x0184, IsCharHealthGreater},
        {0x01AD, LocateCar}, {0x01AF, LocateCar}, {0x01B2, GiveWeaponToChar}, {0x01B9, CharWeapon},
        {0x01C2, ReleaseChar}, {0x01C3, ReleaseCar}, {0x01C8, CreateCharAsPassenger}, {0x020A, SetCarSetting},
        {0x0223, SetCharHealth}, {0x0224, SetCarSetting}, {0x0229, CarThree}, {0x0245, SetAnimGroupForChar},
        {0x02BF, CarQuery}, {0x02CA, CarQuery}, {0x02E2, SetCharSetting}, {0x0330, PlayerCommand},
        {0x034F, ReleaseChar}, {0x0350, SetCharSetting}, {0x0362, WarpCharFromCarToCoord},
        {0x036A, WarpCharIntoCar}, {0x039E, SetCharSetting}, {0x039F, CarThree}, {0x03AB, SetCarSetting}, {0x03ED, SetCarSetting}, {0x03EF, PlayerCommand},
        {0x03F5, SetCarSetting}, {0x0430, WarpCharIntoCar}, {0x0446, SetCharSetting}, {0x0448, IsCharInCar},
        {0x047A, IsCharOnAnyBike}, {0x048F, CharWeapon}, {0x04BA, CarValue}, {0x04C4, GetOffsetFromChar},
        {0x04E0, SetCarSetting}, {0x04F1, CarQuery}, {0x0500, IsPlayerWearing}, {0x0508, CarAction},
        {0x0526, SetCharSetting}, {0x053F, SetCarSetting}, {0x0555, CharWeapon},
        {0x0560, CreateRandomCharAsDriver}, {0x0568, SetCharSetting}, {0x0574, FreezePosition},
        {0x0575, FreezePosition}, {0x0587, SetCarSetting}, {0x05BF, LookAt}, {0x05C0, LookAt},
        {0x05EB, CarValue}, {0x05EC, CarAction}, {0x060B, SetCharSetting}, {0x060E, CarQuery},
        {0x0611, CharAnim}, {0x0613, CharAnim}, {0x0647, LookAt}, {0x067F, SetCarSetting},
        {0x0687, CharAction}, {0x068A, CarValue}, {0x069A, AttachObjectToObject}, {0x06A9, LookAt},
        {0x06AB, CharWeapon}, {0x06D8, MissionTrain}, {0x06D9, MissionTrain}, {0x06DC, CarValue},
        {0x06DD, CarValue}, {0x06FD, CarValue}, {0x070B, CharValue}, {0x070C, CarAction},
        {0x077A, SetCharRelationship}, {0x0840, SetCarSetting}, {0x0792, CharAction}, {0x07DD, SetCharSetting}, {0x0852, SetCarSetting},
        {0x0860, SetCharSetting}, {0x08AF, SetCharHealth}, {0x08C6, SetCharSetting},
        {0x0947, SetCharSayContext}, {0x0967, CharValue}, {0x0968, CharAction}, {0x099A, SetCarSetting},
        {0x09D0, CarQuery}, {0x09F6, SetCharSetting}, {0x0A09, CharValue},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

// Ped queries, locates around cars and objects, proofs and speech that main.scm's threads and
// the SWEET1 mission reach, read as gta_sa.exe 1.0 US reads them.
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// LOCATE_CHAR_*_CAR (CRunningScript::LocateCharCarCommand) and LOCATE_CHAR_*_OBJECT
// (LocateCharObjectCommand): 2D ped entity rx ry highlight (C5), 3D ped entity rx ry rz
// highlight (C6); any means, on foot, in a car in that order.
CMD(LocateCharEntity) {
    const bool cars = command < 0x0471;
    const int first2D = cars ? 0x0202 : 0x0471;
    const bool threeD = command >= first2D + 3;
    vm.CollectParameters(s, threeD ? 6 : 5);
    const Vec3 radius = threeD ? V3(vm, 2) : Vec3{F(vm, 2), F(vm, 3), 0.0f};
    const int mode = command - first2D - (threeD ? 3 : 0);
    const bool highlight = I(vm, threeD ? 5 : 4) != 0;
    const bool result = cars ? vm.world.peds->LocateCar(I(vm, 0), I(vm, 1), radius, threeD, mode, highlight)
                             : vm.world.peds->LocateObject(I(vm, 0), I(vm, 1), radius, threeD, mode, highlight);
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// 0x00A4 IS_CHAR_IN_AREA_3D ped x1 y1 z1 x2 y2 z2 highlight (C8).
CMD(IsCharInArea3D) {
    vm.CollectParameters(s, 8);
    vm.UpdateCompareFlag(s, vm.world.peds->IsInArea3D(I(vm, 0), V3(vm, 1), V3(vm, 4), I(vm, 7) != 0));
    return R::Continue;
}

// 0x04E5 LOCATE_OBJECT_2D object x y rx ry highlight (C6), 0x04E6 LOCATE_OBJECT_3D (C8)
// (CRunningScript::LocateObjectCommand).
CMD(LocateObject) {
    const bool threeD = command == 0x04E6;
    vm.CollectParameters(s, threeD ? 8 : 6);
    const Vec3 at = threeD ? V3(vm, 1) : Vec3{F(vm, 1), F(vm, 2), 0.0f};
    const Vec3 radius = threeD ? V3(vm, 4) : Vec3{F(vm, 3), F(vm, 4), 0.0f};
    vm.UpdateCompareFlag(s, vm.world.objects->Locate(I(vm, 0), at, radius, threeD, I(vm, threeD ? 7 : 5) != 0));
    return R::Continue;
}

// One-ped conditions (C1): 0x044B IS_CHAR_ON_FOOT, 0x094D IS_CHAR_TALKING, 0x0965 IS_CHAR_SWIMMING.
CMD(CharCondition) {
    vm.CollectParameters(s, 1);
    ScriptPeds& peds = *vm.world.peds;
    const bool result = command == 0x044B ? peds.IsOnFoot(I(vm, 0))
        : command == 0x094D               ? peds.IsTalking(I(vm, 0))
                                          : peds.IsSwimming(I(vm, 0));
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// 0x051A HAS_CHAR_BEEN_DAMAGED_BY_CHAR ped other, 0x074F IS_CHAR_RESPONDING_TO_EVENT ped event (C2).
CMD(CharPairCondition) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, command == 0x051A ? vm.world.peds->HasBeenDamagedByChar(I(vm, 0), I(vm, 1))
                                              : vm.world.peds->IsRespondingToEvent(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x02A9 SET_CHAR_ONLY_DAMAGED_BY_PLAYER, 0x054A SET_CHAR_CAN_BE_SHOT_IN_VEHICLE ped on (C2).
CMD(SetCharFlag) {
    vm.CollectParameters(s, 2);
    using S = ScriptPeds::Setting;
    vm.world.peds->Set(I(vm, 0), command == 0x02A9 ? S::OnlyDamagedByPlayer : S::CanBeShotInVehicle, I(vm, 1));
    return R::Continue;
}

// 0x02AB SET_CHAR_PROOFS ped bullet fire explosion collision melee (C6).
CMD(SetCharProofs) {
    vm.CollectParameters(s, 6);
    vm.world.peds->SetProofs(I(vm, 0), I(vm, 1) != 0, I(vm, 2) != 0, I(vm, 3) != 0, I(vm, 4) != 0, I(vm, 5) != 0);
    return R::Continue;
}

// 0x041A GET_AMMO_IN_CHAR_WEAPON ped weapon -> ammo (C2 S1).
CMD(GetAmmoInCharWeapon) {
    vm.CollectParameters(s, 2);
    Store(vm, s, {vm.world.peds->GetAmmoInWeapon(I(vm, 0), I(vm, 1))});
    return R::Continue;
}

// 0x094E DISABLE_CHAR_SPEECH ped stopNow (C2); 0x094F ENABLE_CHAR_SPEECH ped (C1).
CMD(CharSpeech) {
    if (command == 0x094E) {
        vm.CollectParameters(s, 2);
        vm.world.peds->DisableSpeech(I(vm, 0), I(vm, 1) != 0);
    } else {
        vm.CollectParameters(s, 1);
        vm.world.peds->EnableSpeech(I(vm, 0));
    }
    return R::Continue;
}

// 0x0561 CREATE_RANDOM_CHAR_AS_PASSENGER car seat -> ped (C2 S1): a mission script's ped goes on
// the cleanup list.
CMD(CreateRandomCharAsPassenger) {
    vm.CollectParameters(s, 2);
    const std::int32_t ped = vm.world.peds->CreateRandomAsPassenger(I(vm, 0), I(vm, 1), s.usesMissionCleanup);
    Store(vm, s, {ped});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(ped, 2);
    }
    return R::Continue;
}

// 0x01C5 DONT_REMOVE_CHAR ped (C1, case 0x47D7E1): off the cleanup list, mission or not.
CMD(DontRemoveChar) {
    vm.CollectParameters(s, 1);
    vm.RemoveFromMissionCleanup(I(vm, 0), 2);
    return R::Continue;
}

// 0x010F IS_WANTED_LEVEL_GREATER player level (C2, case 0x469A15): FindPlayerWanted(player)->
// m_nWantedLevel > level, signed.
CMD(IsWantedLevelGreater) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, vm.world.players->GetWantedLevel(I(vm, 0)) > I(vm, 1));
    return R::Continue;
}

// 0x0414 SET_FREE_HEALTH_CARE, 0x04E2 SHUT_PLAYER_UP player on (C2).
CMD(PlayerFlag) {
    vm.CollectParameters(s, 2);
    if (command == 0x0414) {
        vm.world.players->SetFreeHealthCare(I(vm, 0), I(vm, 1) != 0);
    } else {
        vm.world.players->ShutUp(I(vm, 0), I(vm, 1) != 0);
    }
    return R::Continue;
}

// 0x01EA GET_MAXIMUM_NUMBER_OF_PASSENGERS car -> count (C1 S1).
CMD(GetMaximumNumberOfPassengers) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.vehicles->GetMaximumNumberOfPassengers(I(vm, 0))});
    return R::Continue;
}

// 0x034E SLIDE_OBJECT object x y z speedX speedY speedZ collision (C8).
CMD(SlideObject) {
    vm.CollectParameters(s, 8);
    vm.UpdateCompareFlag(s, vm.world.objects->Slide(I(vm, 0), V3(vm, 1), V3(vm, 4), I(vm, 7) != 0));
    return R::Continue;
}

#undef CMD

}

void RegisterPedCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x00A4, IsCharInArea3D}, {0x010F, IsWantedLevelGreater}, {0x01C5, DontRemoveChar}, {0x01EA, GetMaximumNumberOfPassengers}, {0x0202, LocateCharEntity},
        {0x0203, LocateCharEntity}, {0x0204, LocateCharEntity}, {0x0205, LocateCharEntity},
        {0x0206, LocateCharEntity}, {0x0207, LocateCharEntity}, {0x02A9, SetCharFlag}, {0x02AB, SetCharProofs},
        {0x034E, SlideObject}, {0x0414, PlayerFlag}, {0x041A, GetAmmoInCharWeapon}, {0x044B, CharCondition},
        {0x0471, LocateCharEntity}, {0x0472, LocateCharEntity}, {0x0473, LocateCharEntity},
        {0x0474, LocateCharEntity}, {0x0475, LocateCharEntity}, {0x0476, LocateCharEntity},
        {0x04E2, PlayerFlag}, {0x04E5, LocateObject}, {0x04E6, LocateObject}, {0x051A, CharPairCondition}, {0x054A, SetCharFlag},
        {0x0561, CreateRandomCharAsPassenger}, {0x074F, CharPairCondition}, {0x094D, CharCondition},
        {0x094E, CharSpeech}, {0x094F, CharSpeech}, {0x0965, CharCondition},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

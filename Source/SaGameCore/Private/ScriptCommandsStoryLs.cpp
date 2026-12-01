// Commands the Los Santos story missions after SWEET4 reach when the headless story pilot plays
// them (script_vm_main --pilot, docs/notes/story.ru.md): SMOKE_1 (TWAR7), RYDER_1 (GUNS1) and on.
// Each case reads its parameters as gta_sa.exe 1.0 US does (case addresses in the comments).
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

ScriptStory& Story(ScriptVm& vm) { return *vm.world.story; }

// 0x00BF GET_TIME_OF_DAY -> hours minutes (S2, case 0x468201): CClock::ms_nGameClockHours
// (0xB70153) and ms_nGameClockMinutes (0xB70152), bytes widened.
CMD(GetTimeOfDay) {
    int hours = 0;
    int minutes = 0;
    vm.world.game->GetTimeOfDay(hours, minutes);
    Store(vm, s, {static_cast<std::uint8_t>(hours), static_cast<std::uint8_t>(minutes)});
    return R::Continue;
}

// 0x08F5 MAKE_PLAYER_GANG_DISAPPEAR (case 0x47600F), 0x08F6 MAKE_PLAYER_GANG_REAPPEAR (case
// 0x476027): no parameters, FindPlayerPed(-1).
CMD(PlayerGangVisibility) {
    Story(vm).MakePlayerGroupDisappear(command == 0x08F5);
    return R::Continue;
}

// 0x0294 SET_CAN_RESPRAY_CAR car on (C2, case 0x47F3B8): bit 1 of +0x868 cleared when on, set
// when off.
CMD(SetCanResprayCar) {
    vm.CollectParameters(s, 2);
    Story(vm).SetCanRespray(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x07EE SET_CAR_ALWAYS_CREATE_SKIDS car on (C2, case 0x472BD0): bit 0 of +0x42D.
CMD(SetCarAlwaysCreateSkids) {
    vm.CollectParameters(s, 2);
    Story(vm).SetAlwaysCreateSkids(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x06DB DELETE_ALL_TRAINS (case 0x498019): CTrain::RemoveAllTrains.
CMD(DeleteAllTrains) {
    Story(vm).RemoveAllTrains();
    return R::Continue;
}

// 0x0951 CLEAR_SKIP (case 0x4777CE): CGameLogic::ClearSkip(false).
CMD(ClearSkip) {
    vm.world.game->ClearSkip(false);
    return R::Continue;
}

// 0x060F SET_SENSE_RANGE ped range (C2, case 0x49162A): seeing and hearing range; ped -1 sets
// every mission ped on the moving list.
CMD(SetSenseRange) {
    vm.CollectParameters(s, 2);
    Story(vm).SetSenseRange(I(vm, 0), F(vm, 1));
    return R::Continue;
}

// 0x09F5 SHUT_ALL_CHARS_UP on (C1, case 0x47B406): non-zero disables all ped speech, zero
// enables it.
CMD(ShutAllCharsUp) {
    vm.CollectParameters(s, 1);
    Story(vm).DisableAllPedSpeech(I(vm, 0) != 0);
    return R::Continue;
}

// 0x03A1 DRAW_SPHERE x y z radius (C4, case 0x484562): z <= -100 is replaced by
// CWorld::FindGroundZForCoord (FCOM with -100.0 at 0x859014); then PlaceMarkerSet with the call
// site as id. The port's id is the script's slot and its instruction pointer after the command.
CMD(DrawSphere) {
    vm.CollectParameters(s, 4);
    Vec3 at = V3(vm, 0);
    if (at.z <= -100.0f) {
        at.z = vm.world.game->FindGroundZForCoord(at.x, at.y);
    }
    const std::uint32_t id = (static_cast<std::uint32_t>(vm.IndexOf(s)) << 24) ^ s.ip;
    Story(vm).DrawSphere(id, at, F(vm, 3));
    return R::Continue;
}

// 0x03FE SET_CHAR_MONEY ped money (C2, case 0x48975D): the low 16 bits.
CMD(SetCharMoney) {
    vm.CollectParameters(s, 2);
    Story(vm).SetCharMoney(I(vm, 0), static_cast<std::int16_t>(I(vm, 1)));
    return R::Continue;
}

// 0x087D SET_GROUP_SEQUENCE group sequence (C2, case 0x471AFE): GetActualScriptThingIndex
// (group, 8) in 0..7, else nothing; the sequence -1 stays -1.
CMD(SetGroupSequence) {
    vm.CollectParameters(s, 2);
    const int group = vm.world.missions->groups.IndexOfHandle(I(vm, 0));
    if (group >= 0 && group < PedGroups::kGroups) {
        Story(vm).SetGroupSequence(group, I(vm, 1));
    }
    return R::Continue;
}

// 0x0940 SET_GROUP_FOLLOW_STATUS group on (C2, case 0x477323): CPedGroup
// m_bMembersEnterLeadersVehicle = (on != 0) for a group index 0..7.
CMD(SetGroupFollowStatus) {
    vm.CollectParameters(s, 2);
    PedGroups& groups = vm.world.missions->groups;
    const int group = groups.IndexOfHandle(I(vm, 0));
    if (group >= 0 && group < PedGroups::kGroups) {
        groups.groups[group].membersEnterLeadersVehicle = I(vm, 1) != 0;
    }
    return R::Continue;
}

// 0x06AE LOAD_GROUP_DECISION_MAKER type -> decision maker (C1 P S1, case 0x4972E2): as 0x060A
// with the group names and decision maker kind 1; a mission script's goes on the cleanup list
// (type 9).
CMD(LoadGroupDecisionMaker) {
    vm.CollectParameters(s, 1);
    const std::int32_t type = I(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t maker = Story(vm).LoadGroupDecisionMaker(type, previous, s.usesMissionCleanup);
    Store(vm, s, {maker});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(maker, 9);
    }
    return R::Continue;
}

// 0x074A ADD_GROUP_DECISION_MAKER_EVENT_RESPONSE maker event task chance*4 inPed inCar (C9, case
// 0x46E4CB): the same code as 0x0709 (GetActualScriptThingIndex(maker, 7) in 0..19, then
// CDecisionMakerTypes::AddEventResponse).
CMD(AddGroupDecisionMakerEventResponse) {
    vm.CollectParameters(s, 9);
    const float chances[4] = {F(vm, 3), F(vm, 4), F(vm, 5), F(vm, 6)};
    vm.world.game->AddCharDecisionMakerEventResponse(I(vm, 0), I(vm, 1), I(vm, 2), chances, I(vm, 7), I(vm, 8));
    return R::Continue;
}

// 0x075B SET_RADAR_ZOOM zoom (C1, case 0x46EAE7): the low byte into CTheScripts::RadarZoomValue.
CMD(SetRadarZoom) {
    vm.CollectParameters(s, 1);
    Story(vm).radarZoom = static_cast<std::uint8_t>(I(vm, 0));
    return R::Continue;
}

// 0x0826 DISPLAY_HUD on (C1, case 0x474128): CTheScripts::bDisplayHud = (on != 0).
CMD(DisplayHud) {
    vm.CollectParameters(s, 1);
    Story(vm).displayHud = I(vm, 0) != 0;
    return R::Continue;
}

// 0x01F7 SET_POLICE_IGNORE_PLAYER player on (C2, case 0x47E1B6).
CMD(SetPoliceIgnorePlayer) {
    vm.CollectParameters(s, 2);
    Story(vm).SetPoliceIgnorePlayer(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// SMOKE_1 (TWAR7).

// 0x0563 ENSURE_PLAYER_HAS_DRIVE_BY_WEAPON player ammo (C2, case 0x48D862).
CMD(EnsurePlayerHasDriveByWeapon) {
    vm.CollectParameters(s, 2);
    Story(vm).EnsurePlayerHasDriveByWeapon(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0172 GET_CHAR_HEADING ped -> degrees (C1 S1, case 0x47CAA9): the heading times 57.295776
// (0x859878) stored as a float, plus 360 when below 0, minus 360 when above 360 (0x859E2C).
float HeadingDegrees(float radians) {
    float heading = radians * 57.2957763671875f;
    if (heading < 0.0f) {
        heading = heading + 360.0f;
    }
    if (heading > 360.0f) {
        heading = heading - 360.0f;
    }
    return heading;
}

CMD(GetCharHeading) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Bits(HeadingDegrees(Story(vm).GetCharHeadingRadians(I(vm, 0))))});
    return R::Continue;
}

// 0x0221 APPLY_BRAKES_TO_PLAYERS_CAR player on (C2, case 0x47E814): CPad::GetPad(player) +0x118
// = 1 or 0.
CMD(ApplyBrakesToPlayersCar) {
    vm.CollectParameters(s, 2);
    Story(vm).ApplyBrakesToPlayersCar(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x02CB IS_CHAR_ON_SCREEN ped (C1, case 0x47FDDD).
CMD(IsCharOnScreen) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, Story(vm).IsCharOnScreen(I(vm, 0)));
    return R::Continue;
}

// 0x0364 HAS_CHAR_SPOTTED_CHAR ped other (C2, case 0x4831A2).
CMD(HasCharSpottedChar) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, Story(vm).HasCharSpottedChar(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x0470 GET_CURRENT_CHAR_WEAPON ped -> type (C1 S1, case 0x48AACF): m_aWeapons
// [m_nActiveWeaponSlot].m_eWeaponType.
CMD(GetCurrentCharWeapon) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.peds->GetCurrentWeapon(I(vm, 0))});
    return R::Continue;
}

// 0x051C HAS_CAR_BEEN_DAMAGED_BY_CHAR car ped (C2, case 0x48D0D2).
CMD(HasCarBeenDamagedByChar) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, Story(vm).HasCarBeenDamagedByChar(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x05B9 TASK_PAUSE ped ms (C2, case 0x48FB0E).
CMD(TaskPause) {
    vm.CollectParameters(s, 2);
    Story(vm).TaskPause(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0648 SET_FOLLOW_NODE_THRESHOLD_DISTANCE ped distance (C2, case 0x4941F5).
CMD(SetFollowNodeThresholdDistance) {
    vm.CollectParameters(s, 2);
    Story(vm).SetFollowNodeThresholdDistance(I(vm, 0), F(vm, 1));
    return R::Continue;
}

// 0x0667 TASK_AIM_GUN_AT_COORD ped x y z ms (C5, case 0x494868).
CMD(TaskAimGunAtCoord) {
    vm.CollectParameters(s, 5);
    Story(vm).TaskAimGunAtCoord(I(vm, 0), V3(vm, 1), I(vm, 4));
    return R::Continue;
}

// 0x072B TASK_WARP_CHAR_INTO_CAR_AS_PASSENGER ped car seat (C3, case 0x46DB5D).
CMD(TaskWarpIntoCarAsPassenger) {
    vm.CollectParameters(s, 3);
    Story(vm).TaskWarpIntoCarAsPassenger(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x0816 SET_CHAR_KINDA_STAY_IN_SAME_PLACE ped on (C2, case 0x473BF5).
CMD(SetCharKindaStayInSamePlace) {
    vm.CollectParameters(s, 2);
    Story(vm).SetKindaStayInSamePlace(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x091D SWITCH_ROADS_BACK_TO_ORIGINAL x1 y1 z1 x2 y2 z2 (C6, case 0x4769F3): each axis swapped
// when the first is greater (FCOMP, AH & 0x41).
CMD(SwitchRoadsBackToOriginal) {
    vm.CollectParameters(s, 6);
    Vec3 a = V3(vm, 0);
    Vec3 b = V3(vm, 3);
    if (a.x > b.x) {
        std::swap(a.x, b.x);
    }
    if (a.y > b.y) {
        std::swap(a.y, b.y);
    }
    if (a.z > b.z) {
        std::swap(a.z, b.z);
    }
    Story(vm).SwitchRoadsBackToOriginal(a, b);
    return R::Continue;
}

// 0x09E0 SET_UP_SKIP_FOR_SPECIFIC_VEHICLE x y z heading car (C5, case 0x47AE2C): SetUpSkip(pos,
// heading, false, car, false). 0x0A35 SET_UP_SKIP_FOR_VEHICLE_FINISHED_BY_SCRIPT (C5, case
// 0x47A129): the same with finishedByScript true.
CMD(SetUpSkipForVehicle) {
    vm.CollectParameters(s, 5);
    Story(vm).SetUpSkip(V3(vm, 0), F(vm, 3), false, I(vm, 4), command == 0x0A35);
    return R::Continue;
}

// 0x0A36 IS_SKIP_WAITING_FOR_SCRIPT_TO_FADE_IN (case 0x47A195).
CMD(IsSkipWaitingForScriptToFadeIn) {
    vm.UpdateCompareFlag(s, Story(vm).IsSkipWaitingForScriptToFadeIn());
    return R::Continue;
}

// 0x09F4 IGNORE_HEIGHT_DIFFERENCE_FOLLOWING_NODES ped on (C2, case 0x47B3BB).
CMD(IgnoreHeightDifferenceFollowingNodes) {
    vm.CollectParameters(s, 2);
    Story(vm).IgnoreHeightDifferenceFollowingNodes(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// RYDER_1 (GUNS1).

// 0x0174 GET_CAR_HEADING car -> degrees (C1 S1, case 0x47CBE1): as GET_CHAR_HEADING.
CMD(GetCarHeading) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Bits(HeadingDegrees(Story(vm).GetCarHeadingRadians(I(vm, 0))))});
    return R::Continue;
}

// 0x01E4 PRINT_WITH_NUMBER key number ms flag (T C3, case 0x47DA71): the flag's low 16 bits;
// then the next message goes to the previous briefs.
CMD(PrintWithNumber) {
    const std::string key = Label(vm, s);
    vm.CollectParameters(s, 3);
    Story(vm).PrintWithNumber(key, I(vm, 0), I(vm, 1), static_cast<std::uint16_t>(I(vm, 2)),
        vm.addNextMessageToPreviousBriefs);
    vm.addNextMessageToPreviousBriefs = true;
    return R::Continue;
}

// 0x0360 OPEN_GARAGE name (T, case 0x482E1D), 0x0361 CLOSE_GARAGE name (T, case 0x482E60).
CMD(OpenCloseGarage) {
    const std::string garage = Label(vm, s);
    if (command == 0x0360) {
        Story(vm).OpenGarage(garage);
    } else {
        Story(vm).CloseGarage(garage);
    }
    return R::Continue;
}

// 0x03B1 IS_GARAGE_CLOSED name (T, case 0x4847E4).
CMD(IsGarageClosed) {
    const std::string garage = Label(vm, s);
    vm.UpdateCompareFlag(s, Story(vm).IsGarageClosed(garage));
    return R::Continue;
}

// 0x0397 SWITCH_CAR_SIREN car on (C2, case 0x48438F).
CMD(SwitchCarSiren) {
    vm.CollectParameters(s, 2);
    Story(vm).SwitchCarSiren(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x04E7 IS_OBJECT_IN_WATER object (C1, case 0x48C29E).
CMD(IsObjectInWater) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, Story(vm).IsObjectInWater(I(vm, 0)));
    return R::Continue;
}

// 0x059C SET_ONSCREEN_COUNTER_FLASH_WHEN_FIRST_DISPLAYED var on (G C1, case 0x48EE90):
// COnscreenTimer::SetCounterFlashWhenFirstDisplayed(var, on != 0).
CMD(SetOnscreenCounterFlash) {
    const std::uint16_t var = vm.GetIndexOfGlobalVariable(s);
    vm.CollectParameters(s, 1);
    vm.world.oddJobs->timer.SetCounterFlashWhenFirstDisplayed(var, I(vm, 0) != 0);
    return R::Continue;
}

// 0x05C2 TASK_SHAKE_FIST ped (C1, case 0x4900B2), 0x05C8 TASK_SCRATCH_HEAD ped (C1, case 0x4902D7).
CMD(TaskGesture) {
    vm.CollectParameters(s, 1);
    if (command == 0x05C2) {
        Story(vm).TaskShakeFist(I(vm, 0));
    } else {
        Story(vm).TaskScratchHead(I(vm, 0));
    }
    return R::Continue;
}

// 0x05D9 TASK_GOTO_CHAR ped target ms radius (C4, case 0x490A55): ms -2 becomes -1 and -1
// becomes 50000.
CMD(TaskGotoChar) {
    vm.CollectParameters(s, 4);
    std::int32_t ms = I(vm, 2);
    if (ms == -2) {
        ms = -1;
    } else if (ms == -1) {
        ms = 50000;
    }
    Story(vm).TaskGotoChar(I(vm, 0), I(vm, 1), ms, F(vm, 3));
    return R::Continue;
}

// 0x0635 TASK_AIM_GUN_AT_CHAR ped target ms (C3, case 0x49283D).
CMD(TaskAimGunAtChar) {
    vm.CollectParameters(s, 3);
    Story(vm).TaskAimGunAtChar(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x0737 IS_CHAR_HOLDING_OBJECT ped object (C2, case 0x46DE3E): a negative handle is "any".
CMD(IsCharHoldingObject) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, Story(vm).IsCharHoldingObject(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x07E7 TASK_DRIVE_POINT_ROUTE_ADVANCED ped car speed p3 mode p5 (C6, case 0x472ABF): mode 0
// becomes -1 and 1 becomes 415.
CMD(TaskDrivePointRouteAdvanced) {
    vm.CollectParameters(s, 6);
    std::int32_t mode = I(vm, 4);
    if (mode == 0) {
        mode = -1;
    } else if (mode == 1) {
        mode = 415;
    }
    Story(vm).TaskDrivePointRouteAdvanced(I(vm, 0), I(vm, 1), F(vm, 2), I(vm, 3), mode, I(vm, 5));
    return R::Continue;
}

// 0x0855 GET_SOUND_LEVEL_AT_COORDS ped x y z -> level (C4 S1, case 0x4711D9): ped -1 is null.
CMD(GetSoundLevelAtCoords) {
    vm.CollectParameters(s, 4);
    Store(vm, s, {Bits(Story(vm).GetSoundLevelAtCoords(I(vm, 0), V3(vm, 1)))});
    return R::Continue;
}

// 0x08E9 SET_OBJECT_AS_STEALABLE object on (C2, case 0x475C40).
CMD(SetObjectAsStealable) {
    vm.CollectParameters(s, 2);
    Story(vm).SetObjectAsStealable(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0972 SET_CHAR_COORDINATES_NO_OFFSET ped x y z (C4, case 0x478599).
CMD(SetCharCoordinatesNoOffset) {
    vm.CollectParameters(s, 4);
    Story(vm).SetCharCoordinatesNoOffset(I(vm, 0), V3(vm, 1));
    return R::Continue;
}

// 0x0A31 SET_PLAYER_GROUP_TO_FOLLOW_NEVER player on (C2, case 0x47A057).
CMD(SetPlayerGroupToFollowNever) {
    vm.CollectParameters(s, 2);
    Story(vm).SetPlayerGroupToFollowNever(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

#undef CMD

}

void RegisterStoryLsCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x00BF, GetTimeOfDay}, {0x08F5, PlayerGangVisibility}, {0x08F6, PlayerGangVisibility},
        {0x0294, SetCanResprayCar}, {0x07EE, SetCarAlwaysCreateSkids}, {0x06DB, DeleteAllTrains},
        {0x0951, ClearSkip}, {0x060F, SetSenseRange}, {0x09F5, ShutAllCharsUp}, {0x03A1, DrawSphere},
        {0x03FE, SetCharMoney}, {0x087D, SetGroupSequence}, {0x0940, SetGroupFollowStatus},
        {0x06AE, LoadGroupDecisionMaker}, {0x074A, AddGroupDecisionMakerEventResponse},
        {0x075B, SetRadarZoom}, {0x0826, DisplayHud}, {0x01F7, SetPoliceIgnorePlayer},
        {0x0563, EnsurePlayerHasDriveByWeapon}, {0x0221, ApplyBrakesToPlayersCar},
        {0x02CB, IsCharOnScreen}, {0x0364, HasCharSpottedChar}, {0x0470, GetCurrentCharWeapon},
        {0x051C, HasCarBeenDamagedByChar}, {0x05B9, TaskPause}, {0x0648, SetFollowNodeThresholdDistance},
        {0x0667, TaskAimGunAtCoord}, {0x072B, TaskWarpIntoCarAsPassenger}, {0x0816, SetCharKindaStayInSamePlace},
        {0x091D, SwitchRoadsBackToOriginal}, {0x09E0, SetUpSkipForVehicle}, {0x0A35, SetUpSkipForVehicle},
        {0x0A36, IsSkipWaitingForScriptToFadeIn}, {0x09F4, IgnoreHeightDifferenceFollowingNodes},
        {0x0174, GetCarHeading}, {0x01E4, PrintWithNumber}, {0x0360, OpenCloseGarage}, {0x0361, OpenCloseGarage},
        {0x03B1, IsGarageClosed}, {0x0397, SwitchCarSiren}, {0x04E7, IsObjectInWater},
        {0x059C, SetOnscreenCounterFlash}, {0x05C2, TaskGesture}, {0x05C8, TaskGesture}, {0x05D9, TaskGotoChar},
        {0x0635, TaskAimGunAtChar}, {0x0737, IsCharHoldingObject}, {0x07E7, TaskDrivePointRouteAdvanced},
        {0x0855, GetSoundLevelAtCoords}, {0x08E9, SetObjectAsStealable}, {0x0972, SetCharCoordinatesNoOffset},
        {0x0A31, SetPlayerGroupToFollowNever},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

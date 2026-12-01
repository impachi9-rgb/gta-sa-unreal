// Commands of the next story missions after SWEET1 (SWEET1B "Cleaning the Hood", SWEET3
// "Drive-Thru", SWEET2 "Nines and AK's"), listed by tools/story_coverage.py. Each case reads its
// parameters as gta_sa.exe 1.0 US does (case addresses in the comments) and keeps what the case
// itself computes (box sorting, time conversions, comparisons, flag words); the rest goes to the
// ScriptWorld system that owns the entity.
#include "ScriptCommandHelpers.h"

#include <algorithm>
#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// The scripted-task time the TASK_* cases pass: -1 is 20 000 ms, -2 is "for ever" (INT_MAX).
std::int32_t TaskTime(std::int32_t milliseconds) {
    if (milliseconds == -1) {
        return 20000;
    }
    return milliseconds == -2 ? 0x7FFFFFFF : milliseconds;
}

// The x87 sort of a box corner pair in 0x03BA (0x4849F4): FLD a, FCOMP b, TEST AH,0x41, JNZ keeps
// the order unless a > b (an unordered pair stays as it is).
void SortPair(float& low, float& high) {
    if (low > high) {
        std::swap(low, high);
    }
}

// 0x01E7 SWITCH_ROADS_ON x1 y1 z1 x2 y2 z2 (C6, 0x47DB67): the box as SWITCH_ROADS_OFF passes it.
CMD(SwitchRoadsOn) {
    vm.CollectParameters(s, 6);
    vm.world.game->SwitchRoadsOn(V3(vm, 0), V3(vm, 3));
    return R::Continue;
}

// 0x03BA CLEAR_AREA_OF_CARS x1 y1 z1 x2 y2 z2 (C6, 0x4849EB): each axis sorted, then
// CWorld::ClearCarsFromArea(min, max) (0x566610).
CMD(ClearAreaOfCars) {
    vm.CollectParameters(s, 6);
    Vec3 low = V3(vm, 0);
    Vec3 high = V3(vm, 3);
    SortPair(low.x, high.x);
    SortPair(low.y, high.y);
    SortPair(low.z, high.z);
    vm.world.game->ClearAreaOfCars(low, high);
    return R::Continue;
}

// 0x052C SET_PLAYER_DRUNKENNESS player level (C2, 0x48D239): CPlayerInfo byte 0x44 = level,
// 0x45 = 0; level 0 also stops the drunk effect (0x71D780).
CMD(SetPlayerDrunkenness) {
    vm.CollectParameters(s, 2);
    vm.world.players->SetDrunkenness(I(vm, 0), static_cast<std::uint8_t>(I(vm, 1)));
    return R::Continue;
}

// 0x056D DOES_CHAR_EXIST ped (C1, 0x48DAB5): CPedPool::GetAtRef is not null.
CMD(DoesCharExist) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.peds->Exists(I(vm, 0)));
    return R::Continue;
}

// 0x05C9 TASK_LOOK_ABOUT ped ms (C2, 0x490313): CTaskSimpleLookAbout for TaskTime(ms).
CMD(TaskLookAbout) {
    vm.CollectParameters(s, 2);
    vm.world.tasks->LookAbout(I(vm, 0), TaskTime(I(vm, 1)));
    return R::Continue;
}

// 0x0631 SET_GROUP_MEMBER group ped (C2, 0x4923BA): the ped gets CTaskComplexBeInGroup through a
// script-command event and joins the group (CPedGroupMembership).
CMD(SetGroupMember) {
    vm.CollectParameters(s, 2);
    vm.world.peds->SetGroupMember(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x06C9 REMOVE_CHAR_FROM_GROUP ped (C1, 0x497CFB): a member that is not the leader leaves its
// group (CPedGroupMembership::RemoveMember, CPedGroup::Process).
CMD(RemoveCharFromGroup) {
    vm.CollectParameters(s, 1);
    vm.world.peds->RemoveFromGroup(I(vm, 0));
    return R::Continue;
}

// 0x07B4 SET_PLAYER_GROUP_RECRUITMENT player on (C2, 0x46C503): clears (on) or sets (off) bit 8 of
// the player data's flag word 0x34.
CMD(SetPlayerGroupRecruitment) {
    vm.CollectParameters(s, 2);
    vm.world.players->SetGroupRecruitment(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x07CB LISTEN_TO_PLAYER_GROUP_COMMANDS ped on (C2, 0x46C9F2): clears (on) or sets (off) bit 5
// of CPed flags 0x474.
CMD(ListenToPlayerGroupCommands) {
    vm.CollectParameters(s, 2);
    vm.world.peds->Set(I(vm, 0), ScriptPeds::Setting::ListenToPlayerGroupCommands, I(vm, 1) != 0);
    return R::Continue;
}

// 0x0829 TASK_DIE_NAMED_ANIM ped anim block delta hold (C1 T T C2, 0x4741AB): CTaskSimpleDie with
// the named animation, blend delta, speed 1.0 and animation flags 0x10, or 0xD0 when the last
// parameter is not zero.
CMD(TaskDieNamedAnim) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    char anim[24]{};
    vm.ReadTextLabelFromScript(s, anim, 24);
    char block[16]{};
    vm.ReadTextLabelFromScript(s, block, 16);
    vm.CollectParameters(s, 2);
    const int flags = I(vm, 1) != 0 ? 0xD0 : 0x10;
    vm.world.tasks->DieNamedAnim(ped, std::string_view(anim, strnlen(anim, 24)),
        std::string_view(block, strnlen(block, 16)), F(vm, 0), flags);
    return R::Continue;
}

// 0x084D ACTIVATE_INTERIOR_PEDS on (C1, 0x470F77): InteriorManager_c::ActivatePeds(on != 0).
CMD(ActivateInteriorPeds) {
    vm.CollectParameters(s, 1);
    vm.world.game->ActivateInteriorPeds(I(vm, 0) != 0);
    return R::Continue;
}

// 0x0864 ENABLE_ENTRY_EXIT_PLAYER_GROUP_WARPING x y radius on (C4, 0x47152E): the entry exit
// nearest (x, y) within radius (CEntryExitManager::FindNearestEntryExit) and its linked one get
// bit 8 of their flags set (on) or cleared.
CMD(EnableEntryExitPlayerGroupWarping) {
    vm.CollectParameters(s, 4);
    vm.world.game->SetEntryExitPlayerGroupWarping(F(vm, 0), F(vm, 1), F(vm, 2), I(vm, 3) != 0);
    return R::Continue;
}

// 0x087E SET_CHAR_DROPS_WEAPONS_WHEN_DEAD ped on (C2, 0x471B4F): clears (on) or sets (off) bit 9
// of CPed flags 0x474.
CMD(SetCharDropsWeaponsWhenDead) {
    vm.CollectParameters(s, 2);
    vm.world.peds->Set(I(vm, 0), ScriptPeds::Setting::DropsWeaponsWhenDead, I(vm, 1) != 0);
    return R::Continue;
}

// 0x08AD SET_CHAR_HAS_USED_ENTRY_EXIT ped x y radius (C4, 0x4750A5): the ped takes the area of the
// nearest entry exit's destination and remembers the entry exit (the player also changes area).
CMD(SetCharHasUsedEntryExit) {
    vm.CollectParameters(s, 4);
    vm.world.peds->SetHasUsedEntryExit(I(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3));
    return R::Continue;
}

// 0x097A REPORT_MISSION_AUDIO_EVENT_AT_POSITION x y z event (C4, 0x478805): the event is read as
// 16 bits (CAudioEngine::ReportMissionAudioEvent 0x507340).
CMD(ReportMissionAudioEventAtPosition) {
    vm.CollectParameters(s, 4);
    vm.world.audio->ReportMissionAudioEventAtPosition(V3(vm, 0), static_cast<std::uint16_t>(I(vm, 3)));
    return R::Continue;
}

// 0x09A8 IS_CHAR_HEAD_MISSING ped (C1, 0x47926D).
CMD(IsCharHeadMissing) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.peds->IsHeadMissing(I(vm, 0)));
    return R::Continue;
}

// 0x09B5 SET_CHAR_SIGNAL_AFTER_KILL ped on (C2, 0x47958C): bit 12 of CPed flags 0x478.
CMD(SetCharSignalAfterKill) {
    vm.CollectParameters(s, 2);
    vm.world.peds->Set(I(vm, 0), ScriptPeds::Setting::SignalAfterKill, I(vm, 1) != 0);
    return R::Continue;
}

// 0x09DD MAKE_ROOM_IN_PLAYER_GANG_FOR_MISSION_PEDS count (C1, 0x47AD5A): the player's group drops
// followers so that `count` more fit (CPedGroupMembership::RemoveNFollowers).
CMD(MakeRoomInPlayerGang) {
    vm.CollectParameters(s, 1);
    vm.world.players->MakeRoomInGroupForMissionPeds(I(vm, 0));
    return R::Continue;
}

// 0x0A20 SET_PLAYER_GROUP_TO_FOLLOW_ALWAYS player on (C2, 0x47BCB7):
// CPlayerPed::ForceGroupToAlwaysFollow(on != 0).
CMD(SetPlayerGroupToFollowAlways) {
    vm.CollectParameters(s, 2);
    vm.world.players->SetGroupToFollowAlways(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0185 IS_CAR_HEALTH_GREATER car health (C2, 0x47CE71): FILD health, FCOMP m_fHealth,
// TEST AH,5, JNP: true when (float)health < m_fHealth; NaN is false.
CMD(IsCarHealthGreater) {
    vm.CollectParameters(s, 2);
    const float health = vm.world.vehicles->GetHealth(I(vm, 0));
    vm.UpdateCompareFlag(s, static_cast<float>(I(vm, 1)) < health);
    return R::Continue;
}

// 0x0227 GET_CAR_HEALTH car -> health (C1 S1, 0x47EA74): m_fHealth through _ftol (truncation).
CMD(GetCarHealth) {
    vm.CollectParameters(s, 1);
    const float health = vm.world.vehicles->GetHealth(I(vm, 0));
    Store(vm, s, {static_cast<std::int32_t>(health)});
    return R::Continue;
}

// 0x02AC SET_CAR_PROOFS car bullet fire explosion collision melee (C6, 0x47F908): CPhysical
// flag bits of 0x40.
CMD(SetCarProofs) {
    vm.CollectParameters(s, 6);
    vm.world.vehicles->SetProofs(I(vm, 0), I(vm, 1) != 0, I(vm, 2) != 0, I(vm, 3) != 0, I(vm, 4) != 0,
        I(vm, 5) != 0);
    return R::Continue;
}

// 0x03AF SWITCH_STREAMING on (C1, 0x48478E): the byte at 0x9654B0 (CStreaming::ms_disableStreaming)
// = (on == 0).
CMD(SwitchStreaming) {
    vm.CollectParameters(s, 1);
    vm.world.game->SwitchStreaming(I(vm, 0) != 0);
    return R::Continue;
}

// 0x04D7 FREEZE_CHAR_POSITION ped on (C2, 0x48BFE3): bit 13 of CPhysical flags 0x40.
CMD(FreezeCharPosition) {
    vm.CollectParameters(s, 2);
    vm.world.peds->FreezePosition(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0519 FREEZE_CAR_POSITION car on (C2, 0x48CFA5): bits 0x200C of CPhysical flags 0x40 and the
// car's speeds cleared (on), or the bits cleared.
CMD(FreezeCarPosition) {
    vm.CollectParameters(s, 2);
    vm.world.vehicles->FreezePosition(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x05BE TASK_DIE ped (C1, 0x48FD8D): CTaskSimpleDie (0x630040) with animation 15 of group 0
// and blend delta 4.0.
CMD(TaskDie) {
    vm.CollectParameters(s, 1);
    vm.world.tasks->Die(I(vm, 0));
    return R::Continue;
}

// 0x05DD TASK_SMART_FLEE_CHAR ped from radius ms (C4, 0x490E63): the radius parameter is an
// integer converted with FILD (a float written by the script reads as its bit pattern); the
// time is passed as it is (no -1/-2 conversion in this case).
CMD(TaskSmartFleeChar) {
    vm.CollectParameters(s, 4);
    vm.world.tasks->SmartFleeChar(I(vm, 0), I(vm, 1), static_cast<float>(I(vm, 2)), I(vm, 3));
    return R::Continue;
}

// 0x017B SET_CHAR_AMMO ped weapon ammo (C3, 0x47CDC7).
CMD(SetCharAmmo) {
    vm.CollectParameters(s, 3);
    vm.world.peds->SetAmmo(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x00E1 IS_BUTTON_PRESSED pad button (C2, 0x4696B8): both read as 16 bits;
// CRunningScript::GetPadState (0x485B10) is not zero and pad 0 is not JustOutOfFrontEnd.
CMD(IsButtonPressed) {
    vm.CollectParameters(s, 2);
    const int pad = static_cast<std::uint16_t>(I(vm, 0));
    const int button = static_cast<std::uint16_t>(I(vm, 1));
    const bool pressed = vm.world.game->GetPadState(pad, button) != 0 && !vm.world.game->JustOutOfFrontEnd();
    vm.UpdateCompareFlag(s, pressed);
    return R::Continue;
}

// 0x01B5 FORCE_WEATHER weather (C1, 0x47D42B): read as 16 bits, zero-extended, to
// CWeather::ForceWeather (0x72A4E0).
CMD(ForceWeather) {
    vm.CollectParameters(s, 1);
    vm.world.game->ForceWeather(static_cast<std::uint16_t>(I(vm, 0)));
    return R::Continue;
}

// 0x035D MAKE_OBJECT_TARGETTABLE object on (C2, 0x482CDB).
CMD(MakeObjectTargettable) {
    vm.CollectParameters(s, 2);
    vm.world.objects->SetTargettable(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0366 HAS_OBJECT_BEEN_DAMAGED object (C1, 0x4831F8).
CMD(HasObjectBeenDamaged) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.objects->HasBeenDamaged(I(vm, 0)));
    return R::Continue;
}

// 0x0458 IS_PLAYER_TARGETTING_OBJECT player object (C2, 0x48A4A9): the player ped's target
// (0x71C) is an object (type 4) and is this one.
CMD(IsPlayerTargettingObject) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, vm.world.players->IsTargettingObject(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x05D4 TASK_ACHIEVE_HEADING ped degrees (C2, 0x49090B): FLD degrees, FMUL 0.0174533 (float at
// 0x8595EC), FSTP float; CTaskSimpleAchieveHeading(radians, 0.5, 0.2).
CMD(TaskAchieveHeading) {
    vm.CollectParameters(s, 2);
    const float radians = F(vm, 1) * 0.0174533f;
    vm.world.tasks->AchieveHeading(I(vm, 0), radians);
    return R::Continue;
}

// 0x0655 TASK_LOOK_AT_OBJECT ped object ms (C3, 0x4944E9): CIKChainManager look at the object
// for TaskTime(ms).
CMD(TaskLookAtObject) {
    vm.CollectParameters(s, 3);
    vm.world.tasks->LookAtObject(I(vm, 0), I(vm, 1), TaskTime(I(vm, 2)));
    return R::Continue;
}

// 0x0723 BREAK_OBJECT object effects (C2, 0x46D754).
CMD(BreakObject) {
    vm.CollectParameters(s, 2);
    vm.world.objects->Break(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x0729 TASK_USE_MOBILE_PHONE ped start (C2, 0x46DA35): start > 0 gives CTaskComplexUseMobilePhone
// (-1 ms); otherwise the phone task is stopped.
CMD(TaskUseMobilePhone) {
    vm.CollectParameters(s, 2);
    vm.world.tasks->UseMobilePhone(I(vm, 0), I(vm, 1) > 0);
    return R::Continue;
}

// 0x081A SET_CHAR_WEAPON_SKILL ped skill (C2, 0x473DA3): the low byte into CPed 0x72C.
CMD(SetCharWeaponSkill) {
    vm.CollectParameters(s, 2);
    vm.world.peds->Set(I(vm, 0), ScriptPeds::Setting::WeaponSkill, static_cast<std::uint8_t>(I(vm, 1)));
    return R::Continue;
}

// 0x08F4 SET_SCRIPT_LIMIT_TO_GANG_SIZE size (C1, 0x475FA0): the low byte into the player data's
// 0x43, then the player's group drops followers above the new limit.
CMD(SetScriptLimitToGangSize) {
    vm.CollectParameters(s, 1);
    vm.world.game->SetScriptLimitToGangSize(static_cast<std::uint8_t>(I(vm, 0)));
    return R::Continue;
}

#undef CMD

}

void RegisterStoryCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x01E7, SwitchRoadsOn}, {0x03BA, ClearAreaOfCars}, {0x052C, SetPlayerDrunkenness},
        {0x056D, DoesCharExist}, {0x05C9, TaskLookAbout}, {0x0631, SetGroupMember},
        {0x06C9, RemoveCharFromGroup}, {0x07B4, SetPlayerGroupRecruitment},
        {0x07CB, ListenToPlayerGroupCommands}, {0x0829, TaskDieNamedAnim}, {0x084D, ActivateInteriorPeds},
        {0x0864, EnableEntryExitPlayerGroupWarping}, {0x087E, SetCharDropsWeaponsWhenDead},
        {0x08AD, SetCharHasUsedEntryExit}, {0x097A, ReportMissionAudioEventAtPosition},
        {0x09A8, IsCharHeadMissing}, {0x09B5, SetCharSignalAfterKill}, {0x09DD, MakeRoomInPlayerGang},
        {0x0A20, SetPlayerGroupToFollowAlways}, {0x0185, IsCarHealthGreater}, {0x0227, GetCarHealth},
        {0x02AC, SetCarProofs}, {0x03AF, SwitchStreaming}, {0x04D7, FreezeCharPosition},
        {0x0519, FreezeCarPosition}, {0x05BE, TaskDie}, {0x05DD, TaskSmartFleeChar},
        {0x017B, SetCharAmmo}, {0x00E1, IsButtonPressed}, {0x01B5, ForceWeather},
        {0x035D, MakeObjectTargettable}, {0x0366, HasObjectBeenDamaged}, {0x0458, IsPlayerTargettingObject},
        {0x05D4, TaskAchieveHeading}, {0x0655, TaskLookAtObject}, {0x0723, BreakObject},
        {0x0729, TaskUseMobilePhone}, {0x081A, SetCharWeaponSkill}, {0x08F4, SetScriptLimitToGangSize},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

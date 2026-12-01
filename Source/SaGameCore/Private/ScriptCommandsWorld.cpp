// World-facing commands the start of the game reaches (main.scm's MAIN, INITIAL, INITIL2 and
// the threads they start, up to the first mission trigger). Each handler reads its parameters
// in the order of gta_sa.exe 1.0 US (tools/scm_exe_commands.py lists it next to the name) and
// hands the work to a ScriptWorld interface. Models below zero name main.scm's used objects
// where the executable's case looks them up (UsedObjectArray, 0xA44B88).
#include "ScriptCommandHelpers.h"

#include <bit>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// 0x0053 CREATE_PLAYER player x y z -> player (C4 S1, case 0x4668DC).
CMD(CreatePlayer) {
    vm.CollectParameters(s, 4);
    const std::int32_t player = I(vm, 0);
    vm.world.players->CreatePlayer(player, V3(vm, 1));
    Store(vm, s, {player});
    return R::Continue;
}

// 0x00C0 SET_TIME_OF_DAY hours minutes (C2).
CMD(SetTimeOfDay) {
    vm.CollectParameters(s, 2);
    vm.world.game->SetTimeOfDay(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0107 CREATE_OBJECT model x y z -> object (C4 S1); 0x029B CREATE_OBJECT_NO_OFFSET.
CMD(CreateObject) {
    vm.CollectParameters(s, 4);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    Store(vm, s, {vm.world.objects->Create(model, V3(vm, 1), command == 0x029B)});
    return R::Continue;
}

// 0x0118 IS_CHAR_DEAD ped (C1).
CMD(IsCharDead) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.peds->IsDead(I(vm, 0)));
    return R::Continue;
}

// 0x014B CREATE_CAR_GENERATOR x y z heading model colour1 colour2 force alarm lock min max
// -> generator (C12 S1); 0x09E2 CREATE_CAR_GENERATOR_WITH_PLATE adds a plate (C12 T S1).
CMD(CreateCarGenerator) {
    vm.CollectParameters(s, 12);
    const Vec3 at = V3(vm, 0);
    const float heading = F(vm, 3);
    const std::int32_t model = I(vm, 4);
    const std::int32_t c1 = I(vm, 5);
    const std::int32_t c2 = I(vm, 6);
    const bool force = I(vm, 7) != 0;
    const std::int32_t alarm = I(vm, 8);
    const std::int32_t lock = I(vm, 9);
    const std::int32_t minDelay = I(vm, 10);
    const std::int32_t maxDelay = I(vm, 11);
    const std::string plate = command == 0x09E2 ? Label(vm, s) : std::string();
    Store(vm, s, {vm.world.game->CreateCarGenerator(at, heading, model, c1, c2, force, alarm, lock, minDelay,
        maxDelay, plate)});
    return R::Continue;
}

// 0x014C SWITCH_CAR_GENERATOR generator count (C2).
CMD(SwitchCarGenerator) {
    vm.CollectParameters(s, 2);
    vm.world.game->SwitchCarGenerator(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0169 SET_FADING_COLOUR r g b (C3).
CMD(SetFadingColour) {
    vm.CollectParameters(s, 3);
    vm.world.camera->SetFadingColour(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x016A DO_FADE ms direction (C2, case 0x47C7C3): TheCamera.Fade(ms * 0.001, (u16)direction);
// a mission-cleanup script records whether it faded out.
CMD(DoFade) {
    vm.CollectParameters(s, 2);
    const float seconds = static_cast<float>(I(vm, 0)) * std::bit_cast<float>(0x3A83126Fu);
    vm.world.camera->Fade(seconds, static_cast<std::uint16_t>(I(vm, 1)));
    if (s.usesMissionCleanup) {
        vm.scriptHasFadedOut = I(vm, 1) != 1;
    }
    return R::Continue;
}

// 0x016C ADD_HOSPITAL_RESTART / 0x016D ADD_POLICE_RESTART x y z heading town (C5).
CMD(AddRestart) {
    vm.CollectParameters(s, 5);
    if (command == 0x016C) {
        vm.world.game->AddHospitalRestart(V3(vm, 0), F(vm, 3), I(vm, 4));
    } else {
        vm.world.game->AddPoliceRestart(V3(vm, 0), F(vm, 3), I(vm, 4));
    }
    return R::Continue;
}

// 0x0173 SET_CHAR_HEADING ped heading (C2).
CMD(SetCharHeading) {
    vm.CollectParameters(s, 2);
    vm.world.peds->SetHeading(I(vm, 0), F(vm, 1));
    return R::Continue;
}

// 0x0176 GET_OBJECT_HEADING object -> heading (C1 S1).
CMD(GetObjectHeading) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Bits(vm.world.objects->GetHeading(I(vm, 0)))});
    return R::Continue;
}

// 0x0177 SET_OBJECT_HEADING object heading (C2).
CMD(SetObjectHeading) {
    vm.CollectParameters(s, 2);
    vm.world.objects->SetHeading(I(vm, 0), F(vm, 1));
    return R::Continue;
}

// 0x018B CHANGE_BLIP_DISPLAY blip display (C2).
CMD(ChangeBlipDisplay) {
    vm.CollectParameters(s, 2);
    vm.world.game->ChangeBlipDisplay(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x01BB GET_OBJECT_COORDINATES object -> x y z (C1 S3).
CMD(GetObjectCoordinates) {
    vm.CollectParameters(s, 1);
    const Vec3 p = vm.world.objects->GetCoordinates(I(vm, 0));
    Store(vm, s, {Bits(p.x), Bits(p.y), Bits(p.z)});
    return R::Continue;
}

// 0x01BC SET_OBJECT_COORDINATES object x y z (C4).
CMD(SetObjectCoordinates) {
    vm.CollectParameters(s, 4);
    vm.world.objects->SetCoordinates(I(vm, 0), V3(vm, 1));
    return R::Continue;
}

// 0x01C7 DONT_REMOVE_OBJECT object (C1).
CMD(DontRemoveObject) {
    vm.CollectParameters(s, 1);
    vm.world.objects->DontRemove(I(vm, 0));
    return R::Continue;
}

// 0x01E8 SWITCH_ROADS_OFF x1 y1 z1 x2 y2 z2 (C6).
CMD(SwitchRoadsOff) {
    vm.CollectParameters(s, 6);
    vm.world.game->SwitchRoadsOff(V3(vm, 0), V3(vm, 3));
    return R::Continue;
}

// 0x01F0 SET_MAX_WANTED_LEVEL level (C1).
CMD(SetMaxWantedLevel) {
    vm.CollectParameters(s, 1);
    vm.world.game->SetMaxWantedLevel(I(vm, 0));
    return R::Continue;
}

// 0x01F5 GET_PLAYER_CHAR player -> ped (C1 S1).
CMD(GetPlayerChar) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.players->GetPlayerChar(I(vm, 0))});
    return R::Continue;
}

// 0x0213 CREATE_PICKUP model type x y z -> pickup (C5 P S1); 0x032B CREATE_PICKUP_WITH_AMMO
// model type ammo x y z (C6 P S1). The peek reads the output variable's current value.
CMD(CreatePickup) {
    const bool ammo = command == 0x032B;
    vm.CollectParameters(s, ammo ? 6 : 5);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    const std::int32_t type = I(vm, 1);
    const std::int32_t count = ammo ? I(vm, 2) : 0;
    const Vec3 at = V3(vm, ammo ? 3 : 2);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->CreatePickup(model, type, at, count, previous)});
    return R::Continue;
}

// 0x0256 IS_PLAYER_PLAYING player (C1).
CMD(IsPlayerPlaying) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.players->IsPlayerPlaying(I(vm, 0)));
    return R::Continue;
}

// 0x02B9 DEACTIVATE_GARAGE name (T).
CMD(DeactivateGarage) {
    vm.world.game->DeactivateGarage(Label(vm, s));
    return R::Continue;
}

// 0x02FA CHANGE_GARAGE_TYPE name type (T C1).
CMD(ChangeGarageType) {
    const std::string garage = Label(vm, s);
    vm.CollectParameters(s, 1);
    vm.world.game->ChangeGarageType(garage, I(vm, 0));
    return R::Continue;
}

// 0x030D SET_PROGRESS_TOTAL, 0x042C SET_TOTAL_NUMBER_OF_MISSIONS, 0x0997
// SET_MISSION_RESPECT_TOTAL (C1).
CMD(SetTotals) {
    vm.CollectParameters(s, 1);
    if (command == 0x030D) {
        vm.world.game->SetProgressTotal(I(vm, 0));
    } else if (command == 0x042C) {
        vm.world.game->SetTotalNumberOfMissions(I(vm, 0));
    } else {
        vm.world.game->SetMissionRespectTotal(I(vm, 0));
    }
    return R::Continue;
}

// 0x034D ROTATE_OBJECT object target step stopOnCollision (C4).
CMD(RotateObject) {
    vm.CollectParameters(s, 4);
    vm.world.objects->Rotate(I(vm, 0), F(vm, 1), F(vm, 2), I(vm, 3) != 0);
    return R::Continue;
}

// 0x0363 SET_VISIBILITY_OF_CLOSEST_OBJECT_OF_TYPE x y z radius model visible (C6).
CMD(SetVisibilityOfClosestObject) {
    vm.CollectParameters(s, 6);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 4));
    vm.world.objects->SetVisibilityOfClosestObjectOfType(V3(vm, 0), F(vm, 3), model, I(vm, 5) != 0);
    return R::Continue;
}

// 0x0373 SET_CAMERA_BEHIND_PLAYER.
CMD(SetCameraBehindPlayer) {
    vm.world.camera->SetCameraBehindPlayer();
    return R::Continue;
}

// 0x0392 SET_OBJECT_DYNAMIC, 0x0550 FREEZE_OBJECT_POSITION, 0x07F7
// SET_OBJECT_COLLISION_DAMAGE_EFFECT object flag (C2).
CMD(ObjectFlag) {
    vm.CollectParameters(s, 2);
    const bool on = I(vm, 1) != 0;
    if (command == 0x0392) {
        vm.world.objects->SetDynamic(I(vm, 0), on);
    } else if (command == 0x0550) {
        vm.world.objects->FreezePosition(I(vm, 0), on);
    } else {
        vm.world.objects->SetCollisionDamageEffect(I(vm, 0), on);
    }
    return R::Continue;
}

// 0x03B7 SWITCH_WORLD_PROCESSING, 0x06C8 SET_LA_RIOTS, 0x06CF DISPLAY_TIMER_BARS, 0x08F8
// SHOW_UPDATE_STATS, 0x09BA DISPLAY_ZONE_NAMES flag (C1).
CMD(GameSwitch) {
    vm.CollectParameters(s, 1);
    const bool on = I(vm, 0) != 0;
    switch (command) {
    case 0x03B7: vm.world.game->SwitchWorldProcessing(on); break;
    case 0x06C8: vm.world.game->SetLaRiots(on); break;
    case 0x06CF: vm.world.game->DisplayTimerBars(on); break;
    case 0x08F8: vm.world.game->ShowUpdateStats(on); break;
    default: vm.world.game->DisplayZoneNames(on); break;
    }
    return R::Continue;
}

// 0x03CB LOAD_SCENE x y z (C3).
CMD(LoadScene) {
    vm.CollectParameters(s, 3);
    vm.world.game->LoadScene(V3(vm, 0));
    return R::Continue;
}

// 0x0400 GET_OFFSET_FROM_OBJECT_IN_WORLD_COORDS object dx dy dz -> x y z (C4 S3).
CMD(GetOffsetFromObject) {
    vm.CollectParameters(s, 4);
    const Vec3 p = vm.world.objects->GetOffsetInWorldCoords(I(vm, 0), V3(vm, 1));
    Store(vm, s, {Bits(p.x), Bits(p.y), Bits(p.z)});
    return R::Continue;
}

// 0x0453 SET_OBJECT_ROTATION object x y z (C4).
CMD(SetObjectRotation) {
    vm.CollectParameters(s, 4);
    vm.world.objects->SetRotation(I(vm, 0), V3(vm, 1));
    return R::Continue;
}

// 0x0459 TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME label (T, case 0x48A503): the label in lower case;
// every active script whose name matches (strcmp) goes to the idle list, the running one too,
// which still finishes its frame.
CMD(TerminateAllScriptsWithThisName) {
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    for (char& c : label) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + 0x20);
        }
    }
    const std::string wanted(label, strnlen(label, 8));
    for (int i = vm.activeScripts; i >= 0;) {
        RunningScript& t = vm.scripts[i];
        const int next = t.next;
        if (t.Name() == wanted) {
            vm.RemoveScriptFromList(t, vm.activeScripts);
            vm.AddScriptToList(t, vm.idleScripts);
            vm.ShutdownThisScript(t);
        }
        i = next;
    }
    return R::Continue;
}

// 0x04CE ADD_SHORT_RANGE_SPRITE_BLIP_FOR_COORD / 0x0570 ..._FOR_CONTACT_POINT x y z sprite
// -> blip (C4 P S1).
CMD(AddSpriteBlip) {
    vm.CollectParameters(s, 4);
    const Vec3 at = V3(vm, 0);
    const std::int32_t sprite = I(vm, 3);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->AddShortRangeSpriteBlipForCoord(at, sprite, command == 0x0570, previous)});
    return R::Continue;
}

// 0x04E4 REQUEST_COLLISION x y (C2).
CMD(RequestCollision) {
    vm.CollectParameters(s, 2);
    vm.world.game->RequestCollision(F(vm, 0), F(vm, 1));
    return R::Continue;
}

// 0x04F8 ADD_SET_PIECE type and twelve coordinates (C13).
CMD(AddSetPiece) {
    vm.CollectParameters(s, 13);
    vm.world.game->AddSetPiece(I(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3), F(vm, 4), F(vm, 5), F(vm, 6), F(vm, 7),
        F(vm, 8), F(vm, 9), F(vm, 10), F(vm, 11), F(vm, 12));
    return R::Continue;
}

// 0x0517 CREATE_LOCKED_PROPERTY_PICKUP x y z message (C3 T P S1); 0x0518
// CREATE_FORSALE_PROPERTY_PICKUP x y z price message (C4 T P S1).
CMD(CreatePropertyPickup) {
    const bool forSale = command == 0x0518;
    vm.CollectParameters(s, forSale ? 4 : 3);
    const Vec3 at = V3(vm, 0);
    const std::int32_t price = forSale ? I(vm, 3) : 0;
    const std::string message = Label(vm, s);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->CreatePropertyPickup(at, price, message, forSale, previous)});
    return R::Continue;
}

// 0x0566 SET_OBJECT_AREA_VISIBLE object area (C2).
CMD(SetObjectAreaVisible) {
    vm.CollectParameters(s, 2);
    vm.world.objects->SetAreaVisible(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x058C GET_PROGRESS_PERCENTAGE -> float (S1).
CMD(GetProgressPercentage) {
    Store(vm, s, {Bits(vm.world.game->GetProgressPercentage())});
    return R::Continue;
}

// 0x0629 SET_INT_STAT / 0x062A SET_FLOAT_STAT stat value (C2).
CMD(SetStat) {
    vm.CollectParameters(s, 2);
    if (command == 0x0629) {
        vm.world.game->SetIntStat(I(vm, 0), I(vm, 1));
    } else {
        vm.world.game->SetFloatStat(I(vm, 0), F(vm, 1));
    }
    return R::Continue;
}

// 0x0652 GET_INT_STAT stat -> value (C1 S1).
CMD(GetIntStat) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.game->GetIntStat(I(vm, 0))});
    return R::Continue;
}

// 0x0746 SET_RELATIONSHIP type pedType otherPedType (C3).
CMD(SetRelationship) {
    vm.CollectParameters(s, 3);
    vm.world.game->SetRelationship(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// Zone settings: 0x0767 SET_ZONE_POPULATION_TYPE, 0x076A SET_ZONE_DEALER_STRENGTH, 0x0874
// SET_ZONE_POPULATION_RACE, 0x09B7 SET_ZONE_NO_COPS zone value (T C1); 0x076C
// SET_ZONE_GANG_STRENGTH zone gang strength (T C2).
CMD(ZoneSetting) {
    const std::string zone = Label(vm, s);
    vm.CollectParameters(s, command == 0x076C ? 2 : 1);
    switch (command) {
    case 0x0767: vm.world.game->SetZonePopulationType(zone, I(vm, 0)); break;
    case 0x076A: vm.world.game->SetZoneDealerStrength(zone, I(vm, 0)); break;
    case 0x076C: vm.world.game->SetZoneGangStrength(zone, I(vm, 0), I(vm, 1)); break;
    case 0x0874: vm.world.game->SetZonePopulationRace(zone, I(vm, 0)); break;
    default: vm.world.game->SetZoneNoCops(zone, I(vm, 0) != 0); break;
    }
    return R::Continue;
}

// 0x0776 REQUEST_IPL name (T).
CMD(RequestIpl) {
    vm.world.game->RequestIpl(Label(vm, s));
    return R::Continue;
}

// 0x07AF GET_PLAYER_GROUP player -> group (C1 S1).
CMD(GetPlayerGroup) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.players->GetPlayerGroup(I(vm, 0))});
    return R::Continue;
}

// 0x07FB SWITCH_ENTRY_EXIT name flag (T C1).
CMD(SwitchEntryExit) {
    const std::string name = Label(vm, s);
    vm.CollectParameters(s, 1);
    vm.world.game->SwitchEntryExit(name, I(vm, 0) != 0);
    return R::Continue;
}

// 0x0814 ADD_STUNT_JUMP start box, landing box, camera, reward (C16).
CMD(AddStuntJump) {
    vm.CollectParameters(s, 16);
    vm.world.game->AddStuntJump(V3(vm, 0), V3(vm, 3), V3(vm, 6), V3(vm, 9), V3(vm, 12), I(vm, 15));
    return R::Continue;
}

// 0x0827 CONNECT_LODS object lod (C2).
CMD(ConnectLods) {
    vm.CollectParameters(s, 2);
    vm.world.objects->ConnectLods(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x08B4 IS_GLOBAL_VAR_BIT_SET_CONST / 0x08B6 IS_GLOBAL_VAR_BIT_SET_LVAR value bit (C2, case
// 0x475244): value & (1 << bit), the shift count masked to five bits as x86 shl does.
CMD(IsBitSet) {
    vm.CollectParameters(s, 2);
    const auto mask = 1u << (static_cast<std::uint32_t>(I(vm, 1)) & 31u);
    vm.UpdateCompareFlag(s, (static_cast<std::uint32_t>(I(vm, 0)) & mask) != 0);
    return R::Continue;
}

// 0x08BA SET_GLOBAL_VAR_BIT_CONST var bit (V C1, case 0x475274).
CMD(SetBit) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    vm.CollectParameters(s, 1);
    const auto mask = 1u << (static_cast<std::uint32_t>(I(vm, 0)) & 31u);
    vm.SetInt(var, static_cast<std::int32_t>(static_cast<std::uint32_t>(vm.GetInt(var)) | mask));
    return R::Continue;
}

// 0x08CA INIT_ZONE_POPULATION_SETTINGS.
CMD(InitZonePopulationSettings) {
    vm.world.game->InitZonePopulationSettings();
    return R::Continue;
}

// 0x08E1 FIND_NUMBER_TAGS_TAGGED -> count (S1).
CMD(FindNumberTagsTagged) {
    Store(vm, s, {vm.world.game->FindNumberTagsTagged()});
    return R::Continue;
}

// 0x08E8 ATTACH_ANIMS_TO_MODEL model ifp (C1 T).
CMD(AttachAnimsToModel) {
    vm.CollectParameters(s, 1);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    vm.world.game->AttachAnimsToModel(model, Label(vm, s));
    return R::Continue;
}

// 0x0914 REGISTER_STREAMED_SCRIPT_INTERNAL index (C1, case 0x476788): the executable only
// reads the parameter.
CMD(RegisterStreamedScriptInternal) {
    vm.CollectParameters(s, 1);
    return R::Continue;
}

// 0x0958 CREATE_SNAPSHOT_PICKUP, 0x0959 CREATE_HORSESHOE_PICKUP, 0x095A CREATE_OYSTER_PICKUP
// x y z -> pickup (C3 S1).
CMD(CreateCollectablePickup) {
    vm.CollectParameters(s, 3);
    Store(vm, s, {vm.world.game->CreateCollectablePickup(command - 0x0958, V3(vm, 0))});
    return R::Continue;
}

// 0x09B4 SET_CLOSEST_ENTRY_EXIT_FLAG x y radius flag on (C5).
CMD(SetClosestEntryExitFlag) {
    vm.CollectParameters(s, 5);
    vm.world.game->SetClosestEntryExitFlag(F(vm, 0), F(vm, 1), F(vm, 2), I(vm, 3), I(vm, 4) != 0);
    return R::Continue;
}

// 0x09CA SET_OBJECT_PROOFS object bullet fire explosion collision melee (C6).
CMD(SetObjectProofs) {
    vm.CollectParameters(s, 6);
    vm.world.objects->SetProofs(I(vm, 0), I(vm, 1) != 0, I(vm, 2) != 0, I(vm, 3) != 0, I(vm, 4) != 0, I(vm, 5) != 0);
    return R::Continue;
}

// 0x0A17 SET_HAS_BEEN_OWNED_FOR_CAR_GENERATOR generator flag (C2).
CMD(SetHasBeenOwnedForCarGenerator) {
    vm.CollectParameters(s, 2);
    vm.world.game->SetHasBeenOwnedForCarGenerator(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

#undef CMD

}

void RegisterWorldCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x0053, CreatePlayer}, {0x00C0, SetTimeOfDay}, {0x0107, CreateObject}, {0x0118, IsCharDead},
        {0x014B, CreateCarGenerator}, {0x014C, SwitchCarGenerator}, {0x0169, SetFadingColour}, {0x016A, DoFade},
        {0x016C, AddRestart}, {0x016D, AddRestart}, {0x0173, SetCharHeading}, {0x0176, GetObjectHeading},
        {0x0177, SetObjectHeading}, {0x018B, ChangeBlipDisplay}, {0x01BB, GetObjectCoordinates},
        {0x01BC, SetObjectCoordinates}, {0x01C7, DontRemoveObject}, {0x01E8, SwitchRoadsOff},
        {0x01F0, SetMaxWantedLevel}, {0x01F5, GetPlayerChar}, {0x0213, CreatePickup}, {0x0256, IsPlayerPlaying},
        {0x029B, CreateObject}, {0x02B9, DeactivateGarage}, {0x02FA, ChangeGarageType}, {0x030D, SetTotals},
        {0x032B, CreatePickup}, {0x034D, RotateObject}, {0x0363, SetVisibilityOfClosestObject},
        {0x0373, SetCameraBehindPlayer}, {0x0392, ObjectFlag}, {0x03B7, GameSwitch}, {0x03CB, LoadScene},
        {0x0400, GetOffsetFromObject}, {0x042C, SetTotals}, {0x0453, SetObjectRotation},
        {0x0459, TerminateAllScriptsWithThisName}, {0x04CE, AddSpriteBlip}, {0x04E4, RequestCollision},
        {0x04F8, AddSetPiece}, {0x0517, CreatePropertyPickup}, {0x0518, CreatePropertyPickup},
        {0x0550, ObjectFlag}, {0x0566, SetObjectAreaVisible}, {0x0570, AddSpriteBlip},
        {0x058C, GetProgressPercentage}, {0x0629, SetStat}, {0x062A, SetStat}, {0x0652, GetIntStat},
        {0x06C8, GameSwitch}, {0x06CF, GameSwitch}, {0x0746, SetRelationship}, {0x0767, ZoneSetting},
        {0x076A, ZoneSetting}, {0x076C, ZoneSetting}, {0x0776, RequestIpl}, {0x07AF, GetPlayerGroup},
        {0x07F7, ObjectFlag}, {0x07FB, SwitchEntryExit}, {0x0814, AddStuntJump},
        {0x0827, ConnectLods}, {0x0874, ZoneSetting}, {0x08B4, IsBitSet},
        {0x08B6, IsBitSet}, {0x08BA, SetBit}, {0x08CA, InitZonePopulationSettings},
        {0x08E1, FindNumberTagsTagged}, {0x08E8, AttachAnimsToModel}, {0x08F8, GameSwitch},
        {0x0914, RegisterStreamedScriptInternal}, {0x0958, CreateCollectablePickup},
        {0x0959, CreateCollectablePickup}, {0x095A, CreateCollectablePickup}, {0x0997, SetTotals},
        {0x09B4, SetClosestEntryExitFlag}, {0x09B7, ZoneSetting}, {0x09BA, GameSwitch},
        {0x09CA, SetObjectProofs}, {0x09E2, CreateCarGenerator}, {0x0A17, SetHasBeenOwnedForCarGenerator},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

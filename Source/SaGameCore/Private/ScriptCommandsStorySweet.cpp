// Commands the story missions reach once the headless story pilot plays them through
// (script_vm_main --pilot, docs/notes/story.ru.md): SWEET1 to SWEET4 and the threads beside them.
// 0x00C2 0x01C1 0x03C0 0x0495 0x04AD 0x0509 0x056C 0x0602 are ScriptCommandsOddJobs.cpp's.
// Each case reads its parameters as gta_sa.exe 1.0 US does (case addresses in the comments).
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// 0x04FC GET_WHEELIE_STATS player -> six values (C1 S6, case 0x48C6D1): CPlayerInfo
// (0xB7CD98 + player * 0x190) words 0x118..0x12C are stored as they are (three of them are
// floats) and then zeroed.
CMD(GetWheelieStats) {
    vm.CollectParameters(s, 1);
    std::int32_t stats[6]{};
    vm.world.players->TakeBestStunts(I(vm, 0), stats);
    Store(vm, s, {stats[0], stats[1], stats[2], stats[3], stats[4], stats[5]});
    return R::Continue;
}

// 0x03BF SET_EVERYONE_IGNORE_PLAYER player on (C2, case 0x484B95): the player ped's CWanted
// m_bEverybodyBackOff; switching it on also stops all law enforcers in their tracks.
CMD(SetEveryoneIgnorePlayer) {
    vm.CollectParameters(s, 2);
    vm.world.players->SetEverybodyIgnorePlayer(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x01F3 IS_CAR_IN_AIR_PROPER car (C1, case 0x47DEC8): true unless one of the entities the car
// collided with in its last step is a building or a vehicle (m_nType & 7 of 1 or 2); peds and
// objects under the wheels still count as air. A world that does not know the collisions (-1)
// answers false.
bool CarInAirProper(const std::uint8_t* types, int count) {
    bool inAir = true;
    for (int i = 0; i < count; ++i) {
        const int type = types[i] & 7;
        if (type == 1 || type == 2) {
            inAir = false;
        }
    }
    return inAir;
}

CMD(IsCarInAirProper) {
    vm.CollectParameters(s, 1);
    std::uint8_t types[6]{};
    const int count = vm.world.vehicles->GetCollidedEntityTypes(I(vm, 0), types);
    vm.UpdateCompareFlag(s, count >= 0 && CarInAirProper(types, count > 6 ? 6 : count));
    return R::Continue;
}

// SWEET4 "Drive-By".

// 0x08EA SET_CREATE_RANDOM_GANG_MEMBERS on (C1, case 0x475C91), 0x099E SET_CREATE_RANDOM_COPS on
// (C1, case 0x478FB2): the "don't create" byte is (on == 0). 0x072C SWITCH_COPS_ON_BIKES on (C1,
// case 0x46DBE9): m_bDisableCopBikes = (on == 0) through 0x407D10. 0x0335 SET_FREE_RESPRAYS on
// (C1, case 0x481808): RespraysAreFree = (on != 0) (EDI is 0 in the handler 0x481300).
CMD(SetGameSwitch) {
    vm.CollectParameters(s, 1);
    const bool on = I(vm, 0) != 0;
    using Switch = ScriptGame::Switch;
    switch (command) {
    case 0x08EA: vm.world.game->SetSwitch(Switch::DontCreateRandomGangMembers, !on); break;
    case 0x099E: vm.world.game->SetSwitch(Switch::DontCreateRandomCops, !on); break;
    case 0x072C: vm.world.game->SetSwitch(Switch::DisableCopBikes, !on); break;
    default: vm.world.game->SetSwitch(Switch::RespraysAreFree, on); break;
    }
    return R::Continue;
}

// 0x0407 GET_OFFSET_FROM_CAR_IN_WORLD_COORDS car dx dy dz -> x y z (C4 S3, case 0x489831).
CMD(GetOffsetFromCar) {
    vm.CollectParameters(s, 4);
    const Vec3 at = vm.world.vehicles->GetOffsetInWorldCoords(I(vm, 0), V3(vm, 1));
    Store(vm, s, {Bits(at.x), Bits(at.y), Bits(at.z)});
    return R::Continue;
}

// 0x0657 OPEN_CAR_DOOR car door (C2, case 0x49467B); 0x0697 POP_CAR_PANEL car panel effects (C3,
// case 0x495AF4: the flag is effects != 0); 0x0698 FIX_CAR_PANEL car panel (C2, case 0x495B44);
// 0x04E1 POP_CAR_BOOT car (C1, case 0x48C1DD).
CMD(CarParts) {
    ScriptVehicles& cars = *vm.world.vehicles;
    switch (command) {
    case 0x0657:
        vm.CollectParameters(s, 2);
        cars.OpenDoor(I(vm, 0), I(vm, 1));
        break;
    case 0x0697:
        vm.CollectParameters(s, 3);
        cars.PopPanel(I(vm, 0), I(vm, 1), I(vm, 2) != 0);
        break;
    case 0x0698:
        vm.CollectParameters(s, 2);
        cars.FixPanel(I(vm, 0), I(vm, 1));
        break;
    default:
        vm.CollectParameters(s, 1);
        cars.PopBoot(I(vm, 0));
        break;
    }
    return R::Continue;
}

// 0x0672 TASK_DESTROY_CAR ped car (C2, case 0x494DC6).
CMD(TaskDestroyCar) {
    vm.CollectParameters(s, 2);
    vm.world.tasks->DestroyCar(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0637 TASK_GO_TO_COORD_WHILE_SHOOTING ped x y z moveState radius slowDown target (C8, case
// 0x4928AD): the target through CPedPool::GetAtRef, the aim offset (0, 0, 0).
CMD(TaskGoToCoordWhileShooting) {
    vm.CollectParameters(s, 8);
    vm.world.tasks->GoToCoordWhileShooting(I(vm, 0), V3(vm, 1), I(vm, 4), F(vm, 5), F(vm, 6), I(vm, 7));
    return R::Continue;
}

// 0x06E3 TASK_WEAPON_ROLL ped right (C2, case 0x498259): CTaskSimpleRunAnim(0, 0x3B or 0x39, 4.0).
CMD(TaskWeaponRoll) {
    vm.CollectParameters(s, 2);
    vm.world.tasks->WeaponRoll(I(vm, 0), I(vm, 1) != 0 ? 0x3B : 0x39);
    return R::Continue;
}

// 0x05DB TASK_FLEE_CHAR ped from radius time (C4, case 0x490B7E): the radius bits through FILD
// (an integer parameter), the time as it is (no -1/-2 conversion), scream on.
CMD(TaskFleeChar) {
    vm.CollectParameters(s, 4);
    vm.world.tasks->FleeChar(I(vm, 0), I(vm, 1), static_cast<float>(I(vm, 2)), I(vm, 3));
    return R::Continue;
}

// 0x06C7 TASK_CAR_TEMP_ACTION ped car action time (C4, case 0x497C50): the car through
// CVehiclePool::GetAtRef unless it is -1 (then null), CTaskSimpleCarSetTempAction(car, action, time).
CMD(TaskCarTempAction) {
    vm.CollectParameters(s, 4);
    vm.world.tasks->CarTempAction(I(vm, 0), I(vm, 1), I(vm, 2), I(vm, 3));
    return R::Continue;
}

#undef CMD

}

void RegisterStorySweetCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x04FC, GetWheelieStats}, {0x03BF, SetEveryoneIgnorePlayer},
        {0x01F3, IsCarInAirProper},
        {0x08EA, SetGameSwitch}, {0x099E, SetGameSwitch}, {0x072C, SetGameSwitch}, {0x0335, SetGameSwitch},
        {0x0407, GetOffsetFromCar}, {0x0657, CarParts}, {0x0697, CarParts},
        {0x0698, CarParts}, {0x04E1, CarParts}, {0x0672, TaskDestroyCar}, {0x0637, TaskGoToCoordWhileShooting},
        {0x06E3, TaskWeaponRoll}, {0x05DB, TaskFleeChar}, {0x06C7, TaskCarTempAction},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

// TASK_* commands and task sequences that the first missions reach. Each case reads its
// parameters as gta_sa.exe 1.0 US does, builds the task and hands it to
// CRunningScript::GivePedScriptedTask, which ScriptTasks implements (a ped handle of -1 adds
// the task to the open sequence).
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

constexpr std::uint8_t kCleanupSequence = 8;

// 0x04EB TASK_TOGGLE_DUCK ped duck, 0x05BA TASK_STAND_STILL ped ms, 0x05CD TASK_LEAVE_CAR ped
// car, 0x05E2 TASK_KILL_CHAR_ON_FOOT ped target, 0x0622 TASK_LEAVE_CAR_IMMEDIATELY ped car,
// 0x0639 TASK_TURN_CHAR_TO_FACE_CHAR ped other (C2).
CMD(TaskTwo) {
    vm.CollectParameters(s, 2);
    ScriptTasks& tasks = *vm.world.tasks;
    const std::int32_t ped = I(vm, 0);
    switch (command) {
    case 0x04EB: tasks.ToggleDuck(ped, I(vm, 1) != 0); break;
    case 0x05BA: tasks.StandStill(ped, I(vm, 1)); break;
    case 0x05CD: tasks.LeaveCar(ped, I(vm, 1)); break;
    case 0x05E2: tasks.KillCharOnFoot(ped, I(vm, 1)); break;
    case 0x0622: tasks.LeaveCarImmediately(ped, I(vm, 1)); break;
    default: tasks.TurnCharToFaceChar(ped, I(vm, 1)); break;
    }
    return R::Continue;
}

// 0x0633 TASK_LEAVE_ANY_CAR, 0x05DE TASK_WANDER_STANDARD ped (C1).
CMD(TaskOne) {
    vm.CollectParameters(s, 1);
    if (command == 0x0633) {
        vm.world.tasks->LeaveAnyCar(I(vm, 0));
    } else {
        vm.world.tasks->WanderStandard(I(vm, 0));
    }
    return R::Continue;
}

// 0x072A TASK_WARP_CHAR_INTO_CAR_AS_DRIVER ped car, 0x0643 SET_SEQUENCE_TO_REPEAT sequence on (C2).
CMD(TaskPair) {
    vm.CollectParameters(s, 2);
    if (command == 0x072A) {
        vm.world.tasks->WarpCharIntoCarAsDriver(I(vm, 0), I(vm, 1));
    } else {
        vm.world.tasks->SetSequenceToRepeat(I(vm, 0), I(vm, 1) != 0);
    }
    return R::Continue;
}

// 0x0646 GET_SEQUENCE_PROGRESS ped -> progress (C1 S1).
CMD(GetSequenceProgress) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.tasks->GetSequenceProgress(I(vm, 0))});
    return R::Continue;
}

// 0x0677 TASK_CHAT_WITH_CHAR ped other leader unknown (C4).
CMD(TaskChatWithChar) {
    vm.CollectParameters(s, 4);
    vm.world.tasks->ChatWithChar(I(vm, 0), I(vm, 1), I(vm, 2) != 0, I(vm, 3));
    return R::Continue;
}

// 0x06A8 TASK_GOTO_CHAR_OFFSET ped target ms radius angle (C5).
CMD(TaskGotoCharOffset) {
    vm.CollectParameters(s, 5);
    vm.world.tasks->GotoCharOffset(I(vm, 0), I(vm, 1), I(vm, 2), F(vm, 3), F(vm, 4));
    return R::Continue;
}

// 0x05CA TASK_ENTER_CAR_AS_PASSENGER ped car ms seat (C4); 0x05CB ..._AS_DRIVER ped car ms (C3).
CMD(TaskEnterCar) {
    if (command == 0x05CA) {
        vm.CollectParameters(s, 4);
        vm.world.tasks->EnterCarAsPassenger(I(vm, 0), I(vm, 1), I(vm, 2), I(vm, 3));
    } else {
        vm.CollectParameters(s, 3);
        vm.world.tasks->EnterCarAsDriver(I(vm, 0), I(vm, 1), I(vm, 2));
    }
    return R::Continue;
}

// 0x05D1 TASK_CAR_DRIVE_TO_COORD ped car x y z speed mode model style (C9).
CMD(TaskCarDriveToCoord) {
    vm.CollectParameters(s, 9);
    vm.world.tasks->CarDriveToCoord(I(vm, 0), I(vm, 1), V3(vm, 2), F(vm, 5), I(vm, 6), I(vm, 7), I(vm, 8));
    return R::Continue;
}

// 0x05D2 TASK_CAR_DRIVE_WANDER ped car speed style (C4).
CMD(TaskCarDriveWander) {
    vm.CollectParameters(s, 4);
    vm.world.tasks->CarDriveWander(I(vm, 0), I(vm, 1), F(vm, 2), I(vm, 3));
    return R::Continue;
}

// 0x06E1 TASK_CAR_MISSION ped car target mission speed style (C6).
CMD(TaskCarMission) {
    vm.CollectParameters(s, 6);
    vm.world.tasks->CarMission(I(vm, 0), I(vm, 1), I(vm, 2), I(vm, 3), F(vm, 4), I(vm, 5));
    return R::Continue;
}

// 0x05D3 TASK_GO_STRAIGHT_TO_COORD ped x y z moveState ms, 0x0603 TASK_GO_TO_COORD_ANY_MEANS
// ped x y z moveState car (C6).
CMD(TaskGoToCoord) {
    vm.CollectParameters(s, 6);
    if (command == 0x05D3) {
        vm.world.tasks->GoStraightToCoord(I(vm, 0), V3(vm, 1), I(vm, 4), I(vm, 5));
    } else {
        vm.world.tasks->GoToCoordAnyMeans(I(vm, 0), V3(vm, 1), I(vm, 4), I(vm, 5));
    }
    return R::Continue;
}

// 0x05D6 FLUSH_ROUTE; 0x05D7 EXTEND_ROUTE x y z (C3); 0x05D8 TASK_FOLLOW_POINT_ROUTE ped
// moveState mode (C3).
CMD(Route) {
    switch (command) {
    case 0x05D6:
        vm.world.tasks->FlushRoute();
        break;
    case 0x05D7:
        vm.CollectParameters(s, 3);
        vm.world.tasks->ExtendRoute(V3(vm, 0));
        break;
    default:
        vm.CollectParameters(s, 3);
        vm.world.tasks->FollowPointRoute(I(vm, 0), I(vm, 1), I(vm, 2));
        break;
    }
    return R::Continue;
}

// 0x0634 TASK_KILL_CHAR_ON_FOOT_WHILE_DUCKING ped target flags duckTime chance (C5).
CMD(TaskKillCharOnFootWhileDucking) {
    vm.CollectParameters(s, 5);
    vm.world.tasks->KillCharOnFootWhileDucking(I(vm, 0), I(vm, 1), I(vm, 2), I(vm, 3), I(vm, 4));
    return R::Continue;
}

// 0x0668 TASK_SHOOT_AT_COORD ped x y z ms (C5).
CMD(TaskShootAtCoord) {
    vm.CollectParameters(s, 5);
    vm.world.tasks->ShootAtCoord(I(vm, 0), V3(vm, 1), I(vm, 4));
    return R::Continue;
}

// 0x0673 TASK_DIVE_AND_GET_UP ped dx dy ms (C4).
CMD(TaskDiveAndGetUp) {
    vm.CollectParameters(s, 4);
    vm.world.tasks->DiveAndGetUp(I(vm, 0), F(vm, 1), F(vm, 2), I(vm, 3));
    return R::Continue;
}

// 0x0713 TASK_DRIVE_BY ped targetPed targetCar x y z radius style rightSideOnly fireRate (C10).
CMD(TaskDriveBy) {
    vm.CollectParameters(s, 10);
    vm.world.tasks->DriveBy(I(vm, 0), I(vm, 1), I(vm, 2), V3(vm, 3), F(vm, 6), I(vm, 7), I(vm, 8) != 0, I(vm, 9));
    return R::Continue;
}

// 0x0605 TASK_PLAY_ANIM, 0x0812 TASK_PLAY_ANIM_NON_INTERRUPTABLE ped anim block delta loop
// lockX lockY lockFinal ms (C1 T T C6, CRunningScript::PlayAnimScriptCommand 0x1569460): the
// animation name is read with 24 bytes, the block with 16 (ammu.scm's SHP_G_LIFT_IN is longer
// than 8).
CMD(TaskPlayAnim) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    const std::string anim = LabelOf<24>(vm, s);
    const std::string block = LabelOf<16>(vm, s);
    vm.CollectParameters(s, 6);
    vm.world.tasks->PlayAnim(ped, anim, block, F(vm, 0), I(vm, 1) != 0, I(vm, 2) != 0, I(vm, 3) != 0, I(vm, 4) != 0,
        I(vm, 5), command == 0x0812);
    return R::Continue;
}

// 0x070A TASK_PICK_UP_OBJECT ped object x y z bone flag anim block time (C7 T T C1,
// CRunningScript::ScriptTaskPickUpObject 0x156B440): the clip read with 0x18 bytes, the block
// with 0x10 (0x156B4D4, 0x156B4EA).
CMD(TaskPickUpObject) {
    vm.CollectParameters(s, 7);
    const std::int32_t ped = I(vm, 0);
    const std::int32_t object = I(vm, 1);
    const Vec3 offset = V3(vm, 2);
    const int bone = I(vm, 5);
    const int flag = I(vm, 6);
    const std::string anim = LabelOf<0x18>(vm, s);
    const std::string block = LabelOf<0x10>(vm, s);
    vm.CollectParameters(s, 1);
    vm.world.tasks->PickUpObject(ped, object, offset, bone, flag, anim, block, I(vm, 0));
    return R::Continue;
}

// 0x0615 OPEN_SEQUENCE_TASK -> sequence (P S1, case 0x49186F): the old handle in the output
// variable is peeked; a mission script's new sequence goes on the cleanup list, a failed one
// (-1) does not.
CMD(OpenSequenceTask) {
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t sequence = vm.world.tasks->OpenSequence(previous, s.usesMissionCleanup);
    if (sequence != -1 && s.usesMissionCleanup) {
        vm.AddToMissionCleanup(sequence, kCleanupSequence);
    }
    Store(vm, s, {sequence});
    return R::Continue;
}

// 0x0616 CLOSE_SEQUENCE_TASK, 0x061B CLEAR_SEQUENCE_TASK sequence (C1).
CMD(SequenceTask) {
    vm.CollectParameters(s, 1);
    if (command == 0x0616) {
        vm.world.tasks->CloseSequence(I(vm, 0));
    } else {
        vm.world.tasks->ClearSequence(I(vm, 0));
        if (s.usesMissionCleanup) {
            vm.RemoveFromMissionCleanup(I(vm, 0), kCleanupSequence);
        }
    }
    return R::Continue;
}

// 0x0618 PERFORM_SEQUENCE_TASK ped sequence (C2).
CMD(PerformSequenceTask) {
    vm.CollectParameters(s, 2);
    vm.world.tasks->PerformSequence(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x062E GET_SCRIPT_TASK_STATUS ped command -> status (C2 S1).
CMD(GetScriptTaskStatus) {
    vm.CollectParameters(s, 2);
    Store(vm, s, {vm.world.tasks->GetScriptTaskStatus(I(vm, 0), I(vm, 1))});
    return R::Continue;
}

// 0x07A1 SET_NEXT_DESIRED_MOVE_STATE state (C1): the move state of the next scripted go-to task.
CMD(SetNextDesiredMoveState) {
    vm.CollectParameters(s, 1);
    vm.world.game->SetNextDesiredMoveState(I(vm, 0));
    return R::Continue;
}

// 0x060A LOAD_CHAR_DECISION_MAKER type -> decision maker (C1 P S1): a mission script's goes on
// the cleanup list (type 9).
CMD(LoadCharDecisionMaker) {
    vm.CollectParameters(s, 1);
    const std::int32_t type = I(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t maker = vm.world.game->LoadCharDecisionMaker(type, previous, s.usesMissionCleanup);
    Store(vm, s, {maker});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(maker, 9);
    }
    return R::Continue;
}

#undef CMD

}

void RegisterTaskCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x04EB, TaskTwo}, {0x05BA, TaskTwo}, {0x05CA, TaskEnterCar}, {0x05CB, TaskEnterCar}, {0x05CD, TaskTwo},
        {0x05D1, TaskCarDriveToCoord}, {0x05D2, TaskCarDriveWander}, {0x05D3, TaskGoToCoord}, {0x05D6, Route},
        {0x05D7, Route}, {0x05D8, Route}, {0x05E2, TaskTwo}, {0x0603, TaskGoToCoord}, {0x0605, TaskPlayAnim},
        {0x060A, LoadCharDecisionMaker}, {0x0615, OpenSequenceTask}, {0x0616, SequenceTask},
        {0x0618, PerformSequenceTask}, {0x061B, SequenceTask}, {0x0622, TaskTwo}, {0x062E, GetScriptTaskStatus},
        {0x0633, TaskOne}, {0x05DE, TaskOne}, {0x072A, TaskPair}, {0x0643, TaskPair},
        {0x0646, GetSequenceProgress}, {0x0677, TaskChatWithChar}, {0x06A8, TaskGotoCharOffset}, {0x0634, TaskKillCharOnFootWhileDucking}, {0x0639, TaskTwo},
        {0x0668, TaskShootAtCoord}, {0x0673, TaskDiveAndGetUp}, {0x06E1, TaskCarMission},
        {0x070A, TaskPickUpObject}, {0x0713, TaskDriveBy}, {0x07A1, SetNextDesiredMoveState},
        {0x0812, TaskPlayAnim},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

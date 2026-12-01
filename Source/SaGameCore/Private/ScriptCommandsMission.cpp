// Mission flow commands that belong to the VM, from the gta_sa.exe 1.0 US disassembly.
#include "ScriptVm.h"
#include "ScriptWorld.h"

#include <algorithm>
#include <cstring>

namespace sa::scm {
namespace {

using R = OpcodeResult;

// 0x0417 LOAD_AND_LAUNCH_MISSION_INTERNAL id (case 0x489921). The mission's 69 000 bytes are
// read from main.scm at MultiScriptArray[id] into the mission block (a shorter read leaves
// the rest of the block as it was), mission locals are wiped and the new script is the
// mission. Mission packs (NumberOfExclusiveMissionScripts, MPACK files) are not supported.
R LoadAndLaunchMission(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    const std::int32_t id = vm.scriptParams[0];
    if (vm.numberOfExclusiveMissionScripts > 0) {
        vm.Fault(s, "mission packs are not supported");
        return R::Wait;
    }
    if (id < 0 || id >= kMaxMissionScripts) {
        vm.Fault(s, "mission id out of range");
        return R::Wait;
    }
    vm.LoadAndLaunchMission(id);
    return R::Continue;
}

// 0x00D7 LAUNCH_MISSION label: a plain new script (0x46943A).
R LaunchMission(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    vm.StartNewScript(static_cast<std::uint32_t>(vm.scriptParams[0]));
    return R::Continue;
}

// 0x00D8 MISSION_HAS_FINISHED: CMissionCleanup::Process for a script that uses it (0x46945E).
R MissionHasFinished(ScriptVm& vm, RunningScript& s, int) {
    if (s.usesMissionCleanup) {
        vm.ProcessMissionCleanup();
    }
    return R::Continue;
}

// 0x0111 SET_DEATHARREST_STATE flag: only the value 1 enables the check.
R SetDeathArrestState(ScriptVm& vm, RunningScript& s, int) {
    vm.CollectParameters(s, 1);
    s.isDeathArrestCheckEnabled = vm.scriptParams[0] == 1;
    return R::Continue;
}

// 0x0112 HAS_DEATHARREST_BEEN_EXECUTED.
R HasDeathArrestBeenExecuted(ScriptVm& vm, RunningScript& s, int) {
    vm.UpdateCompareFlag(s, s.doneDeathArrest);
    return R::Continue;
}

// 0x0180 SET_ON_MISSION_FLAG $var (0x47CE00): skips the type byte and keeps the 16-bit offset
// of the global, whatever the type.
R SetOnMissionFlag(ScriptVm& vm, RunningScript& s, int) {
    s.ip += 1;
    vm.onAMissionFlag = static_cast<std::uint16_t>(vm.FetchInt16(s));
    return R::Continue;
}

// 0x0317 REGISTER_MISSION_GIVEN: CStats::IncrementStat(146 MISSION_ATTEMPTS, 1.0).
R RegisterMissionGiven(ScriptVm& vm, RunningScript&, int) {
    vm.world.game->IncrementStat(146, 1.0f);
    return R::Continue;
}

// 0x0318 REGISTER_MISSION_PASSED label (0x480D75): the stats and the last-mission text go to
// the game (CStats::RegisterMissionPassed and friends).
R RegisterMissionPassed(ScriptVm& vm, RunningScript& s, int) {
    char label[8]{};
    vm.ReadTextLabelFromScript(s, label, 8);
    vm.world.game->RegisterMissionPassed(std::string_view(label, strnlen(label, 8)));
    return R::Continue;
}

}

// The body of 0x0417 LOAD_AND_LAUNCH_MISSION_INTERNAL for a valid id.
void ScriptVm::LoadAndLaunchMission(std::int32_t id) {
    world.game->SuspendTimer(true);
    const auto& file = MainScm();
    const auto offset = static_cast<std::uint32_t>(multiScriptArray[static_cast<std::size_t>(id)]);
    if (offset < file.size()) {
        const std::size_t count = std::min<std::size_t>(kMissionScriptSize, file.size() - offset);
        std::memcpy(&scriptSpace[kMainScriptSize], &file[offset], count);
        missionLocals.fill(0);
        RunningScript* mission = StartNewScript(kMainScriptSize);
        if (mission) {
            mission->usesMissionCleanup = true;
            mission->isMission = true;
            mission->baseIp = kMainScriptSize;
        }
        alreadyRunningAMissionScript = true;
        world.game->ClearSkip(false);
    }
    world.game->SuspendTimer(false);
}

void RegisterMissionCommands() {
    ScriptVm::Register(0x00D7, LaunchMission);
    ScriptVm::Register(0x00D8, MissionHasFinished);
    ScriptVm::Register(0x0111, SetDeathArrestState);
    ScriptVm::Register(0x0112, HasDeathArrestBeenExecuted);
    ScriptVm::Register(0x0180, SetOnMissionFlag);
    ScriptVm::Register(0x0317, RegisterMissionGiven);
    ScriptVm::Register(0x0318, RegisterMissionPassed);
    ScriptVm::Register(0x0417, LoadAndLaunchMission);
}

}

// The commands of interiors and mission audio not registered elsewhere: parameters in the order
// of gta_sa.exe 1.0 US. docs/notes/interiors.ru.md.
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// 0x03D7 SET_MISSION_AUDIO_POSITION slot x y z (C4, case 0x4853E2): CAudioEngine::
// SetMissionAudioPosition((uint8)(slot) - 1, position).
CMD(SetMissionAudioPosition) {
    vm.CollectParameters(s, 4);
    vm.world.audio->SetMissionAudioPosition(I(vm, 0), {F(vm, 1), F(vm, 2), F(vm, 3)});
    return R::Continue;
}

#undef CMD

}

void RegisterInteriorCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x03D7, SetMissionAudioPosition},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

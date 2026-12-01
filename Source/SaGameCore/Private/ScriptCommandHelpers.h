#pragma once

// Helpers shared by the command files: parameters as ints, floats and vectors, text labels and
// stored results, read and written exactly as the executable's handlers do.
#include "ScriptVm.h"
#include "ScriptWorld.h"

#include <bit>
#include <cstring>
#include <initializer_list>
#include <string>

namespace sa::scm::commands {

using R = OpcodeResult;

inline std::int32_t I(ScriptVm& vm, int i) { return vm.scriptParams[i]; }
inline float F(ScriptVm& vm, int i) { return std::bit_cast<float>(vm.scriptParams[i]); }
inline Vec3 V3(ScriptVm& vm, int i) { return {F(vm, i), F(vm, i + 1), F(vm, i + 2)}; }

inline std::string Label(ScriptVm& vm, RunningScript& s) {
    char text[8]{};
    vm.ReadTextLabelFromScript(s, text, 8);
    return std::string(text, strnlen(text, 8));
}

// A label the handler reads into a longer buffer (animation names: 24 bytes, blocks: 16).
template <std::size_t Size>
inline std::string LabelOf(ScriptVm& vm, RunningScript& s) {
    char text[Size]{};
    vm.ReadTextLabelFromScript(s, text, Size);
    return std::string(text, strnlen(text, Size));
}

inline void Store(ScriptVm& vm, RunningScript& s, std::initializer_list<std::int32_t> values) {
    int i = 0;
    for (std::int32_t v : values) {
        vm.scriptParams[i++] = v;
    }
    vm.StoreParameters(s, i);
}

inline std::int32_t Bits(float value) { return std::bit_cast<std::int32_t>(value); }

#define SCM_COMMAND(name) R name(ScriptVm& vm, [[maybe_unused]] RunningScript& s, [[maybe_unused]] int command)

}

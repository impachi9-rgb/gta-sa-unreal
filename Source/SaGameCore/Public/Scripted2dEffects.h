#pragma once

#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {

inline constexpr std::uint16_t kScripted2dEffectCount = 64;

struct ScriptedEffectEndpoint {
    std::int32_t effect{}, waitingTask{}, partnerTask{}, partnerUseMode{};
};
struct ScriptedEffectPair {
    std::array<ScriptedEffectEndpoint, 2> endpoints{};
    std::uint8_t usePartnerImmediately{};
};
struct ScriptedEffectPairs {
    std::int32_t count{};
    std::array<ScriptedEffectPair, 4> pairs{};
};
struct Scripted2dEffectSlot {
    std::uint8_t active{};
    std::uint16_t scriptReference{};
    std::int32_t sequenceTask{};
    std::array<std::int32_t, 4> userTypes{}, userPedTypes{};
    std::uint8_t useList{};
    ScriptedEffectPairs effectPairs{};
    std::uint8_t useAgain{};
    float radius{};
};
struct Scripted2dEffectsState {
    std::array<Scripted2dEffectSlot, kScripted2dEffectCount> slots{};
};
struct ScriptedEffectReleaseServices {
    // The host chooses the manager handle; it is not an x86 pointer.
    std::function<std::uint32_t()> getManager;
    std::function<void(std::uint32_t, std::uint16_t)> removeEffect;
};

SA_CORE_API void InitializeScripted2dEffects(Scripted2dEffectsState& state);
SA_CORE_API std::int32_t AddScripted2dEffect(Scripted2dEffectsState& state, float radius);
// Requires a valid slot, including a slot that is already inactive.
SA_CORE_API void ReturnScripted2dEffect(Scripted2dEffectsState& state, std::uint16_t index,
    const ScriptedEffectReleaseServices& services);
// The host resolves an effect reference to an optional slot. Out-of-pool references
// have no slot; invalid pair locations remain -1 instead of becoming a dereference.
SA_CORE_API std::int32_t FindScripted2dEffectIndex(std::optional<std::uint16_t> effect);
SA_CORE_API std::int32_t GetScriptedEffectPairIndex(std::optional<std::uint16_t> effect);

} // namespace sa

#include "Scripted2dEffects.h"

namespace sa {
namespace {
// CScriptedEffectPairs reset helper, 0x6F9EB0. The second partnerTask
// of each pair is skipped by the original stores and deliberately survives.
void ResetPairs(ScriptedEffectPairs& pairs) {
    pairs.count = 0;
    for (auto& pair : pairs.pairs) {
        pair.endpoints[0] = {-1, -1, -1, -1};
        pair.endpoints[1].effect = -1;
        pair.endpoints[1].waitingTask = -1;
        pair.endpoints[1].partnerUseMode = -1;
        pair.usePartnerImmediately = 0;
    }
}
void ResetAllocation(Scripted2dEffectSlot& slot) {
    slot.sequenceTask = -1;
    slot.userTypes.fill(-1);
    slot.userPedTypes.fill(-1);
    slot.useList = 0;
    ResetPairs(slot.effectPairs);
    slot.useAgain = 0;
}
}

// CScripted2dEffects::Init, 0x6FA6F0.
void InitializeScripted2dEffects(Scripted2dEffectsState& state) {
    for (auto& slot : state.slots) {
        slot.active = 0;
        slot.scriptReference = 1;
        ResetAllocation(slot);
        slot.radius = -1.0f;
    }
}

// CScripted2dEffects::AddScripted2DEffect, 0x6FA7C0.
std::int32_t AddScripted2dEffect(Scripted2dEffectsState& state, float radius) {
    for (std::uint16_t index = 0; index < kScripted2dEffectCount; ++index) {
        auto& slot = state.slots[index];
        if (slot.active != 0) continue;
        slot.active = 1;
        ResetAllocation(slot);
        slot.radius = radius;
        return index;
    }
    return -1;
}

// CScripted2dEffects::ReturnScripted2DEffect, 0x6F9E80. Clearing activation
// precedes both manager lookup (0x5EE190) and removal (0x5EBA30).
void ReturnScripted2dEffect(Scripted2dEffectsState& state, std::uint16_t index,
    const ScriptedEffectReleaseServices& services) {
    state.slots[index].active = 0;
    const auto manager = services.getManager();
    services.removeEffect(manager, index);
}

// CScripted2dEffects::GetIndex, 0x6F9F60. No activation check is made.
std::int32_t FindScripted2dEffectIndex(std::optional<std::uint16_t> effect) {
    return effect && *effect < kScripted2dEffectCount ? *effect : -1;
}

// CScripted2dEffects::GetEffectPairs, 0x6FA840: the original result for an
// unknown effect is one element BEFORE its pairs array. Keep that location
// as index -1; the host must not dereference it.
std::int32_t GetScriptedEffectPairIndex(std::optional<std::uint16_t> effect) {
    return FindScripted2dEffectIndex(effect);
}

} // namespace sa

#pragma once
#include "AudioSoundManager.h"
#include <vector>
namespace sa {
// HandlePedSwing 0x4E1A40 / HandlePedHit 0x4E1CC0: loaded-bank decisions.
// The surrounding audio entity supplies position, owner, volume table and delayed start.
SA_CORE_API std::vector<AudioPlayParams>
FightSounds(std::int32_t weapon, std::int32_t event, bool victimPed, std::int32_t swingType, float volume,
            float defaultVolume, const std::function<std::int32_t(std::int32_t, std::int32_t)>& random);
} // namespace sa

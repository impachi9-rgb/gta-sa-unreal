#pragma once

#include "HandlingData.h"
#include <functional>
#include <optional>
#include <span>

namespace sa {

SA_CORE_API void ConstructVehicleAnimationGroup(VehicleAnimationGroup&);
SA_CORE_API void CopyVehicleAnimationGroup(VehicleAnimationGroup& destination, const VehicleAnimationGroup& source);
SA_CORE_API void InitializeVehicleAnimationGroup(VehicleAnimationGroup&, std::uint32_t first, std::uint32_t second,
    std::uint32_t animationFlags, std::uint32_t specialFlags, const std::array<float, 5>& generalTiming,
    const std::array<float, 4>& startTiming, const std::array<float, 4>& endTiming);
// Every table index must be valid; timing is 0..3, door offset kind is 0..6.
SA_CORE_API std::int32_t VehicleDataGroupForAnim(std::span<const VehicleAnimationGroup>, std::int32_t index, std::int32_t anim);
SA_CORE_API bool VehicleDataUsesTruckAnims(std::span<const VehicleAnimationGroup>, std::int32_t index);
SA_CORE_API bool VehicleDataUsesKartAnims(std::span<const VehicleAnimationGroup>, std::int32_t index);
struct VehicleInOutTiming { float start{}, end{}; };
SA_CORE_API VehicleInOutTiming VehicleDataInOutTiming(std::span<const VehicleAnimationGroup>, std::int32_t index,
    std::int32_t timing);
// Host animation lookup + decompression. Return the final frame's translation,
// or nullopt for a sequence with no frames. A valid sequence must exist.
using VehicleAnimationTranslation = std::function<std::optional<Vector3>(std::int32_t group, std::int32_t anim)>;
SA_CORE_API Vector3 VehicleDataDoorOffset(std::span<VehicleAnimationGroup>, std::int32_t index, std::int32_t kind,
    const VehicleAnimationTranslation&);
}

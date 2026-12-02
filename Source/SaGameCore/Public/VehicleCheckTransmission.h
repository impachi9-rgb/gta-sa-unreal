#pragma once

#include "HandlingData.h"
#include <array>
#include <functional>
#include <optional>

namespace sa {
struct UpsideDownCarTimer {
    std::int32_t handle{-1};
    std::uint32_t elapsed{};
};
using UpsideDownCarTimers = std::array<UpsideDownCarTimer, 6>;
// nullopt means an invalid vehicle reference; otherwise the vehicle's current
// IsCarUpsideDown result. The host resolves full-byte pool generations.
using ResolveUpsideDownCar = std::function<std::optional<bool>(std::int32_t)>;
SA_CORE_API void AddUpsideDownCar(UpsideDownCarTimers&, std::int32_t handle);
SA_CORE_API void RemoveUpsideDownCar(UpsideDownCarTimers&, std::int32_t handle);
SA_CORE_API bool HasCarBeenUpsideDown(const UpsideDownCarTimers&, std::int32_t handle);
// timeStep must be finite and its millisecond conversion fit int64_t.
SA_CORE_API void UpdateUpsideDownCarTimers(UpsideDownCarTimers&, float timeStep, const ResolveUpsideDownCar&);
// currentGear must index one of the six records, even if it exceeds numberOfGears.
SA_CORE_API void CalculateSimpleCarGear(Transmission&, float speed, std::uint8_t& currentGear);
// conversion must be positive, finite, and keep the reciprocal/products in the
// normal float range. The native debug display always emits six records.
using TransmissionGearLogger = std::function<void(std::int32_t index, float max, float up, float down)>;
SA_CORE_API void DisplayTransmissionGearRatios(const Transmission&, float conversion, const TransmissionGearLogger&);
}

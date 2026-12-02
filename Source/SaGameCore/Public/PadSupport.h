#pragma once

#include "InputDeviceState.h"
#include <array>
#include <functional>
#include <optional>

namespace sa {

struct PadFeedbackState {
    std::uint32_t lastTouched{};
    std::int16_t shakeDuration{};
    std::uint8_t shakeFrequency{};
};
struct TrainPadShakeInputs {
    bool rumbleEnabled{}, cutsceneRunning{};
    float cameraX{}, cameraY{};
    // Called twice when the first query finds a vehicle. In that case the
    // second query must still return a vehicle, as the original dereferences it.
    std::function<std::optional<std::int32_t>(std::int32_t, bool)> playerVehicleType;
};

SA_CORE_API void ClearPadKeyboardHistory(std::array<KeyboardDeviceState, 3>& history);
SA_CORE_API void SetPadTouched(PadFeedbackState& state, std::uint32_t now);
SA_CORE_API std::uint32_t GetPadTouchedTimeDelta(const PadFeedbackState& state, std::uint32_t now);
SA_CORE_API void StartTrainPadShake(PadFeedbackState& state, float x, float y,
    const TrainPadShakeInputs& inputs);
SA_CORE_API void ProcessPadPCSpecificStuff(PadFeedbackState& state);
SA_CORE_API void StopPadShaking(PadFeedbackState& state);
// The original routines use pad 0's left-stick X and separate global histories.
SA_CORE_API bool PadNegativeAxisReleased(std::int16_t current, std::int16_t& previous);
SA_CORE_API bool PadPositiveAxisReleased(std::int16_t current, std::int16_t& previous);

} // namespace sa

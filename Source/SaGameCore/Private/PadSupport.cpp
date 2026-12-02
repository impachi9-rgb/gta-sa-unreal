#include "PadSupport.h"
#include <cmath>

namespace sa {

// CPad::ClearKeyBoardHistory, 0x53F1E0: three CKeyboardState::Clear calls.
void ClearPadKeyboardHistory(std::array<KeyboardDeviceState, 3>& history) {
    for (auto& state : history) ClearKeyboardState(state);
}

// CPad::SetTouched, 0x53F200.
void SetPadTouched(PadFeedbackState& state, std::uint32_t now) { state.lastTouched = now; }

// CPad::GetTouchedTimeDelta, 0x53F210: unsigned subtraction wraps.
std::uint32_t GetPadTouchedTimeDelta(const PadFeedbackState& state, std::uint32_t now) {
    return now - state.lastTouched;
}

// CPad::StartShake_Train, 0x53FA70. The repeated player-vehicle query is
// intentional; camera position and duration are read after those services.
void StartTrainPadShake(PadFeedbackState& state, float x, float y, const TrainPadShakeInputs& inputs) {
    if (!inputs.rumbleEnabled || inputs.cutsceneRunning) return;
    if (inputs.playerVehicleType(-1, false)) {
        if (inputs.playerVehicleType(-1, false).value() == 6) return;
    }
    const float dy = inputs.cameraY - y;
    const float dx = inputs.cameraX - x;
    const float squared = dy * dy + dx * dx;
    if (!(squared < 4900.0f) || state.shakeDuration >= 100) return;
    state.shakeDuration = 100;
    const float remaining = 70.0f - std::sqrt(squared);
    const float frequency = remaining + 30.0f;
    state.shakeFrequency = static_cast<std::uint8_t>(static_cast<std::int32_t>(frequency));
}

// CPad::ProcessPCSpecificStuff, 0x53FB40: a single RET.
void ProcessPadPCSpecificStuff(PadFeedbackState&) {}

// CPad::StopShaking, 0x53FB50: RET 4, with no reads or writes.
void StopPadShaking(PadFeedbackState&) {}

// CPad::sub_540A10, 0x540A10.
bool PadNegativeAxisReleased(std::int16_t current, std::int16_t& previous) {
    const bool released = current == 0 && previous < 0;
    previous = current;
    return released;
}

// CPad::sub_540A40, 0x540A40.
bool PadPositiveAxisReleased(std::int16_t current, std::int16_t& previous) {
    const bool released = current == 0 && previous > 0;
    previous = current;
    return released;
}

} // namespace sa

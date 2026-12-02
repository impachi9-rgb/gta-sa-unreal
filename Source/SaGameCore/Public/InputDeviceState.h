#pragma once

#include "PlayerControl.h"
#include <array>
#include <cstdint>

namespace sa {

// Raw key values are words, not booleans. Keep noncanonical pressed values intact
// until the host maps them into KeyboardKeys.
struct KeyboardDeviceState {
    std::array<std::uint16_t, 12> functionKeys{};
    std::array<std::uint16_t, 256> standardKeys{};
    std::array<std::uint16_t, 43> specialKeys{};
    // The executable skips this word when clearing. It is not a mapped key.
    std::uint16_t reservedWord{};
};

struct MouseDeviceState {
    // Left, right, middle, wheel up/down, extra 1/2.
    std::array<std::uint8_t, 7> buttons{};
    float wheel{}, x{}, y{};
};

SA_CORE_API void ClearControllerState(ControllerState& state);
SA_CORE_API bool ControllerHasInput(const ControllerState& state);
SA_CORE_API void ClearKeyboardState(KeyboardDeviceState& state);
SA_CORE_API void InitializeMouseState(MouseDeviceState& state);
SA_CORE_API void ClearMouseButtons(MouseDeviceState& state);
SA_CORE_API bool MouseHasInput(const MouseDeviceState& state);

} // namespace sa

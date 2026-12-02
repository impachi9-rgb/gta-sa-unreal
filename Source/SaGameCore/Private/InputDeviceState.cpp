#include "InputDeviceState.h"
#include <algorithm>

namespace sa {

// CControllerState::Clear, 0x53EF80: all 24 words, including auxiliary fields.
void ClearControllerState(ControllerState& state) {
    state = {};
}

// CControllerState::CheckForInput, 0x53EFF0: the last four words are ignored.
bool ControllerHasInput(const ControllerState& s) {
    return s.rightStickX != 0 || s.rightStickY != 0 || s.leftStickX != 0 || s.leftStickY != 0
        || s.dPadUp != 0 || s.dPadDown != 0 || s.dPadLeft != 0 || s.dPadRight != 0
        || s.buttonTriangle != 0 || s.buttonCross != 0 || s.buttonCircle != 0 || s.buttonSquare != 0
        || s.start != 0 || s.select != 0
        || s.leftShoulder1 != 0 || s.leftShoulder2 != 0 || s.rightShoulder1 != 0 || s.rightShoulder2 != 0
        || s.shockButtonL != 0 || s.shockButtonR != 0;
}

// CKeyboardState::Clear, 0x53F090: key words are cleared, the reserved word survives.
void ClearKeyboardState(KeyboardDeviceState& state) {
    state.functionKeys.fill(0);
    state.standardKeys.fill(0);
    state.specialKeys.fill(0);
}

// CMouseControllerState::Constructor, 0x53F220.
void InitializeMouseState(MouseDeviceState& state) {
    state = {};
}

// CMouseControllerState::Clear, 0x53F250: motion is deliberately retained.
void ClearMouseButtons(MouseDeviceState& state) {
    state.buttons.fill(0);
}

// CMouseControllerState::CheckForInput, 0x53F270. Both unequal and
// unordered x87 comparisons report input; wheel motion is not inspected.
bool MouseHasInput(const MouseDeviceState& state) {
    return std::any_of(state.buttons.begin(), state.buttons.end(), [](auto value) { return value != 0; })
        || state.x != 0.0f || state.y != 0.0f;
}

} // namespace sa

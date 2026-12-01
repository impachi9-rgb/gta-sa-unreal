#include "ControllerConfig.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sa {

namespace {

using namespace controller_action;

constexpr std::int32_t kSettingsVersion = 6;
constexpr char kNotValidYet[] = "THIS FILE IS NOT VALID YET"; // 0x8D2BE4, 26 characters compared

// CFileMgr::Read / Seek on the file's bytes: a read past the end fills what is there.
class FileReader {
public:
    explicit FileReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
    void Read(void* out, std::size_t size) {
        const std::size_t available = at_ < bytes_.size() ? bytes_.size() - at_ : 0;
        const std::size_t count = std::min(size, available);
        if (count != 0) {
            std::memcpy(out, bytes_.data() + at_, count);
        }
        at_ += count;
    }
    void SeekSet(std::size_t offset) { at_ = offset; }
    void SeekCur(std::size_t offset) { at_ += offset; }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t at_{};
};

// The first-person cameras: MODE_1STPERSON, SNIPER, ROCKETLAUNCHER, ROCKETLAUNCHER_HS,
// M16_1STPERSON and CAMERA.
bool FirstPersonCamera(std::int16_t mode) {
    return mode == 0x10 || mode == 7 || mode == 8 || mode == 0x33 || mode == 0x22 || mode == 0x2E;
}

}

bool KeyboardKeys::Set(std::int32_t keyCode, bool down) {
    if (keyCode >= 0 && keyCode < 255) {
        standard[static_cast<std::size_t>(keyCode)] = down;
        return true;
    }
    if (keyCode >= rs_key::Esc && keyCode <= rs_key::Apps) {
        special[static_cast<std::size_t>(keyCode - rs_key::Esc)] = down;
        return true;
    }
    return false;
}

bool GetIsKeyboardKeyDown(const KeyboardKeys& keys, std::int32_t keyCode) {
    if (keyCode >= 0 && keyCode < 255 && keys.standard[static_cast<std::size_t>(keyCode)]) {
        return true;
    }
    if (keyCode >= rs_key::Esc && keyCode <= rs_key::Apps) {
        return keys.special[static_cast<std::size_t>(keyCode - rs_key::Esc)];
    }
    return false;
}

bool GetIsMouseButtonDown(const MouseButtons& mouse, std::int32_t button) {
    switch (button) {
    case mouse_button::Left: return mouse.left;
    case mouse_button::Middle: return mouse.middle;
    case mouse_button::Right: return mouse.right;
    case mouse_button::WheelUp: return mouse.wheelUp;
    case mouse_button::WheelDown: return mouse.wheelDown;
    case mouse_button::Extra1: return mouse.extra1;
    case mouse_button::Extra2: return mouse.extra2;
    default: return false;
    }
}

std::int32_t MouseWheelNotches::Step(MouseButtons& mouse) {
    // 0x53F3C0: wheelUp for lZ > 0, wheelDown for lZ < 0, neither for 0.
    const std::int32_t notches = notches_;
    mouse.wheelUp = notches > 0;
    mouse.wheelDown = notches < 0;
    notches_ = 0;
    return notches;
}

std::int32_t WheelExtraCycles(std::int32_t notches, bool padEdgeFromWheel) {
    const std::int32_t extra = notches - (padEdgeFromWheel ? 1 : 0);
    return extra > 0 ? extra : 0;
}

bool GetIsMouseButtonUp(const MouseButtons& mouse, std::int32_t button) {
    switch (button) {
    case mouse_button::Left: return !mouse.left;
    case mouse_button::Middle: return !mouse.middle;
    case mouse_button::Right: return !mouse.right;
    case mouse_button::WheelUp: return !mouse.wheelUp;
    case mouse_button::WheelDown: return !mouse.wheelDown;
    case mouse_button::Extra1: return !mouse.extra1;
    case mouse_button::Extra2: return !mouse.extra2;
    default: return false;
    }
}

void ControllerConfig::MakeControllerActionsBlank() {
    for (std::int32_t type = 0; type < controller_type::Count; ++type) {
        for (std::int32_t action = 0; action < Count; ++action) {
            ClearSettingsAssociatedWithAction(action, type);
        }
    }
}

void ControllerConfig::ClearSettingsAssociatedWithAction(std::int32_t action, std::int32_t type) {
    auto& keys = actions[static_cast<std::size_t>(action)];
    switch (type) {
    case controller_type::Keyboard:
    case controller_type::OptionalExtraKey:
        keys[static_cast<std::size_t>(type)] = {rs_key::Null, 0};
        break;
    case controller_type::Mouse:
    case controller_type::JoyStick:
        keys[static_cast<std::size_t>(type)] = {0, 0};
        break;
    default:
        break;
    }
    ResetSettingOrder(action);
}

void ControllerConfig::ResetSettingOrder(std::int32_t action) {
    auto& keys = actions[static_cast<std::size_t>(action)];
    // The executable keeps the candidate's index across the orders (it starts at 0 once).
    std::size_t candidate = 0;
    for (std::int32_t order = 1; order <= 4; ++order) {
        if (keys[3].order == order || keys[2].order == order || keys[1].order == order || keys[0].order == order) {
            continue;
        }
        // No binding has this order: the binding with the lowest order above it takes it.
        bool found = false;
        std::int32_t other = keys[0].order;
        if (order < other && other != 0) {
            found = true;
            candidate = 0;
        }
        other = keys[1].order;
        if (order < other && other != 0) {
            if (!found || keys[candidate].order > other) {
                found = true;
                candidate = 1;
            }
        }
        other = keys[2].order;
        if (order < other && other != 0) {
            if (!found || keys[candidate].order > other) {
                found = true;
                candidate = 2;
            }
        }
        other = keys[3].order;
        if (order < other && other != 0) {
            if (!found || other < keys[candidate].order) {
                found = true;
                candidate = 3;
            }
        }
        if (found) {
            keys[candidate].order = order;
        }
    }
}

void ControllerConfig::SetControllerKeyAssociatedWithAction(std::int32_t action, std::int32_t keyCode, std::int32_t type) {
    ResetSettingOrder(action);
    auto& keys = actions[static_cast<std::size_t>(action)];
    std::int32_t count = keys[0].keyCode != rs_key::Null ? 1 : 0;
    if (keys[1].keyCode != rs_key::Null) {
        ++count;
    }
    if (keys[2].keyCode != 0) {
        ++count;
    }
    if (keys[3].keyCode != 0) {
        ++count;
    }
    keys[static_cast<std::size_t>(type)] = {keyCode, count + 1};
}

void ControllerConfig::SetMouseButtonAssociatedWithAction(std::int32_t action, std::int32_t button) {
    auto& keys = actions[static_cast<std::size_t>(action)];
    std::int32_t count = keys[0].keyCode != rs_key::Null ? 1 : 0;
    if (keys[1].keyCode != rs_key::Null) {
        ++count;
    }
    if (keys[2].keyCode != 0) {
        ++count;
    }
    if (keys[3].keyCode != 0) {
        ++count;
    }
    keys[controller_type::Mouse] = {button, count + 1};
}

void ControllerConfig::InitDefaultControlConfiguration(std::uint8_t language) {
    using namespace rs_key;
    const auto set = [this](std::int32_t action, std::int32_t key, std::int32_t type) {
        SetControllerKeyAssociatedWithAction(action, key, type);
    };
    const bool french = language == 1, german = language == 2;
    set(GoForward, Up, 0);
    set(GoBack, Down, 0);
    set(GoLeft, Left, 0);
    set(GoRight, Right, 0);
    if (german) {
        set(ConversationYes, 'Z', 0);
        set(PedSniperZoomIn, 'Y', 1);
    } else {
        set(ConversationYes, 'Y', 0);
        set(PedSniperZoomIn, 'X', 1);
    }
    if (french) {
        set(GoForward, 'Z', 1);
        set(GoLeft, 'Q', 1);
        set(PedCycleWeaponLeft, 'A', 0);
        set(PedSniperZoomOut, 'W', 1);
    } else {
        set(GoForward, 'W', 1);
        set(GoLeft, 'A', 1);
        set(PedCycleWeaponLeft, 'Q', 0);
        set(PedSniperZoomOut, 'Z', 1);
    }
    set(GoBack, 'S', 1);
    set(GoRight, 'D', 1);
    set(PedCycleWeaponRight, 'E', 0);
    set(PedCycleWeaponRight, PadEnter, 1);
    set(PedCycleWeaponLeft, PadDel, 1);
    set(PedFireWeapon, PadIns, 0);
    set(PedFireWeapon, LCtrl, 1);
    set(PedSniperZoomIn, PgUp, 0);
    set(PedSniperZoomOut, PgDn, 0);
    set(PedFireWeaponAlt, '\\', 0);
    set(GroupControlFwd, 'G', 0);
    set(GroupControlBwd, 'H', 0);
    set(ConversationNo, 'N', 0);
    set(VehicleEnterExit, 'F', 1);
    set(VehicleEnterExit, Enter, 0);
    set(CameraChangeViewAllSituations, 'V', 0);
    set(CameraChangeViewAllSituations, Home, 1);
    set(PedJumping, LShift, 0);
    set(PedJumping, RCtrl, 1);
    set(PedSprint, ' ', 0);
    set(PedDuck, 'C', 0);
    set(PedAnswerPhone, Tab, 0);
    set(PedWalk, LAlt, 0);
    set(PedLockTarget, Del, 0);
    set(PedLockTarget, CapsLk, 1);
    set(Ped1rstPersonLookLeft, PadLeft, 0);
    set(Ped1rstPersonLookRight, PadRight, 0);
    set(Ped1rstPersonLookUp, PadDown, 0);
    set(Ped1rstPersonLookDown, PadUp, 0);
    set(PedCenterCameraBehindPlayer, '#', 0);
    set(PedLookBehind, PadEnd, 0);
    set(VehicleSteerUp, Up, 0);
    set(VehicleSteerDown, Down, 0);
    set(VehicleRadioStationUp, Ins, 0);
    if (french) {
        set(VehicleSteerLeft, 'Q', 0);
        set(VehicleLookLeft, 'A', 0);
        set(VehicleRadioStationUp, 0x60, 1);
        set(ToggleSubmissions, 0xE9, 0);
        set(VehicleAccelerate, 'Z', 0);
    } else {
        set(VehicleSteerLeft, 'A', 0);
        set(VehicleLookLeft, 'Q', 0);
        set(VehicleRadioStationUp, '4', 1);
        set(ToggleSubmissions, '2', 0);
        set(VehicleAccelerate, 'W', 0);
    }
    set(ToggleSubmissions, Plus, 1);
    set(VehicleFireWeapon, RCtrl, 0);
    set(VehicleFireWeapon, LAlt, 1);
    set(VehicleFireWeaponAlt, LCtrl, 0);
    set(VehicleFireWeaponAlt, PadIns, 1);
    set(VehicleBrake, 'S', 0);
    set(VehicleSteerRight, 'D', 0);
    set(VehicleSteerLeft, Left, 1);
    set(VehicleSteerRight, Right, 1);
    set(VehicleHorn, CapsLk, 0);
    set(VehicleHorn, 'H', 1);
    set(VehicleHandbrake, ' ', 0);
    set(VehicleHandbrake, RCtrl, 1);
    set(VehicleLookRight, 'E', 0);
    set(VehicleTurretLeft, PadLeft, 0);
    set(VehicleTurretRight, PadRight, 0);
    set(VehicleTurretUp, PadDown, 0);
    set(VehicleTurretDown, PadUp, 0);
    set(VehicleTurretUp, End, 1);
    set(VehicleTurretDown, Del, 1);
    set(VehicleRadioTrackSkip, 1005, 0); // F5
    set(VehicleRadioStationDown, Del, 0);
    set(VehicleRadioStationDown, 'R', 1);
    set(PedCycleTargetLeft, '[', 0);
    set(PedCycleTargetRight, ']', 0);
    ClearSimButtonPressCheckers();
}

void ControllerConfig::InitDefaultControlConfigMouse(const MouseButtons& present) {
    if (present.left) {
        mouseFoundInitSet = true;
        SetMouseButtonAssociatedWithAction(PedFireWeapon, mouse_button::Left);
        SetMouseButtonAssociatedWithAction(VehicleFireWeapon, mouse_button::Left);
    }
    if (present.right) {
        SetMouseButtonAssociatedWithAction(PedLockTarget, mouse_button::Right);
        SetMouseButtonAssociatedWithAction(VehicleMouseLook, mouse_button::Right);
    }
    if (present.middle) {
        SetMouseButtonAssociatedWithAction(VehicleLookBehind, mouse_button::Middle);
        SetMouseButtonAssociatedWithAction(PedLookBehind, mouse_button::Middle);
    }
    if (present.wheelUp || present.wheelDown) {
        SetMouseButtonAssociatedWithAction(PedCycleWeaponLeft, mouse_button::WheelUp);
        SetMouseButtonAssociatedWithAction(PedCycleWeaponRight, mouse_button::WheelDown);
        SetMouseButtonAssociatedWithAction(VehicleRadioStationUp, mouse_button::WheelUp);
        SetMouseButtonAssociatedWithAction(VehicleRadioStationDown, mouse_button::WheelDown);
        SetMouseButtonAssociatedWithAction(PedSniperZoomIn, mouse_button::WheelUp);
        SetMouseButtonAssociatedWithAction(PedSniperZoomOut, mouse_button::WheelDown);
    }
}

void ControllerConfig::ClearSimButtonPressCheckers() {
    stickLeftXBothDown.fill(false);
    stickLeftYBothDown.fill(false);
    stickRightXBothDown.fill(false);
    stickRightYBothDown.fill(false);
}

bool ControllerConfig::LoadSettings(std::span<const std::uint8_t> file, SettingsRead* read) {
    const auto said = [read](SettingsRead what) {
        if (read) {
            *read = what;
        }
    };
    FileReader in(file);
    char header[0x1D]{};
    in.Read(header, sizeof(header));
    if (std::strncmp(header, kNotValidYet, 0x1A) == 0) {
        said(SettingsRead::NotValidYet);
        return true;
    }
    in.SeekSet(0);
    std::int32_t version = 0;
    in.Read(&version, 4);
    if (version < kSettingsVersion) {
        said(SettingsRead::OlderVersion);
        return true;
    }
    // Every action id is checked before anything is changed. A short file leaves the last id
    // read in place, as CFileMgr::Read does.
    std::int32_t id = 0;
    for (std::int32_t type = 0; type < controller_type::Count; ++type) {
        for (std::int32_t action = 0; action < Count; ++action) {
            in.Read(&id, 4);
            if (id != action) {
                said(SettingsRead::BadTable);
                return false;
            }
            in.SeekCur(8);
        }
    }
    in.SeekSet(4);
    MakeControllerActionsBlank();
    for (std::size_t type = 0; type < controller_type::Count; ++type) {
        for (std::size_t action = 0; action < Count; ++action) {
            in.SeekCur(4);
            std::int32_t pair[2]{actions[action][type].keyCode, actions[action][type].order};
            in.Read(pair, 8);
            actions[action][type] = {pair[0], pair[1]};
        }
    }
    said(SettingsRead::Table);
    return true;
}

void ControllerConfig::SaveSettings(std::vector<std::uint8_t>& out) const {
    const auto put = [&out](std::int32_t value) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
        out.insert(out.end(), bytes, bytes + 4);
    };
    for (std::size_t type = 0; type < controller_type::Count; ++type) {
        for (std::size_t action = 0; action < Count; ++action) {
            put(static_cast<std::int32_t>(action));
            put(actions[action][type].keyCode);
            put(actions[action][type].order);
        }
    }
}

void ControllerConfig::ButtonDownDriving(std::int32_t key, std::int32_t type, ControllerState& state) {
    const auto t = static_cast<std::size_t>(type);
    const auto bound = [&](std::int32_t action) { return actions[static_cast<std::size_t>(action)][t].keyCode == key; };
    if (bound(VehicleFireWeapon)) {
        state.buttonCircle = 255;
    }
    if (bound(VehicleFireWeaponAlt)) {
        state.leftShoulder1 = 255;
    }
    if (bound(VehicleLookBehind)) {
        state.leftShoulder2 = 255;
        state.rightShoulder2 = 255;
    }
    if (bound(VehicleLookLeft)) {
        state.leftShoulder2 = 255;
    }
    if (bound(VehicleLookRight)) {
        state.rightShoulder2 = 255;
    }
    if (bound(VehicleMouseLook)) {
        state.vehicleMouseLook = 255;
    }
    if (bound(VehicleHorn)) {
        state.shockButtonL = 255;
    }
    if (bound(VehicleHandbrake)) {
        state.rightShoulder1 = 255;
    }
    if (bound(VehicleAccelerate)) {
        state.buttonCross = 255;
    }
    if (bound(VehicleBrake)) {
        state.buttonSquare = 255;
    }
    // The left stick's both-down flags are only read here, never raised: the later key of an
    // axis wins.
    if (bound(VehicleSteerUp)) {
        state.leftStickY = stickLeftYBothDown[t] ? std::int16_t{0} : std::int16_t{-128};
    }
    if (bound(VehicleSteerDown)) {
        state.leftStickY = stickLeftYBothDown[t] ? std::int16_t{0} : std::int16_t{128};
    }
    if (bound(VehicleSteerLeft)) {
        state.leftStickX = stickLeftXBothDown[t] ? std::int16_t{0} : std::int16_t{-128};
    }
    if (bound(VehicleSteerRight)) {
        state.leftStickX = stickLeftXBothDown[t] ? std::int16_t{0} : std::int16_t{128};
    }
    if (bound(VehicleRadioStationUp)) {
        state.dPadUp = 255;
    }
    if (bound(VehicleRadioStationDown)) {
        state.dPadDown = 255;
    }
    if (bound(VehicleRadioTrackSkip)) {
        state.radioTrackSkip = 255;
    }
    if (bound(ToggleSubmissions)) {
        state.shockButtonR = 255;
    }
    if (bound(VehicleTurretLeft)) {
        if (state.rightStickX == 128 || stickRightXBothDown[t]) {
            state.rightStickX = 0;
            stickRightXBothDown[t] = true;
        } else {
            state.rightStickX = -128;
        }
    }
    if (bound(VehicleTurretRight)) {
        if (state.rightStickX == -128 || stickRightXBothDown[t]) {
            state.rightStickX = 0;
            stickRightXBothDown[t] = true;
        } else {
            state.rightStickX = 128;
        }
    }
    if (bound(VehicleTurretUp)) {
        if (state.rightStickY == -128 || stickRightYBothDown[t]) {
            state.rightStickY = 0;
            stickRightYBothDown[t] = true;
        } else {
            state.rightStickY = 128;
        }
    }
    if (bound(VehicleTurretDown)) {
        if (state.rightStickY == 128 || stickRightYBothDown[t]) {
            state.rightStickY = 0;
            stickRightYBothDown[t] = true;
        } else {
            state.rightStickY = -128;
        }
    }
}

void ControllerConfig::ButtonDownFirstPersonOnly(std::int32_t key, std::int32_t type, ControllerState& state) const {
    const auto t = static_cast<std::size_t>(type);
    const auto bound = [&](std::int32_t action) { return actions[static_cast<std::size_t>(action)][t].keyCode == key; };
    if (bound(PedSniperZoomIn)) {
        state.buttonSquare = 255;
    }
    if (bound(PedSniperZoomOut)) {
        state.buttonCross = 255;
    }
    if (bound(PedDuck)) {
        state.shockButtonL = 255;
    }
}

void ControllerConfig::ButtonDownThirdPersonOnly(std::int32_t key, std::int32_t type,
                                                 const ControllerPadContext& context, ControllerState& state) const {
    const auto t = static_cast<std::size_t>(type);
    const auto bound = [&](std::int32_t action) { return actions[static_cast<std::size_t>(action)][t].keyCode == key; };
    if (bound(PedLookBehind)) {
        state.shockButtonR = 255;
    }
    if (bound(PedJumping)) {
        state.buttonSquare = 255;
    }
    if (bound(PedAnswerPhone)) {
        state.leftShoulder1 = 255;
    }
    if (bound(PedCycleWeaponLeft)) {
        state.leftShoulder2 = 255;
    }
    if (bound(PedCycleWeaponRight)) {
        state.rightShoulder2 = 255;
    }
    if (bound(PedSprint)) {
        state.buttonCross = 255;
    }
    if (bound(PedDuck)) {
        state.shockButtonL = 255;
    }
    if (context.controlMethod == 1 && bound(PedCenterCameraBehindPlayer)) {
        state.leftShoulder1 = 255;
    }
}

void ControllerConfig::ButtonDownFirstAndThirdPersonOnly(std::int32_t key, std::int32_t type,
                                                         const ControllerPadContext& context, ControllerState& state) {
    const auto t = static_cast<std::size_t>(type);
    const auto bound = [&](std::int32_t action) { return actions[static_cast<std::size_t>(action)][t].keyCode == key; };
    if (bound(PedFireWeapon)) {
        state.buttonCircle = 255;
    }
    if (bound(PedFireWeaponAlt)) {
        state.leftShoulder1 = 255;
    }
    if (bound(PedLockTarget)) {
        state.rightShoulder1 = 255;
    }
    if (bound(GoForward)) {
        state.leftStickY = stickLeftYBothDown[t] ? std::int16_t{0} : std::int16_t{-128};
    }
    if (bound(GoBack)) {
        state.leftStickY = stickLeftYBothDown[t] ? std::int16_t{0} : std::int16_t{128};
    }
    if (bound(GoLeft)) {
        state.leftStickX = stickLeftXBothDown[t] ? std::int16_t{0} : std::int16_t{-128};
    }
    if (bound(GoRight)) {
        state.leftStickX = stickLeftXBothDown[t] ? std::int16_t{0} : std::int16_t{128};
    }
    if (bound(PedWalk)) {
        state.pedWalk = 255;
    }
    if (bound(GroupControlFwd)) {
        if (state.dPadDown == 0) {
            state.dPadUp = 255;
        } else {
            state.dPadDown = 0;
            state.dPadUp = 0;
        }
    }
    if (bound(GroupControlBwd)) {
        if (state.dPadUp == 0) {
            state.dPadDown = 255;
        } else {
            state.dPadDown = 0;
            state.dPadUp = 0;
        }
    }
    if (bound(Ped1rstPersonLookLeft)) {
        if (state.rightStickX == 128 || stickRightXBothDown[t]) {
            state.rightStickX = 0;
            stickRightXBothDown[t] = true;
        } else {
            state.rightStickX = -128;
        }
    }
    if (bound(Ped1rstPersonLookRight)) {
        if (state.rightStickX == -128 || stickRightXBothDown[t]) {
            state.rightStickX = 0;
            stickRightXBothDown[t] = true;
        } else {
            state.rightStickX = 128;
        }
    }
    if (context.controlMethod == 1) {
        if (bound(Ped1rstPersonLookUp)) {
            if (state.rightStickY == -128 || stickRightYBothDown[t]) {
                state.rightStickY = 0;
                stickRightYBothDown[t] = true;
            } else {
                state.rightStickY = 128;
            }
        }
        if (bound(Ped1rstPersonLookDown)) {
            if (state.rightStickY == 128 || stickRightYBothDown[t]) {
                state.rightStickY = 0;
                stickRightYBothDown[t] = true;
            } else {
                state.rightStickY = -128;
            }
        }
    }
}

void ControllerConfig::ButtonDownAllStates(std::int32_t key, std::int32_t type, ControllerState& state) const {
    const auto t = static_cast<std::size_t>(type);
    const auto bound = [&](std::int32_t action) { return actions[static_cast<std::size_t>(action)][t].keyCode == key; };
    if (bound(CameraChangeViewAllSituations)) {
        state.select = 255;
    }
    if (bound(ConversationNo)) {
        if (state.dPadRight == 0) {
            state.dPadLeft = 255;
        } else {
            state.dPadLeft = 0;
            state.dPadRight = 0;
        }
    }
    if (bound(ConversationYes)) {
        if (state.dPadLeft == 0) {
            state.dPadRight = 255;
        } else {
            state.dPadLeft = 0;
            state.dPadRight = 0;
        }
    }
    if (bound(NetworkTalk)) {
        state.chatIndicated = 255;
    }
}

// The body AffectPadFromKeyBoard and AffectPadFromMouse run for a binding that is down.
void ControllerConfig::ButtonDown(std::int32_t key, std::int32_t type, const ControllerPadContext& context,
                                  ControllerState& state) {
    const bool driving = context.playerDriving && context.disablePlayerControls == 0;
    const auto enterExit = [&] {
        // AffectControllerStateOn_ButtonDown_VehicleAndThirdPersonOnly (0x52FD20), inlined.
        if (actions[VehicleEnterExit][static_cast<std::size_t>(type)].keyCode == key) {
            state.buttonTriangle = 255;
        }
    };
    if (driving) {
        ButtonDownDriving(key, type, state);
        enterExit();
    } else {
        ButtonDownFirstAndThirdPersonOnly(key, type, context, state);
        if (FirstPersonCamera(context.cameraMode)) {
            ButtonDownFirstPersonOnly(key, type, state);
        } else {
            ButtonDownThirdPersonOnly(key, type, context, state);
            enterExit();
        }
    }
    ButtonDownAllStates(key, type, state);
}

void ControllerConfig::AffectPadFromKeyBoard(const KeyboardKeys& keys, const ControllerPadContext& context,
                                             ControllerState& state) {
    const bool enabled = !context.padNumber && !context.menuActive;
    // AffectControllerStateOn_ButtonUp_All_Player_States (0x52FD40), inlined.
    const auto buttonUp = [&](std::int32_t key, std::size_t type) {
        if (actions[NetworkTalk][type].keyCode == key) {
            state.chatIndicated = 0;
        }
        if (actions[VehicleMouseLook][type].keyCode == key) {
            state.vehicleMouseLook = 0;
        }
    };
    for (std::size_t action = 0; action < Count; ++action) {
        const std::int32_t first = actions[action][0].keyCode;
        if (GetIsKeyboardKeyDown(keys, first) && enabled && first != rs_key::Null) {
            ButtonDown(first, 0, context, state);
        }
        const std::int32_t second = actions[action][1].keyCode;
        if (GetIsKeyboardKeyDown(keys, second) && enabled && second != rs_key::Null) {
            ButtonDown(second, 1, context, state);
        }
        if (!GetIsKeyboardKeyDown(keys, first)) {
            if (first != rs_key::Null && !context.menuActive) {
                buttonUp(first, 0);
            }
        } else if (!GetIsKeyboardKeyDown(keys, second) && second != rs_key::Null && !context.menuActive) {
            buttonUp(second, 1);
        }
    }
}

void ControllerConfig::AffectPadFromMouse(const MouseButtons& mouse, const ControllerPadContext& context,
                                          ControllerState& state) {
    const bool enabled = !context.padNumber && !context.menuActive;
    for (std::size_t action = 0; action < Count; ++action) {
        const std::int32_t button = actions[action][controller_type::Mouse].keyCode;
        if (GetIsMouseButtonDown(mouse, button) && enabled && button != 0) {
            ButtonDown(button, controller_type::Mouse, context, state);
        }
        if (GetIsMouseButtonUp(mouse, button) && button != 0 && !context.menuActive) {
            if (actions[NetworkTalk][controller_type::Mouse].keyCode == button) {
                state.chatIndicated = 0;
            }
            if (actions[VehicleMouseLook][controller_type::Mouse].keyCode == button) {
                state.vehicleMouseLook = 0;
            }
        }
    }
}

ControllerState ReconcileTwoControllersInput(const ControllerState& a, const ControllerState& b) {
    ControllerState out;
    const auto either = [](std::int16_t x, std::int16_t y) -> std::int16_t { return x != 0 || y != 0 ? 255 : 0; };
    out.leftShoulder1 = either(a.leftShoulder1, b.leftShoulder1);
    out.leftShoulder2 = either(a.leftShoulder2, b.leftShoulder2);
    out.rightShoulder1 = either(a.rightShoulder1, b.rightShoulder1);
    out.rightShoulder2 = either(a.rightShoulder2, b.rightShoulder2);
    out.start = either(a.start, b.start);
    out.select = either(a.select, b.select);
    out.buttonSquare = either(a.buttonSquare, b.buttonSquare);
    out.buttonTriangle = either(a.buttonTriangle, b.buttonTriangle);
    out.buttonCross = either(a.buttonCross, b.buttonCross);
    out.buttonCircle = either(a.buttonCircle, b.buttonCircle);
    out.shockButtonL = either(a.shockButtonL, b.shockButtonL);
    out.shockButtonR = either(a.shockButtonR, b.shockButtonR);
    out.chatIndicated = either(a.chatIndicated, b.chatIndicated);
    out.pedWalk = either(a.pedWalk, b.pedWalk);
    out.radioTrackSkip = either(a.radioTrackSkip, b.radioTrackSkip);
    out.vehicleMouseLook = either(a.vehicleMouseLook, b.vehicleMouseLook);
    // A stick axis: the larger of two deflections to the same side, 0 when they oppose.
    const auto axis = [](std::int16_t x, std::int16_t y) -> std::int16_t {
        std::int16_t result = 0;
        if (x >= 0 && y >= 0) {
            result = y < x ? x : y;
        }
        if (x < 1 && y < 1) {
            result = y <= x ? y : x;
        }
        if ((x > 0 && y < 0) || (x < 0 && y > 0)) {
            result = 0;
        }
        return result;
    };
    out.leftStickX = axis(a.leftStickX, b.leftStickX);
    out.leftStickY = axis(a.leftStickY, b.leftStickY);
    out.rightStickX = axis(a.rightStickX, b.rightStickX);
    out.rightStickY = axis(a.rightStickY, b.rightStickY);
    out.dPadUp = either(a.dPadUp, b.dPadUp);
    out.dPadDown = either(a.dPadDown, b.dPadDown);
    out.dPadLeft = either(a.dPadLeft, b.dPadLeft);
    out.dPadRight = either(a.dPadRight, b.dPadRight);
    // Opposite directions of the d-pad and the left stick together cancel.
    if ((out.dPadUp != 0 || out.leftStickY < 0) && (out.dPadDown != 0 || out.leftStickY > 0)) {
        out.dPadUp = 0;
        out.dPadDown = 0;
        out.leftStickY = 0;
    }
    if ((out.dPadLeft != 0 || out.leftStickX < 0) && (out.dPadRight != 0 || out.leftStickX > 0)) {
        out.dPadLeft = 0;
        out.dPadRight = 0;
        out.leftStickX = 0;
    }
    return out;
}

namespace {

// CGeneral::GetATanOfXY (0x53CC70) as its x87 result: a quadrant sum rounds once to float, the
// first octant's bare arc tangent comes back unrounded (the reading of CameraTransition.cpp).
double GetATanOfXYWide(float x, float y) {
    constexpr float kPi = 3.14159274f, kHalfPi = 1.57079637f, kThreeHalfPi = 4.71238899f, kTwoPi = 6.28318548f;
    if (x == 0.0f && y == 0.0f) {
        return 0.0;
    }
    const auto arc = [](float ratio) { return std::atan(static_cast<double>(ratio)); };
    const auto rounded = [](double value) { return static_cast<double>(static_cast<float>(value)); };
    const float ax = x < 0.0f ? -x : x, ay = y < 0.0f ? -y : y;
    if (ax < ay) {
        if (y > 0.0f) {
            return rounded(x > 0.0f ? double{kHalfPi} - arc(x / y) : arc(-1.0f / y * x) + double{kHalfPi});
        }
        return rounded(x > 0.0f ? arc(-1.0f / y * x) + double{kThreeHalfPi} : double{kThreeHalfPi} - arc(x / y));
    }
    if (y > 0.0f) {
        return x > 0.0f ? arc(y / x) : rounded(double{kPi} - arc(-1.0f / x * y));
    }
    return rounded(x > 0.0f ? double{kTwoPi} - arc(-1.0f / x * y) : arc(y / x) + double{kPi});
}

}

bool EvaluateCarPosition(float pedForwardX, float pedForwardY, float pedX, float pedY, float carX, float carY,
                         float distance, float& best) {
    constexpr float kPi = 3.14159274f, kTwoPi = 6.28318548f, kInvTwoPi = 0.159154937f;
    // The game runs the x87 unit at 24-bit precision (the oracle's control word 0x7F): every
    // step rounds to float.
    const auto heading = static_cast<float>(GetATanOfXYWide(pedForwardX, pedForwardY));
    // GetATanOfXY's first-octant result is the CRT's unrounded arc tangent; the subtraction
    // rounds once.
    float angle = static_cast<float>(static_cast<double>(heading) - GetATanOfXYWide(carX - pedX, carY - pedY));
    while (angle > kPi) {
        angle -= kTwoPi;
    }
    while (angle < -kPi) {
        angle += kTwoPi;
    }
    if (angle < 0.f) {
        angle = -angle;
    }
    const float score = (10.f - distance) * (1.f - angle * kInvTwoPi);
    if (best <= score) {
        best = score;
        return true;
    }
    return false;
}

ControllerState PadStateFromDevices(const ControllerState& keyboard, const ControllerState& joystick,
                                    const ControllerState& mouse) {
    return ReconcileTwoControllersInput(mouse, ReconcileTwoControllersInput(keyboard, joystick));
}

}

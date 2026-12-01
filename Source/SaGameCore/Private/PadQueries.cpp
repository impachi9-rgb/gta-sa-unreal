#include "PlayerControl.h"

// CPad queries of the player's controls, from the gta_sa.exe 1.0 US disassembly. Each starts
// with the DisablePlayerControls test (+0x10E) unless noted; Mode (+0x10A) is compared unsigned.
namespace sa {

namespace {

bool JustDown(std::int16_t now, std::int16_t before) {
    return now != 0 && before == 0;
}

std::uint16_t Mode(const PadInput& pad) {
    return static_cast<std::uint16_t>(pad.mode);
}

}

bool PadInput::CycleWeaponLeftJustDown() const {
    if (disablePlayerControls != 0 || disablePlayerCycleWeapon) {
        return false;
    }
    return JustDown(newState.leftShoulder2, oldState.leftShoulder2);
}

bool PadInput::CycleWeaponRightJustDown() const {
    if (disablePlayerControls != 0 || disablePlayerCycleWeapon) {
        return false;
    }
    return JustDown(newState.rightShoulder2, oldState.rightShoulder2);
}

bool PadInput::GetExitVehicle() const {
    if (disablePlayerControls != 0 || disablePlayerExitCar) {
        return false;
    }
    switch (Mode(*this)) {
    case 0: case 1: case 3: return newState.buttonTriangle != 0;
    case 2: return newState.leftShoulder1 != 0;
    default: return false;
    }
}

std::int8_t PadInput::GetMeleeAttack(bool checkAllButtons) const {
    if (disablePlayerControls != 0) {
        return 0;
    }
    if (newState.buttonCircle != 0) {
        return 1;
    }
    if (checkAllButtons) {
        if (newState.buttonCross != 0) {
            return 2;
        }
        if (newState.buttonSquare != 0) {
            return 3;
        }
        if (newState.buttonTriangle != 0) {
            return 4;
        }
    }
    return 0;
}

std::int8_t PadInput::MeleeAttackJustDown(bool checkAllButtons) const {
    if (disablePlayerControls != 0) {
        return 0;
    }
    if (JustDown(newState.buttonCircle, oldState.buttonCircle)) {
        return 1;
    }
    if (checkAllButtons) {
        if (JustDown(newState.buttonCross, oldState.buttonCross)) {
            return 2;
        }
        if (newState.buttonSquare != 0) {
            return 3; // held, not its edge
        }
        if (JustDown(newState.buttonTriangle, oldState.buttonTriangle)) {
            return 4;
        }
    }
    return 0;
}

bool PadInput::GetEnterTargeting() const {
    if (disablePlayerControls != 0) {
        return false;
    }
    const std::uint16_t m = Mode(*this);
    if (m < 3) {
        return JustDown(newState.rightShoulder1, oldState.rightShoulder1);
    }
    return m == 3 && JustDown(newState.leftShoulder1, oldState.leftShoulder1);
}

bool PadInput::ShiftTargetLeftJustDown() const {
    return disablePlayerControls == 0 && JustDown(newState.leftShoulder2, oldState.leftShoulder2);
}

bool PadInput::ShiftTargetRightJustDown() const {
    return disablePlayerControls == 0 && JustDown(newState.rightShoulder2, oldState.rightShoulder2);
}

bool PadInput::GetDisplayVitalStats(bool pedAiming) const {
    if (disablePlayerControls != 0 || disablePlayerDisplayVitalStats) {
        return false;
    }
    return Mode(*this) < 4 && !pedAiming && newState.leftShoulder1 != 0;
}

bool PadInput::SniperZoomIn() const {
    if (disablePlayerControls != 0) {
        return false;
    }
    switch (Mode(*this)) {
    case 0: case 1: case 3: return newState.leftShoulder2 != 0 || newState.buttonSquare != 0;
    case 2: return newState.buttonTriangle != 0;
    default: return false;
    }
}

bool PadInput::SniperZoomOut() const {
    if (disablePlayerControls != 0) {
        return false;
    }
    switch (Mode(*this)) {
    case 0: case 1: case 3: return newState.rightShoulder2 != 0 || newState.buttonCross != 0;
    case 2: return newState.buttonSquare != 0;
    default: return false;
    }
}

bool PadInput::GetGroupControlForward() const {
    return disablePlayerControls == 0 && newState.dPadUp != 0;
}

bool PadInput::GetGroupControlBack() const {
    return disablePlayerControls == 0 && newState.dPadDown != 0;
}

bool PadInput::ConversationYesJustDown() const {
    return disablePlayerControls == 0 && JustDown(newState.dPadRight, oldState.dPadRight);
}

bool PadInput::ConversationNoJustDown() const {
    return disablePlayerControls == 0 && JustDown(newState.dPadLeft, oldState.dPadLeft);
}

bool PadInput::GroupControlForwardJustDown() const {
    return disablePlayerControls == 0 && JustDown(newState.dPadUp, oldState.dPadUp);
}

bool PadInput::GroupControlBackJustDown() const {
    return disablePlayerControls == 0 && JustDown(newState.dPadDown, oldState.dPadDown);
}

bool PadInput::CycleCameraModeJustDown() const {
    switch (Mode(*this)) {
    case 0: case 2: case 3:
        return JustDown(newState.select, oldState.select);
    case 1:
        return JustDown(newState.dPadUp, oldState.dPadUp) || JustDown(newState.dPadDown, oldState.dPadDown);
    default:
        return false;
    }
}

namespace {

// 0x5401A3 / 0x540273: whether left shoulder 1 fires for this ped.
bool LeftShoulderFires(const PadInput& pad, const PadInput::WeaponPed& ped) {
    const bool fires = ped.present && (ped.useGunTask || ped.gangDrivebyTask || ped.attached);
    return fires && !pad.disablePlayerFireWeaponWithL1;
}

}

std::int32_t PadInput::GetWeapon(const WeaponPed& ped) const {
    if (disablePlayerControls != 0 || disablePlayerFireWeapon) {
        return 0;
    }
    const bool leftShoulder = LeftShoulderFires(*this, ped);
    switch (Mode(*this)) {
    case 0: case 1: {
        const std::int32_t circle = newState.buttonCircle;
        return leftShoulder ? circle + newState.leftShoulder1 : circle;
    }
    case 2: return newState.buttonCross;
    case 3: return newState.rightShoulder1;
    default: return 0;
    }
}

bool PadInput::WeaponJustDown(const WeaponPed& ped) const {
    if (disablePlayerControls != 0 || disablePlayerFireWeapon) {
        return false;
    }
    const bool leftShoulder = LeftShoulderFires(*this, ped);
    switch (Mode(*this)) {
    case 0: case 1:
        // 0x53EF60 (circle), then 0x53EDC0 (left shoulder 1).
        return JustDown(newState.buttonCircle, oldState.buttonCircle)
            || (leftShoulder && JustDown(newState.leftShoulder1, oldState.leftShoulder1));
    case 2: return JustDown(newState.buttonCross, oldState.buttonCross);       // 0x4D59E0
    case 3: return JustDown(newState.rightShoulder1, oldState.rightShoulder1); // 0x53EE20
    default: return false;
    }
}

bool PadInput::CycleCameraModeUpJustDown() const {
    switch (Mode(*this)) {
    case 0: case 2: case 3:
        return JustDown(newState.select, oldState.select);
    case 1:
        return JustDown(newState.dPadUp, oldState.dPadUp);
    default:
        return false;
    }
}

bool PadInput::CycleCameraModeDownJustDown() const {
    return Mode(*this) == 1 && JustDown(newState.dPadDown, oldState.dPadDown);
}

bool PadInput::HornJustDown() const {
    if (disablePlayerControls != 0) {
        return false;
    }
    switch (Mode(*this)) {
    case 0: case 3: return JustDown(newState.shockButtonL, oldState.shockButtonL);
    case 1: return JustDown(newState.leftShoulder1, oldState.leftShoulder1);   // 0x53EDC0
    case 2: return JustDown(newState.rightShoulder1, oldState.rightShoulder1); // 0x53EE20
    default: return false;
    }
}

bool PadInput::GetHydraulicJump() const {
    return disablePlayerControls == 0 && newState.shockButtonR != 0;
}

std::int16_t PadInput::GetCarGunUpDown() const {
    if (disablePlayerControls != 0) {
        return 0;
    }
    const std::uint16_t m = Mode(*this);
    if (m < 3) {
        return newState.rightStickY;
    }
    if (m == 3) {
        return static_cast<std::int16_t>((static_cast<std::int32_t>(newState.dPadUp) - static_cast<std::int32_t>(newState.dPadDown)) / 2);
    }
    return 0;
}

std::int16_t PadInput::GetCarGunLeftRight() const {
    if (disablePlayerControls != 0) {
        return 0;
    }
    const std::uint16_t m = Mode(*this);
    if (m < 3) {
        return newState.rightStickX;
    }
    if (m == 3) {
        return static_cast<std::int16_t>((static_cast<std::int32_t>(newState.dPadRight) - static_cast<std::int32_t>(newState.dPadLeft)) / 2);
    }
    return 0;
}

std::int16_t PadInput::GetCarGunFired() const {
    if (disablePlayerControls != 0) {
        return 0;
    }
    const std::uint16_t m = Mode(*this);
    if (m < 3) {
        if (newState.buttonCircle != 0) {
            return 1;
        }
        return !disablePlayerFireWeaponWithL1 && newState.leftShoulder1 != 0 ? 2 : 0;
    }
    return m == 3 && newState.rightShoulder1 != 0 ? 1 : 0;
}

std::int16_t PadInput::CarGunJustDown() const {
    if (disablePlayerControls != 0) {
        return 0;
    }
    const std::uint16_t m = Mode(*this);
    if (m < 3) {
        if (JustDown(newState.buttonCircle, oldState.buttonCircle)) {
            return 1;
        }
        return !disablePlayerFireWeaponWithL1 && JustDown(newState.leftShoulder1, oldState.leftShoulder1) ? 2 : 0;
    }
    return m == 3 && JustDown(newState.rightShoulder1, oldState.rightShoulder1) ? 1 : 0;
}

}

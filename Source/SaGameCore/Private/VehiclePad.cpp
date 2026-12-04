#include "VehiclePad.h"

namespace sa {

// Every getter starts with the DisablePlayerControls test (+0x10E) and switches on Mode
// (+0x10A, 0..3); the PC keyboard and mouse use mode 0.

std::int16_t GetSteeringLeftRight(const PadInput& pad) {
    if (pad.disablePlayerControls || pad.mode > 3) {
        return 0;
    }
    return pad.newState.leftStickX;
}

std::int16_t GetSteeringUpDown(const PadInput& pad) {
    if (pad.disablePlayerControls || pad.mode > 3) {
        return 0;
    }
    return pad.newState.leftStickY;
}

std::int16_t GetAccelerate(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return 0;
    }
    switch (pad.mode) {
    case 0: case 1: case 2:
        return pad.newState.buttonCross;
    case 3: {
        const auto axis = static_cast<std::int16_t>(-2 * pad.newState.rightStickY);
        return axis < 0 ? 0 : axis;
    }
    default:
        return 0;
    }
}

bool GetAccelerateJustDown(const PadInput& pad) {
    if (pad.disablePlayerControls || static_cast<std::uint16_t>(pad.mode) > 3) return false;
    if (pad.mode == 3) return pad.newState.rightStickY != 0 && pad.oldState.rightStickY == 0;
    return pad.newState.buttonCross != 0 && pad.oldState.buttonCross == 0;
}

std::int16_t GetBrake(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return 0;
    }
    switch (pad.mode) {
    case 0: case 1: case 2:
        return pad.newState.buttonSquare;
    case 3: {
        const auto axis = static_cast<std::int16_t>(2 * pad.newState.rightStickY);
        return axis < 0 ? 0 : axis;
    }
    default:
        return 0;
    }
}

std::int16_t GetHandBrake(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return 0;
    }
    switch (pad.mode) {
    case 0: case 1:
        return pad.newState.rightShoulder1;
    case 2:
        return pad.newState.buttonTriangle;
    case 3:
        return pad.newState.leftShoulder1;
    default:
        return 0;
    }
}

bool GetHorn(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return false;
    }
    switch (pad.mode) {
    case 0: case 3:
        return pad.newState.shockButtonL != 0;
    case 1:
        return pad.newState.leftShoulder1 != 0;
    case 2:
        return pad.newState.rightShoulder1 != 0;
    default:
        return false;
    }
}

bool GetLookLeft(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return false;
    }
    // Not with both look buttons, nor on the frame the right one is let go.
    if (pad.newState.leftShoulder2 && !pad.oldState.leftShoulder2) {
        return false;
    }
    if (!pad.newState.rightShoulder2 && pad.oldState.rightShoulder2) {
        return false;
    }
    return pad.newState.leftShoulder2 && !pad.newState.rightShoulder2;
}

bool GetLookRight(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return false;
    }
    if (pad.newState.rightShoulder2 && !pad.oldState.rightShoulder2) {
        return false;
    }
    if (!pad.newState.rightShoulder2 && pad.oldState.rightShoulder2) {
        return false;
    }
    return pad.newState.rightShoulder2 && !pad.newState.leftShoulder2;
}

bool GetLookBehindForCar(const PadInput& pad) {
    if (pad.disablePlayerControls) {
        return false;
    }
    return (pad.newState.leftShoulder2 || pad.oldState.leftShoulder2) &&
           (pad.newState.rightShoulder2 || pad.oldState.rightShoulder2);
}

bool ExitVehicleJustDown(const PadInput& pad, bool disablePlayerEnterCar) {
    if (pad.disablePlayerControls || disablePlayerEnterCar) {
        return false;
    }
    switch (pad.mode) {
    case 0: case 1: case 3:
        return pad.newState.buttonTriangle && !pad.oldState.buttonTriangle;
    case 2:
        return pad.newState.leftShoulder1 && !pad.oldState.leftShoulder1;
    default:
        return false;
    }
}

VehiclePadInput DriverPadInput(const PadInput& pad) {
    VehiclePadInput in;
    in.steerLeftRight = GetSteeringLeftRight(pad);
    in.steerUpDown = GetSteeringUpDown(pad);
    in.accelerate = GetAccelerate(pad);
    in.brake = GetBrake(pad);
    in.lookLeft = GetLookLeft(pad);
    in.lookRight = GetLookRight(pad);
    in.landingGearJustDown = pad.newState.shockButtonR != 0 && pad.oldState.shockButtonR == 0 && !pad.disablePlayerControls;
    in.handbrake = GetHandBrake(pad) != 0;
    in.leftShoulder1 = pad.newState.leftShoulder1 != 0;
    in.leftShoulder1Before = pad.oldState.leftShoulder1 != 0;
    in.sprint = GetAccelerateJustDown(pad);
    in.disablePlayerControls = pad.disablePlayerControls != 0;
    in.hornJustDown = pad.HornJustDown();
    in.horn = GetHorn(pad);
    in.vehicleMouseLook = pad.newState.vehicleMouseLook != 0;
    in.carGunFired = pad.GetCarGunFired();
    in.lookBehind = GetLookBehindForCar(pad);
    in.carGunUpDown = pad.GetCarGunUpDown();
    return in;
}

ControllerState DrivingControllerState(const DrivingKeys& keys) {
    // CheckAndSetStick: a second key on the same axis while the first is held sets 0.
    const auto stick = [](bool negative, bool positive) -> std::int16_t {
        if (negative && positive) {
            return 0;
        }
        return negative ? -128 : positive ? 128 : 0;
    };
    ControllerState state;
    state.leftStickX = stick(keys.steerLeft, keys.steerRight);
    state.leftStickY = stick(keys.steerUp, keys.steerDown);
    state.buttonCross = keys.accelerate ? 255 : 0;
    state.buttonSquare = keys.brake ? 255 : 0;
    state.rightShoulder1 = keys.handbrake ? 255 : 0;
    state.buttonTriangle = keys.enterExit ? 255 : 0;
    state.leftShoulder2 = keys.lookLeft ? 255 : 0;
    state.rightShoulder2 = keys.lookRight ? 255 : 0;
    state.shockButtonR = keys.landingGear ? 255 : 0;
    state.shockButtonL = keys.horn ? 255 : 0;
    state.leftShoulder1 = keys.fireAlt ? 255 : 0;
    state.dPadUp = keys.radioStationUp ? 255 : 0;
    state.dPadDown = keys.radioStationDown ? 255 : 0;
    return state;
}

}

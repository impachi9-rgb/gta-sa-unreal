#include "HeliPhysics.h"
#include "VehiclePhysicsInternal.h"

namespace sa::vehphys {
void HeliProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    auto& v = c.car;
    const auto controls = HeliKeyboardControls(input.pad);
    v.heli.lateral = controls.lateral;
    v.heli.pitch = controls.pitch;
    v.heli.roll = controls.roll;
    v.heli.throttle = controls.throttle;
    // 0x6C4D75: ground-wheel steering is zero, brake on, gas zero, handbrake off.
    v.steerAngle = 0.f;
    v.brakePedal = 1.f;
    v.gasPedal = 0.f;
    v.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    // Mouse/altitude-hold/disabled-player velocity correction need their own host inputs.
    if ((input.pad.lookLeft && input.pad.lookRight) || input.pad.disablePlayerControls)
        ++c.world.unportedPaths;
}

void HeliProcessFlyingCarStuff(Context& c, const VehicleFrameInput& input) {
    auto& v = c.car;
    HeliRotorState rotor;
    rotor.speed = v.heli.rotorSpeed;
    rotor.vehicleFlags = v.vehicleFlags;
    rotor.collisionRecords = v.numEntitiesCollided;
    StepHeliRotor(rotor, {input.timeStep, v.handling.modelFlags, v.physicalFlags, v.modelId, v.status});
    v.heli.rotorSpeed = rotor.speed;
    v.vehicleFlags = rotor.vehicleFlags;
    v.numEntitiesCollided = rotor.collisionRecords;
    const bool active = v.status==0 || v.status==8 || v.status==3;
    const bool resting = v.numContactWheels>=4 && v.heli.throttle<=0.f &&
        std::fabs(v.moveSpeed.x)<.02f && std::fabs(v.moveSpeed.y)<.02f && std::fabs(v.moveSpeed.z)<.02f;
    if (active && v.heli.rotorSpeed>.15f && !resting) {
        HeliFlyingInputs in;
        in.timeStep = input.timeStep;
        in.lateral = v.heli.lateral;
        in.pitch = v.heli.pitch;
        in.roll = v.heli.roll;
        in.throttle = v.heli.throttle;
        in.windDirection = input.windDirection;
        in.missionVehicle = input.missionVehicle;
        in.minimumTilt = (v.vehicleFlags & 0x10000000u)!=0;
        HeliFlyingControl(v, v.heli.handling, in);
    }
    // Blade/world collisions and their damage/audio stage are not included in this port.
}

void HeliPreRender(Context& c) {
    auto& v = c.car;
    HeliRotorState rotor;
    rotor.speed = v.heli.rotorSpeed;
    rotor.mainAngle = v.heli.rotorAngle;
    rotor.tailAngle = v.heli.tailRotorAngle;
    StepHeliRotorAngles(rotor, v.modelId, c.ts());
    v.heli.rotorAngle = rotor.mainAngle;
    v.heli.tailRotorAngle = rotor.tailAngle;
}
}

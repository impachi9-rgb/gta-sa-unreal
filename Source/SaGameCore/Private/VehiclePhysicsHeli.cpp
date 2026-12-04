// CHeli stages of the vehicle physics pass (CHeli::ProcessControl 0x6C7050 calls
// CAutomobile::ProcessControl 0x6B1880 first): docs/notes/heli.ru.md.
#include "HeliPhysics.h"
#include "VehiclePhysicsInternal.h"

namespace sa::vehphys {
void HeliProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    auto& v = c.car;
    HeliPlayerInputs in;
    in.timeStep = input.timeStep;
    in.mouseX = input.mouseX;
    in.mouseY = input.mouseY;
    in.useMouse3rdPerson = input.useMouse3rdPerson;
    in.enableMouseFlying = input.enableMouseFlying;
    // FindPlayerPed()->KeepAreaAroundPlayerClear() (0x60C1E0) under DisablePlayerControls: the
    // ped world's clearing is not ported; counted as an unported path.
    if (HeliPlayerControlInputs(v, v.heli.lastControlInput, input.pad, in))
        ++c.world.unportedPaths;
    // 0x6C4D75: ground-wheel steering is zero, brake on, gas zero, handbrake off.
    v.steerAngle = 0.f;
    v.brakePedal = 1.f;
    v.gasPedal = 0.f;
    v.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
}

void HeliProcessFlyingCarStuff(Context& c, const VehicleFrameInput& input) {
    auto& v = c.car;
    HeliRotorState rotor;
    rotor.speed = v.heli.rotorSpeed;
    rotor.vehicleFlags = v.vehicleFlags;
    rotor.collisionRecords = v.numEntitiesCollided;
    const HeliRotorInputs rotorInputs{input.timeStep, v.handling.modelFlags, v.physicalFlags, v.modelId, v.status};
    StepHeliRotor(rotor, rotorInputs);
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

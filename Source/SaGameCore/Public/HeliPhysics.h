#pragma once

#include "SaCoreExport.h"
#include "VehiclePhysics.h"
#include <cstdint>

namespace sa {

struct HeliRotorState {
    float mainAngle{}, tailAngle{};
    float speed{};                        // CAutomobile +0x84C
    std::uint32_t vehicleFlags{};          // +0x428
    std::uint8_t collisionRecords{};       // CPhysical +0xB8
};
struct HeliRotorInputs {
    float timeStep{1.f};
    std::uint32_t modelFlags{};
    std::uint32_t physicalFlags{};
    std::int32_t modelId{487};
    std::uint8_t status{};
};
struct HeliFlyingInputs {
    float timeStep{1.f};
    float lateral{}, pitch{}, roll{}, throttle{};
    Vector3 windDirection{};
    bool missionVehicle{}, minimumTilt{};
};
SA_CORE_API HeliFlyingInputs HeliKeyboardControls(const VehiclePadInput& pad);
// CVehicle::FlyingControl (0x6D85F0), FLIGHTMODEL_HELI (6).
// Controls are explicit normalized values, with the CPad sentinel already resolved.
SA_CORE_API void HeliFlyingControl(VehiclePhysicsState& vehicle, const FlyingHandling& handling,
    const HeliFlyingInputs& inputs);

// CHeli::ProcessFlyingCarStuff 0x6C4E7F..0x6C4F43: rotor start/stop only.
// The flight forces and blade collision that follow are separate stages.
SA_CORE_API void StepHeliRotor(HeliRotorState& state, const HeliRotorInputs& inputs);
// CHeli::PreRender 0x6C5605..0x6C56E9, rotor angles only.
SA_CORE_API void StepHeliRotorAngles(HeliRotorState& state, int model, float timeStep);

}

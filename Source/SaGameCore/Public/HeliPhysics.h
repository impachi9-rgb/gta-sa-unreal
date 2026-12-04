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
// What CHeli::ProcessControlInputs (0x6C4830) reads besides the pad's sticks and pedals.
struct HeliPlayerInputs {
    float timeStep{1.f};                   // CTimer::ms_fTimeStep (0xB7CB5C)
    // CPad::GetAmountMouseMoved: NewMouseControllerState.X/Y (0xB73424/0xB73428) of the step.
    float mouseX{}, mouseY{};
    bool useMouse3rdPerson{};              // CCamera::m_bUseMouse3rdPerson (0xB6EC2E)
    bool enableMouseFlying{};              // CVehicle::m_bEnableMouseFlying (0xC1CC03)
};
// The whole of CHeli::ProcessControlInputs (0x6C4830..0x6C4E50) for the player's helicopter: the
// controls in vehicle.heli (throttle, mouse or keyboard pitch and roll, yaw), the horn's hover
// (0x6C4B4F), the 0.28 speed cap under DisablePlayerControls (0x6C4D9A) and the badly damaged
// helicopter's sinking spin (0x6C4E1A). Mouse flying keeps its controls from the last call and
// reads and sets CVehicle::m_nLastControlInput (0xC1CC04), passed as lastControlInput. The pedals
// set at 0x6C4D75 are the caller's. Returns true where the exe calls
// FindPlayerPed()->KeepAreaAroundPlayerClear() (0x60C1E0), which is the caller's too.
SA_CORE_API bool HeliPlayerControlInputs(VehiclePhysicsState& vehicle, std::int32_t& lastControlInput,
    const VehiclePadInput& pad, const HeliPlayerInputs& inputs);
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

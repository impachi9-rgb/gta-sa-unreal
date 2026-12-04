#pragma once
#include "VehiclePhysics.h"

namespace sa {
struct PlaneFlyingInputs {
    float timeStep{1.f};
    float lateral{}, pitch{}, roll{}, throttle{};
    Vector3 windDirection{};
    bool missionVehicle{};
    // IsSubPlane (m_nVehicleSubType == 4, 0x6D96DE, 0x6D974F): the stall counter and the gear-down
    // lift. False for an automobile flown by CarsFly.
    bool plane{true};
    // The steeringLeftRight argument was the -9999.99 marker (0x6D9377): the roll takes the
    // scaled lateral control instead of `roll`.
    bool rollFromLateral{};
    // IsAutomobile (m_nVehicleType == 0, 0x6D8E05): only an automobile takes the ground branch.
    bool automobile{true};
    // FLIGHTMODEL_PLANE_GLIDER (5, CBoat with BoatsFly): the thrust * 0.1 (0x6D8FC6).
    bool glider{};
};
// CVehicle::FlyingControl 0x6D85F0, FLIGHTMODEL_PLANE (3), explicit controls.
SA_CORE_API void PlaneFlyingControl(VehiclePhysicsState& vehicle, const FlyingHandling& handling,
    const PlaneFlyingInputs& inputs);
// Keyboard branch of CPlane::ProcessControlInputs 0x6CADD0, ordinary planes.
// The -9999.99 markers of FlyingControl (0x6D8B1D..0x6D8DFE): the controls from the driver's pad,
// all 0 without one (pad null: not STATUS_PLAYER).
SA_CORE_API void PlaneFlyingControlsFromPad(PlaneFlyingInputs& inputs, const VehiclePadInput* pad);
// CAutomobile::ProcessFlyingCarStuff (0x6A8500): with the CarsFly cheat an automobile of status
// player, physics or remote controlled that moves flies as FLIGHTMODEL_PLANE with pad controls.
// CBoat::ProcessControl 0x6F1FBA: with the BoatsFly cheat a boat other than the Skimmer flies as
// FLIGHTMODEL_PLANE_GLIDER with pad controls, after ProcessBoatControl.
SA_CORE_API void BoatFlyingControl(VehiclePhysicsState& vehicle, const VehicleFrameInput& input);
SA_CORE_API void AutomobileFlyingCarStuff(VehiclePhysicsState& vehicle, const VehicleFrameInput& input);
SA_CORE_API void PlaneKeyboardControls(VehiclePhysicsState& vehicle, const VehiclePadInput& pad, float timeStep);
SA_CORE_API void StepPlaneGear(VehiclePhysicsState& vehicle, bool toggle, float timeStep);
SA_CORE_API void SetPlaneGearUp(VehiclePhysicsState& vehicle); // 0x6CAC20
SA_CORE_API void SetPlaneGearDown(VehiclePhysicsState& vehicle); // 0x6CAC70
// Undamaged, ordinary-plane propeller/flight gate of ProcessFlyingCarStuff 0x6CB7C0.
SA_CORE_API bool StepPlanePropeller(VehiclePhysicsState& vehicle, float timeStep);
// CPlane::ProcessControl 0x6C9318: hand the stall time to audio, then clear it.
SA_CORE_API void FinishPlaneControl(PlanePhysicsState& plane);
SA_CORE_API void StepPlanePropellerAngle(PlanePhysicsState& plane, float timeStep);
struct PlaneSurfaceAngles {
    float rudder{}, leftElevator{}, rightElevator{}, leftAileron{}, rightAileron{};
    float leftGear{}, rightGear{}, propeller{};
};
// Scalar angles from CPlane::PreRender; the host applies them about the model's hinge axes.
SA_CORE_API PlaneSurfaceAngles GetPlaneSurfaceAngles(const PlanePhysicsState& plane, int modelId);
}

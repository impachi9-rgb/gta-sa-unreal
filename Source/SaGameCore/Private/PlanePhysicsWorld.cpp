#include "PlanePhysics.h"
#include "VehiclePhysicsInternal.h"
namespace sa::vehphys {
void PlaneProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    PlaneKeyboardControls(c.car,input.pad,input.timeStep);
    if (input.pad.disablePlayerControls) ++c.world.unportedPaths;
}
void PlaneProcessFlyingCarStuff(Context& c, const VehicleFrameInput& input) {
    auto& v=c.car;
    if (!StepPlanePropeller(v,input.timeStep)) return;
    PlaneFlyingInputs in;
    in.timeStep=input.timeStep;
    in.lateral=v.plane.lateral;in.pitch=v.plane.pitch;in.roll=v.plane.roll;in.throttle=v.plane.throttle;
    in.windDirection=input.windDirection;in.missionVehicle=input.missionVehicle;
    PlaneFlyingControl(v,v.plane.handling,in);
}
void PlanePreRender(Context& c) {
    StepPlanePropellerAngle(c.car.plane,c.ts());
}
}

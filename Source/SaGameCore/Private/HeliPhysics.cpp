#include "HeliPhysics.h"
#include <algorithm>

namespace sa {
HeliFlyingInputs HeliKeyboardControls(const VehiclePadInput& pad) {
    HeliFlyingInputs in;
    in.throttle = float(int(pad.accelerate)-int(pad.brake))*(1.f/255.f);
    in.pitch = std::clamp(float(pad.steerUpDown)*0.0078125f,-1.f,1.f);
    in.roll = std::clamp(float(-int(pad.steerLeftRight))*0.0078125f,-1.f,1.f);
    in.lateral = pad.lookLeft ? -1.f : float(pad.lookRight);
    return in;
}
void StepHeliRotorAngles(HeliRotorState& s, int model, float timeStep) {
    float main = timeStep*s.speed;
    if (model==469 || model==447 || model==487 || model==488 || model==497) main *= 1.66f;
    s.mainAngle -= main;
    while (s.mainAngle < -6.2831854820251465f) s.mainAngle += 6.2831854820251465f;
    float tail = timeStep*s.speed;
    tail = model==417 ? tail+tail : tail*2.3f;
    s.tailAngle -= tail;
    // Native PreRender only wraps positive tail angles; normal decreasing angles stay negative.
    while (s.tailAngle > 6.2831854820251465f) s.tailAngle -= 6.2831854820251465f;
}

void StepHeliRotor(HeliRotorState& s, const HeliRotorInputs& in) {
    if (in.status != 0 && in.status != 8 && in.status != 3) {
        if (!(in.modelFlags & 0x02000000u)) return;
        s.vehicleFlags &= ~0x10u;
        const float decay = in.timeStep * 0.00055f;
        if (decay < s.speed) {
            s.collisionRecords = 0;
            s.speed -= decay;
        } else s.speed = 0.f;
        return;
    }
    // The increment is per invocation, not scaled by the timestep.
    if (s.speed < 0.22f && !(in.physicalFlags & 0x100u))
        s.speed += in.modelId == 465 || in.modelId == 501 ? 0.003f : 0.001f;
}
}

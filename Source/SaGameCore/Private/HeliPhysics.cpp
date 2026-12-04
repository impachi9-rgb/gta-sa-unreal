#include "HeliPhysics.h"
#include "VehiclePhysicsInternal.h"
#include <algorithm>
#include <cmath>

namespace sa {
using vehphys::CrossProduct;
using vehphys::DotYZX;
using vehphys::MulPow;
using vehphys::Normalise;
using vehphys::PowDouble;
bool HeliPlayerControlInputs(VehiclePhysicsState& v, std::int32_t& last, const VehiclePadInput& pad,
    const HeliPlayerInputs& in) {
    auto& h = v.heli;
    h.throttle = float(int(pad.accelerate)-int(pad.brake))*(1.f/255.f);
    const auto keyboard = [&] {
        last = 0;
        h.pitch = float(pad.steerUpDown)*0.0078125f;
        h.roll = float(-int(pad.steerLeftRight))*0.0078125f;
    };
    if (in.useMouse3rdPerson && in.enableMouseFlying) {
        // 0x6C4893: mouse movement, or mouse controls still held with no stick since the mouse
        // flew last (the x87 "!= 0" also takes a NaN as moved).
        const bool moved = !(in.mouseX == 0.f) || !(in.mouseY == 0.f);
        const bool held = (std::fabs(h.roll) > 0.f || std::fabs(h.pitch) > 0.f) && last == 2 &&
            pad.steerLeftRight == 0 && pad.steerUpDown == 0;
        if (moved || held) {
            last = 2;
            if (!pad.vehicleMouseLook) {
                h.roll = h.roll - in.mouseX*0.0025f;
                h.pitch = in.mouseY*0.0025f + h.pitch;
            }
            // 0x6C49E8: small controls return towards level, 0.98 a 50 Hz step (CRT pow, 0x822130).
            if (std::fabs(h.roll) < 0.5f) h.roll = MulPow(PowDouble(0.98f, in.timeStep), h.roll);
            if (std::fabs(h.pitch) < 0.5f) h.pitch = MulPow(PowDouble(0.98f, in.timeStep), h.pitch);
        } else if (pad.steerLeftRight != 0 || pad.steerUpDown != 0 || last != 2) {
            keyboard();
        }
    } else {
        keyboard();
    }
    h.pitch = std::clamp(h.pitch, -1.f, 1.f);
    h.roll = std::clamp(h.roll, -1.f, 1.f);
    h.lateral = pad.lookLeft ? -1.f : float(pad.lookRight);
    // 0x6C4B4F: the horn hovers an upright helicopter: pitch and roll steer against its drift
    // along the level forward and right, clamped to +-2 (pitch by fPitchStabilise +0x24, roll by
    // fRollStabilise +0x1C).
    if (pad.horn && v.matrix.up.z > 0.f) {
        h.lateral = 0.f;
        Vector3 across = CrossProduct({0.f, 0.f, 1.f}, v.matrix.right);
        Normalise(across);
        h.pitch = std::clamp(DotYZX(across, v.moveSpeed)*h.handling.pitchStability, -2.f, 2.f);
        across = CrossProduct(v.matrix.forward, {0.f, 0.f, 1.f});
        Normalise(across);
        h.roll = std::clamp(DotYZX(across, v.moveSpeed)*h.handling.rollStability, -2.f, 2.f);
    }
    bool keepAreaClear = false;
    if (pad.disablePlayerControls) {
        keepAreaClear = true;
        // 0x6C4DB4: over 0.28 the speed is scaled back to 0.28.
        const float speed = std::sqrt(vehphys::SquaredXYZ(v.moveSpeed));
        if (speed > 0.28f) {
            const float scale = 0.28f / speed;
            v.moveSpeed = {scale*v.moveSpeed.x, scale*v.moveSpeed.y, scale*v.moveSpeed.z};
        }
    }
    // 0x6C4E1A: under 250 health it sinks and spins.
    if (v.health < 250.f) {
        h.throttle = -0.1f;
        h.lateral = h.lateral + 0.5f;
    }
    return keepAreaClear;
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

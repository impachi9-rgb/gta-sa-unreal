#include "FollowCamera.h"

#include "CameraZoom.h"

#include "CarAIInternal.h"
#include "FollowCameraMath.h"
#include "VehiclePad.h"

#include <cmath>
#include <cstdio>

// CCam::Process_FollowCar_SA (0x5245B0) for an automobile, the car part of CCam::Process and
// CCamera::CamControl's car zoom, ported from the gta_sa.exe 1.0 US disassembly (gta-reversed
// afbc26d7 has the function unreversed). Floats follow the x87 at PC=24: fsin, fcos, fpatan
// and the CRT pow and asin results stay double until the next arithmetic stores them.
namespace sa {
using namespace follow_camera;

namespace {

// The vehicle camera settings at 0x8CC600 (CARCAM_SET, 15 floats per camera type): 0 cars,
// 1 bikes and quads, 2 helicopters (and the Hydra hovering), 3 planes, 4 boats, 5 RC cars,
// 6 RC helicopters.
struct CarCameraSettings {
    float heightScale;      // +0x00 times the box top
    float distanceOffset;   // +0x04 added to the car zoom
    float heightOffset;     // +0x08 subtracted from the scaled box top
    float lagDistanceScale; // +0x0C times the tweaked car length
    float historyDistance;  // +0x10 the far history point (x0.65 at car zoom 1, types 0 and 1)
    float alphaBlend;       // +0x14 pow(x, step) for the pitch approach
    float alphaStep;        // +0x18 per step limit of that approach
    float unused1C;
    float betaBlend;        // +0x20 pow(x, step) for the yaw and pitch speeds
    float betaSpeedLimit;   // +0x24
    float rotateRate;       // +0x28 per step rate of swinging behind the car's motion
    float rotateLimit;      // +0x2C per step limit of that swing
    float stickScale;       // +0x30
    float alphaMax;         // +0x34
    float alphaMin;         // +0x38 lowest pitch is -alphaMin
};
constexpr CarCameraSettings kCarCamSet[7] = {
    {Bits(0x3FA66666), Bits(0x3F800000), Bits(0x3ECCCCCD), Bits(0x41200000), Bits(0x41700000),
     Bits(0x3F000000), Bits(0x3F800000), Bits(0x3F800000), Bits(0x3F59999A), Bits(0x3E4CCCCD),
     Bits(0x3D99999A), Bits(0x3D4CCCCD), Bits(0x3F4CCCCD), Bits(0x3F490FDB), Bits(0x3FC6D3F2)},
    {Bits(0x3F8CCCCD), Bits(0x3F800000), Bits(0x3DCCCCCD), Bits(0x41200000), Bits(0x41300000),
     Bits(0x3F000000), Bits(0x3F800000), Bits(0x3F800000), Bits(0x3F59999A), Bits(0x3E4CCCCD),
     Bits(0x3D99999A), Bits(0x3D4CCCCD), Bits(0x3F400000), Bits(0x3F490FDB), Bits(0x3FC6D3F2)},
    {Bits(0x3F8CCCCD), Bits(0x3F800000), Bits(0x3E4CCCCD), Bits(0x41200000), Bits(0x41700000),
     Bits(0x3D4CCCCD), Bits(0x3D4CCCCD), Bits(0x00000000), Bits(0x3F666666), Bits(0x3D4CCCCD),
     Bits(0x3C23D70A), Bits(0x3D4CCCCD), Bits(0x3F800000), Bits(0x3E32B8C3), Bits(0x3F9C61AA)},
    {Bits(0x3F8CCCCD), Bits(0x40600000), Bits(0x3E4CCCCD), Bits(0x41200000), Bits(0x41C80000),
     Bits(0x3F000000), Bits(0x3F800000), Bits(0x3F800000), Bits(0x3F400000), Bits(0x3DCCCCCD),
     Bits(0x3BA3D70A), Bits(0x3E4CCCCD), Bits(0x3F800000), Bits(0x3FC6D3F2), Bits(0x3FC6D3F2)},
    {Bits(0x3FA66666), Bits(0x3F800000), Bits(0x3ECCCCCD), Bits(0x41200000), Bits(0x41700000),
     Bits(0x3F000000), Bits(0x3F800000), Bits(0x00000000), Bits(0x3F666666), Bits(0x3D4CCCCD),
     Bits(0x3BA3D70A), Bits(0x3D4CCCCD), Bits(0x3F800000), Bits(0x3EB2B8C3), Bits(0x3F9C61AA)},
    {Bits(0x3F8CCCCD), Bits(0x3F800000), Bits(0x3E4CCCCD), Bits(0x41200000), Bits(0x40A00000),
     Bits(0x3F000000), Bits(0x3F800000), Bits(0x3F800000), Bits(0x3F400000), Bits(0x3DCCCCCD),
     Bits(0x3BA3D70A), Bits(0x3E4CCCCD), Bits(0x3F800000), Bits(0x3F490FDB), Bits(0x3FC6D3F2)},
    {Bits(0x3F8CCCCD), Bits(0x3F800000), Bits(0x3E4CCCCD), Bits(0x41200000), Bits(0x40A00000),
     Bits(0x3F000000), Bits(0x3F800000), Bits(0x3F800000), Bits(0x3F400000), Bits(0x3DCCCCCD),
     Bits(0x3BA3D70A), Bits(0x3E4CCCCD), Bits(0x3F800000), Bits(0x3EB2B8C3), Bits(0x3F9C61AA)},
};

// Car zoom pitch offsets by zoom 1/2/3 (0x8CC41C, 0x8CC430, 0x8CC444) and array position
// (CCamera::GetArrPosForVehicleType). The car zoom distances are in CameraZoom.cpp.
constexpr float kZoomAlpha[3][5] = {
    {Bits(0x3DA3D70A), Bits(0x3DA3D70A), Bits(0x3E19999A), Bits(0x3DA3D70A), Bits(0x3DA3D70A)},
    {Bits(0x3D8F5C29), Bits(0x3DA3D70A), Bits(0x3E99999A), Bits(0x3DA3D70A), Bits(0x3DA3D70A)},
    {Bits(0x3D6147AE), Bits(0x3D4CCCCD), Bits(0x3E19999A), Bits(0x3D75C28F), Bits(0x3DA3D70A)}};

float Dot(const Vector3& a, const Vector3& b) { return a.z * b.z + a.y * b.y + a.x * b.x; }

// The model checks of 0x5254BE: these models keep the stick off the pitch.
bool NoStickPitch(std::int16_t model) {
    switch (model) {
    case 0x1BB: case 0x1E6: case 0x196: case 0x20C: case 0x250: case 0x208: case 0x20D: case 0x212: case 0x213:
        return true;
    default:
        return false;
    }
}

}

std::int32_t FollowCarCameraType(const FollowCarVehicle& vehicle) {
    // 0x524624: RC models first, then the vehicle class and subtype.
    switch (vehicle.modelId) {
    case 0x1B9: case 0x1D0: case 0x234: case 0x252: // rcbandit, rcbaron, rctiger, rccam
        return 5;
    case 0x1D1: case 0x1F5: // rcraider, rcgoblin
        return 6;
    default:
        break;
    }
    if (vehicle.vehicleType == 9) {
        return 1;
    }
    switch (vehicle.vehicleSubType) {
    case 2:
        return 1;
    case 3:
        return 2;
    case 4:
        // 0x524679: the Hydra hovers with the helicopter's camera once its nozzle reaches 3000
        // (0x8D33C8, a signed short).
        if (vehicle.modelId == 0x208 && static_cast<std::int32_t>(vehicle.vtolNozzle) >= 3000) {
            return 2;
        }
        return vehicle.modelId == 0x21B ? 0 : 3; // the Vortex keeps the car's camera
    case 5:
        return 4;
    default:
        return 0;
    }
}

void FollowCamera::ProcessCarDirection(const PadInput& pad, const FollowCarVehicle& vehicle, FollowCameraOutputs& out) {
    auto& s = state_;
    // CCam::Process 0x52706A: the collision check frame counter.
    s.frameNumWereAt = s.frameNumWereAt + 1;
    if (static_cast<std::int32_t>(s.frameNumWereAt) > static_cast<std::int32_t>(s.doCollisionCheckEveryNumOfFrames)) {
        s.frameNumWereAt = 1;
    }
    s.collisionChecksOn = s.frameNumWereAt == s.doCollisionChecksOnFrameNum;

    // 0x5272C9: back from a look to the side or behind, the camera jumps behind the car.
    if (s.directionWasLooking != 3) {
        if (!GetLookBehindForCar(pad) || GetLookLeft(pad) || GetLookRight(pad)) {
            s.camDirectlyBehind = true;
        }
    }
    // 0x527793: the car's look direction; helicopters and planes look only behind.
    const bool noSideLook = vehicle.appearance == vehicle_appearance::Heli
        || vehicle.appearance == vehicle_appearance::Plane;
    s.directionWasLooking = s.cameraDirection;
    std::int32_t direction = 3;
    if (GetLookBehindForCar(pad)) {
        direction = 0;
    } else if (GetLookLeft(pad) && !noSideLook) {
        direction = 1;
    } else if (GetLookRight(pad) && !noSideLook) {
        direction = 2;
    }
    if (direction != s.directionWasLooking) {
        out.justSwitched = true;
    }
    s.cameraDirection = direction;
    if (out.justSwitched) {
        s.curDistForCam = 1.f;
        s.resetOldMatrix = true;
    }
}

void FollowCamera::FinishCarFrame(const FollowCarVehicle& vehicle, bool firstPerson, std::int32_t mode, float timeStep,
                                  CameraCollisionWorld* world, FollowCameraOutputs& out) {
    auto& s = state_;
    // 0x527DF0: looking behind, left or right replaces the view after the mode. A train's
    // MODE_BEHINDCAR is a car mode there too (0x5206A7, 0x520E59): the looks move the camera
    // and cast it against the world as for a car.
    s.lookingBehind = s.lookingLeft = s.lookingRight = false;
    if (s.cameraDirection == 0) {
        LookBehindVehicle(vehicle, firstPerson, timeStep, world, out, mode);
    } else if (s.cameraDirection == 1) {
        LookRightVehicle(vehicle, firstPerson, false, timeStep, world, out, mode);
    } else if (s.cameraDirection == 2) {
        LookRightVehicle(vehicle, firstPerson, true, timeStep, world, out, mode);
    }
    out.lookBehind = s.cameraDirection != 3;
    s.directionWasLooking = s.cameraDirection;
    out.source = s.source;
    out.front = s.front;
    out.up = s.up;
    out.fov = s.fov;
    out.orientation = ToFloat(Atan2(s.front.x, s.front.y));
}

FollowCameraOutputs FollowCamera::ProcessCarFrame(const PadInput& pad, const FollowCarVehicle& vehicle,
                                                  const FollowCarInputs& in, CameraCollisionWorld* world) {
    FollowCameraOutputs out;
    out.justSwitched = in.justSwitched;
    // The car zoom of CamControl runs before (UpdateCarZoom).
    ProcessCarDirection(pad, vehicle, out);
    // MODE_CAM_ON_A_STRING: the target is the vehicle's position.
    ProcessFollowCar(pad, vehicle, vehicle.matrix.position, in, world, false, out);
    FinishCarFrame(vehicle, false, in.mode, in.timeStep, world, out);
    return out;
}

void FollowCamera::ProcessFollowCar(const PadInput& pad, const FollowCarVehicle& vehicle, Vector3 target,
                                    const FollowCarInputs& in, CameraCollisionWorld* world, bool scriptCall,
                                    FollowCameraOutputs& out) {
    auto& s = state_;
    const std::int32_t camType = FollowCarCameraType(vehicle);
    const CarCameraSettings& c = kCarCamSet[camType];
    const float ts = in.timeStep;
    const Matrix& m = vehicle.matrix;
    std::int32_t arrPos = 0;
    GetArrPosForVehicleType(vehicle.appearance, arrPos);

    // 0x5246CA: distances and the zoom's pitch offset.
    float baseDistance = s.carZoomSmoothed + c.distanceOffset;
    float zoomAlpha = 0.f;
    if (vehicle.status == 8) {
        zoomAlpha = kZoomAlpha[1][arrPos];
    } else if (s.carZoom >= 1 && s.carZoom <= 3) {
        zoomAlpha = kZoomAlpha[s.carZoom - 1][arrPos];
    }
    float boxTop = vehicle.boxMax.z;
    const float carLength = std::fabs(vehicle.boxMin.y) + std::fabs(vehicle.boxMin.y);
    // 0x5248F2: no trailer (its branch, 0x52478C, is not ported). Bikes and quads lift the
    // camera by 0.4 box units while they carry a passenger, 0.02 per step; others reset it.
    if (vehicle.vehicleSubType == 9 || vehicle.vehicleSubType == 2) {
        const float rate = ts * Bits(0x3CA3D70A); // 0.02
        if (vehicle.hasPassenger) {
            if (s.carHeliOffset < 1.f) {
                const float lifted = rate + s.carHeliOffset;
                s.carHeliOffset = 1.f < lifted ? 1.f : lifted;
            }
        } else if (s.carHeliOffset > 0.f) {
            const float lowered = s.carHeliOffset - rate;
            s.carHeliOffset = 0.f > lowered ? 0.f : lowered;
        }
        boxTop = Bits(0x3ECCCCCD) * s.carHeliOffset + boxTop;
    } else {
        s.carHeliOffset = 0.f;
    }
    const float tweakedLength = in.tweakDistance * carLength;
    baseDistance = baseDistance + tweakedLength;
    const float lagDistance = tweakedLength * c.lagDistanceScale;
    float targetZ = target.z;
    if (vehicle.appearance == vehicle_appearance::Heli && vehicle.status != 8) {
        // 0x5249E6: a helicopter's camera looks at 0.6 box heights up its own up axis.
        const float upX = Bits(0x3F19999A) * m.up.x * boxTop;
        const float upY = Bits(0x3F19999A) * m.up.y * boxTop;
        const float upZ = Bits(0x3F19999A) * m.up.z * boxTop;
        target.x = upX + target.x;
        target.y = upY + target.y;
        targetZ = upZ + target.z;
    } else {
        // 0x524A43: the camera rises over tall cars.
        const float rise = boxTop * c.heightScale - c.heightOffset;
        if (rise > 0.f) {
            targetZ = target.z + rise;
            baseDistance = rise + baseDistance;
            zoomAlpha = Bits(0x3E99999A) / baseDistance * rise + zoomAlpha; // 0.3 / distance
        }
    }
    target.z = in.tweakAltitude * targetZ;
    zoomAlpha = in.tweakAngle + zoomAlpha;
    float historyMin = c.historyDistance;
    if (s.carZoom == 1 && (camType == 0 || camType == 1)) {
        historyMin = historyMin * Bits(0x3F266666); // 0.65
    }
    const float historyDistance = baseDistance > historyMin ? baseDistance : historyMin;
    s.caMaxDistance = baseDistance; // 0x524AF5
    // 0x524AF5: the FOV widens with forward speed and settles back to 70.
    const bool resetStatics = s.resetStatics;
    if (!resetStatics) {
        // 0x524B0B: only automobiles and bikes widen the view with speed.
        const float forwardSpeed = Dot(vehicle.moveSpeed, m.forward);
        if ((vehicle.vehicleSubType == 0 || vehicle.vehicleSubType == 9) && forwardSpeed > Bits(0x3ECCCCCD)) {
            s.fov = (forwardSpeed - Bits(0x3ECCCCCD)) * ts + s.fov;
        }
        if (s.fov > 70.f) {
            s.fov = ToFloat(Pow(Bits(0x3F7AE148), ts) * static_cast<double>(s.fov - 70.f)) + 70.f;
        }
        if (s.fov > 100.f) {
            s.fov = 100.f;
        } else if (s.fov < 70.f) {
            s.fov = 70.f;
        }
    } else {
        s.fov = 70.f;
    }

    // 0x524BE8: a reset puts the camera behind (or in front of) the car.
    if (resetStatics || s.camDirectlyBehind || s.camDirectlyInFront) {
        s.resetStatics = false;
        s.rotating = false;
        s.collisionChecksOn = true;
        s.resetOldMatrix = true;
        if (!in.lookingAtVector && !scriptCall) {
            s.alpha = 0.f;
            const double heading = Atan2(-m.forward.x, m.forward.y);
            const double beta = heading - kHalfPi;
            s.beta = ToFloat(beta);
            if (s.camDirectlyInFront) {
                s.beta = s.beta + kPi;
            }
        }
        s.betaSpeed = 0.f;
        s.alphaSpeed = 0.f;
        s.distance = 1000.f;
        const double cosAlpha = std::cos(static_cast<double>(s.alpha));
        s.front = {ToFloat(-(std::cos(static_cast<double>(s.beta)) * cosAlpha)),
                   ToFloat(-(std::sin(static_cast<double>(s.beta)) * cosAlpha)),
                   ToFloat(std::sin(static_cast<double>(s.alpha)))};
        s.targetHistory[0] = {target.x - historyDistance * s.front.x, target.y - historyDistance * s.front.y,
                              target.z - historyDistance * s.front.z};
        s.targetHistoryTime0 = in.timeInMilliseconds;
        s.targetHistory[1] = {target.x - baseDistance * s.front.x, target.y - baseDistance * s.front.y,
                              target.z - baseDistance * s.front.z};
        s.historyPoints = 0;
        if (!in.lookingAtVector && !scriptCall) {
            s.alpha = -zoomAlpha;
        }
    }

    // 0x524DA9: the direction from the far history point to the target.
    s.front = {target.x - s.targetHistory[0].x, target.y - s.targetHistory[0].y, target.z - s.targetHistory[0].z};
    Normalise(s.front);
    const Vector3 toNear{target.x - s.targetHistory[1].x, target.y - s.targetHistory[1].y,
                         target.z - s.targetHistory[1].z};
    const float nearDistance = std::sqrt(toNear.x * toNear.x + toNear.y * toNear.y + toNear.z * toNear.z);
    // The FSUB at PC=24 rounds the angle to a float (0x524E3D).
    float frontBeta = ToFloat(Atan2(-s.front.x, s.front.y) - kHalfPi);
    if (frontBeta < -kPi) {
        frontBeta = frontBeta + kTwoPi;
    }
    // The direction of motion, near the front's when the car barely moves.
    float motionBeta;
    if (std::sqrt(vehicle.moveSpeed.x * vehicle.moveSpeed.x + vehicle.moveSpeed.y * vehicle.moveSpeed.y) >
        Bits(0x3CA3D70A)) {
        motionBeta = ToFloat(Atan2(-vehicle.moveSpeed.x, vehicle.moveSpeed.y) - kHalfPi);
    } else {
        motionBeta = frontBeta;
    }
    if (motionBeta > ToFloat(frontBeta + kPi)) {
        motionBeta = ToFloat(motionBeta - kTwoPi);
    } else if (motionBeta < ToFloat(frontBeta - kPi)) {
        motionBeta = ToFloat(motionBeta + kTwoPi);
    }
    // 0x524EC1: swing towards the motion by the sideways speed, limited per step.
    const float rate = ts * c.rotateRate;
    const float limit = ts * c.rotateLimit;
    const float along = Dot(vehicle.moveSpeed, s.front);
    const Vector3 sideways{vehicle.moveSpeed.x - along * s.front.x, vehicle.moveSpeed.y - along * s.front.y,
                           vehicle.moveSpeed.z - along * s.front.z};
    const float sidewaysSpeed = std::sqrt(sideways.x * sideways.x + sideways.z * sideways.z + sideways.y * sideways.y);
    float swing = rate * sidewaysSpeed;
    if (swing > 1.f) {
        swing = 1.f;
    }
    float turn = ToFloat((motionBeta - frontBeta) * swing);
    if (turn > limit) {
        turn = limit;
    } else if (turn < -limit) {
        turn = -limit;
    }
    float betaTarget = ToFloat(frontBeta + turn);
    if (betaTarget > s.beta + kPi) {
        betaTarget = betaTarget - kTwoPi;
    } else if (betaTarget < s.beta - kPi) {
        betaTarget = betaTarget + kTwoPi;
    }
    // 0x524FD7: max(1, step); followRateFix (a deviation) divides by the step itself.
    const float steps = in.followRateFix ? ts : (1.f > ts ? 1.f : ts);
    const float betaRate = (betaTarget - s.beta) / steps;

    // 0x525008: the pitch of the front, and the lag distance when the near point is close.
    float frontZ = s.front.z;
    if (frontZ > 1.f) {
        frontZ = 1.f;
    } else if (frontZ < -1.f) {
        frontZ = -1.f;
    }
    float alphaTarget = ToFloat(Asin(frontZ));
    if (nearDistance < baseDistance && baseDistance > lagDistance) {
        baseDistance = lagDistance > nearDistance ? lagDistance : nearDistance;
    }

    // 0x5250BB: the pitch limit; a slow car on its wheels looks over its own roof.
    float alphaLimit = c.alphaMax;
    // 0x5250BB: x² + y² + z² in that order, against 0x863244 (0x3D23D70B, an ulp above 0.04f).
    const Vector3& v = vehicle.moveSpeed;
    const float speedSquared = v.x * v.x + v.y * v.y + v.z * v.z;
    // 0x5250F5: not for a bike with fewer than 4 wheels down, a helicopter or a plane in the air.
    const bool overRoof = !(vehicle.vehicleType == 9 && vehicle.numContactWheels < 4) &&
        vehicle.vehicleSubType != 3 && !(vehicle.vehicleSubType == 4 && vehicle.numContactWheels == 0);
    if (speedSquared < Bits(0x3D23D70B) && overRoof) {
        Vector3 across = Cross(m.forward, Vector3{0.f, 0.f, 1.f});
        Normalise(across);
        Vector3 over = Cross(across, m.forward);
        Normalise(over);
        if (Dot(over, s.front) > 0.f) {
            const float heightDifference = target.z - m.position.z + vehicle.heightAboveRoad;
            const double heading = Atan2(-m.forward.x, m.forward.y);
            // 0x5251FC: FST keeps the unrounded |sin| in ST0, and the CRT asin (0x821E70) takes it
            // from there; its sum, difference, product and root round at PC=24.
            const double sideSin = std::fabs(std::sin(static_cast<double>(s.beta - ToFloat(heading - kHalfPi))));
            const float root = std::sqrt(ToFloat(1.0 + sideSin) * ToFloat(1.0 - sideSin));
            const double side = std::atan2(sideSin, static_cast<double>(root));
            const double corner = std::atan2(static_cast<double>(vehicle.boxMax.x), static_cast<double>(-vehicle.boxMin.y));
            float reach;
            if (side > corner) {
                // Seen from the side: past the half width plus 1.2, at max(0, pi/2 - side).
                const float halfWidth = Bits(0x3F99999A) + vehicle.boxMax.x;
                float angle = ToFloat(kHalfPi - side);
                angle = 0.f > angle ? 0.f : angle;
                reach = ToFloat(halfWidth / std::cos(static_cast<double>(angle)));
            } else {
                // Seen from behind: past the rear plus 1.5.
                reach = ToFloat((Bits(0x3FC00000) - vehicle.boxMin.y) / std::cos(side));
            }
            const double heading2 = Atan2(-m.forward.x, m.forward.y);
            const double facing = std::cos(static_cast<double>(s.beta - ToFloat(heading2 - kHalfPi)));
            const double pitch = std::atan2(static_cast<double>(m.forward.z),
                static_cast<double>(std::sqrt(m.forward.x * m.forward.x + m.forward.y * m.forward.y)));
            const double over2 = std::atan2(static_cast<double>(heightDifference),
                static_cast<double>(reach * Bits(0x3F99999A)));
            // 0x5252BE / 0x5252D7: FMULP and FADDP at PC=24 round each step to a float.
            alphaLimit = ToFloat(over2 + static_cast<double>(ToFloat(pitch * facing)));
            if (vehicle.vehicleType == 0 && vehicle.numContactWheels > 1) {
                const float roll = Dot(vehicle.turnSpeed, m.forward);
                if (std::fabs(roll) < Bits(0x3D4CCCCD)) {
                    const double facing2 = std::cos(static_cast<double>(s.beta - ToFloat(heading2 - kHalfPi) + kHalfPi));
                    const double bank = std::atan2(static_cast<double>(m.right.z),
                        static_cast<double>(std::sqrt(m.right.x * m.right.x + m.right.y * m.right.y)));
                    alphaLimit = ToFloat(bank * facing2) + alphaLimit;
                }
            }
        }
    }
    alphaTarget = alphaTarget - zoomAlpha;
    if (alphaTarget > alphaLimit) {
        alphaTarget = alphaLimit;
    } else if (alphaTarget < -c.alphaMin) {
        alphaTarget = -c.alphaMin;
    }
    // 0x5253A6: the pitch approaches its target by 1 - 0.5^step, limited per step.
    const float alphaStep = ts * c.alphaStep;
    // 0x5253C7: FSUBR at PC=24 rounds 1 - pow to a float before the product.
    float alphaDelta = ToFloat(1.0 - Pow(c.alphaBlend, ts)) * (alphaTarget - s.alpha);
    if (alphaDelta > alphaStep) {
        alphaDelta = alphaStep;
    } else if (alphaDelta < -alphaStep) {
        alphaDelta = -alphaStep;
    }

    // 0x52540D: the aim stick (the right stick on a pad; none with the mouse).
    const float fovScale = s.fov * Bits(0x3C4CCCCD); // /80
    // CPad::AimWeaponLeftRight / UpDown (0x541040, 0x5410C0) without a ped: the right stick.
    const std::int16_t aimX = pad.disablePlayerControls ? std::int16_t{} : pad.newState.rightStickX;
    const std::int16_t aimY = pad.disablePlayerControls ? std::int16_t{} : pad.newState.rightStickY;
    const float stickX = static_cast<float>(-aimX);
    float stickY = static_cast<float>(aimY);
    if (in.useMouse3rdPerson) {
        stickY = 0.f;
    }
    float betaStick = std::fabs(stickX) * (fovScale * Bits(0x3D924925)) * stickX * Bits(0x3BE56042) * Bits(0x3BE56042);
    float alphaStick = std::fabs(stickY) * (fovScale * Bits(0x3D2F8AF9)) * stickY * Bits(0x3BE56042) * Bits(0x3BE56042);
    bool autoAlpha = true;
    if (NoStickPitch(vehicle.modelId)) {
        alphaStick = 0.f;
    } else if (vehicle.modelId == 0x234 || (vehicle.vehicleType == 0 && (vehicle.handlingFlags & 0x20000))) {
        // 0x5254F6: the handling flag counts for automobiles (class 0) only.
        betaStick = 0.f;
        alphaStick = 0.f;
    } else {
        autoAlpha = false;
    }
    if (s.cameraDirection != 3) {
        alphaStick = 0.f;
        betaStick = 0.f;
    }
    // 0x52553F: steering up or down tilts the camera while the driver drives.
    const std::int16_t steerUpDown = GetSteeringUpDown(pad);
    if (camType == 0 && std::fabs(static_cast<float>(steerUpDown)) > 120.f && !vehicle.driverLeaving) {
        const float ud = static_cast<float>(steerUpDown);
        alphaStick = std::fabs(ud) * (s.fov * Bits(0x3C4CCCCD) * Bits(0x3D2F8AF9)) * ud * Bits(0x3BE56042) *
            Bits(0x3BE56042) * 0.5f + alphaStick;
    }
    if (alphaStick > 0.f) {
        alphaStick = alphaStick * 0.5f;
    }
    // 0x525615: the mouse turns the camera and holds it for 50 steps.
    bool mouseMoved = false;
    if (in.useMouse3rdPerson && pad.disablePlayerControls == 0) {
        const float mouseY = in.mouseY + in.mouseY;
        const float mouseX = in.mouseX * -2.f;
        const bool moved = mouseX != 0.f || mouseY != 0.f;
        // 0x525639: helicopters and planes read the mouse flying option instead.
        const bool mouseDrives = vehicle.vehicleSubType == 4 || vehicle.vehicleSubType == 3
            ? in.enableMouseFlying : in.enableMouseSteering;
        if (moved && (pad.newState.vehicleMouseLook != 0 || !mouseDrives)) {
            alphaStick = mouseY * fovScale * in.mouseAccelHorizontal;
            betaStick = mouseX * fovScale * in.mouseAccelHorizontal;
            s.betaSpeed = 0.f;
            s.alphaSpeed = 0.f;
            alphaTarget = s.alpha;
            s.carMouseHold = Bits(0x3F800000) * 50.f;
            mouseMoved = true;
        } else if (s.carMouseHold > 0.f) {
            s.betaSpeed = 0.f;
            s.alphaSpeed = 0.f;
            alphaStick = 0.f;
            betaStick = 0.f;
            alphaTarget = s.alpha;
            const float left = s.carMouseHold - ts;
            s.carMouseHold = 0.f > left ? 0.f : left;
            mouseMoved = true;
        }
    }
    // 0x5257D2: the models without stick pitch level the camera to the zoom's pitch.
    if (autoAlpha) {
        if (in.cameraMode != 18) {
            s.carAutoAlphaDone = false;
        }
        if (in.cameraMode != 18 || !s.carAutoAlphaDone) {
            if (std::fabs(zoomAlpha + s.alpha) > Bits(0x3D4CCCCD)) {
                alphaStick = (-zoomAlpha - s.alpha) * Bits(0x3D4CCCCD);
            } else {
                s.carAutoAlphaDone = true;
            }
        } else {
            s.carAutoAlphaDone = true;
        }
    }
    alphaStick = alphaStick * c.stickScale;
    betaStick = betaStick * c.stickScale;

    // 0x525850: the yaw speed, damped by 0.85^step.
    const float damp = ToFloat(Pow(c.betaBlend, ts));
    const float speedLimit = c.betaSpeedLimit;
    float betaWanted = betaStick + betaRate;
    if (betaWanted > speedLimit) {
        betaWanted = speedLimit;
    } else if (betaWanted < -speedLimit) {
        betaWanted = -speedLimit;
    }
    const float keep = 1.f - damp;
    s.betaSpeed = keep * betaWanted + damp * s.betaSpeed;
    if (std::fabs(s.betaSpeed) < Bits(0x38D1B717)) {
        s.betaSpeed = 0.f;
    }
    s.beta = (mouseMoved ? betaStick : ts * s.betaSpeed) + s.beta;
    if (in.lookingAtVector) {
        s.beta = ToFloat(car_ai_detail::GetATanOfXYWide(s.front.x, s.front.y) + kPi); // 0x525923
    }
    // CCam::ClipBeta (0x509C50).
    if (s.beta < -kPi) {
        s.beta = s.beta + kTwoPi;
    } else if (s.beta > kPi) {
        s.beta = s.beta - kTwoPi;
    }

    // 0x52593E: on its wheels and below the target pitch, the camera rises towards it.
    // Camera types 0 and 1 only: cars (CAutomobile +0x960) and bikes (CBike +0x804).
    if (camType <= 1 && alphaTarget < s.alpha && !(nearDistance < baseDistance) &&
        (vehicle.vehicleType == 0 || vehicle.vehicleType == 9) && vehicle.numContactWheels > 1) {
        alphaStick = (alphaTarget - s.alpha) * Bits(0x3D99999A) + alphaStick;
    }
    s.alphaSpeed = keep * alphaStick + damp * s.alphaSpeed;
    const float alphaSpeedLimit = alphaStick > 0.f ? speedLimit * 0.5f : speedLimit;
    if (s.alphaSpeed > alphaSpeedLimit) {
        s.alphaSpeed = alphaSpeedLimit;
    } else if (s.alphaSpeed < -alphaSpeedLimit) {
        s.alphaSpeed = -alphaSpeedLimit;
    }
    if (std::fabs(s.alphaSpeed) < Bits(0x38D1B717)) {
        s.alphaSpeed = 0.f;
    }
    if (mouseMoved) {
        alphaTarget = alphaStick + alphaTarget;
        s.alpha = alphaStick + s.alpha;
    } else {
        alphaTarget = ts * s.alphaSpeed + alphaTarget;
        s.alpha = alphaDelta + s.alpha;
    }
    if (s.alpha > alphaLimit) {
        s.alpha = alphaLimit;
        s.alphaSpeed = 0.f;
    } else if (s.alpha < -c.alphaMin) {
        s.alpha = -c.alphaMin;
        s.alphaSpeed = 0.f;
    }
    // 0x525AB5: changes below 0.0001 are dropped.
    if (std::fabs(s.carLastAlpha - s.alpha) < Bits(0x38D1B717)) {
        s.alpha = s.carLastAlpha;
    }
    s.carLastAlpha = s.alpha;
    if (std::fabs(s.carLastBeta - s.beta) < Bits(0x38D1B717)) {
        s.beta = s.carLastBeta;
    }
    s.carLastBeta = s.beta;

    // 0x525B0E: the view.
    const double cosAlpha = std::cos(static_cast<double>(s.alpha));
    s.front = {ToFloat(-(std::cos(static_cast<double>(s.beta)) * cosAlpha)),
               ToFloat(-(std::sin(static_cast<double>(s.beta)) * cosAlpha)),
               ToFloat(std::sin(static_cast<double>(s.alpha)))};
    s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                RoundCameraCoordinate(s.source.z, 4)};
    GetVectorsReadyForRW(s.front, s.up);
    s.camDirectlyBehind = false;
    s.camDirectlyInFront = false;
    s.source = {target.x - baseDistance * s.front.x, target.y - baseDistance * s.front.y,
                target.z - baseDistance * s.front.z};
    // The history follows the pitch target plus the zoom's offset.
    alphaTarget = alphaTarget + zoomAlpha;
    s.targetCoorsForFudgeInter = target;
    s.targetHistory2 = s.targetHistory[0];
    // 0x525C4F stores cos(alphaTarget) as a float first.
    const double cosTarget = ToFloat(std::cos(static_cast<double>(alphaTarget)));
    const float hx = ToFloat(-(std::cos(static_cast<double>(s.beta)) * cosTarget));
    const float hy = ToFloat(-(std::sin(static_cast<double>(s.beta)) * cosTarget));
    const double sinTarget = std::sin(static_cast<double>(alphaTarget));
    const float hz = ToFloat(sinTarget);
    // 0x525CA1: the far point multiplies the FSIN result still in the register, the near one
    // (0x525CE3) the float stored from it.
    s.targetHistory[0] = {target.x - hx * historyDistance, target.y - hy * historyDistance,
                          target.z - ToFloat(sinTarget * static_cast<double>(historyDistance))};
    s.targetHistory[1] = {target.x - hx * baseDistance, target.y - hy * baseDistance, target.z - hz * baseDistance};

    // CCamera::SetColVarsVehicle (0x50CCA0): rows 9 (types 0 and 4), 12, 15, 18, 21, 24 plus the
    // car zoom.
    static constexpr std::uint8_t kColVarsBase[7] = {9, 12, 15, 18, 9, 21, 24};
    const std::uint8_t row = static_cast<std::uint8_t>(kColVarsBase[camType] + s.carZoom);
    if (row != s.colVarsIndex) {
        s.colVarsIndex = row;
        s.curDistForCam = 1.f;
    }
    if (s.cameraDirection == 3) {
        // 0x525D64: CWorld::pIgnoreEntity is the car, TheCamera's extra entities are dropped,
        // CameraVehicleModeSpecialCases (0x50CDE0), CameraColDetAndReact, ImproveNearClip.
        out.collisionTested = true;
        if (world) {
            world->ClearExtraEntities();
            world->VehicleModeSpecialCases(vehicle.moveSpeed, vehicle.towedEntity);
        }
        CameraColDetAndReact(s.source, target, ts, world, out, &vehicle);
        ImproveNearClip(s.source, target, &vehicle, nullptr, out);
        s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                    RoundCameraCoordinate(s.source.z, 4)};
    }
    s.camDirectlyBehind = false;
    s.camDirectlyInFront = false;
    s.source = {RoundCameraCoordinate(s.source.x, 4), RoundCameraCoordinate(s.source.y, 4),
                RoundCameraCoordinate(s.source.z, 4)};
    GetVectorsReadyForRW(s.front, s.up);
    s.carLookAt = target; // 0x525E31
}

}

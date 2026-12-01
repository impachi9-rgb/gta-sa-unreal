#include "FollowCamera.h"

#include "CameraNearClip.h"
#include "FollowCameraMath.h"

#include <cmath>

// Ported from the gta_sa.exe 1.0 US disassembly. Every comparison keeps the x87 branch the
// original takes, including its result for NaN; see FollowCameraMath.h for the rounding.
namespace sa {
using namespace follow_camera;

float RoundCameraCoordinate(float value, int digits) {
    // 0x50A0A0: x * 10^(n+1) (+5 for x >= 0, else -5), * 0.1, modf, / 10^n.
    float scaled = ToFloat(std::pow(10.0, digits + 1) * static_cast<double>(value));
    scaled = !(value < 0.f) ? scaled + 5.f : scaled - 5.f;
    scaled = scaled * Bits(0x3DCCCCCD);
    const double whole = std::trunc(static_cast<double>(scaled));
    return ToFloat(whole / std::pow(10.0, digits));
}

void GetVectorsReadyForRW(Vector3& front, Vector3& up) {
    up = {0.f, 0.f, 1.f};
    Normalise(front);
    if (front.x == 0.f && front.y == 0.f) {
        front.x = Bits(0x38D1B717); // 0.0001
        front.y = Bits(0x38D1B717);
    }
    Vector3 right = Cross(front, up);
    Normalise(right);
    up = Cross(right, front);
}

bool FollowCamera::CameraColDetAndReact(Vector3& source, const Vector3& target, float timeStep,
                                        CameraCollisionWorld* world, FollowCameraOutputs& out,
                                        const FollowCarVehicle* vehicle) {
    auto& s = state_;
    const CamColVars& vars = kCamColVars[s.colVarsIndex];
    const Vector3 offset{source.x - target.x, source.y - target.y, source.z - target.z};
    float radius = std::sqrt(offset.z * offset.z + offset.y * offset.y + offset.x * offset.x) * vars.radiusScale
        * Bits(0x3E967A10); // 0.2939
    // 0x5201F5: with a vehicle to ignore (gCurCamColVars >= 10), the sphere stays below a
    // limit and its row's maximum.
    if (!(s.colVarsIndex < 10) && vehicle) {
        float limit;
        if (vehicle->vehicleSubType == 0) {
            // 0x520217: an automobile (+0x594 is 0): the target's height over the car's lowest
            // sphere bottom, at least 0.2.
            if (vehicle->modelId != s.colVehicleModel) {
                // 0x520231 runs over the model's spheres; the host gives their lowest bottom.
                s.colVehicleLowestZ = vehicle->lowestSphereZ;
                s.colVehicleModel = vehicle->modelId;
            }
            const Matrix& m = vehicle->matrix;
            limit = (target.z - m.position.z) * m.up.z + (target.y - m.position.y) * m.up.y
                + (target.x - m.position.x) * m.up.x;
            limit = limit - s.colVehicleLowestZ;
            if (!(Bits(0x3E4CCCCD) <= limit)) { // 0.2
                limit = Bits(0x3E4CCCCD);
            }
        } else {
            // 0x52034B: any other vehicle (a train, a bike, a boat, a helicopter...): half the
            // shortest side of its model's bounding box.
            const float hx = (vehicle->boxMax.x - vehicle->boxMin.x) * 0.5f;
            const float hy = (vehicle->boxMax.y - vehicle->boxMin.y) * 0.5f;
            const float hz = (vehicle->boxMax.z - vehicle->boxMin.z) * 0.5f;
            limit = hz;
            if (hx < hy) {
                if (hx < hz) {
                    limit = hx;
                }
            } else if (hy < hz) {
                limit = hy;
            }
        }
        if (!(limit > vars.radiusMax)) {
            if (limit < radius) {
                radius = limit;
            }
        } else if (vars.radiusMax < radius) {
            radius = vars.radiusMax;
        }
    }
    if (radius > vars.radiusMax) {
        radius = vars.radiusMax;
    }
    if (radius < Bits(0x3F266666)) { // 0.65
        radius = Bits(0x3F266666);
    }
    float minDistance = vars.minDistance;
    if (!(s.colVarsIndex > 9)) {
        const float near = s.colVarsIndex > 3 ? Bits(0x3E99999A) : Bits(0x3E3851EC); // 0.3 / 0.18
        const Vector3 d{source.x - target.x, source.y - target.y, source.z - target.z};
        minDistance = near / std::sqrt(d.z * d.z + d.y * d.y + d.x * d.x);
    }
    // 0x52046E: behind a bike or a BMX (+0x590 is 9) the cast may come in to 0.05, and the
    // near clip follows below half the distance.
    const bool bike = !(s.colVarsIndex < 10) && vehicle && vehicle->vehicleType == 9;
    if (bike) {
        minDistance = Bits(0x3D4CCCCD); // 0x8CCE0C: 0.05
    }
    s.lastCollisionRadius = radius;
    float distance = 1.f;
    bool hit = false;
    // ConeCastCollisionResolve (0x51A5D0): nothing to test when source and target coincide.
    if (!(source.x == target.x && source.y == target.y && source.z == target.z)) {
        const ColSphere lookAt{target, radius, ColSurface{0, 0, 0xFF, 0}};
        const ColSphere camera{source, radius, ColSurface{0, 0, 0xFF, 0}};
        float coneDistance = 0.f;
        if (world && world->CameraConeCastVsWorldCollision(lookAt, camera, coneDistance, minDistance)) {
            hit = true;
            distance = coneDistance;
            if (distance <= vars.nearClipBelow) {
                out.nearClipSet = true;
                out.nearClip = vars.nearClip;
            }
        }
    } else {
        // The original leaves its local distance unset here; it reads as stack garbage.
        distance = 1.f;
    }
    if (distance < s.curDistForCam) {
        s.curDistForCam = distance;
    } else {
        if (!s.colLastSourceSet) {
            s.colLastSourceSet = true;
            s.colLastSource = {};
        }
        const Vector3 moved{source.x - s.colLastSource.x, source.y - s.colLastSource.y,
                            source.z - s.colLastSource.z};
        const float limit = Bits(0x3C23D70A) * Bits(0x3C23D70A); // 0.01 * 0.01
        if (limit < moved.z * moved.z + moved.y * moved.y + moved.x * moved.x) {
            float recover = timeStep * vars.recoverRate * (distance - s.curDistForCam);
            if (recover > Bits(0x3D4CCCCD)) { // 0.05
                recover = Bits(0x3D4CCCCD);
            }
            s.curDistForCam = recover + s.curDistForCam;
        }
        s.colLastSource = source;
    }
    if (s.curDistForCam > 1.f) {
        s.curDistForCam = 1.f;
    }
    source = {offset.x * s.curDistForCam + target.x, offset.y * s.curDistForCam + target.y,
              offset.z * s.curDistForCam + target.z};
    if (bike && s.curDistForCam < 0.5f) {
        out.nearClipSet = true;
        out.nearClip = Bits(0x3D4CCCCD); // 0x8CCDFC: 0.05
    }
    return hit;
}

void FollowCamera::ImproveNearClip(const Vector3& source, const Vector3& target, const FollowCarVehicle* vehicle,
                                   const FollowCameraPed* ped, FollowCameraOutputs& out) {
    out.improveNearClip = true;
    if (!nearClipEnvironment) {
        return;
    }
    const auto& s = state_;
    ImproveNearClipInputs in;
    // CCamera::Process sets 0.3 (0x52B899) before the cameras; CameraColDetAndReact may have
    // set its own since.
    in.nearClip = out.nearClipSet ? out.nearClip : Bits(0x3E99999A);
    in.source = source;
    in.target = target;
    in.front = s.front;
    in.fov = s.fov;
    in.curDistForCam = s.curDistForCam;
    in.lastCollisionRadius = s.lastCollisionRadius;
    in.pedZoom = s.pedZoom;
    in.hasVehicle = vehicle != nullptr;
    in.vehicleSubType = vehicle ? vehicle->vehicleSubType : 0;
    in.ped = vehicle ? nullptr : ped;
    const ImproveNearClipResult result = sa::ImproveNearClip(in, *nearClipEnvironment);
    out.nearClipSet = true;
    out.nearClip = result.nearClip;
    out.nearClipPedHitModelMissing = out.nearClipPedHitModelMissing || result.pedHitModelMissing;
}

Vector3 FollowCamera::ProcessTarget(const PadInput& pad, const FollowCameraPed& ped, const FollowCameraInputs& in,
                                    FollowCameraTaskHooks* hooks, bool aimMode, bool fighting,
                                    FollowCameraOutputs& out) {
    auto& s = state_;
    out.justSwitched = in.justSwitched;

    // CCam::Process 0x52706A: the collision check frame counter (every check runs regardless).
    s.frameNumWereAt = s.frameNumWereAt + 1;
    if (static_cast<std::int32_t>(s.frameNumWereAt) > static_cast<std::int32_t>(s.doCollisionCheckEveryNumOfFrames)) {
        s.frameNumWereAt = 1;
    }
    s.collisionChecksOn = s.frameNumWereAt == s.doCollisionChecksOnFrameNum;

    // CCam::Process 0x527332: the player's position, the climb task's camera target.
    Vector3 position = ped.position;
    if (ped.climbing && hooks) {
        hooks->ClimbCameraTargetPos(position);
    }
    const Vector3 d{s.previousTarget.x - position.x, s.previousTarget.y - position.y,
                    s.previousTarget.z - position.z};
    // CCam::Using3rdPersonMouseCam (0x50A850): the mouse camera only in MODE_FOLLOWPED.
    const bool mouseCam = in.useMouse3rdPerson && !aimMode;
    Vector3 target = position;
    Vector3 speed{};
    // 0x5273EB: not below a step of 0.2; targetFilterAnyRate (a deviation) only not at a zero step.
    const bool stepLargeEnough = in.targetFilterAnyRate ? in.timeStep > 0.f : !(in.timeStep < Bits(0x3E4CCCCD));
    if (!(d.z * d.z + d.y * d.y + d.x * d.x > 9.f) && stepLargeEnough && !mouseCam
        && !s.camDirectlyBehind && !s.camDirectlyInFront) {
        if (fighting && aimMode) {
            // 0x52744B: a fighting player in MODE_AIMWEAPON: (1 - 0.9^step) of the way to the
            // ped, no speed.
            const float keep = ToFloat(Pow(Bits(0x3F666666), in.timeStep));
            const float towards = 1.f - keep;
            target = {towards * position.x + keep * s.previousTarget.x, towards * position.y + keep * s.previousTarget.y,
                      towards * position.z + keep * s.previousTarget.z};
        } else {
            // 0x5274B3: pad control smooths the horizontal position.
            const float a = ToFloat(1.0 - Pow(Bits(0x3F19999A), in.timeStep));  // 1 - 0.6^step
            const float b = ToFloat(1.0 - Pow(Bits(0x3F4CCCCD), in.timeStep));  // 1 - 0.8^step
            const Vector3 predicted{s.previousTargetSpeed.x * in.timeStep + s.previousTarget.x,
                                    s.previousTargetSpeed.y * in.timeStep + s.previousTarget.y,
                                    s.previousTargetSpeed.z * in.timeStep + s.previousTarget.z};
            const float keep = 1.f - a;
            const Vector3 smoothed{a * position.x + keep * predicted.x, a * position.y + keep * predicted.y,
                                   a * position.z + keep * predicted.z};
            const Vector3 moved{smoothed.x - s.previousTarget.x, smoothed.y - s.previousTarget.y,
                                position.z - s.previousTarget.z};
            const float keepSpeed = 1.f - b;
            // max(1, step); targetFilterAnyRate (a deviation) divides by the step itself.
            const float reciprocal = 1.f / (in.targetFilterAnyRate || !(1.f > in.timeStep) ? in.timeStep : 1.f);
            speed = {reciprocal * (b * moved.x) + keepSpeed * s.previousTargetSpeed.x,
                     reciprocal * (b * moved.y) + keepSpeed * s.previousTargetSpeed.y, 0.f};
            target = {smoothed.x, smoothed.y, position.z};
        }
    }
    s.previousTarget = target;
    s.previousTargetSpeed = speed;

    // 0x527793: the look direction of the active camera.
    s.directionWasLooking = s.cameraDirection;
    s.cameraDirection = 3;
    const bool notInTransition = !in.transitionState;
    if (aimMode) {
        // 0x52790E: MODE_AIMWEAPON always looks forward.
        if (s.directionWasLooking != 3) {
            s.curDistForCam = 1.f;
        }
        s.cameraDirection = 3;
    } else if (pad.disablePlayerControls == 0 && pad.newState.shockButtonR != 0) {
        // CPad::GetLookBehindForPed (0x53FEC0).
        if (s.directionWasLooking != 0 && notInTransition) {
            out.justSwitched = true;
        }
        s.cameraDirection = 0;
    } else {
        if (s.directionWasLooking != 3) {
            s.curDistForCam = 1.f;
        }
        s.cameraDirection = 3;
    }
    if (out.justSwitched) {
        s.curDistForCam = 1.f;
    }
    return target;
}

void FollowCamera::FinishFrame(FollowCameraOutputs& out) {
    auto& s = state_;
    out.lookBehind = s.cameraDirection == 0;
    s.directionWasLooking = s.cameraDirection;
    out.source = s.source;
    out.front = s.front;
    out.up = s.up;
    out.fov = s.fov;
    // CCamera::CalculateDerivedValues (0x515186): m_fOrientation from the camera matrix forward.
    out.orientation = ToFloat(Atan2(s.front.x, s.front.y));
}

void FollowCamera::ApplyLookBehindPed(const FollowCameraPed& ped, float timeStep, CameraCollisionWorld* world,
                                      FollowCameraOutputs& out) {
    auto& s = state_;
    s.lookingBehind = s.lookingLeft = s.lookingRight = false;
    if (s.cameraDirection != 0) {
        return;
    }
    LookBehindPed(ped, timeStep, world, out);
    out.source = s.source;
    out.front = s.front;
    out.up = s.up;
    out.orientation = ToFloat(Atan2(s.front.x, s.front.y));
}

FollowCameraOutputs FollowCamera::ProcessFrame(const PadInput& pad, const FollowCameraPed& ped,
                                               const FollowCameraInputs& in, CameraCollisionWorld* world,
                                               FollowCameraTaskHooks* hooks) {
    FollowCameraOutputs out;
    const Vector3 target = ProcessTarget(pad, ped, in, hooks, false, false, out);
    ProcessFollowPed(pad, ped, target, in, world, hooks, false, out);
    FinishFrame(out);
    return out;
}

FollowCameraOutputs FollowCamera::ProcessAimFrame(const PadInput& pad, const FollowCameraPed& ped,
                                                  const AimWeaponPed& aim, const FollowCameraInputs& in,
                                                  CameraCollisionWorld* world, FollowCameraTaskHooks* hooks) {
    FollowCameraOutputs out;
    const Vector3 target = ProcessTarget(pad, ped, in, hooks, true, aim.fighting, out);
    ProcessAimWeapon(pad, ped, aim, target, in, world, out);
    FinishFrame(out);
    return out;
}

}

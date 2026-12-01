#include "FollowCamera.h"

#include "CameraZoom.h"
#include "CarAIInternal.h"
#include "FollowCameraMath.h"

#include <cmath>

// The car's first-person view (CCam::Process_1stPerson, 0x517EA0) and the looks behind and to
// the sides (CCam::LookBehind 0x520690, CCam::LookRight 0x520E40), ported from the gta_sa.exe
// 1.0 US disassembly (gta-reversed has them unreversed). Floats follow the x87 at PC=24 as in
// FollowCameraMath.h. docs/notes/follow-camera.ru.md.
namespace sa {
using namespace follow_camera;

namespace {

// CGeneral::GetATanOfXY (0x53CC70) as the x87 leaves it: its octants, quotients and float
// constants (CarAI.cpp). std::atan2 differed from it in the last bit (camera_near_clip oracle).
double ATanOfXY(float x, float y) { return car_ai_detail::GetATanOfXYWide(x, y); }

constexpr std::int32_t kVehicleTypeBoat = 5;   // CVehicle +0x590
constexpr std::int32_t kModeCamOnAString = 18;  // CCam::m_nMode (+0xC)
constexpr float kFirstPersonNearClip = Bits(0x3D4CCCCD); // 0.05 (0x8CCE50 and the literal)

// The ped look-behind tables by m_nPedZoom - 1: source height (0x8CCE40), look-at height
// (0x8CCE34), swimming: scale of the source about the look-at (0x8CCE28) and height (0x8CCE1C).
constexpr float kLookBehindSourceZ[3] = {Bits(0x3F19999A), 0.f, 0.f};
constexpr float kLookBehindTargetZ[3] = {Bits(0x3F19999A), Bits(0x3F19999A), Bits(0x3F19999A)};
constexpr float kLookBehindSwimScale[3] = {Bits(0xBF800000), Bits(0xBF800000), Bits(0xBF800000)};
constexpr float kLookBehindSwimZ[3] = {0.f, Bits(0x3F800000), Bits(0x3F800000)};

}

void FollowCamera::HandleCameraMotionForDucking(const FollowCameraPed& ped, float timeStep, Vector3& source,
                                                Vector3& target) {
    auto& s = state_;
    float duckTarget = 0.f;
    if (ped.duckLowersCamera) {
        const Vector3& v = ped.moveSpeed;
        // 0x50CFE1: 0x8630EC, then 0x8CCB94 - 1 standing, 0x8CCB98 - 0.5 moving.
        duckTarget = v.x * v.x + v.y * v.y + v.z * v.z <= Bits(0x358637BE) ? Bits(0x3E99999A) - 1.f
                                                                          : Bits(0x3E99999A) - 0.5f;
    }
    s.duckCamMotionFactor = timeStep * Bits(0x3DCCCCCD) * (duckTarget - s.duckCamMotionFactor) + s.duckCamMotionFactor;
    source.z = s.duckCamMotionFactor + source.z;
    target.z = s.duckCamMotionFactor + target.z;
}

void FollowCamera::ProcessFirstPersonVehicle(const FollowCarVehicle& vehicle, const FollowCarInputs& in,
                                             FollowCameraOutputs& out) {
    auto& s = state_;
    const Matrix& m = vehicle.matrix;
    s.fov = 70.f;
    if (s.resetStatics) {
        // CCam::Process passes the target's heading: GetATanOfXY of the forward's x and y.
        const float orientation = ToFloat(ATanOfXY(m.forward.x, m.forward.y));
        s.beta = orientation;
        s.alpha = 0.f;
        s.initialPlayerOrientation = orientation;
        s.firstPersonUpsideDownLift = 0.f;
        s.firstPersonWheelCamTime = 0.f;
    }
    // 0x517F3C: in the first 3000 ms of CTimer time (0x8CCD14 starts at -1) the original tries
    // CCam::Process_WheelCam first; that camera is not ported.
    const float now = static_cast<float>(in.timeInMilliseconds);
    if (now - Bits(0xBF800000) < Bits(0x453B8000)) {
        out.wheelCamSkipped = true;
    }
    // 0x518090: the seat dummy, raised and moved forward a little, in the vehicle's axes.
    const Vector3 offset{0.f, vehicle.firstPersonDummy.y + Bits(0x3DA3D70A), vehicle.firstPersonDummy.z + Bits(0x3F1EB852)};
    s.fov = 60.f;
    s.source = Multiply3x3(m, offset);
    s.source = {s.source.x + m.position.x, m.position.y + s.source.y, m.position.z + s.source.z};
    if (vehicle.vehicleType == kVehicleTypeBoat) {
        s.source.z = s.source.z + 0.5f;
    }
    // 0x5182E8: CVehicle::IsUpsideDown (up.z <= -0.9) lifts the view up to 0.5 by 0.03 a frame.
    if (!(m.up.z <= Bits(0xBF666666))) {
        if (0.f <= s.firstPersonUpsideDownLift) {
            s.firstPersonUpsideDownLift = 0.f;
        } else {
            s.firstPersonUpsideDownLift = s.firstPersonUpsideDownLift - Bits(0x3CF5C28F);
        }
    } else if (0.5f <= s.firstPersonUpsideDownLift) {
        s.firstPersonUpsideDownLift = 0.5f;
    } else {
        s.firstPersonUpsideDownLift = s.firstPersonUpsideDownLift + Bits(0x3CF5C28F);
    }
    s.source.z = s.firstPersonUpsideDownLift + s.source.z;
    s.front = m.forward;
    Normalise(s.front);
    s.up = m.up;
    Normalise(s.up);
    Vector3 right = Cross(s.front, s.up);
    Normalise(right);
    s.up = Cross(right, s.front);
    Normalise(s.up);
    // Under water the original sets a motion blur (CCamera::SetMotionBlur, not ported).
    s.resetStatics = false;
}

FollowCameraOutputs FollowCamera::ProcessCarFirstPersonFrame(const PadInput& pad, const FollowCarVehicle& vehicle,
                                                             const FollowCarInputs& in, CameraCollisionWorld* world) {
    FollowCameraOutputs out;
    out.justSwitched = in.justSwitched;
    ProcessCarDirection(pad, vehicle, out);
    // MODE_1STPERSON: CCam::Process_1stPerson.
    ProcessFirstPersonVehicle(vehicle, in, out);
    FinishCarFrame(vehicle, true, 16, in.timeStep, world, out); // MODE_1STPERSON
    return out;
}

void FollowCamera::LookBehindVehicle(const FollowCarVehicle& vehicle, bool firstPerson, float timeStep,
                                     CameraCollisionWorld* world, FollowCameraOutputs& out, std::int32_t mode) {
    auto& s = state_;
    const Matrix& m = vehicle.matrix;
    // 0x52073E: the front first points from the source at the vehicle.
    s.front = {m.position.x - s.source.x, m.position.y - s.source.y, m.position.z - s.source.z};
    if (!firstPerson) {
        // 0x52078E: the camera moves ahead of the car and looks back at Process_FollowCar_SA's
        // target from its distance in MODE_CAM_ON_A_STRING, from 15.5 (0x5207C1) in the other
        // car modes (a train's MODE_BEHINDCAR).
        const Vector3 lookAt = s.carLookAt;
        s.lookingBehind = true;
        const float distance = mode == kModeCamOnAString ? s.caMaxDistance : Bits(0x41780000);
        s.source = m.forward;
        s.source.z = s.source.z + Bits(0x3E4CCCCD); // 0.2
        const float dz = distance * s.source.z;
        s.source = {lookAt.x + distance * s.source.x, lookAt.y + distance * s.source.y, dz + lookAt.z};
        // 0x520877: the car ignored, the extra entities dropped, CameraVehicleModeSpecialCases,
        // CameraColDetAndReact; ImproveNearClip once the front is set (0x52090E).
        out.collisionTested = true;
        if (world) {
            world->ClearExtraEntities();
            world->VehicleModeSpecialCases(vehicle.moveSpeed, vehicle.towedEntity);
        }
        CameraColDetAndReact(s.source, lookAt, timeStep, world, out, &vehicle);
        s.front = {m.position.x - s.source.x, m.position.y - s.source.y, m.position.z - s.source.z};
        GetVectorsReadyForRW(s.front, s.up);
        ImproveNearClip(s.source, lookAt, &vehicle, nullptr, out);
    } else {
        // 0x520929: the first-person view turns round inside the car.
        s.lookingBehind = true;
        out.nearClipSet = true;
        out.nearClip = kFirstPersonNearClip;
        s.front = m.forward;
        Normalise(s.front);
        if (vehicle.vehicleType == kVehicleTypeBoat) {
            s.source.z = s.source.z - 0.5f;
        }
        if (vehicle.appearance == vehicle_appearance::Heli) {
            // 0x520A30: a helicopter looks down.
            s.front = {m.up.x * -1.f, m.up.y * -1.f, m.up.z * -1.f};
            s.up = m.forward;
            const Vector3 move{s.front.x * 0.25f, s.front.y * 0.25f, s.front.z * 0.25f};
            s.source = {move.x + s.source.x, move.y + s.source.y, move.z + s.source.z};
        } else {
            const Vector3 move{s.front.x * 0.25f, s.front.y * 0.25f, s.front.z * 0.25f};
            s.source = {move.x + s.source.x, move.y + s.source.y, move.z + s.source.z};
            s.front = {-s.front.x, -s.front.y, -s.front.z};
        }
    }
    GetVectorsReadyForRW(s.front, s.up);
}

void FollowCamera::LookRightVehicle(const FollowCarVehicle& vehicle, bool firstPerson, bool right, float timeStep,
                                    CameraCollisionWorld* world, FollowCameraOutputs& out, std::int32_t mode) {
    auto& s = state_;
    const Matrix& m = vehicle.matrix;
    float side = 1.f;
    if (!right) {
        s.lookingLeft = true;
        side = -1.f;
    } else {
        s.lookingRight = true;
    }
    if (firstPerson) {
        // 0x5211F1: the first-person view turns to the side window.
        out.nearClipSet = true;
        out.nearClip = kFirstPersonNearClip;
        if (vehicle.vehicleType == kVehicleTypeBoat) {
            // A boat with a driver takes the driver's head (not ported: the view stays put).
            if (!vehicle.hasDriver) {
                s.source.z = s.source.z - 0.5f;
            } else {
                out.boatDriverHeadSkipped = true;
            }
        }
        const Vector3 move{m.right.x * Bits(0x3EB33333), m.right.y * Bits(0x3EB33333), m.right.z * Bits(0x3EB33333)};
        s.source = {s.source.x - move.x, s.source.y - move.y, s.source.z - move.z};
        s.up = m.up;
        Normalise(s.up);
        s.front = m.forward;
        Normalise(s.front);
        s.front = right ? Cross(s.front, s.up) : Cross(s.up, s.front);
        Normalise(s.front);
        return;
    }
    // 0x520EED: the camera swings round to the side at the car camera's distance in
    // MODE_CAM_ON_A_STRING, at 9 (0x520F17) in the other car modes (a train's MODE_BEHINDCAR).
    // Mode 22's distance (0x520F21) is not ported: no caller passes that mode.
    const Vector3 position = m.position;
    const float distance = mode == kModeCamOnAString ? s.caMaxDistance : Bits(0x41100000);
    Vector3 forward = m.forward;
    Normalise(forward);
    // The sum rounds at PC=24; fcos and fsin do not, the products and sums do.
    const float angle = ToFloat(ATanOfXY(forward.x, forward.y) + static_cast<double>(side * kHalfPi));
    s.source.x = ToFloat(std::cos(static_cast<double>(angle)) * static_cast<double>(distance)) + position.x;
    s.source.y = ToFloat(std::sin(static_cast<double>(angle)) * static_cast<double>(distance)) + position.y;
    const float oldZ = s.source.z;
    // 0x521007: the car ignored, the extra entities dropped, CameraVehicleModeSpecialCases;
    // LookRight does not call ImproveNearClip.
    out.collisionTested = true;
    if (world) {
        world->ClearExtraEntities();
        world->VehicleModeSpecialCases(vehicle.moveSpeed, vehicle.towedEntity);
    }
    CameraColDetAndReact(s.source, position, timeStep, world, out, &vehicle);
    // 0x521059: the side of the car's box under the camera, its top, and the target's height
    // decide how high the camera stays.
    float z = right ? m.right.z * vehicle.boxMin.x : vehicle.boxMax.x * m.right.z;
    z = z + position.z;
    z = vehicle.boxMax.z * m.up.z + z;
    const float fudgeZ = s.targetCoorsForFudgeInter.z;
    const float top = z < fudgeZ ? fudgeZ : z;
    float height;
    if (!(oldZ < Bits(0x3DCCCCCD) + top)) {
        height = top + Bits(0x3DCCCCCD);
    } else {
        height = oldZ;
    }
    if (!(height > s.source.z)) {
        height = s.source.z;
    }
    s.source.z = height;
    s.front = {position.x - s.source.x, position.y - s.source.y, position.z - s.source.z};
    s.front.z = s.front.z + Bits(0x3F8CCCCD); // 1.1
    GetVectorsReadyForRW(s.front, s.up);
}

void FollowCamera::LookBehindPed(const FollowCameraPed& ped, float timeStep, CameraCollisionWorld* world,
                                 FollowCameraOutputs& out) {
    auto& s = state_;
    s.lookingBehind = true;
    Vector3 lookAt = ped.position;
    // 0x520B78: behind the ped's back along the camera's heading, tilted by the ground.
    s.source = {ToFloat(-std::cos(static_cast<double>(s.beta))), ToFloat(-std::sin(static_cast<double>(s.beta))), 0.f};
    const Vector3& n = ped.groundNormal;
    const float dot = n.z * s.source.z + n.y * s.source.y + n.x * s.source.x;
    s.source.z = (s.source.z - dot) + Bits(0x3E99999A); // 0.3
    Normalise(s.source);
    float distance = 2.f + s.pedZoomSmoothed;
    if (!(Bits(0x3F19999A) <= distance)) { // 0.6
        distance = Bits(0x3F19999A);
    }
    s.source = {distance * s.source.x + lookAt.x, distance * s.source.y + lookAt.y, distance * s.source.z + lookAt.z};
    const std::uint32_t zoom = s.pedZoom >= 1 && s.pedZoom <= 3 ? s.pedZoom - 1 : 1;
    if (ped.swimming) {
        // 0x520C92: swimming, the source mirrors through the ped and rises.
        const float scale = kLookBehindSwimScale[zoom];
        const Vector3 d{lookAt.x - s.source.x, lookAt.y - s.source.y, lookAt.z - s.source.z};
        s.source = {d.x * scale + lookAt.x, d.y * scale + lookAt.y, d.z * scale + lookAt.z};
        s.source.z = kLookBehindSwimZ[zoom] + s.source.z;
    }
    s.source.z = kLookBehindSourceZ[zoom] + s.source.z;
    lookAt.z = lookAt.z + kLookBehindTargetZ[zoom];
    HandleCameraMotionForDucking(ped, timeStep, s.source, lookAt);
    // 0x520D89: bCamCollideWith* set, CameraColDetAndReact (the object the ped holds is the
    // collision world's extra entity), ImproveNearClip once the front is set (0x520DF3).
    out.collisionTested = true;
    if (world) {
        world->PedModeSpecialCases();
    }
    CameraColDetAndReact(s.source, lookAt, timeStep, world, out);
    s.front = {lookAt.x - s.source.x, lookAt.y - s.source.y, lookAt.z - s.source.z};
    GetVectorsReadyForRW(s.front, s.up);
    ImproveNearClip(s.source, lookAt, nullptr, &ped, out);
    if (s.pedZoom == 1) {
        // 0x520DF8: the closest zoom pulls the near plane in to 0.05 when it is farther.
        out.nearClipSet = true;
        out.nearClip = kFirstPersonNearClip;
    }
    GetVectorsReadyForRW(s.front, s.up);
}

}

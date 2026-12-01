#pragma once

#include "ColModel.h"
#include "SaCoreExport.h"

#include <cstdint>

// The near clip plane of the PC follow cameras, ported from the gta_sa.exe 1.0 US
// disassembly: CCamera::ImproveNearClip (0x516B20) and CCamera::CalculateGroundHeight
// (0x514B80) it reads. Names follow gta-reversed; addresses and what is not ported are in
// docs/notes/camera-near-clip.ru.md. Vectors are in GTA axes.
namespace sa {

class CollisionWorld;
struct FollowCameraPed;

// CCamera::CalculateGroundHeight's statics: the camera position of the last vertical line
// (0xB70034, guard 0xB70040) and its three results.
struct CameraGroundHeightState {
    bool positionSet{};                   // bit 0 of 0xB70040
    Vector3 position{};                   // 0xB70034
    float ground{};                       // 0xB70028: type 0
    float roof{};                         // 0xB7002C: type 2, the hit model's top
    float hit{};                          // 0xB70030: type 1, the line's hit height
};

// CCamera::CalculateGroundHeight (0x514B80). cameraPosition is TheCamera's matrix position
// (the view of the last frame). When it moved more than 20 m on an axis from the last line,
// CWorld::ProcessVerticalLine from z = 1000 down to -1000 over buildings and dummies runs
// again. type 0 is the ground (the hit height under a model wider or longer than 120 m, else
// the model's bottom, never below 0), 1 the hit height, 2 the hit model's top.
SA_CORE_API float CalculateGroundHeight(CameraGroundHeightState& state, CollisionWorld& world,
                                        const Vector3& cameraPosition, std::int32_t type);

// What ImproveNearClip reads beyond the camera.
class SA_CORE_API NearClipEnvironment {
public:
    virtual ~NearClipEnvironment() = default;
    // CCamera::CalculateGroundHeight(0) for this frame (see above).
    virtual float GroundHeight() = 0;
    // CWaterLevel::GetWaterLevel(x, y, z, &level, false, nullptr): false without water.
    virtual bool WaterLevel(const Vector3& at, float& level) {
        (void)at, (void)level;
        return false;
    }
    // CPedModelInfo::AnimatePedColModelSkinnedWorld (0x4C7170) of the target ped: its hit
    // model's spheres in world space; the original reads the first twelve. False when the host
    // has none (ImproveNearClip then leaves the plane and says so).
    virtual bool PedHitModel(ColModel& model) {
        (void)model;
        return false;
    }
};

struct ImproveNearClipInputs {
    float nearClip{0.3f};                 // RwCameraGetNearClipPlane(Scene.camera) before the call
    Vector3 source{}, target{};           // the third and fourth arguments
    Vector3 front{0.f, 1.f, 0.f};         // the active CCam's m_vecFront
    float fov{70.f};                      // its m_fFOV
    float curDistForCam{1.f};             // gCurDistForCam 0x8CCB84
    float lastCollisionRadius{};          // gLastRadiusUsedInCollisionPreventionOfCamera 0xB6EC6C
    std::uint32_t pedZoom{2};             // TheCamera.m_nPedZoom (0xB6F0F0)
    // The first argument: the camera's vehicle (CVehicle +0x594 below), or none.
    bool hasVehicle{};
    std::int32_t vehicleSubType{};
    // The second argument (only without a vehicle): the target ped, or none.
    const FollowCameraPed* ped{};
};

struct ImproveNearClipResult {
    float nearClip{};                     // the plane after the call
    bool set{};                           // RwCameraSetNearClipPlane ran
    bool pedHitModelMissing{};            // a standing ped without PedHitModel: nothing set
};

// CCamera::ImproveNearClip (0x516B20). The final CCollision::CheckPeds call (0x4154A0, a
// packed function that marks peds in front of the camera) is not ported: the collision world
// holds no peds.
SA_CORE_API ImproveNearClipResult ImproveNearClip(const ImproveNearClipInputs& in, NearClipEnvironment& env);

}

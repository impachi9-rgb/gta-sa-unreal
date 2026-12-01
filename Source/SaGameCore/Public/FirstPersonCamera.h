#pragma once

#include "CameraTransition.h"
#include "FollowCamera.h"
#include "PlayerControl.h"
#include "SaCoreExport.h"

#include <cstdint>

// The first-person weapon cameras of gta_sa.exe 1.0 US, ported from the disassembly (gta-reversed
// is the map of names; it leaves Process_M16_1stPerson to the exe): CCam::Process_M16_1stPerson
// (0x5105C0) for MODE_SNIPER (7), MODE_M16_1STPERSON (34), MODE_HELICANNON_1STPERSON (45) and
// MODE_CAMERA (46), with its zoom; CCam::Process_Rocket (0x511B50) for MODE_ROCKETLAUNCHER (8)
// and MODE_ROCKETLAUNCHER_HS (51); WellBufferMe (0x509AE0); and the part of
// CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x6859A0) that picks the mode.
// docs/notes/sniper-camera.ru.md lists what is ported.
namespace sa {

// The modes are sa::cam_mode (CameraTransition.h).

// True for the modes Process_M16_1stPerson and Process_Rocket run (CCamera::Using1stPersonWeaponMode
// 0x50BFF0 is true for 7, 8, 34, 46 and 51).
SA_CORE_API bool IsFirstPersonWeaponMode(std::int16_t mode);

// What the cameras read of the player ped (TheCamera.m_pTargetEntity).
struct FirstPersonPed {
    bool isPlayer{true};
    bool attached{};                // m_pAttachedTo (+0xFC): the attached branch is not ported
    bool hasTargetedObject{};       // CPlayerPed +0x71C
    float currentRotation{};        // m_fCurrentRotation (+0x558)
    Vector3 head{};                 // GetBonePosition(BONE_HEAD = 5, true)
    Vector3 forward{0, 1, 0}, right{1, 0, 0};
    bool ducking{};                 // bIsDucking (+0x46C bit 26)
};

struct FirstPersonInputs {
    std::int16_t mode{cam_mode::Sniper};   // Cams[ActiveCam].m_nMode
    float timeStep{1.0f};
    std::uint32_t timeInMilliseconds{};
    bool useMouse3rdPerson{true};           // CCamera::m_bUseMouse3rdPerson (0xB6EC2E)
    float mouseX{}, mouseY{}, mouseWheel{}; // CPad::NewMouseControllerState X, Y, Z
    // ControlsManager.GetMouseButtonAssociatedWithAction(PED_SNIPER_ZOOM_IN = 8 / OUT = 9):
    // 4 wheel up, 5 wheel down, 0 none.
    std::int32_t zoomInMouseButton{4}, zoomOutMouseButton{5};
    bool sniperZoomIn{}, sniperZoomOut{};   // CPad::SniperZoomIn / Out (0x540B30 / 0x540B80)
    std::int16_t lookAroundLeftRight{}, lookAroundUpDown{}; // CPad::LookAroundLeftRight / UpDown
    bool padDisabled{};                     // CPad +0x10E (DisablePlayerControls) or +0x117
    float mouseAccelHorizontal{0.0025f};    // 0xB6EC1C
    float mouseAccelVertical{0.0015f};      // 0xB6EC18
};

// The statics and CCam fields the two cameras keep beside FollowCameraState.
struct FirstPersonState {
    float targetFov{70.0f};                 // 0xB6FFE8
    bool lineBlocked{};                     // 0xB6FFF4: last frame's line test failed
    float initialPlayerOrientation{};       // CCam +0xA8
    float fovSpeed{};                       // CCam +0xB8
};

class SA_CORE_API FirstPersonWorld {
public:
    virtual ~FirstPersonWorld() = default;
    // CWorld::GetIsLineOfSightClear(from, to, buildings, vehicles, no peds, objects, no dummies,
    // see-through, camera-ignored objects ignored).
    virtual bool LineOfSightClear(const Vector3& from, const Vector3& to) = 0;
};

struct FirstPersonOutputs {
    Vector3 source{}, front{}, up{};
    float fov{70.0f};
    bool nearClipSet{};
    float nearClip{};                       // RwCameraSetNearClipPlane(Scene.camera, nearClip)
    float heading{};                        // the target ped's m_fCurrentRotation and m_fAimingRotation
    bool notPorted{};                       // the attached ped's branch or the heat-seeker lock-on
};

// CCam::Process_M16_1stPerson (0x5105C0) on Cams[0] (state: alpha, beta, FOV, the speeds,
// resetStatics, collisionChecksOn, source, front, up).
SA_CORE_API FirstPersonOutputs ProcessM16FirstPerson(FollowCameraState& cam, FirstPersonState& fp,
                                                     const FirstPersonPed& ped, const FirstPersonInputs& in,
                                                     FirstPersonWorld& world);
// CCam::Process_Rocket (0x511B50). The heat-seeker's target pick (heatSeeking) is not ported.
SA_CORE_API FirstPersonOutputs ProcessRocket(FollowCameraState& cam, FirstPersonState& fp, const FirstPersonPed& ped,
                                             const FirstPersonInputs& in, bool heatSeeking);

// WellBufferMe (0x509AE0).
SA_CORE_API void WellBufferMe(float target, float& current, float& speed, float maxSpeed, float acceleration,
                              bool isAngle, float timeStep);

// The first-person entry of ProcessPlayerWeapon (0x685AE0): for a weapon with
// WEAPONFLAGS_FIRSTPERSON and no targeted object, the mode SetNewPlayerWeaponMode asks for
// (0 none) when the target button went down, was held in a frame the task skipped, or
// TheCamera +0x20 (m_bEnable1rstPersonCamCntrlsScript) is set; the ped state becomes
// PEDSTATE_SNIPER_MODE (12) then.
SA_CORE_API std::int16_t FirstPersonModeForWeapon(std::int32_t weaponType);

// CPad::SniperZoomIn (0x540B30): LS2 or square (triangle in pad mode 2); SniperZoomOut
// (0x540B80): RS2 or cross (square in mode 2). Both are off while controls are disabled.
SA_CORE_API bool SniperZoomIn(const PadInput& pad);
SA_CORE_API bool SniperZoomOut(const PadInput& pad);
// CPad::LookAroundLeftRight (0x540BD0) / LookAroundUpDown (0x540CC0): the left stick (the right
// with the byte at 0x8CD782 set), the larger of the two without the mouse camera (when
// 0xB73403 is clear or the ped is attached), 0 inside 35, else (v -+ 35) * 1.376344 truncated.
SA_CORE_API std::int16_t LookAroundLeftRight(const PadInput& pad, bool useMouse3rdPerson, bool swapSticks,
                                             bool padFlagB73403, bool pedAttached);
SA_CORE_API std::int16_t LookAroundUpDown(const PadInput& pad, bool useMouse3rdPerson, bool swapSticks,
                                          bool padFlagB73403, bool pedAttached);

} // namespace sa

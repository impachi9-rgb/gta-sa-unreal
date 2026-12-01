#pragma once

#include "FollowCamera.h"
#include "SaCoreExport.h"

#include <cstdint>

// The camera's flight from one mode's view to the next, from the gta_sa.exe 1.0 US
// disassembly: CCamera::StartTransition (0x515200), the transition part of CCamera::Process
// (0x52B8A8..0x52C5EA: the end of the transition, the two-phase blend of source, target, up
// and FOV, the line of sight clamp), CCamera::StoreValuesDuringInterPol (0x50C290),
// CCam::KeepTrackOfTheSpeed (0x509DF0) with the true angles of CCam::Process
// (0x527D0D..0x527DB4), and CCam::Init (0x50E490) for the fields FollowCameraState keeps.
// Names follow gta-reversed and plugin-sdk; docs/notes/camera-transition.ru.md lists the
// addresses, what is left out and where the executable differs from what one would expect.
// All vectors are in GTA axes (x east, y north, z up, metres); times are milliseconds of
// CTimer::m_snTimeInMilliseconds.
namespace sa {

// eCamMode values the transition code tests.
namespace cam_mode {
inline constexpr std::int16_t TopDown = 1, BehindCar = 3, FollowPed = 4, Sniper = 7, RocketLauncher = 8,
    Syphon = 11, Fixed = 15, FirstPerson = 16, CamOnAString = 18, BehindBoat = 22, SyphonCrimInFront = 28,
    PedDeadBaby = 29, M16FirstPerson = 34, SpecialFixedForSyphon = 35, TopDownPed = 37, SniperRunabout = 39,
    RocketLauncherRunabout = 40, FirstPersonRunabout = 41, M16FirstPersonRunabout = 42, FightCamRunabout = 43,
    HeliCannonFirstPerson = 45, Camera = 46, RocketLauncherHs = 51, RocketLauncherRunaboutHs = 52,
    AimWeapon = 53;
}

// The part of the active CCam the transition reads: its view after CCam::Process.
struct CameraTransitionCam {
    Vector3 source{};                     // m_vecSource
    Vector3 targetCoorsForFudgeInter{};   // m_vecTargetCoorsForFudgeInter
    Vector3 up{0.f, 0.f, 1.f};            // m_vecUp
    Vector3 front{0.f, 0.f, -1.f};        // m_vecFront
    float fov{70.f};                      // m_fFOV
};

// The CCamera transition fields, the CCam fields only the transition uses, and the statics of
// CCam::KeepTrackOfTheSpeed. The defaults are a camera that has not moved yet.
struct CameraTransitionState {
    // CCamera.
    bool transitionState{};               // m_bTransitionState (+0x58)
    bool transitionJustStarted{};         // m_bTransitionJUSTStarted (+0x57)
    bool doingSpecialInterPolation{};     // m_bDoingSpecialInterPolation (+0x4F)
    bool waitForInterpolToFinish{};       // m_bWaitForInterpolToFinish (+0x3A)
    bool itsOkToLookJustAtThePlayer{};    // m_bItsOkToLookJustAtThePlayer (+0x3B)
    bool useTransitionBeta{};             // m_bUseTransitionBeta (+0x37)
    std::uint32_t timeTransitionStart{};  // m_nTimeTransitionStart (+0x78)
    std::uint32_t transitionDuration{};   // m_nTransitionDuration (+0x7C)
    std::uint32_t transitionDurationTargetCoors{}; // m_nTransitionDurationTargetCoors (+0x80)
    float fractionInterToStopMoving{};    // +0xC10
    float fractionInterToStopCatchUp{};   // +0xC14
    float fractionInterToStopMovingTarget{};  // +0xC18
    float fractionInterToStopCatchUpTarget{}; // +0xC1C
    Vector3 startingSourceForInterPol{};  // +0x890
    Vector3 startingTargetForInterPol{};  // +0x89C
    Vector3 startingUpForInterPol{};      // +0x8A8
    float startingAlphaForInterPol{};     // +0x11C
    float startingBetaForInterPol{};      // +0x118
    float startingFovForInterPol{};       // +0x170
    Vector3 sourceSpeedAtStartInter{};    // +0x8B4
    Vector3 targetSpeedAtStartInter{};    // +0x8C0
    Vector3 upSpeedAtStartInter{};        // +0x8CC
    float alphaSpeedAtStartInter{};       // +0xF8
    float betaSpeedAtStartInter{};        // +0x108
    float fovSpeedAtStartInter{};         // +0x114
    Vector3 sourceWhenInterPol{};         // +0x8D8
    Vector3 targetWhenInterPol{};         // +0x8E4
    Vector3 upWhenInterPol{};             // +0x8F0
    float fovWhenInterPol{};              // +0x110
    Vector3 sourceDuringInter{};          // +0x914
    Vector3 targetDuringInter{};          // +0x920
    Vector3 upDuringInter{};              // +0x92C
    float alphaDuringInterPol{};          // +0x100
    float betaDuringInterPol{};           // +0x104
    float fovDuringInter{};               // +0xEC
    // CCam (the active camera).
    float trueBeta{};                     // m_fTrueBeta (+0xA0)
    float trueAlpha{};                    // m_fTrueAlpha (+0xA4)
    Vector3 sourceSpeedOverOneFrame{};    // +0x124
    Vector3 targetSpeedOverOneFrame{};    // +0x130
    Vector3 upOverOneFrame{};             // +0x13C
    float alphaSpeedOverOneFrame{};       // +0x40
    float betaSpeedOverOneFrame{};        // +0x44
    float fovSpeedOverOneFrame{};         // +0x74
    // CCam::KeepTrackOfTheSpeed statics: the guard bits at 0xB6FF8C and last frame's values.
    std::uint32_t speedGuard{};           // 0xB6FF8C (bits 0..5)
    Vector3 previousSource{};             // 0xB6FF80
    Vector3 previousTarget{};             // 0xB6FF74
    Vector3 previousUp{};                 // 0xB6FF68
    float previousBeta{};                 // 0xB6FF64
    float previousAlpha{};                // 0xB6FF60
    float previousFov{};                  // 0xB6FF5C
};

// What CCamera::StartTransition reads besides the transition state.
struct CameraTransitionStart {
    std::int16_t newMode{cam_mode::FollowPed}; // the argument
    std::int16_t oldMode{cam_mode::FollowPed}; // Cams[ActiveCam].m_nMode
    std::uint32_t timeInMilliseconds{};
    CameraTransitionCam cam;              // the active camera as its last frame left it
    float horizontalAngle{};              // its m_fHorizontalAngle
    bool targetIsPed{true};               // m_pTargetEntity is a ped
    bool lookingAtPlayer{true};           // m_bLookingAtPlayer (+0x2B)
    bool justCameOutOfGarage{};           // m_bJustCameOutOfGarage (+0x28)
    bool targetJustCameOffTrain{};        // m_bTargetJustCameOffTrain (+0x35)
    bool playerWasOnBike{};               // m_bPlayerWasOnBike (+0x27)
    // The forward of FindPlayerVehicle's matrix or, without a vehicle, of the player ped's: the
    // first-person modes take their heading from it.
    Vector3 playerForward{0.f, 1.f, 0.f};
    bool scriptParametersSet{};           // m_bScriptParametersSetForInterPol (+0x50)
    float scriptStopMoving{};             // m_fScriptPercentageInterToStopMoving (+0xC24)
    float scriptCatchUp{};                // m_fScriptPercentageInterToCatchUp (+0xC28)
    std::uint32_t scriptTime{};           // m_nScriptTimeForInterPolation (+0xC2C)
};

// What CCamera::StartTransition writes outside the transition state: the caller applies it
// to the camera and the ped it owns.
struct CameraTransitionStartResult {
    // CCam::Init ran on the active camera; its horizontal angle is then restored to the value
    // below. False between MODE_FOLLOWPED and MODE_CAM_ON_A_STRING, which only swap the mode.
    bool camInit{};
    float horizontalAngle{};              // m_fHorizontalAngle after the call
    bool verticalAngleSet{};              // m_fVerticalAngle written (first-person modes, dead ped)
    float verticalAngle{};
    bool betaSpeedCleared{};              // m_fBetaSpeed = 0 (behind car / boat)
    bool transitionBetaSet{};             // m_fTransitionBeta written
    float transitionBeta{};
    bool camDirectlyInFront{};            // m_bCamDirectlyInFront set
    // The target ped's m_fCurrentRotation and m_fAimingRotation, when a first-person mode
    // is left with a ped as target.
    bool pedRotationSet{};
    float pedRotation{};
};

// One frame of the transition part of CCamera::Process.
struct CameraTransitionFrame {
    std::uint32_t timeInMilliseconds{};
    std::int16_t mode{cam_mode::FollowPed}; // Cams[ActiveCam].m_nMode
    CameraTransitionCam cam;              // the active camera after CCam::Process
    // The camera's front before CCam::Process ran this frame (after CamControl): a turn of
    // more than 0.3 rad between the two sets m_bJust_Switched.
    Vector3 frontBefore{0.f, 0.f, -1.f};
    bool justSwitched{};                  // m_bJust_Switched as CamControl and CCam::Process left it
    std::int32_t directionWasLooking{3};  // Cams[ActiveCam].m_nDirectionWasLooking
    bool targetIsVehicle{};               // m_pTargetEntity is a vehicle
    Vector3 targetPosition{};             // its position (the line of sight starts there)
    bool lookingAtPlayer{true};           // m_bLookingAtPlayer
    bool lookingAtVector{};               // m_bLookingAtVector (+0x2C)
    bool camStairsForPlayer{};            // CCullZones::CamStairsForPlayer
    bool playerIsInGarage{};              // m_bPlayerIsInGarage (+0x26)
};

struct CameraTransitionOutputs {
    // The view CCamera::Process puts into the camera matrix (before shake and the drunk sway).
    Vector3 source{}, front{}, up{};
    float fov{};
    float orientation{};                  // m_fOrientation = atan2(front.x, front.y)
    bool blended{};                       // the transition replaced the camera's own view
    // How much of a change of the camera's own view reaches the blended one: 0 while the old
    // view coasts, the catch-up weight after that, 1 without a transition.
    float cameraWeight{1.f};
    bool justSwitched{};                  // m_bJust_Switched after the frame
    bool lineOfSightHit{};                // the source was pulled to the first obstacle
    bool nearClipSet{};                   // RwCameraSetNearClipPlane(0.05) after that hit
    float nearClip{};
};

// CWorld::ProcessLineOfSight(origin, target, point, entity, buildings, no vehicles, no peds,
// objects, no dummies, see-through check, camera-ignore check, no shoot-through check) as
// CCamera::Process calls it (0x52C5A9). Returns true and the hit point when something is hit.
class CameraTransitionWorld {
public:
    virtual ~CameraTransitionWorld() = default;
    virtual bool ProcessLineOfSight(const Vector3& origin, const Vector3& target, Vector3& point) = 0;
};

class SA_CORE_API CameraTransition {
public:
    CameraTransitionState& State() { return state_; }
    const CameraTransitionState& State() const { return state_; }

    // CCamera::StartTransition (0x515200). CamControl sets doingSpecialInterPolation first
    // when a transition is still running (0x52B1C3), and does not call it at all while
    // waitForInterpolToFinish is set.
    CameraTransitionStartResult StartTransition(const CameraTransitionStart& start);

    // The end of CCam::Process (0x527D0D..0x527DB4): the true angles of the camera and, when
    // no transition runs, CCam::KeepTrackOfTheSpeed on its own view.
    void TrackCamera(const CameraTransitionCam& cam, bool justSwitched);

    // CCamera::Process from the camera's turn check to the line of sight clamp
    // (0x52B8A8..0x52C5EA). world may be null (no clamp).
    CameraTransitionOutputs Process(const CameraTransitionFrame& frame, CameraTransitionWorld* world);

    // CCamera::StoreValuesDuringInterPol (0x50C290).
    void StoreValuesDuringInterPol(const Vector3& source, const Vector3& target, const Vector3& up, float fov);

    // CCam::KeepTrackOfTheSpeed (0x509DF0).
    void KeepTrackOfTheSpeed(const Vector3& source, const Vector3& target, const Vector3& up, float alpha,
                             float beta, float fov, bool justSwitched);

private:
    CameraTransitionState state_;
};

// CCam::Init (0x50E490) on the fields FollowCameraState keeps. The mode, the fields of modes
// that are not ported and CIdleCam::Reset are the caller's.
SA_CORE_API void InitFollowCameraCam(FollowCameraState& state);

// The executable draws the ped and the vehicle with one CCam (TheCamera.Cams[0]) and one set of
// camera globals; the port keeps one FollowCamera for the ped and one per vehicle. A mode switch
// hands the CCam over: copies the CCam fields (angles and their speeds, FOV, distance, the target
// history, m_bResetStatics, the look flags) and the globals both modes share (gCameraDirection,
// gCurCamColVars, gCurDistForCam, 0xB700DC, 0xB6EC6C, CCamera's directly-behind/in-front requests
// and +0x971) from `from` into `to`. The zooms and the statics each mode's Process keeps for itself
// stay `to`'s. Call it before StartTransition: FOLLOWPED <-> CAM_ON_A_STRING changes only m_nMode
// (0x515603), so the new mode continues from these angles; every other pair runs CCam::Init.
SA_CORE_API void CarryOverCam(const FollowCameraState& from, FollowCameraState& to);

// CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString (0x50BD40; script command 0x0373
// SET_CAMERA_BEHIND_PLAYER, 0x483320): sets m_bCamDirectlyBehind, which the next follow camera
// step consumes by turning behind the player. m_fPedOrientForBehindOrInFront, which it also
// stores, is not read by the ported ped and car modes.
SA_CORE_API void SetCameraDirectlyBehind(FollowCameraState& state);

// What the next CCamera::CamControl (0x52A2C7..0x52A4AA) makes of CCamera::RestoreWithJumpCut
// (0x50BAB0; RESTORE_CAMERA_JUMPCUT 0x4807A3, DeleteCutsceneData 0x5AFEEE, resurrection,
// entry/exit teleports) on the camera FollowCameraState keeps: Cams[active].m_bResetStatics and
// the smoothed zooms back to their bases. A reset follow camera turns behind its target on its
// next step. The caller ends the transition (m_bTransitionState, m_bDoingSpecialInterPolation)
// and switches to the mode RestoreWithJumpCut picks (FOLLOWPED on foot, CAM_ON_A_STRING in a car).
// The SetCameraDirectlyBehind CamControl adds there runs only for modes other than the
// follow-ped and car ones, or without the mouse camera; the caller adds it in those cases.
SA_CORE_API void ApplyRestoreWithJumpCut(FollowCameraState& state);

}

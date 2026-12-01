#pragma once

#include "ColModel.h"
#include "Collision.h"
#include "PlayerControl.h"
#include "SaCoreExport.h"

#include <cstdint>

// The PC third-person camera behind a player on foot, ported from the gta_sa.exe 1.0 US
// disassembly: the player part of CCam::Process (0x526FC0), CCam::Process_FollowPed_SA
// (0x522D40) with the CCamera helpers it calls, CCamera::CameraColDetAndReact (0x520190)
// and the ped zoom of CCamera::CamControl. Names follow gta-reversed; addresses, divergences
// and what is not ported are listed in docs/notes/follow-camera.ru.md. All vectors are in
// GTA axes (x east, y north, z up, metres).
namespace sa {

struct FollowCarVehicle;
struct FollowCarInputs;
class NearClipEnvironment;

// CCollision::CameraConeCastVsWorldCollision (0x41B000): sweeps a sphere from lookAt towards
// camera against the world. On a hit it returns true and sets distance to the free fraction
// of the way, no lower than minDistance. The implementer filters entities as the original's
// BuildCacheOfCameraCollision does (the target ped, TheCamera.m_pExtraEntity: the entity the
// ped holds, see CCamera::CameraGenericModeSpecialCases 0x50CD30) and honours
// CCollision::bCamCollideWith* (the follow camera sets all of them).
class CameraCollisionWorld {
public:
    virtual ~CameraCollisionWorld() = default;
    virtual bool CameraConeCastVsWorldCollision(const ColSphere& lookAt, const ColSphere& camera,
                                                float& distance, float minDistance) = 0;
    // CCamera::CameraVehicleModeSpecialCases (0x50CDE0), before the car camera's cast: the
    // CCollision::bCamCollideWith* flags by the vehicle's speed, and the vehicle it tows
    // (+0x4C8, a world index or -1) added to TheCamera.m_pExtraEntity.
    virtual void VehicleModeSpecialCases(const Vector3& moveSpeed, std::int32_t towedEntity) {
        (void)moveSpeed, (void)towedEntity;
    }
    // bCamCollideWithVehicles, Objects and Peds set again by the ped cameras (0x5244B4,
    // CCamera::CameraPedAimModeSpecialCases 0x50CDA0, CCam::LookBehind 0x520D89).
    virtual void PedModeSpecialCases() {}
    // TheCamera.m_nExtraEntitiesCount = 0 (0x525D72, 0x52087D, 0x52100C): the car cameras
    // drop the ped's extra entities before CameraVehicleModeSpecialCases.
    virtual void ClearExtraEntities() {}
};

// Task code the camera calls; the defaults do nothing (no climb, no enter-car task).
class FollowCameraTaskHooks {
public:
    virtual ~FollowCameraTaskHooks() = default;
    // CTaskSimpleClimb::GetCameraTargetPos (0x67A390), when the ped has a climb task.
    virtual void ClimbCameraTargetPos(Vector3& target) { (void)target; }
    // CTaskSimpleClimb::GetCameraStickModifier (0x67A5D0).
    virtual void ClimbCameraStickModifier(float& alpha, float& beta, float& stickAlpha, float& stickBeta) {
        (void)alpha, (void)beta, (void)stickAlpha, (void)stickBeta;
    }
    // 0x63A380, the camera stick modifier of the active TASK_COMPLEX_ENTER_CAR_AS_DRIVER (701).
    virtual void EnterCarAsDriverCameraStickModifier(float distance, float& alpha, float& beta,
                                                     float& stickAlpha, float& stickBeta) {
        (void)distance, (void)alpha, (void)beta, (void)stickAlpha, (void)stickBeta;
    }
};

// What the camera reads from the player ped and its tasks.
struct FollowCameraPed {
    Vector3 position{};                   // matrix position
    Vector3 forward{0.f, 1.f, 0.f};       // matrix forward (CPlaceable::GetForward)
    Vector3 moveSpeed{};                  // CPhysical::m_vecMoveSpeed
    Vector3 groundNormal{0.f, 0.f, 1.f};  // CPed +0x578
    float currentRotation{};              // CPed::m_fCurrentRotation
    bool isStanding{true};                // CPed::bIsStanding
    // CTaskSimpleDuck (secondary task) present, bIsDucking set and the task's byte +0x19 clear.
    bool duckLowersCamera{};
    bool swimming{};                      // CPedIntelligence::GetTaskSwim
    std::int16_t swimState{};             // CTaskSimpleSwim +0xA (4 keeps the normal pitch)
    bool jetPack{};                       // GetTaskJetPack
    bool usingParachute{};                // GetUsingParachute
    // GetTaskUseGun with state (+0x10) 2 or 3 and a weapon info whose flag bit 1 is clear:
    // the walk stick may turn the camera.
    bool useGunTurnsWithWalkStick{};
    bool climbing{};                      // GetTaskClimb (calls the climb hooks)
    bool enterCarAsDriver{};              // active task TASK_COMPLEX_ENTER_CAR_AS_DRIVER
    bool hasStandingOnEntity{};           // CPed::m_standingOnEntity
    Vector3 standingOnMoveSpeed{};        // its m_vecMoveSpeed
    bool standingOnTrain{};               // it, or the entity it is attached to, is a train
    // CPad::AimWeaponLeftRight/UpDown(ped) without mouse look: attached to an entity, or in a
    // vehicle that the ped does not drive. Then the larger of the two sticks steers.
    bool aimWithEitherStick{};
};

// One frame of the world and settings the original reads from globals.
struct FollowCameraInputs {
    float timeStep{1.f};                  // CTimer::ms_fTimeStep
    std::uint32_t timeInMilliseconds{};   // CTimer::m_snTimeInMilliseconds
    bool useMouse3rdPerson{true};         // CCamera::m_bUseMouse3rdPerson (PC mouse look)
    float mouseX{}, mouseY{};             // CPad::NewMouseControllerState.X / .Y
    float mouseAccelHorizontal{0.0025f};  // CCamera::m_fMouseAccelHorzntl (used for both axes)
    // The aim camera (MODE_AIMWEAPON) reads these too.
    float mouseAccelVertical{0.0015f};    // CCamera::m_fMouseAccelVertical (0xB6EC18)
    float crossHairMultX{0.53f};          // CCamera::m_f3rdPersonCHairMultX (0xB6EC14)
    float crossHairMultY{0.4f};           // CCamera::m_f3rdPersonCHairMultY (0xB6EC10)
    float aspectRatio{4.f / 3.f};         // CDraw::ms_fAspectRatio (0xC3EFA4)
    bool interior{};                      // CGame::currArea != 0
    bool justCameOutOfGarage{};           // CCamera::m_bJustCameOutOfGarage
    bool transitionState{};               // CCamera::m_bTransitionState
    bool justSwitched{};                  // CCamera::m_bJust_Switched (cleared by CCamera::Process)
    bool fading{};                        // CCamera::m_bFading
    bool fadeOut{};                       // CCamera::m_nFadeInOutFlag == FADE_OUT
    std::uint8_t fadeValue{};             // CDraw::FadeValue
    Vector3 cameraForward{0.f, 1.f, 0.f}; // TheCamera.GetForward(): last frame's camera matrix
    // CIdleCam may take over (0x524532): nobody but the player controls the camera
    // (m_nWhoIsInControlOfTheCamera != 1), no co-op game, no script FOV/source/look-at override.
    bool scriptControlsCamera{};
    bool coopGame{};
    bool scriptOverride{};
    // Not in the executable (a deviation, off by default): the turn behind the ped is divided
    // by the time step even below 1, where 0x52381D divides by 1 and the camera then turns
    // faster per second the higher the frame rate (HighFpsFixes' followCameraRate does the
    // same). docs/notes/frame-camera.ru.md.
    bool followRateFix{};
    // Not in the executable (a deviation, off by default): the smoothing of the camera's target
    // (CCam::Process 0x5274B3, every mode without the mouse camera, so always while aiming) runs
    // at any time step. The executable skips it below a step of 0.2 (above 250 FPS) and divides
    // the target's speed by max(1, step), so above 50 FPS its speed comes out short and the target
    // lags a moving ped, and with frame times around 4 ms it switches on and off frame to frame.
    // With the option the speed is divided by the step itself and nothing is skipped; at a step
    // of 1 or more (50 FPS or fewer) both are the executable's. docs/notes/frame-camera.ru.md.
    bool targetFilterAnyRate{};
};

// CCam, CCamera and function-static state the follow camera keeps between frames. The
// defaults are the executable's after CCamera::Init (0x5BC520) and static initialisers.
struct FollowCameraState {
    // CCam (TheCamera.Cams[0]).
    bool resetStatics{true};              // m_bResetStatics
    bool rotating{};                      // m_bRotating
    bool collisionChecksOn{true};         // m_bCollisionChecksOn
    std::uint32_t doCollisionChecksOnFrameNum{1};      // m_nDoCollisionChecksOnFrameNum
    std::uint32_t doCollisionCheckEveryNumOfFrames{9}; // m_nDoCollisionCheckEveryNumOfFrames
    std::uint32_t frameNumWereAt{};       // m_nFrameNumWereAt
    std::int32_t directionWasLooking{3};  // m_nDirectionWasLooking
    float alpha{};                        // m_fVerticalAngle (pitch, radians)
    float alphaSpeed{};                   // m_fAlphaSpeed
    float fov{70.f};                      // m_fFOV (degrees)
    float beta{};                         // m_fHorizontalAngle
    float betaSpeed{};                    // m_fBetaSpeed
    float distance{30.f};                 // m_fDistance
    float zoomOneZExtra{0.06f}, zoomTwoZExtra{-0.1f}, zoomTwoInteriorZExtra{0.f}, zoomThreeZExtra{-0.07f};
    float zoomGroundOne{-0.55f}, zoomGroundTwo{1.5f}, zoomGroundThree{3.6f};
    Vector3 targetCoorsForFudgeInter{};   // m_vecTargetCoorsForFudgeInter
    Vector3 front{0.f, 0.f, -1.f};        // m_vecFront
    Vector3 source{};                     // m_vecSource
    Vector3 up{0.f, 0.f, 1.f};            // m_vecUp
    Vector3 targetHistory[2]{};           // m_avecTargetHistoryPos[0..1]
    std::uint32_t targetHistoryTime0{};   // m_anTargetHistoryTime[0]
    std::uint32_t historyPoints{};        // m_nCurrentHistoryPoints
    // CCamera.
    std::uint32_t pedZoom{2};             // m_nPedZoom (1..3)
    float pedZoomBase{}, pedZoomTotal{}, pedZoomSmoothed{};
    bool camDirectlyBehind{}, camDirectlyInFront{}; // requests, cleared by the follow camera
    float duckCamMotionFactor{}, duckAimCamMotionFactor{};
    // Process_FollowPed_SA statics.
    float lastDistance{};                 // 0xB6EC50
    bool forceBehind{};                   // 0xB6EC54: GetForceCameraBehindPlayer latch
    float lastAlpha{-9999.f}, lastBeta{-9999.f}; // 0x8CCE74, 0x8CCE6C
    // CCam::Process statics: the smoothed player position for pad (non-mouse) control.
    Vector3 previousTarget{0.f, 0.f, 10000.f}; // 0x8CCC3C
    Vector3 previousTargetSpeed{};        // 0xB6EC7C
    std::int32_t cameraDirection{3};      // gCameraDirection 0x8CC384 (3 forward, 0 behind)
    // CameraColDetAndReact and SetColVarsPed globals.
    std::uint8_t colVarsIndex{5};         // gCurCamColVars 0x8CCB80
    float curDistForCam{1.f};             // gCurDistForCam 0x8CCB84
    bool colLastSourceSet{};              // guard of 0xB700DC
    Vector3 colLastSource{};              // 0xB700DC
    float lastCollisionRadius{};          // gLastRadiusUsedInCollisionPreventionOfCamera 0xB6EC6C
    // The car camera (docs/notes/vehicle-ingame.ru.md): CCamera's car zoom, CCam history
    // point 2 and the statics of Process_FollowCar_SA and CameraColDetAndReact.
    std::int32_t carZoom{2};              // m_nCarZoom (0..5, CCamera::Init sets 2)
    float carZoomBase{}, carZoomTotal{}, carZoomSmoothed{}; // +0xB8, +0xBC, +0xC0
    Vector3 targetHistory2{};             // m_avecTargetHistoryPos[2]
    float carHeliOffset{};                // 0xB7011C (helicopter and trailer lift, 0 for cars)
    float carMouseHold{};                 // 0xB70118: steps the mouse keeps the camera
    bool carAutoAlphaDone{};              // 0xB70114
    float carLastAlpha{-9999.f}, carLastBeta{-9999.f}; // 0x8CCEB0, 0x8CCEA8
    std::int32_t colVehicleModel{-1};     // 0xB700F0: the model 0xB700EC was taken from
    float colVehicleLowestZ{100.f};       // 0xB700EC: lowest sphere bottom of that model
    bool resetOldMatrix{};                // TheCamera +0x971 (0xB6F999)
    float caMaxDistance{};                // CCam::m_fCaMaxDistance (+0xD0), the car camera's distance
    Vector3 carLookAt{};                  // 0xB6F018: Process_FollowCar_SA's target, LookBehind's look-at
    // CCam::Process_1stPerson (0x517EA0) for a vehicle.
    float firstPersonUpsideDownLift{};    // 0xB7004C
    float firstPersonWheelCamTime{};      // 0xB6F18C (the bike wheel camera, not ported)
    float initialPlayerOrientation{};     // CCam::m_fInitialPlayerOrientation
    // CCam::m_bLookingBehind / m_bLookingLeft / m_bLookingRight of the last frame.
    bool lookingBehind{}, lookingLeft{}, lookingRight{};
    // The aim camera (docs/notes/weapons.ru.md): CCam::Process_AimWeapon's statics.
    std::uint32_t aimGuard{};             // 0xB70110: bit 0 lock-on point, 1 and 2 melee angles
    Vector3 aimLockOnPoint{};             // 0xB70104
    float meleeAimPitch{}, meleeAimYaw{}; // 0xB70100 (3 degrees), 0xB700FC (20 degrees)
    float meleeLockOnSide{};              // 0xB700F8
    float lockOnBlend{};                  // 0xB700F4
    bool aimTurnDone{};                   // 0xB6EC44: the camera has turned to the ped's heading
    std::int32_t aimTurnTime{};           // 0xB6EC48
    float aimHeading{-1001.f};            // 0x8CC530 (below -1000: not taken yet)
    std::uint32_t aimEnterTime{};         // 0xB6EC4C
};

// What the aim camera reads from the player ped beyond FollowCameraPed. Only a player on
// foot without a targeted entity is ported (docs/notes/weapons.ru.md).
struct AimWeaponPed {
    Vector3 right{1.f, 0.f, 0.f};         // matrix right
    std::int32_t weaponType{};            // the active slot's eWeaponType
    bool meleeFire{};                     // the aim weapon info's m_nWeaponFire is FIRETYPE_MELEE
    bool aimWithArm{};                    // that info's flag bit 1 (WEAPONFLAGS_AIMWITHARM)
    bool meleeWeapon{};                   // CWeapon::IsTypeMelee of the active slot (0x73B1C0)
    bool newHairCut{};                    // CPedClothesDesc::HasVisibleNewHairCut(1) (0x5A7970)
    bool isDucking{};                     // CPed::bIsDucking (+0x46C bit 26)
    bool fighting{};                      // CPedIntelligence::GetTaskFighting (CCam::Process)
};

struct FollowCameraOutputs {
    Vector3 source{}, front{}, up{};
    float fov{};
    float orientation{};                  // TheCamera.m_fOrientation = atan2(front.x, front.y)
    bool nearClipSet{};                   // RwCameraSetNearClipPlane from CameraColDetAndReact
    float nearClip{};
    bool collisionTested{};               // CameraColDetAndReact ran (direction forward)
    // CCamera::ImproveNearClip ran (with FollowCamera::nearClipEnvironment set; then
    // nearClipSet is true and nearClip is the plane after it) or would have run (without).
    bool improveNearClip{};
    bool nearClipPedHitModelMissing{};    // ImproveNearClip found no ped hit model (nothing set)
    bool aimingRotationSet{};             // ped->m_fAimingRotation written
    float aimingRotation{};
    bool lookAtRequested{};               // g_ikChainMan.LookAt("FollowPedSA", ped, 1500, -1, point,
    Vector3 lookAtPoint{};                //   false, 0.25, 500, 3, false)
    bool lookBehind{};                    // the view looks behind or to a side (CCam::LookBehind / LookRight ran)
    bool wheelCamSkipped{};               // Process_1stPerson would try Process_WheelCam first (not ported)
    bool boatDriverHeadSkipped{};         // LookRight in a boat's first-person view: the driver's head (not ported)
    bool justSwitched{};                  // CCamera::m_bJust_Switched after the frame
    bool idleCamProcess{};                // CIdleCam::Process should run; otherwise its timer resets
    // The aim camera turns the ped: m_fCurrentRotation (the aiming rotation above gets the same
    // value), CEntity::SetHeading's argument, and CPlayerPedData::m_fLookPitch (+0x54).
    bool currentRotationSet{};
    float currentRotation{};
    bool headingSet{};
    float heading{};
    bool lookPitchSet{};
    float lookPitch{};
};

// The follow-ped camera as a step trace of the executable records it after a step
// (docs/notes/trace-recorder.ru.md, version 2): what FollowCamera::RestoreFollowPed needs to
// continue from that step as the executable did. A version 1 trace has only the source, the
// front and the FOV; hasAngles and hasHistory say what else is known.
struct FollowPedSnapshot {
    Vector3 source{}, front{0.f, 1.f, 0.f};
    float fov{70.f};
    bool hasAngles{};                     // alpha and beta recorded; otherwise from the front
    float alpha{}, alphaSpeed{}, beta{}, betaSpeed{};
    // Without a recorded zoom these defaults are a camera rested at zoom 2, nothing in the way.
    std::uint32_t pedZoom{2};
    float pedZoomSmoothed{1.5f};
    float curDistForCam{1.f};
    bool hasHistory{};
    Vector3 history0{}, history1{};
    float lastDistance{};
    float duckCamMotionFactor{};
};

class SA_CORE_API FollowCamera {
public:
    FollowCameraState& State() { return state_; }
    const FollowCameraState& State() const { return state_; }

    // What CCamera::ImproveNearClip (CameraNearClip.h) reads from the world and the ped. When
    // set, every camera that calls ImproveNearClip in the executable runs it after its cast and
    // reports the plane in FollowCameraOutputs::nearClip (from CCamera::Process's 0.3); when
    // null, only out.improveNearClip says it would have run.
    NearClipEnvironment* nearClipEnvironment{};

    // Puts the follow-ped camera (Cams[0] in MODE_FOLLOWPED, the CCamera zoom and the statics
    // of Process_FollowPed_SA and CameraColDetAndReact) into the state a trace recorded, so
    // that the next ProcessFrame continues from it instead of restarting behind the ped. Not a
    // function of the executable. Without a recorded history the history is placed where a
    // camera that has rested at these angles keeps it: along alpha + the height offset at the
    // history distance and at the recorded distance from the target, or the wanted one when it
    // is not shorter (0x5242BB with wantedAlpha = alpha).
    void RestoreFollowPed(const FollowPedSnapshot& snapshot, const Vector3& pedPosition, bool interior);

    // The ped zoom part of CCamera::CamControl that runs before the cameras (CameraZoom.cpp):
    // cycle is -1 for CPad::CycleCameraModeUpJustDown, +1 for the down button, 0 otherwise
    // (CyclePedZoom in CameraZoom.h applies the original's conditions and is what the game
    // uses; a non-zero cycle here steps unconditionally), then m_fPedZoomBase and the
    // smoothing. failedCullZoneTest is CCamera::m_bFailedCullZoneTestPreviously.
    void UpdatePedZoom(int cycle, float timeStep, bool failedCullZoneTest = false);

    // The car zoom part of CamControl (0x528AE6..0x528CD9) for a vehicle target after the
    // cycle (CycleCarZoom): m_fCarZoomBase from the zoom and the vehicle's array position
    // (GetArrPosForVehicleType), then the smoothing. Returns true when the zoom selects
    // MODE_1STPERSON (car zoom 0 out of a garage).
    bool UpdateCarZoom(std::int32_t arrPos, bool playerIsInGarage, bool failedCullZoneTest, float timeStep);

    // CCam::Process for the active camera in MODE_FOLLOWPED with the player as target and
    // CCamera::m_bUseMouse3rdPerson or pad control: target position, look direction, then
    // Process_FollowPed_SA. world may be null (no camera collision).
    FollowCameraOutputs ProcessFrame(const PadInput& pad, const FollowCameraPed& ped, const FollowCameraInputs& in,
                                     CameraCollisionWorld* world, FollowCameraTaskHooks* hooks = nullptr);

    // CCam::Process in MODE_AIMWEAPON (53) with the player on foot as target, then
    // CCam::Process_AimWeapon (0x521500). The host switches the mode (CCamera::CamControl)
    // and sets resetStatics on the switch.
    FollowCameraOutputs ProcessAimFrame(const PadInput& pad, const FollowCameraPed& ped, const AimWeaponPed& aim,
                                        const FollowCameraInputs& in, CameraCollisionWorld* world,
                                        FollowCameraTaskHooks* hooks = nullptr);

    // CCam::Process_AimWeapon (0x521500) for a player on foot without a targeted entity.
    void ProcessAimWeapon(const PadInput& pad, const FollowCameraPed& ped, const AimWeaponPed& aim, Vector3 target,
                          const FollowCameraInputs& in, CameraCollisionWorld* world, FollowCameraOutputs& out);

    // CCam::Process_FollowPed_SA (0x522D40) for a player ped. scriptCall is the last argument
    // (true from the script command that resets the camera behind the player).
    void ProcessFollowPed(const PadInput& pad, const FollowCameraPed& ped, Vector3 target,
                          const FollowCameraInputs& in, CameraCollisionWorld* world,
                          FollowCameraTaskHooks* hooks, bool scriptCall, FollowCameraOutputs& out);

    // CCamera::CameraColDetAndReact (0x520190). vehicle is CWorld::pIgnoreEntity when it is
    // a vehicle (the car camera); null for the ped camera.
    bool CameraColDetAndReact(Vector3& source, const Vector3& target, float timeStep,
                              CameraCollisionWorld* world, FollowCameraOutputs& out,
                              const FollowCarVehicle* vehicle = nullptr);

    // CCam::Process in MODE_CAM_ON_A_STRING with the player's vehicle as target: the
    // collision frame counter, the car's look direction, CCamera::CamControl's car zoom, then
    // Process_FollowCar_SA (0x5245B0). See FollowCarVehicle for what is ported.
    FollowCameraOutputs ProcessCarFrame(const PadInput& pad, const FollowCarVehicle& vehicle,
                                        const FollowCarInputs& in, CameraCollisionWorld* world);

    // CCam::Process in MODE_1STPERSON with the player's vehicle as target (car zoom 0): the
    // collision frame counter, the car's look direction, CCam::Process_1stPerson (0x517EA0),
    // then LookBehind / LookRight. Not for bikes (their wheel camera is not ported).
    FollowCameraOutputs ProcessCarFirstPersonFrame(const PadInput& pad, const FollowCarVehicle& vehicle,
                                                   const FollowCarInputs& in, CameraCollisionWorld* world);

    // CCam::Process_1stPerson (0x517EA0) for a vehicle that is not a bike.
    void ProcessFirstPersonVehicle(const FollowCarVehicle& vehicle, const FollowCarInputs& in, FollowCameraOutputs& out);

    // CCam::LookBehind (0x520690) and CCam::LookRight (0x520E40, right = false looks left) for
    // the car cameras (mode 18 MODE_CAM_ON_A_STRING, 3 MODE_BEHINDCAR of a train) and the car's
    // first-person view; they replace the view after the mode when the look buttons are held.
    void LookBehindVehicle(const FollowCarVehicle& vehicle, bool firstPerson, float timeStep,
                           CameraCollisionWorld* world, FollowCameraOutputs& out, std::int32_t mode = 18);
    void LookRightVehicle(const FollowCarVehicle& vehicle, bool firstPerson, bool right, float timeStep,
                          CameraCollisionWorld* world, FollowCameraOutputs& out, std::int32_t mode = 18);
    // CCam::Process 0x527DF0 after ProcessFrame: while the look-behind button is held
    // (out.lookBehind), CCam::LookBehind replaces the view; out gets the new view. Kept apart
    // from ProcessFrame so that the follow camera's oracle, which stops at the mode's return
    // (0x527CF3), still compares ProcessFrame alone.
    void ApplyLookBehindPed(const FollowCameraPed& ped, float timeStep, CameraCollisionWorld* world,
                            FollowCameraOutputs& out);
    // CCam::LookBehind (0x520690) for the player on foot (MODE_FOLLOWPED).
    void LookBehindPed(const FollowCameraPed& ped, float timeStep, CameraCollisionWorld* world,
                       FollowCameraOutputs& out);

    // CCam::Process_FollowCar_SA (0x5245B0) for the camera type of FollowCarCameraType.
    void ProcessFollowCar(const PadInput& pad, const FollowCarVehicle& vehicle, Vector3 target,
                          const FollowCarInputs& in, CameraCollisionWorld* world, bool scriptCall,
                          FollowCameraOutputs& out);

private:
    // CCam::Process up to the mode: the target, the look direction. aimMode is MODE_AIMWEAPON.
    Vector3 ProcessTarget(const PadInput& pad, const FollowCameraPed& ped, const FollowCameraInputs& in,
                          FollowCameraTaskHooks* hooks, bool aimMode, bool fighting, FollowCameraOutputs& out);
    void FinishFrame(FollowCameraOutputs& out);
    // CCam::Process 0x52706A..0x52792F for a vehicle target: the collision frame counter and
    // the look direction.
    void ProcessCarDirection(const PadInput& pad, const FollowCarVehicle& vehicle, FollowCameraOutputs& out);
    // CCam::Process 0x527DF0: LookBehind / LookRight after a vehicle mode.
    void FinishCarFrame(const FollowCarVehicle& vehicle, bool firstPerson, std::int32_t mode, float timeStep,
                        CameraCollisionWorld* world, FollowCameraOutputs& out);
    // CCamera::ImproveNearClip (0x516B20) on the near clip of out, when nearClipEnvironment
    // is set. vehicle is its first argument, ped its second (one of them is null).
    void ImproveNearClip(const Vector3& source, const Vector3& target, const FollowCarVehicle* vehicle,
                         const FollowCameraPed* ped, FollowCameraOutputs& out);
    // CCamera::HandleCameraMotionForDucking (0x50CFA0) with the update flag clear.
    void HandleCameraMotionForDucking(const FollowCameraPed& ped, float timeStep, Vector3& source, Vector3& target);

    FollowCameraState state_;
};

// The 0x50A0A0 helper: rounds to `digits` decimals through x * 10^(digits+1) +- 5.
SA_CORE_API float RoundCameraCoordinate(float value, int digits);
// CCam::GetVectorsReadyForRW (0x509CE0): normalises front and rebuilds up.
SA_CORE_API void GetVectorsReadyForRW(Vector3& front, Vector3& up);

// What the car camera reads from the player's vehicle (CCam::CamTargetEntity). The camera type
// (FollowCarCameraType) picks the settings of cars, bikes, helicopters, planes, boats and RC
// models; the trailer's camera and the passenger's drive-by look (0x525749) are not ported.
struct FollowCarVehicle {
    Matrix matrix;                        // CPlaceable matrix
    Vector3 moveSpeed{}, turnSpeed{};     // CPhysical
    Vector3 boxMin{}, boxMax{};           // the model's ColModel bounding box
    float lowestSphereZ{100.f};           // min(centre.z - radius) of its spheres (0x520260)
    std::int16_t modelId{};               // m_nModelIndex
    std::uint8_t status{};                // m_nStatus (0 STATUS_PLAYER)
    std::uint8_t numContactWheels{};      // CAutomobile +0x960
    std::uint32_t handlingFlags{};        // m_nHandlingFlagsIntValue (+0x38C)
    float heightAboveRoad{};              // CAutomobile::GetHeightAboveRoad: m_fFrontHeightAboveRoad
    bool driverIsPlayer2{};               // the driver's m_nPedType is PLAYER2: pad 1 steers
    // The driver's active task is TASK_COMPLEX_LEAVE_CAR (704), which keeps the steer-up/down
    // tilt (0x5255A7) off.
    bool driverLeaving{};
    bool vehicleLightsFlag{};             // m_nVehicleFlags +0x429 bit 4 (sets 0x9655E5)
    // CVehicle::GetVehicleAppearance (0x6D1080), CameraZoom.h's vehicle_appearance.
    std::int32_t appearance{1};
    std::int32_t vehicleType{};           // CVehicle +0x590 (0 automobile, 5 boat, 6 train, 9 bike and BMX)
    // CVehicle +0x594: 0 automobile, 1 monster truck, 2 quad, 3 heli, 4 plane, 5 boat, 6 train, 9 bike,
    // 10 BMX. Helicopters and planes are vehicleType 0 with subtype 3 or 4. CameraColDetAndReact
    // limits the sphere by the lowest sphere only for 0; ImproveNearClip looks at 3 and 4.
    std::int32_t vehicleSubType{};
    std::uint16_t vtolNozzle{};           // CAutomobile +0x86C, the Hydra's nozzle (m_wMiscComponentAngle)
    bool hasPassenger{};                  // CVehicle::m_apPassengers[0] (bikes and quads lift the camera)
    std::int32_t towedEntity{-1};         // CVehicle +0x4C8 as a CollisionWorld index (-1 none)
    bool hasDriver{true};                 // CVehicle::m_pDriver
    // The first-person camera's dummy (Process_1stPerson): the model's m_avDummyPos[4]
    // (ped_frontseat) for every vehicle type but boats, m_avDummyPos[0] for boats.
    Vector3 firstPersonDummy{};
};

// The CARCAM_SET row Process_FollowCar_SA uses (0x524624..0x5246C6): 0 car, 1 bike or quad,
// 2 helicopter (and a Hydra with its nozzle at 3000 or more), 3 plane (the Vortex is 0), 4 boat,
// 5 RC car, 6 RC helicopter.
SA_CORE_API std::int32_t FollowCarCameraType(const FollowCarVehicle& vehicle);

struct FollowCarInputs {
    float timeStep{1.f};                  // CTimer::ms_fTimeStep
    std::uint32_t timeInMilliseconds{};
    bool useMouse3rdPerson{true};         // CCamera::m_bUseMouse3rdPerson
    float mouseX{}, mouseY{};             // CPad::NewMouseControllerState X / Y
    float mouseAccelHorizontal{0.0025f};  // CCamera::m_fMouseAccelHorzntl
    bool enableMouseSteering{};           // CVehicle::m_bEnableMouseSteering (0xC1CC02)
    bool enableMouseFlying{};             // CVehicle::m_bEnableMouseFlying (0xC1CC03), helicopters and planes
    // CCamera::ApplyVehicleCameraTweaks (0x50A480): 1, 1, 0 for every model but rcgoblin.
    float tweakDistance{1.f}, tweakAltitude{1.f}, tweakAngle{};
    bool lookingAtVector{};               // TheCamera +0x28 (0xB6F050)
    bool transitionState{};               // CCamera::m_bTransitionState
    bool justSwitched{};                  // CCamera::m_bJust_Switched
    std::int32_t cameraMode{18};          // gCameraMode (0x8CC388), MODE_CAM_ON_A_STRING
    // CCam::m_nMode: 18 MODE_CAM_ON_A_STRING, or 3 MODE_BEHINDCAR, which CCamera::CamControl
    // gives a train (+0x590 = 6, 0x528148). CCam::Process sends both to Process_FollowCar_SA
    // (jump table 0x527F4C), and CCam::LookBehind and LookRight (0x5206A7, 0x520E59) take both
    // as car modes; only their distances differ (FollowCameraLook.cpp).
    std::int32_t mode{18};
    // Not in the executable: 0x524FD7's divisor is the time step below 1 too (see
    // FollowCameraInputs::followRateFix).
    bool followRateFix{};
};

}

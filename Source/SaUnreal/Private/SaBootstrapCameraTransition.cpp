// Presentation boundary for the camera's flight between modes. CCamera::StartTransition and
// the blend of CCamera::Process live in SaGameCore, read from the 1.0 US executable
// (docs/notes/camera-transition.ru.md).
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaVehicleSession.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCameraTransition, Log, All);

namespace {

// CWorld::ProcessLineOfSight as CCamera::Process calls it (0x52C5A9): buildings and objects,
// with the see-through and the camera-ignore checks.
class FSaCameraTransitionWorld final : public sa::CameraTransitionWorld
{
public:
    explicit FSaCameraTransitionWorld(sa::CollisionWorld& InCollision) : Collision(InCollision)
    {
    }
    bool ProcessLineOfSight(const sa::Vector3& Origin, const sa::Vector3& Target, sa::Vector3& Point) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.objects = true;
        Query.seeThroughCheck = true;
        Query.cameraIgnoreCheck = true;
        sa::ColPoint Hit;
        std::int32_t Entity = -1;
        if (!Collision.ProcessLineOfSight(Origin, Target, Hit, Entity, Query))
        {
            return false;
        }
        Point = Hit.point;
        return true;
    }

private:
    sa::CollisionWorld& Collision;
};

}

void ASaBootstrapGameMode::InitCameraTransition()
{
    const TCHAR* CommandLine = SaCommandLine();
    bCameraNoTransition = FParse::Param(CommandLine, TEXT("SaCameraNoTransition"));
    bCameraBetaLog = FParse::Param(CommandLine, TEXT("SaCameraBetaLog"));
    FParse::Value(CommandLine, TEXT("SaCameraAimToggle="), CameraAimToggleMs);
    if (bCameraNoTransition)
    {
        UE_LOG(LogSaCameraTransition, Display, TEXT("Camera transition: off (-SaCameraNoTransition), modes switch at once."));
    }
    // The follow cameras run once per drawn frame (docs/notes/frame-camera.ru.md). Below a time
    // step of 1 (above 50 FPS) the executable divides their turn behind the target by 1, not by
    // the step (0x52381D, 0x524FD7): at 450 FPS the car camera swings back behind a turning car
    // about fifteen times slower than at 30 FPS (bug 47, tests/follow_car_frame_rate.cpp). By
    // default the port divides by the step at any rate (a deviation, as HighFpsFixes'
    // followCameraRate): the camera behaves as the executable's at 30 FPS. -SaCameraFollowRateExe
    // keeps the executable's divisor.
    bCameraFollowRateFix = !FParse::Param(CommandLine, TEXT("SaCameraFollowRateExe"));
    // -SaCameraWallCheck: count the vehicle camera frames with a wall between the vehicle and the
    // camera (CheckVehicleCameraWall, bug 12).
    bCameraWallCheck = FParse::Param(CommandLine, TEXT("SaCameraWallCheck"));
    // The smoothing of the camera's target (0x5274B3, always on while aiming): the executable
    // skips it below a time step of 0.2 and divides its speed by max(1, step), so above 50 FPS the
    // target lags a moving ped and with frame times around 4 ms it flickers (HighFpsFixes'
    // aimCameraShake pins the camera's step at 1, which also covers it). -SaSmoothAimStrafe
    // runs it at any step and divides by the step itself (a deviation, the executable's own
    // formula at 50 FPS or fewer).
    bSmoothAimStrafe = FParse::Param(CommandLine, TEXT("SaSmoothAimStrafe"));
    UE_LOG(LogSaCameraTransition, Display, TEXT("Camera target smoothing: %s."),
        bSmoothAimStrafe ? TEXT("at any time step, speed divided by the step (-SaSmoothAimStrafe, a deviation)")
                         : TEXT("as the executable's (skipped below a step of 0.2, speed divided by max(1, step))"));
    // The camera's clock: the executable's integer one, which adds each frame's truncated
    // milliseconds (CTimer::Update 0x561B10), or with -SaCameraSmoothClock the game clock of the
    // drawn moment (a deviation: transitions last their time at any frame rate).
    bCameraSmoothClock = FParse::Param(CommandLine, TEXT("SaCameraSmoothClock"));
    UE_LOG(LogSaCameraTransition, Display, TEXT("Camera clock: %s."),
        bCameraSmoothClock ? TEXT("the drawn moment's game time (-SaCameraSmoothClock, a deviation)")
                           : TEXT("the frame's truncated milliseconds, as CTimer::Update"));
    UE_LOG(LogSaCameraTransition, Display, TEXT("Follow camera: once per drawn frame; turn-behind rate %s."),
        bCameraFollowRateFix ? TEXT("divided by the time step at any frame rate, as the executable's at 30 FPS (a deviation; -SaCameraFollowRateExe for the executable's)")
                             : TEXT("as the executable's (max(1, time step): slower above 50 FPS, -SaCameraFollowRateExe)"));
}

bool ASaBootstrapGameMode::CameraAimToggleHeld() const
{
    // -SaCameraAimToggle=<ms>: the aim button is held every other period (unattended checks).
    return CameraAimToggleMs > 0.f && (static_cast<int64>(ElapsedMilliseconds / CameraAimToggleMs) & 1) != 0;
}

bool ASaBootstrapGameMode::BeginCameraMode(int16 Mode, sa::FollowCameraState& Camera)
{
    const int16 Old = ActiveCameraMode;
    ActiveCameraMode = Mode;
    sa::CameraTransitionState& State = CamTransition.State();
    // The first camera, a camera that jumped (a teleport cleared the drawn pose) and the
    // option show the new mode at once.
    if (Old < 0 || bCameraNoTransition || !CameraCurrent.bValid)
    {
        State.transitionState = false;
        State.doingSpecialInterPolation = false;
        return false;
    }
    // CCamera::CamControl (0x52AEC8): a new mode starts a transition; while one still runs,
    // the next starts from where the blended view is (0x52B1C3). The jump cuts of the
    // first-person modes, the garages and the syphon filter's wait are not ported.
    if (State.transitionState)
    {
        State.doingSpecialInterPolation = true;
    }
    sa::CameraTransitionStart Start;
    Start.newMode = Mode;
    Start.oldMode = Old;
    Start.timeInMilliseconds = CameraTimeMs;
    Start.cam = ActiveCameraView;
    Start.horizontalAngle = ActiveCameraBeta;
    Start.targetIsPed = Old != sa::cam_mode::CamOnAString;
    Start.justCameOutOfGarage = bCameraJustCameOutOfGarage; // CamControl's flag this frame (bug 253)
    Start.playerForward = PedPhysics.matrix.forward;
    const sa::CameraTransitionStartResult Result = CamTransition.StartTransition(Start);
    if (Result.camInit)
    {
        // CCam::Init on the camera, its horizontal angle kept.
        sa::InitFollowCameraCam(Camera);
        Camera.beta = Result.horizontalAngle;
    }
    if (Result.transitionBetaSet && !bLoggedTransitionBeta)
    {
        bLoggedTransitionBeta = true;
        UE_LOG(LogSaCameraTransition, Warning,
            TEXT("Camera transition: m_fTransitionBeta (between the ped and the car camera) is not ported; each keeps its own angle."));
    }
    UE_LOG(LogSaCameraTransition, Display, TEXT("Camera transition: %d -> %d at %u ms, %u ms (%.2f/%.2f), look-at %u ms%s."),
        Old, Mode, State.timeTransitionStart, State.transitionDuration, State.fractionInterToStopMoving,
        State.fractionInterToStopCatchUp, State.transitionDurationTargetCoors,
        State.doingSpecialInterPolation ? TEXT(", from the running one") : TEXT(""));
    return true;
}

sa::FollowCameraOutputs ASaBootstrapGameMode::BlendCamera(const sa::FollowCameraOutputs& Out, const sa::FollowCameraState& Camera,
    const sa::Vector3& FrontBefore, bool bTargetIsVehicle, const sa::Vector3& TargetPosition)
{
    sa::CameraTransitionCam View;
    View.source = Out.source;
    View.targetCoorsForFudgeInter = Camera.targetCoorsForFudgeInter;
    View.up = Out.up;
    View.front = Out.front;
    View.fov = Out.fov;
    ActiveCameraView = View;
    ActiveCameraBeta = Camera.beta;
    CameraBlendWeight = 1.f;
    if (bCameraNoTransition)
    {
        return Out;
    }
    sa::CameraTransitionState& State = CamTransition.State();
    if (!CameraCurrent.bValid && State.transitionState)
    {
        // The player was moved: the camera jumps with it.
        State.transitionState = false;
        State.doingSpecialInterPolation = false;
    }
    const bool bWasFlying = State.transitionState;
    // The end of CCam::Process, then CCamera::Process's transition part.
    CamTransition.TrackCamera(View, Out.justSwitched);
    sa::CameraTransitionFrame Frame;
    Frame.timeInMilliseconds = CameraTimeMs;
    Frame.mode = ActiveCameraMode;
    Frame.cam = View;
    Frame.frontBefore = FrontBefore;
    Frame.justSwitched = Out.justSwitched;
    Frame.directionWasLooking = Camera.directionWasLooking;
    Frame.targetIsVehicle = bTargetIsVehicle;
    Frame.targetPosition = TargetPosition;
    Frame.camStairsForPlayer = Zones.CamStairsForPlayer();
    Frame.playerIsInGarage = CameraPlayerIsInGarage(); // no line of sight clamp through the door
    FSaCameraTransitionWorld World(Collision);
    const sa::CameraTransitionOutputs Blend = CamTransition.Process(Frame, &World);
    if (bWasFlying && !State.transitionState)
    {
        UE_LOG(LogSaCameraTransition, Display, TEXT("Camera transition: finished at %u ms."), Frame.timeInMilliseconds);
    }
    sa::FollowCameraOutputs Result = Out;
    Result.source = Blend.source;
    Result.front = Blend.front;
    Result.up = Blend.up;
    Result.fov = Blend.fov;
    Result.orientation = Blend.orientation;
    Result.justSwitched = Blend.justSwitched;
    if (Blend.nearClipSet)
    {
        Result.nearClipSet = true;
        Result.nearClip = Blend.nearClip;
    }
    CameraBlendWeight = Blend.cameraWeight;
    return Result;
}

sa::FollowCameraState& ASaBootstrapGameMode::PlayerFollowCamera()
{
    return PlayerInVehicle && VehicleSession ? VehicleSession->Camera.State() : PedCamera.State();
}

void ASaBootstrapGameMode::CameraRestoreWithJumpCut(const TCHAR* Why)
{
    // RestoreWithJumpCut picks MODE_FOLLOWPED on foot and MODE_CAM_ON_A_STRING in a car; the
    // host's CamControl picks the same from the player's state each frame. CamControl then
    // (0x52A2C7) restarts that camera and ends the transition (0x52A4AA: m_bTransitionState,
    // m_bDoingSpecialInterPolation). Its SetCameraDirectlyBehind call is skipped for both modes.
    sa::ApplyRestoreWithJumpCut(PlayerFollowCamera());
    CamTransition.State().transitionState = false;
    CameraPrevious.bValid = false;
    CameraCurrent.bValid = false;
    RequestCameraCut(TEXT("RestoreWithJumpCut"));
    UE_LOG(LogSaCameraTransition, Display, TEXT("Camera: RestoreWithJumpCut (%s): the follow camera restarts behind the player."), Why);
}

void ASaBootstrapGameMode::CameraSetBehindPlayer(const TCHAR* Why)
{
    sa::SetCameraDirectlyBehind(PlayerFollowCamera());
    UE_LOG(LogSaCameraTransition, Display, TEXT("Camera: SetCameraDirectlyBehindForFollowPed (%s)."), Why);
}

void ASaBootstrapGameMode::CameraReinitialiseForLoad()
{
    sa::FollowCameraState& Camera = PedCamera.State();
    // CCam::Init on Cams[0] (m_bResetStatics among them: the first step turns behind the ped).
    sa::InitFollowCameraCam(Camera);
    // CCamera::Init's own fields the port keeps in FollowCameraState.
    Camera.camDirectlyBehind = false;
    Camera.camDirectlyInFront = false;
    Camera.pedZoomBase = Camera.pedZoomTotal = Camera.pedZoomSmoothed = 0.f;
    Camera.carZoomBase = Camera.carZoomTotal = Camera.carZoomSmoothed = 0.f;
    CamTransition.State().transitionState = false;
    CameraPrevious.bValid = false;
    CameraCurrent.bValid = false;
    UE_LOG(LogSaCameraTransition, Display, TEXT("Camera: CCamera::Init for the load."));
}

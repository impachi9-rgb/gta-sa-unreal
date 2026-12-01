#include "SaBootstrapGameMode.h"

#include "CameraZoom.h"
#include "SaAudio.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"
#include "SaVehicleContent.h"

// The "change camera view" button (V / Home) of CCamera::CamControl (CameraZoom.h,
// docs/notes/follow-camera.ru.md): CPad's cycle edge is taken on the step that saw it and used
// by the next camera frame (the cameras run every drawn frame); the cull zone check, the ped
// and car zoom, the first-person car view and the frontend click.
DEFINE_LOG_CATEGORY_STATIC(LogSaCameraView, Log, All);

void ASaBootstrapGameMode::LatchCameraCycle()
{
    // CPad 0 as CPad::Update leaves it this step: OldState is the previous step's state, on
    // foot or in a vehicle (PedPad is updated on foot only, bug 174), sa::CameraCycleLatch.
    CameraCycle.Step(StepPadState, PedPad.mode, PedPad.disablePlayerControls);
}

sa::PadInput ASaBootstrapGameMode::TakeCameraCyclePad()
{
    // A pad without an edge when no step saw one since the last camera frame: CamControl runs
    // every frame, the pad changes only on steps.
    return CameraCycle.Take();
}

sa::CameraZoomConditions ASaBootstrapGameMode::CameraZoomConditionsNow() const
{
    sa::CameraZoomConditions C;
    C.replayPlayback = false; // CReplay is not ported
    C.wideScreenOn = (CutscenePlayer && CutscenePlayer->Core().WideScreen()) || (ScriptWorld && ScriptWorld->WideScreen());
    C.failedCullZoneTest = CameraCull.failedCullZoneTestPreviously;
    // m_bFirstPersonBeingUsed is the pad's first-person look (not ported); the first-person
    // weapons are other modes.
    C.firstPersonBeingUsed = false;
    // m_bLookingAtPlayer: off while a script camera holds the view.
    FVector Location;
    FRotator Rotation;
    float Fov = 0.f;
    C.lookingAtPlayer = !(ScriptWorld && ScriptWorld->CameraView(Location, Rotation, Fov));
    C.whoIsInControlOfTheCamera = 0;
    C.coopGame = false;
    C.disableFirstPersonInCar = false; // set only by script commands that are not ported
    return C;
}

void ASaBootstrapGameMode::BeginCameraControl(sa::PadInput& OutCyclePad)
{
    // CamControl 0x52802D: the cull zone check, every frame whatever the target.
    CameraCull.Update(Zones.CamCloseInForPlayer());
    OutCyclePad = TakeCameraCyclePad();
    CameraModeBeforeControl = ActiveCameraMode;
}

void ASaBootstrapGameMode::CameraZoomPed(const sa::PadInput& CyclePad, float TimeStep)
{
    sa::FollowCameraState& Camera = PedCamera.State();
    const std::uint32_t Before = Camera.pedZoom;
    Camera.pedZoom = sa::CyclePedZoom(CyclePad, Camera.pedZoom, CameraZoomConditionsNow());
    if (Camera.pedZoom != Before)
    {
        UE_LOG(LogSaCameraView, Display, TEXT("Camera view: on foot zoom %u -> %u."), Before, Camera.pedZoom);
    }
    PedCamera.UpdatePedZoom(0, TimeStep, CameraCull.failedCullZoneTestPreviously);
}

bool ASaBootstrapGameMode::CameraZoomCar(const sa::PadInput& CyclePad, std::int32_t Appearance, float TimeStep,
    sa::FollowCameraState& SessionCamera)
{
    // TheCamera's car zoom lives with the ped camera (one CCamera); the vehicle session's camera
    // takes it for the frame.
    sa::FollowCameraState& Camera = PedCamera.State();
    const std::int32_t Before = Camera.carZoom;
    Camera.carZoom = sa::CycleCarZoom(CyclePad, Camera.carZoom, CameraZoomConditionsNow());
    if (Camera.carZoom != Before)
    {
        UE_LOG(LogSaCameraView, Display, TEXT("Camera view: vehicle zoom %d -> %d."), Before, Camera.carZoom);
    }
    std::int32_t ArrPos = 0;
    sa::GetArrPosForVehicleType(Appearance, ArrPos);
    SessionCamera.carZoom = Camera.carZoom;
    SessionCamera.carZoomBase = Camera.carZoomBase;
    SessionCamera.carZoomTotal = Camera.carZoomTotal;
    SessionCamera.carZoomSmoothed = Camera.carZoomSmoothed;
    sa::FollowCamera Zoom;
    Zoom.State() = SessionCamera;
    // CGarages: the player is never in a garage camera zone (not ported).
    const bool bFirstPerson = Zoom.UpdateCarZoom(ArrPos, false, CameraCull.failedCullZoneTestPreviously, TimeStep);
    SessionCamera.carZoomBase = Camera.carZoomBase = Zoom.State().carZoomBase;
    SessionCamera.carZoomTotal = Camera.carZoomTotal = Zoom.State().carZoomTotal;
    SessionCamera.carZoomSmoothed = Camera.carZoomSmoothed = Zoom.State().carZoomSmoothed;
    // Car zoom 5 is the cinematic camera (StepObbeCamera in SaBootstrapObbeCamera.cpp).
    return bFirstPerson;
}

void ASaBootstrapGameMode::EndCameraControl(const sa::PadInput& CyclePad)
{
    // CamControl 0x52B6BC: the frontend click of the camera button, when the view changed or
    // the follow cameras run.
    const int16 Mode = ActiveCameraMode;
    if (!CyclePad.CycleCameraModeJustDown())
    {
        return;
    }
    if (CameraModeBeforeControl == Mode && Mode != sa::cam_mode::FollowPed && Mode != sa::cam_mode::CamOnAString)
    {
        return;
    }
    const sa::CameraZoomConditions C = CameraZoomConditionsNow();
    if (C.replayPlayback || !(C.lookingAtPlayer || C.whoIsInControlOfTheCamera == 2) || C.wideScreenOn)
    {
        return;
    }
    UE_LOG(LogSaCameraView, Display, TEXT("Camera view: frontend click (event 0x20), mode %d."), Mode);
    if (Audio)
    {
        Audio->MenuEvents({0x20});
    }
}

void ASaBootstrapGameMode::LogUnportedCameraView(const sa::FollowCameraOutputs& Out, bool bBike, bool bBoat, bool bWanted)
{
    if (Out.wheelCamSkipped && !bLoggedWheelCam)
    {
        bLoggedWheelCam = true;
        UE_LOG(LogSaCameraView, Display,
            TEXT("Camera view: Process_1stPerson tries CCam::Process_WheelCam in the first 3 s of game time; not ported."));
    }
    if (Out.boatDriverHeadSkipped && !bLoggedBoatHead)
    {
        bLoggedBoatHead = true;
        UE_LOG(LogSaCameraView, Display, TEXT("Camera view: a boat's side look from the driver's head is not ported."));
    }
    if (bWanted && (bBike || bBoat) && !bLoggedBikeFirstPerson)
    {
        bLoggedBikeFirstPerson = true;
        UE_LOG(LogSaCameraView, Display,
            TEXT("Camera view: the first-person view of a %s is not ported; the vehicle camera is drawn."),
            bBike ? TEXT("bike") : TEXT("boat"));
    }
}

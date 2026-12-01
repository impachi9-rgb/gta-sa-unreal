#include "SaBootstrapGameMode.h"

#include "ObbeCamera.h"
#include "SaVehicle.h"
#include "SaVehicleContent.h"
#include "WorldRenderer.h"

// The vehicle cinematic camera (car zoom 5, CCamera::m_bObbeCinematicCarCamOn): the core's
// ObbeCamera.h fed once per drawn frame from the player's car and the collision world, drawn
// with a jump cut. docs/notes/obbe-camera.ru.md.
DEFINE_LOG_CATEGORY_STATIC(LogSaObbeCamera, Log, All);

namespace {

// The world queries of the cinematic camera on the host's collision world, water and drawn camera.
class FObbeWorld final : public sa::ObbeCameraWorld
{
public:
    sa::CollisionWorld& Collision;
    const sa::WaterLevel* Water{};
    sa::WaterWaveInputs Waves{};
    std::int32_t IgnoreEntity{-1};
    sa::CameraFrustum Frustum;
    sa::Vector3 VehicleCentre{};
    float VehicleRadius{};

    explicit FObbeWorld(sa::CollisionWorld& InCollision) : Collision(InCollision) {}

    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override
    {
        sa::CollisionWorld::Query Query; // buildings only
        return Collision.GetIsLineOfSightClear(From, To, Query);
    }
    float FindGroundZFor3DCoord(float X, float Y, float Z, bool& bFound) override
    {
        return Collision.FindGroundZFor3DCoord({X, Y, Z}, &bFound);
    }
    float FindRoofZFor3DCoord(float X, float Y, float Z, bool& bFound) override
    {
        return Collision.FindRoofZFor3DCoord(X, Y, Z, &bFound);
    }
    bool GetWaterLevel(float X, float Y, float Z, float& Level) override
    {
        return Water && Water->GetWaterLevel({X, Y, Z}, Level, true, Waves);
    }
    bool PlayerVehicleOnScreen() override
    {
        // CEntity::GetIsOnScreen: the bounding sphere against the last drawn camera.
        return Frustum.IsSphereVisible(VehicleCentre, VehicleRadius);
    }
    bool SphereTouchesBuildingsOrVehicles(const sa::Vector3& Centre, float Radius) override
    {
        sa::CollisionWorld::Query Query;
        Query.vehicles = true;
        return Collision.TestSphereAgainstWorld(Centre, Radius, -1, Query) >= 0;
    }
    bool LineHitsBuildingsOrVehicles(const sa::Vector3& From, const sa::Vector3& To) override
    {
        sa::CollisionWorld::Query Query;
        Query.vehicles = true;
        sa::ColPoint Point;
        std::int32_t Entity = -1;
        const std::int32_t Saved = Collision.ignoreEntity;
        Collision.ignoreEntity = IgnoreEntity;
        const bool bHit = Collision.ProcessLineOfSight(From, To, Point, Entity, Query);
        Collision.ignoreEntity = Saved;
        return bHit;
    }
    bool AnyLampPostInRange(const sa::Vector3& Centre, float Radius) override
    {
        // CWorld::FindObjectsInRange over lamp posts: the host's objects are not searched (see the note).
        (void)Centre;
        (void)Radius;
        return false;
    }
};

}

int16 ASaBootstrapGameMode::StepObbeCamera(const FCameraTick& Tick, const sa::FollowCarVehicle& Target)
{
    const sa::VehiclePhysicsState& Car = Vehicle->Physics();
    const FSaVehicleModel& Model = Vehicle->Model();
    const sa::TimerState& Time = Tick.bInterpolated ? FrameTimer.State() : Timer.State();
    sa::ObbeCameraInputs In;
    In.timeMs = Tick.TimeInMilliseconds;
    In.frameCounter = Time.frameCounter;
    In.timeStepNonClipped = Time.timeStepNonClipped;
    In.rightStickX = StepPadState.rightStickX;
    In.inVehicle = true;
    In.vehicleIsBoat = Model.Boat;
    In.targetIsSkimmer = Car.modelId == 460;
    In.playerCoors = Target.matrix.position;
    In.playerSpeed = Car.moveSpeed;
    In.wantedLevel = PlayerWantedLevel();
    In.vehicleForward = Target.matrix.forward;
    // The vehicle pool for the cop car cameras (7, 8) is not passed: they find no car.
    In.vehicles = nullptr;
    In.targetIsVehicle = true;
    In.targetPosition = Target.matrix.position;
    In.targetRight = Target.matrix.right;
    In.targetForward = Target.matrix.forward;
    In.targetUp = Target.matrix.up;
    In.targetMoveSpeed = Car.moveSpeed;
    In.cameraSource = DrawnCameraSet ? DrawnCameraPosition : Target.matrix.position;

    FObbeWorld World(Collision);
    World.Water = WaterLoaded ? &Water : nullptr;
    const sa::WeatherState& Weather = GameWeather.State();
    World.Waves = sa::WaterWaveInputs{Tick.TimeInMilliseconds, 0, Weather.wavyness, Weather.sunGlare};
    World.IgnoreEntity = Vehicle->PedWorldEntity;
    const sa::Vector3 Forward = DrawnCameraForward;
    const sa::Vector3 Up = DrawnCameraUp;
    const sa::Vector3 Right{Forward.y * Up.z - Forward.z * Up.y, Forward.z * Up.x - Forward.x * Up.z,
                            Forward.x * Up.y - Forward.y * Up.x};
    FVector2D ViewportSize(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(ViewportSize);
    }
    World.Frustum = sa::CameraFrustum::Make(In.cameraSource, Right, Forward, Up, CameraCurrent.Fov,
        static_cast<std::int32_t>(ViewportSize.X), static_cast<std::int32_t>(ViewportSize.Y),
        GNearClippingPlane / 100.f, 2000.f);
    const sa::Matrix& M = Target.matrix;
    const sa::Vector3& C = Car.collision.sphereCentre;
    World.VehicleCentre = {M.right.x * C.x + M.forward.x * C.y + M.up.x * C.z + M.position.x,
                           M.right.y * C.x + M.forward.y * C.y + M.up.y * C.z + M.position.y,
                           M.right.z * C.x + M.forward.z * C.y + M.up.z * C.z + M.position.z};
    World.VehicleRadius = Car.collision.sphereRadius;

    const int32 IndexBefore = ObbeCamera.index;
    sa::ProcessObbeCinemaCameraCar(ObbeCamera, In, World, Random);
    sa::ProcessObbeActiveCam(ObbeCamera, In, World, Random);
    if (ObbeCamera.index != IndexBefore)
    {
        UE_LOG(LogSaObbeCamera, Display, TEXT("Cinematic camera: table %d (obbe mode %d), camera mode %d."),
            ObbeCamera.index, ObbeCamera.index >= 0 ? sa::kObbeCarModes[ObbeCamera.index] : -1, ObbeCamera.view.camMode);
    }
    if (ObbeCamera.helpMessage && Interface)
    {
        // CHud::SetHelpMessage(TheText.Get("CINCAM"), true, false, false).
        Interface->Help.SetHelpMessage(Interface->GetText("CINCAM"), true, false, false, Interface->HelpBlockers);
    }
    if (ObbeCamera.dw.lampPostPathSkipped && !bLoggedLampPostCamera)
    {
        bLoggedLampPostCamera = true;
        UE_LOG(LogSaObbeCamera, Display, TEXT("Cinematic camera: the lamp post cameras (CamMan, Birdy) are not ported."));
    }
    if (!bLoggedObbeUnported)
    {
        bLoggedObbeUnported = true;
        UE_LOG(LogSaObbeCamera, Display,
            TEXT("Cinematic camera: not ported: the lamp post cameras (CCam::Process_DW_CamManCam, Process_DW_BirdyCam: no lamp post is found), the cop car cameras (the vehicle pool is not passed)."));
    }
    return ObbeCamera.view.camMode;
}

bool ASaBootstrapGameMode::DrawObbeCameraView(int16 CamMode, const sa::Vector3& Target)
{
    const sa::ObbeCameraView& View = ObbeCamera.view;
    if ((CamMode != sa::obbe_cam_mode::Fixed && CamMode != sa::obbe_cam_mode::DwHeliChase) || !View.viewValid)
    {
        if ((CamMode == sa::obbe_cam_mode::CamOnAString || CamMode == sa::obbe_cam_mode::WheelCam) && !bLoggedObbeCopCamera)
        {
            bLoggedObbeCopCamera = true;
            UE_LOG(LogSaObbeCamera, Display, TEXT("Cinematic camera: a cop car camera (mode %d) is not drawn; the car camera is."), CamMode);
        }
        return false;
    }
    // TakeControl with JUMP_CUT: a new view starts without a transition or interpolation.
    const bool bCut = ActiveCameraMode != CamMode || ObbeCamera.index != ObbeDrawnIndex;
    ActiveCameraMode = CamMode;
    ObbeDrawnIndex = ObbeCamera.index;
    if (bCut)
    {
        CamTransition.State().transitionState = false;
    }
    sa::FollowCameraOutputs Out;
    Out.source = View.source;
    Out.front = View.front;
    Out.up = View.up;
    Out.fov = View.fov;
    Out.justSwitched = bCut; // TakeControl(..., JUMP_CUT) sets m_bJust_Switched
    PushCameraPose(Out, Target, 1);
    // RwCameraSetNearClipPlane of this code (0.15 for the fixed views, 0.4 in Finalise_DW_CineyCams),
    // m_fNearClipScript while m_bUseNearClipScript is on (CCamera::Process applies it).
    if (View.useNearClipScript)
    {
        CameraCurrent.NearClip = View.nearClipScript;
    }
    else if (View.nearClip > 0.f)
    {
        CameraCurrent.NearClip = View.nearClip; // the RenderWare camera keeps the last value
    }
    if (bCut)
    {
        CameraPrevious = CameraCurrent;
    }
    return true;
}

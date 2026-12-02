#include "SaLocalPlayer.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SceneView.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCameraCut, Log, All);

namespace
{
struct FCameraCutOptions
{
    bool bOff = false;      // -SaNoCameraCut: no cut is signalled (Unreal's own 45/75 degree resets remain)
    bool bLog = false;      // -SaCameraCutLog: one line per cut
    double CosDegrees = 0;  // cos of -SaCameraCutDegrees= (30 by default)
    double Centimetres = 0; // -SaCameraCutMetres= (20 by default), in Unreal units
};

const FCameraCutOptions& CameraCutOptions()
{
    static TSaPerRunOnce<FCameraCutOptions> Once;
    return Once.Get([]
    {
        FCameraCutOptions O;
        O.bOff = FParse::Param(SaCommandLine(), TEXT("SaNoCameraCut"));
        O.bLog = FParse::Param(SaCommandLine(), TEXT("SaCameraCutLog"));
        double Degrees = 30.0, Metres = 20.0;
        FParse::Value(SaCommandLine(), TEXT("SaCameraCutDegrees="), Degrees);
        FParse::Value(SaCommandLine(), TEXT("SaCameraCutMetres="), Metres);
        O.CosDegrees = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Degrees, 0.0, 180.0)));
        O.Centimetres = Metres * 100.0;
        UE_LOG(LogSaCameraCut, Display, TEXT("Camera cut: %s (a drawn view turned over %.0f degrees or moved over %.1f m since the last one, or a jump the game asked for)."),
            O.bOff ? TEXT("off (-SaNoCameraCut)") : TEXT("on"), Degrees, Metres);
        return O;
    });
}
}

FSceneView* USaLocalPlayer::CalcSceneView(FSceneViewFamily* ViewFamily, FVector& OutViewLocation, FRotator& OutViewRotation,
                                          FViewport* Viewport, FViewElementDrawer* ViewDrawer, int32 StereoViewIndex)
{
    FSceneView* View = Super::CalcSceneView(ViewFamily, OutViewLocation, OutViewRotation, Viewport, ViewDrawer, StereoViewIndex);
    UWorld* World = GetWorld();
    ASaBootstrapGameMode* Mode = World ? World->GetAuthGameMode<ASaBootstrapGameMode>() : nullptr;
    if (!View || !Mode)
    {
        return View;
    }
    // Bug 336: Unreal culls a primitive by the last frame's occlusion (hardware queries, HZB) and
    // TSR blends in the last frame's picture. It resets both by itself only past 45 degrees
    // (GEngine->CameraRotationThreshold, occlusion) and 75 degrees or 100 m (TSR and motion
    // vectors). A jump the game makes in one frame (look behind and its release, a jump cut, a
    // cutscene's shot change) is marked a camera cut here instead, on that frame only:
    // everything in the new frustum is drawn and the history starts again. Ordinary turning
    // stays below the threshold and keeps the history.
    const FCameraCutOptions& Options = CameraCutOptions();
    const TCHAR* Asked = Mode->TakeCameraCut();
    const uint32 Run = SaRunGeneration();
    if (Run != CutCheckRun)
    {
        CutCheckRun = Run;
        bCutCheckValid = false;
        CameraCuts = 0;
    }
    const FVector Forward = View->ViewRotation.Vector();
    const FVector Location = View->ViewLocation;
    const uint64 Frame = View->Family ? View->Family->FrameNumber : GFrameCounter;
    // Once per drawn frame: a second view of the same frame compares with the same last one.
    if (Frame != LastCutCheckFrame || !bCutCheckValid)
    {
        const double Cos = bCutCheckValid ? FVector::DotProduct(Forward, LastCutCheckForward) : 1.0;
        const double Moved = bCutCheckValid ? FVector::Distance(Location, LastCutCheckLocation) : 0.0;
        const TCHAR* Why = Asked;
        if (!Why && bCutCheckValid && Cos < Options.CosDegrees)
        {
            Why = TEXT("turn");
        }
        if (!Why && bCutCheckValid && Moved > Options.Centimetres)
        {
            Why = TEXT("move");
        }
        if (Why && !Options.bOff)
        {
            View->bCameraCut = true;
            ++CameraCuts;
            if (Options.bLog)
            {
                UE_LOG(LogSaCameraCut, Display, TEXT("Camera cut %d (%s): frame %llu, turned %.1f degrees, moved %.2f m."), CameraCuts,
                    Why, static_cast<unsigned long long>(Frame), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cos, -1.0, 1.0))),
                    Moved / 100.0);
            }
        }
        LastCutCheckFrame = Frame;
        LastCutCheckForward = Forward;
        LastCutCheckLocation = Location;
        bCutCheckValid = true;
    }
    return View;
}

bool USaLocalPlayer::GetProjectionData(FViewport* Viewport, FSceneViewProjectionData& ProjectionData,
                                       int32 StereoViewIndex) const
{
    if (!Super::GetProjectionData(Viewport, ProjectionData, StereoViewIndex))
    {
        return false;
    }
    const UWorld* World = GetWorld();
    const ASaBootstrapGameMode* Mode = World ? World->GetAuthGameMode<ASaBootstrapGameMode>() : nullptr;
    if (!Mode)
    {
        return true;
    }
    // RenderWare's view window: CDraw::ms_fFOV is the horizontal angle of the whole picture, and
    // the window's height is its width over the menu's aspect ratio. Unreal does not keep the
    // camera's FOV as the horizontal angle on every viewport shape (on 16:9 the picture came
    // out about 85 degrees wide for a 70 degree camera, so the ported CRenderer, which culls
    // with the game's angle, hid objects near the picture's sides), so both scales are set
    // here: M[0][0] = 1 / tan(FOV / 2), M[1][1] = aspect * M[0][0].
    FMatrix& M = ProjectionData.ProjectionMatrix;
    const APlayerController* Controller = GetPlayerController(World);
    if (M.M[3][3] == 0.f && M.M[0][0] > 0.f && Controller && Controller->PlayerCameraManager)
    {
        const float HalfFov = FMath::DegreesToRadians(Controller->PlayerCameraManager->GetFOVAngle() * 0.5f);
        M.M[0][0] = 1.f / FMath::Tan(HalfFov);
        M.M[1][1] = M.M[0][0] * Mode->DrawAspectRatio();
    }
    // RwCameraSetNearClipPlane of the game's camera (the first-person weapon modes): Unreal's
    // reversed-Z projection keeps the near plane in M[3][2] (infinite far plane, M[2][2] = 0)
    // or as n / (n - f) and -f n / (n - f).
    const float NearClip = Mode->DrawNearClip() * 100.f;
    if (NearClip > 0.f && M.M[3][3] == 0.f)
    {
        if (M.M[2][2] == 0.f)
        {
            M.M[3][2] = NearClip;
        }
        else
        {
            const double Far = -M.M[3][2] / M.M[2][2];
            M.M[2][2] = NearClip / (NearClip - Far);
            M.M[3][2] = -Far * NearClip / (NearClip - Far);
        }
    }
    return true;
}

#include "SaLocalPlayer.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "SaBootstrapGameMode.h"
#include "SceneView.h"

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

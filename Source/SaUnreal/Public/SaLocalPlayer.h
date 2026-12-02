#pragma once

#include "CoreMinimal.h"
#include "Engine/LocalPlayer.h"

#include "SaLocalPlayer.generated.h"

// The RenderWare camera of a fullscreen video mode (CameraSize, app_camera.cpp): the view window
// is tan(FOV / 2) wide and that over CDraw::ms_fAspectRatio high, whatever the screen's shape.
// A 4:3 picture on a 16:9 screen is therefore stretched, as the PC game draws it.
//
// Camera cuts (bug 336, ADR 0173): a drawn view the game mode asked to cut
// (ASaBootstrapGameMode::RequestCameraCut) or one that turned or moved too far since the last
// drawn view is marked FSceneView::bCameraCut, so Unreal draws everything in the new frustum
// instead of trusting the last frame's occlusion and temporal history.
UCLASS()
class SAUNREAL_API USaLocalPlayer : public ULocalPlayer
{
    GENERATED_BODY()

public:
    virtual bool GetProjectionData(FViewport* Viewport, FSceneViewProjectionData& ProjectionData,
                                   int32 StereoViewIndex = INDEX_NONE) const override;
    virtual FSceneView* CalcSceneView(FSceneViewFamily* ViewFamily, FVector& OutViewLocation, FRotator& OutViewRotation,
                                      FViewport* Viewport, FViewElementDrawer* ViewDrawer = nullptr,
                                      int32 StereoViewIndex = INDEX_NONE) override;

private:
    FVector LastCutCheckLocation = FVector::ZeroVector;
    FVector LastCutCheckForward = FVector::XAxisVector;
    uint64 LastCutCheckFrame = 0;
    uint32 CutCheckRun = 0;
    bool bCutCheckValid = false;
    int32 CameraCuts = 0;
};

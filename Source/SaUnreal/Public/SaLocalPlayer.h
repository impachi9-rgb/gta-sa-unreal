#pragma once

#include "CoreMinimal.h"
#include "Engine/LocalPlayer.h"

#include "SaLocalPlayer.generated.h"

// The RenderWare camera of a fullscreen video mode (CameraSize, app_camera.cpp): the view window
// is tan(FOV / 2) wide and that over CDraw::ms_fAspectRatio high, whatever the screen's shape.
// A 4:3 picture on a 16:9 screen is therefore stretched, as the PC game draws it.
UCLASS()
class SAUNREAL_API USaLocalPlayer : public ULocalPlayer
{
    GENERATED_BODY()

public:
    virtual bool GetProjectionData(FViewport* Viewport, FSceneViewProjectionData& ProjectionData,
                                   int32 StereoViewIndex = INDEX_NONE) const override;
};

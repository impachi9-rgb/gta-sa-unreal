#pragma once

// The camera drawn this frame as CCamera's frustum (as UpdateRenderer builds it) and
// CCamera::FindCamFOV: the Unreal camera's horizontal FOV, which the GTA cameras set. False
// without a player camera (SaBootstrapPickups.cpp).
#include "CoreMinimal.h"

#include "TimeCycle.h"

class UWorld;
namespace sa {
class CameraFrustum;
}

bool SaCameraView(const UWorld* World, const sa::Vector3& Position, const sa::Vector3& Forward, const sa::Vector3& Up,
    sa::CameraFrustum& Frustum, float& Fov);

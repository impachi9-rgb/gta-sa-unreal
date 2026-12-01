#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"

#include "SaHud.generated.h"

// Draws the game's interface (FSaInterface) after the 3D scene, as Render2dStuff does.
UCLASS()
class SAUNREAL_API ASaHud : public AHUD
{
    GENERATED_BODY()

public:
    void DrawHUD() override;
};

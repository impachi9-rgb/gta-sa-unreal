#include "SaHud.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "SaBootstrapGameMode.h"
#include "SaGraphicsOptions.h"

void ASaBootstrapGameMode::DrawFpsOverlay(UCanvas* Target) const
{
    if (!bFpsOverlay || FpsText.IsEmpty() || !Target || !GEngine)
    {
        return;
    }
    // A crisp panel instead of the engine's debug message: the font at its own size (scaling a
    // bitmap font blurs it), scaled only by whole steps with the screen height, white on a
    // translucent dark box with a thin shadow.
    // The large engine font (about twice the medium one the panel first used), at its own size.
    UFont* Font = GEngine->GetLargeFont();
    const float Scale = FMath::Max(1.f, FMath::FloorToFloat(Target->ClipY / 2160.f));
    // A second line gives where the screenshot was taken: the player's position and the drawn
    // camera's position and direction, in the game's coordinates (metres, z up). The heading is
    // the game's (0 = north, +y; 90 = west), the pitch positive upwards.
    const sa::Vector3& P = PedPhysics.matrix.position;
    const sa::Vector3& C = DrawnCameraPosition;
    const sa::Vector3& F = DrawnCameraForward;
    float Heading = FMath::RadiansToDegrees(FMath::Atan2(-F.x, F.y));
    if (Heading < 0.f)
    {
        Heading += 360.f;
    }
    const float Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(F.z, -1.f, 1.f)));
    const FString Where = FString::Printf(TEXT("CJ %.1f, %.1f, %.1f   camera %.1f, %.1f, %.1f   heading %.0f   pitch %.0f"),
        P.x, P.y, P.z, C.x, C.y, C.z, Heading, Pitch);
    const TArray<FString> Lines{FpsText, Where};
    float Width = 0, LineHeight = 0;
    for (const FString& Line : Lines)
    {
        float W = 0, H = 0;
        Target->StrLen(Font, Line, W, H);
        Width = FMath::Max(Width, W * Scale);
        LineHeight = FMath::Max(LineHeight, H * Scale);
    }
    const float Pad = 8.f * Scale;
    const FVector2D Origin(16.f * Scale, 16.f * Scale);
    FCanvasTileItem Box(Origin, FVector2D(Width + Pad * 2, LineHeight * Lines.Num() + Pad * 2), FLinearColor(0.f, 0.f, 0.f, 0.55f));
    Box.BlendMode = SE_BLEND_Translucent;
    Target->DrawItem(Box);
    for (int32 Index = 0; Index < Lines.Num(); ++Index)
    {
        FCanvasTextItem Text(Origin + FVector2D(Pad, Pad + LineHeight * Index), FText::FromString(Lines[Index]), Font,
            FLinearColor(0.92f, 0.96f, 1.f));
        Text.Scale = FVector2D(Scale, Scale);
        Text.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.8f), FVector2D(Scale, Scale));
        Target->DrawItem(Text);
    }
}

void ASaBootstrapGameMode::DrawGraphicsOptions(UCanvas* Target) const
{
    if (GraphicsOptions)
    {
        GraphicsOptions->Draw(Target);
    }
}

void ASaHud::DrawHUD()
{
    Super::DrawHUD();
    if (UWorld* World = GetWorld())
    {
        if (ASaBootstrapGameMode* Mode = World->GetAuthGameMode<ASaBootstrapGameMode>())
        {
            Mode->PrepareHelpBox();
            Mode->DrawPhotoFlash(Canvas);
            if (!Mode->PhotoHidesHud())
            {
                Mode->DrawInterface(Canvas);
            }
            Mode->DrawFpsOverlay(Canvas);
            Mode->DrawGraphicsOptions(Canvas);
            Mode->FlushHelpBoxAudio();
        }
    }
}

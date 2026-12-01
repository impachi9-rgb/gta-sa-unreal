// The sky beyond the gradient and the birds in the bootstrap game mode (docs/notes/sky.ru.md).
// The core's Sky.h runs on the simulation step in the executable's places (CClouds::Update and
// CBirds::Update in CGame::Process, the render functions once a step as the executable's once a
// frame at 30 FPS); this file feeds it and draws what it returns every frame:
//   - CClouds::Render (the moon with its phase, the night stars, the low clouds, the rainbow, the
//     shooting star): placed again from the drawn camera and drawn far out on the view rays
//     (0.95 of the far clip, as the sun corona), additive (M_GtaCorona); the executable draws
//     them first with the depth test off, so the world covers them;
//   - CClouds::RenderBottomFromHeight: the cloud layer and puffs above a high camera, in the world;
//   - the volumetric clouds (cloudhigh) above 220 m, in the world;
//   - CBirds: the birds' triangles, moved between the last two steps.
// -SaNoSky switches it off; -SaNoBirds, -SaNoVolumetricClouds the two parts; -SaMoonNoPhases draws
// the moon as the executable on PC without SilentPatch (always full); -SaSkyLog logs the counts.
#include "SaBootstrapGameMode.h"
#include "SaProfileSystems.h"
#include "SaScenarioSequence.h"
#include "SaTextureDeband.h"

#include "SaVehicle.h"

#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "SaImmediateMeshComponent.h"
#include "UObject/StrongObjectPtr.h"

#include "Coronas.h"
#include "Sky.h"
#include "WaterRender.h"
#include "SaRenderOnly.h"

#include <array>
#include <cmath>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaSky, Log, All);

namespace {

using namespace sa::sky;

// Decoded texels, linear light (the texture's sRGB bytes) and alpha.
struct FPixels
{
    int32 Width{}, Height{};
    TArray<FLinearColor> Texels;
    bool Valid() const { return Width > 0 && Height > 0; }
    FLinearColor At(float U, float V) const
    {
        // Bilinear, clamped: the executable's sprite filtering.
        const float X = FMath::Clamp(U * Width - 0.5f, 0.f, Width - 1.f), Y = FMath::Clamp(V * Height - 0.5f, 0.f, Height - 1.f);
        const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
        const int32 X1 = FMath::Min(X0 + 1, Width - 1), Y1 = FMath::Min(Y0 + 1, Height - 1);
        const float Fx = X - X0, Fy = Y - Y0;
        const FLinearColor A = FMath::Lerp(Texels[Y0 * Width + X0], Texels[Y0 * Width + X1], Fx);
        const FLinearColor B = FMath::Lerp(Texels[Y1 * Width + X0], Texels[Y1 * Width + X1], Fx);
        return FMath::Lerp(A, B, Fy);
    }
};

// bDeband (bug 184): the clouds' and the sun's soft sprites cover much of the sky, so their 8-bit
// steps are smoothed (SaTextureDeband.h, off with -SaExeTextureSteps); the moon's detail is not.
bool DecodePng(const FString& Path, FPixels& Out, bool bDeband = false)
{
    TArray<uint8> Bytes;
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent) || !Png.IsValid() ||
        !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return false;
    }
    Out.Width = static_cast<int32>(Png->GetWidth());
    Out.Height = static_cast<int32>(Png->GetHeight());
    if (bDeband)
    {
        SaDecodeDebanded(Raw, Out.Width, Out.Height, true, false, Out.Texels);
        return Out.Texels.Num() == Out.Width * Out.Height;
    }
    Out.Texels.SetNumUninitialized(Out.Width * Out.Height);
    for (int32 I = 0; I < Out.Width * Out.Height; ++I)
    {
        const FColor Byte(Raw[I * 4 + 2], Raw[I * 4 + 1], Raw[I * 4 + 0], Raw[I * 4 + 3]);
        FLinearColor C = FLinearColor::FromSRGBColor(Byte);
        C.A = Byte.A / 255.f;
        Out.Texels[I] = C;
    }
    return true;
}

// Half floats of linear light (bug 156: no 8-bit steps when a small texture covers much of the
// screen), as the coronas' textures.
UTexture2D* MakeTexture(const FPixels& P)
{
    UTexture2D* T = UTexture2D::CreateTransient(P.Width, P.Height, PF_FloatRGBA);
    if (!T)
    {
        return nullptr;
    }
    T->Filter = TF_Bilinear;
    T->AddressX = TA_Clamp;
    T->AddressY = TA_Clamp;
    T->SRGB = false;
    T->NeverStream = true;
    FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
    FFloat16Color* Dest = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
    for (int32 I = 0; I < P.Width * P.Height; ++I)
    {
        Dest[I] = FFloat16Color(P.Texels[I]);
    }
    Mip.BulkData.Unlock();
    T->UpdateResource();
    return T;
}

FVector ToUnreal(const sa::Vector3& P, const sa::Vector3& Origin)
{
    return FVector((P.x - Origin.x) * 100.0, -(P.y - Origin.y) * 100.0, (P.z - Origin.z) * 100.0);
}

sa::Vector3 Add(const sa::Vector3& A, const sa::Vector3& B, float K)
{
    return {A.x + B.x * K, A.y + B.y * K, A.z + B.z * K};
}

sa::Vector3 Cross(const sa::Vector3& A, const sa::Vector3& B)
{
    return {A.y * B.z - A.z * B.y, A.z * B.x - A.x * B.z, A.x * B.y - A.y * B.x};
}

sa::Vector3 Normalised(const sa::Vector3& V)
{
    const float L = std::sqrt(V.x * V.x + V.y * V.y + V.z * V.z);
    return L > 1e-6f ? sa::Vector3{V.x / L, V.y / L, V.z / L} : sa::Vector3{1.f, 0.f, 0.f};
}

struct FSection
{
    TArray<FVector> Positions;
    TArray<int32> Triangles;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;

    // One vertex in the world material's layout: the day colour as the linear value of the game's
    // byte, the night pair as bytes (SaBootstrapFx.cpp).
    int32 Add(const FVector& P, const FVector2D& Uv, const FColor& Bytes)
    {
        Positions.Add(P);
        Uvs.Add(Uv);
        Colours.Add(FLinearColor::FromSRGBColor(Bytes));
        Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
        Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        return Positions.Num() - 1;
    }
    // Both windings: the immediate mode draws without culling.
    void Triangle(int32 A, int32 B, int32 C) { Triangles.Append({A, B, C, A, C, B}); }
};

struct FSkyState
{
    bool bInit{}, bDisabled{}, bNoBirds{}, bNoVolumetric{}, bMoonNoPhases{}, bLog{};
    FString ContentRoot;
    Clouds Sky;
    CloudBottoms Bottoms;
    VolumetricClouds Volumetric;
    Birds Flock;
    // The render functions' rand: a stream of their own (as the weather effects', a deviation).
    sa::CrtRandom RenderRandom{0x51E7};
    float DistanceToWater{};

    // The step's results.
    sa::Vector3 StepCamera{};
    std::vector<SkySprite> SkySprites;
    std::vector<SkyMesh> SkyMeshes;
    std::vector<SkySprite> BottomSprites;
    std::vector<SkyMesh> BottomMeshes;
    std::vector<SkyMesh> VolumetricMeshes;
    std::vector<SkyMesh> BirdMeshes;
    std::vector<std::int32_t> BirdOf;
    std::array<sa::Vector3, Birds::kMax> BirdPrevious{}, BirdCurrent{};

    // Textures: the additive ones with alpha 1 (their blend is ONE, ONE), the others as they are.
    TMap<int32, TStrongObjectPtr<UTexture2D>> Textures;
    FPixels MoonPixels, MaskPixels;
    TStrongObjectPtr<UTexture2D> MoonTexture;
    int32 MoonDay{-1};

    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<USaImmediateMeshComponent> FarMesh, WorldMesh;
    TStrongObjectPtr<UMaterialInterface> AdditiveParent, AlphaParent;
    TMap<UTexture2D*, TStrongObjectPtr<UMaterialInstanceDynamic>> AdditiveMaterials, AlphaMaterials;
    TSet<FString> Logged;
    double LastLog{};

    void Once(const FString& Key, const FString& Text)
    {
        if (!Logged.Contains(Key))
        {
            Logged.Add(Key);
            UE_LOG(LogSaSky, Display, TEXT("%s"), *Text);
        }
    }

    UTexture2D* Texture(SkyTexture Which)
    {
        const int32 Key = static_cast<int32>(Which);
        if (const TStrongObjectPtr<UTexture2D>* Found = Textures.Find(Key))
        {
            return Found->Get();
        }
        const TCHAR* Name = Which == SkyTexture::CoronaStar ? TEXT("coronastar")
            : Which == SkyTexture::Cloud1                  ? TEXT("cloud1")
            : Which == SkyTexture::CloudMasked             ? TEXT("cloudmasked")
            : Which == SkyTexture::CloudHigh               ? TEXT("cloudhigh")
                                                           : TEXT("white");
        FPixels P;
        UTexture2D* T = nullptr;
        if (DecodePng(FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), FString(Name) + TEXT(".png")), P,
                Which == SkyTexture::CoronaStar || Which == SkyTexture::Cloud1 || Which == SkyTexture::CloudMasked || Which == SkyTexture::CloudHigh))
        {
            if (Which == SkyTexture::CoronaStar || Which == SkyTexture::Cloud1)
            {
                for (FLinearColor& C : P.Texels)
                {
                    C.A = 1.f;
                }
            }
            T = MakeTexture(P);
        }
        if (!T)
        {
            Once(FString(TEXT("texture ")) + Name, FString::Printf(TEXT("Sky: textures/particle/%s.png is missing; it is not drawn."), Name));
        }
        Textures.Add(Key, TStrongObjectPtr<UTexture2D>(T));
        return T;
    }

    // The moon of the three passes of CClouds::Render (0x713B74 .. 0x713D02) as one texture.
    // The executable writes the frame's alpha under the moon (a black sprite: 1), then draws the
    // lunar mask, shifted by the day of the month, and adds the moon times the frame's alpha
    // (DESTALPHA, ONE). On PC the back buffer has no alpha and the moon is always full; SilentPatch
    // (MoonphasesFix) writes the mask's alpha with SRCALPHA, ZERO: the moon times mask alpha
    // squared where the mask lies. The port draws SilentPatch's phases (the default of AGENTS.md);
    // -SaMoonNoPhases the full moon. The mask's place relative to the moon depends on the day only:
    // centre +0.7 of the moon's half height down and (day / 31 - 0.5) * 5.4 half widths across,
    // half sizes 1.7 times the moon's.
    UTexture2D* Moon(int32 Day)
    {
        if (MoonTexture.IsValid() && MoonDay == Day)
        {
            return MoonTexture.Get();
        }
        if (!MoonPixels.Valid())
        {
            const FString Particle = FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"));
            if (!DecodePng(FPaths::Combine(Particle, TEXT("coronamoon.png")), MoonPixels))
            {
                Once(TEXT("moon"), TEXT("Sky: textures/particle/coronamoon.png is missing; the moon is not drawn."));
                return nullptr;
            }
            if (!bMoonNoPhases && !DecodePng(FPaths::Combine(Particle, TEXT("lunar.png")), MaskPixels))
            {
                Once(TEXT("lunar"), TEXT("Sky: textures/particle/lunar.png is missing; the moon is drawn full."));
            }
        }
        const float Days = static_cast<float>(static_cast<uint8>(Day)) * 0.032258063554763794f;
        const float OffsetX = (Days - 0.5f) * 5.4f;   // in moon half widths
        const float OffsetY = 0.7000000476837158f;   // in moon half heights
        FPixels P = MoonPixels;
        for (int32 Y = 0; Y < P.Height; ++Y)
        {
            for (int32 X = 0; X < P.Width; ++X)
            {
                FLinearColor& C = P.Texels[Y * P.Width + X];
                float Keep = 1.f;
                if (MaskPixels.Valid())
                {
                    const float Sx = (X + 0.5f) / P.Width * 2.f - 1.f;   // the moon's half extents, -1 .. 1
                    const float Sy = (Y + 0.5f) / P.Height * 2.f - 1.f;
                    const float Mx = (Sx - OffsetX) / 1.7f, My = (Sy - OffsetY) / 1.7f;
                    if (Mx >= -1.f && Mx <= 1.f && My >= -1.f && My <= 1.f)
                    {
                        const float A = MaskPixels.At((Mx + 1.f) * 0.5f, (My + 1.f) * 0.5f).A;
                        Keep = A * A;
                    }
                }
                C = FLinearColor(C.R * Keep, C.G * Keep, C.B * Keep, 1.f);
            }
        }
        MoonTexture.Reset(MakeTexture(P));
        MoonDay = Day;
        return MoonTexture.Get();
    }

    UMaterialInterface* Material(UTexture2D* Tex, bool bAdditive)
    {
        if (!AdditiveParent.IsValid() && !AlphaParent.IsValid())
        {
            AdditiveParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaCorona.M_GtaCorona"),
                nullptr, LOAD_NoWarn | LOAD_Quiet));
            if (!AdditiveParent.IsValid())
            {
                AdditiveParent.Reset(LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/SaMaterials/Fx/M_GtaFx_Additive.M_GtaFx_Additive"), nullptr, LOAD_NoWarn | LOAD_Quiet));
                Once(TEXT("additive"), TEXT("Sky: M_GtaCorona is missing (tools/ue_corona_materials.py); the fogged additive "
                    "particle material draws the sky sprites."));
            }
            AlphaParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha"),
                nullptr, LOAD_NoWarn | LOAD_Quiet));
        }
        UMaterialInterface* Parent = bAdditive ? AdditiveParent.Get() : AlphaParent.Get();
        if (!Parent || !Tex)
        {
            return nullptr;
        }
        auto& Map = bAdditive ? AdditiveMaterials : AlphaMaterials;
        if (const TStrongObjectPtr<UMaterialInstanceDynamic>* Found = Map.Find(Tex))
        {
            return Found->Get();
        }
        UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
        M->SetTextureParameterValue(TEXT("BaseColorTexture"), Tex);
        Map.Add(Tex, TStrongObjectPtr<UMaterialInstanceDynamic>(M));
        return M;
    }
};

FSkyState& State()
{
    static TSaPerRun<FSkyState> S;
    return S.Get();
}

// CSprite's colour: colour * intensity >> 8 (CalcSpriteColor).
FColor SpriteColour(const SkySprite& S)
{
    const auto Scale = [&S](uint8 C) { return static_cast<uint8>((static_cast<int32>(C) * S.intensity) >> 8); };
    return FColor(Scale(S.red), Scale(S.green), Scale(S.blue), S.alpha);
}

// The four screen corners of a sprite: RenderOneXLUSprite's rectangle, or
// RenderBufferedOneXLUSprite_Rotate_Dimension's rotated one (0x70EAB0).
void SpriteCorners(const SkySprite& S, float X, float Y, float HalfW, float HalfH, FVector2f (&Out)[4])
{
    if (S.call != SkySprite::Call::BufferedRotateDimension)
    {
        Out[0] = {X - HalfW, Y - HalfH};
        Out[1] = {X + HalfW, Y - HalfH};
        Out[2] = {X + HalfW, Y + HalfH};
        Out[3] = {X - HalfW, Y + HalfH};
        return;
    }
    // Corners (u, v) = (0,0) (1,0) (1,1) (0,1) of the rectangle (-w, -h) .. (w, h) turned as the
    // executable turns it: x' = x cos + y sin, y' = y cos - x sin (corner 0 is
    // (x - w cos - h sin, y - h cos + w sin)).
    const float Sin = std::sin(S.rotation), Cos = std::cos(S.rotation);
    const FVector2f Corner[4] = {{-HalfW, -HalfH}, {HalfW, -HalfH}, {HalfW, HalfH}, {-HalfW, HalfH}};
    for (int32 K = 0; K < 4; ++K)
    {
        Out[K] = {X + Corner[K].X * Cos + Corner[K].Y * Sin, Y + Corner[K].Y * Cos - Corner[K].X * Sin};
    }
}

}

void ASaBootstrapGameMode::StepSky()
{
    FSkyState& S = State();
    if (!S.bInit)
    {
        S.bInit = true;
        S.bDisabled = FParse::Param(SaCommandLine(), TEXT("SaNoSky"));
        S.bNoBirds = FParse::Param(SaCommandLine(), TEXT("SaNoBirds"));
        S.bNoVolumetric = FParse::Param(SaCommandLine(), TEXT("SaNoVolumetricClouds"));
        S.bMoonNoPhases = FParse::Param(SaCommandLine(), TEXT("SaMoonNoPhases"));
        S.bLog = FParse::Param(SaCommandLine(), TEXT("SaSkyLog"));
        FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), S.ContentRoot);
        S.Flock.Init();
        UE_LOG(LogSaSky, Display, TEXT("Sky: %s; birds %s, volumetric clouds %s, moon %s."), S.bDisabled ? TEXT("off (-SaNoSky)") : TEXT("on"),
            S.bNoBirds ? TEXT("off") : TEXT("on"), S.bNoVolumetric ? TEXT("off") : TEXT("on"),
            S.bMoonNoPhases ? TEXT("full as on PC without SilentPatch (-SaMoonNoPhases)") : TEXT("with SilentPatch's phases"));
        S.Once(TEXT("not ported"), TEXT("Sky: not ported: CEntity::ModifyMatrixForTreeInWind and ModifyMatrixForBannerInWind "
            "(trees and banners in the wind), CEntity::BuildWindSockMatrix, the wind of the FX particles, the desired water "
            "flow of FindNearestWaterAndItsFlow (docs/notes/sky.ru.md)."));
    }
    if (S.bDisabled)
    {
        return;
    }
    const sa::WeatherState& W = GameWeather.State();
    sa::Vector3 Forward{0.f, 1.f, 0.f};
    const sa::Vector3 Camera = StepCameraPosition(&Forward);
    S.StepCamera = Camera;
    const float TimeStep = Timer.State().timeStep;
    const uint32 Frame = StepFrameCounter();
    const sa::ClockState& Clk = Clock.State();
    const bool bHaveColours = TimeCycleLoaded;
    const sa::ColourSet Colours = bHaveColours ? TimeCycle.Current() : sa::ColourSet{};

    // The step camera as CSprite::CalcScreenCoors sees it (no roll: the step keeps the front only).
    sa::coronas::SpriteCamera Cam;
    Cam.position = Camera;
    Cam.forward = Normalised(Forward);
    Cam.right = Normalised(Cross(Cam.forward, {0.f, 0.f, 1.f}));
    Cam.up = Cross(Cam.right, Cam.forward);
    const APlayerController* Player = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    Cam.fovDegrees = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetFOVAngle() : 70.f;
    Cam.viewWindowX = FMath::Tan(FMath::DegreesToRadians(Cam.fovDegrees * 0.5f));
    Cam.viewWindowY = Cam.viewWindowX / DrawAspectRatio();
    Cam.nearClip = DrawNearClip() > 0.f ? DrawNearClip() : GNearClippingPlane / 100.f;
    Cam.farClip = bHaveColours ? Colours.farClip : 800.f;
    FVector2D Viewport(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(Viewport);
    }
    Cam.rasterWidth = static_cast<float>(FMath::Max(1, FMath::FloorToInt(Viewport.X)));
    Cam.rasterHeight = static_cast<float>(FMath::Max(1, FMath::FloorToInt(Viewport.Y)));
    const auto Calc = [&Cam](const sa::Vector3& P) { return sa::coronas::CalcScreenCoors(Cam, P); };

    // CGame::Process: CClouds::Update (0x53C07C).
    S.Sky.Update(std::atan2(Forward.x, Forward.y), W.wind, TimeStep);

    // CClouds::Render (Game::RenderScene, before the world).
    CloudsInputs In;
    In.camera.position = Camera;
    In.camera.forward = Cam.forward;
    In.camera.right = Cam.right;
    In.camera.up = Cam.up;
    In.canSeeOutside = CurrArea == 0;
    In.hours = Clk.hours;
    In.minutes = Clk.minutes;
    In.seconds = Clk.seconds;
    In.days = Clk.day;
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    In.cloudCoverage = W.cloudCoverage;
    In.foggyness = W.foggyness;
    In.extraSunnyness = W.extraSunnyness;
    In.rainbow = W.rainbow;
    In.oldWeatherType = W.oldWeatherType;
    In.newWeatherType = W.newWeatherType;
    In.lowCloudsRed = Colours.lowCloudsRed;
    In.lowCloudsGreen = Colours.lowCloudsGreen;
    In.lowCloudsBlue = Colours.lowCloudsBlue;
    In.farClipZ = Cam.farClip;
    S.SkySprites.clear();
    S.SkyMeshes.clear();
    S.Sky.Render(In, Calc, S.RenderRandom, S.SkySprites, S.SkyMeshes);
    S.Once(TEXT("moon size"), TEXT("Sky: CCoronas::MoonSize stays 3: the sniper shot at the moon (CBulletInfo) does not grow it yet."));

    // CClouds::RenderBottomFromHeight (Game::RenderScene, after the plants).
    S.BottomSprites.clear();
    S.BottomMeshes.clear();
    if (CurrArea == 0)
    {
        BottomInputs B;
        B.cameraPosition = Camera;
        B.timeStep = TimeStep;
        B.wind = W.wind;
        B.fluffyBottomRed = Colours.fluffyCloudsBottomRed;
        B.fluffyBottomGreen = Colours.fluffyCloudsBottomGreen;
        B.fluffyBottomBlue = Colours.fluffyCloudsBottomBlue;
        B.cloudAlpha = Colours.cloudAlpha;
        S.Bottoms.Render(B, Calc, S.BottomSprites, S.BottomMeshes);
    }

    // CClouds::VolumetricCloudsRender (Game::RenderEffects).
    S.VolumetricMeshes.clear();
    if (!S.bNoVolumetric)
    {
        VolumetricInputs V;
        V.canSeeOutsideArea = CurrArea == 0;
        V.playerInArea0 = CurrArea == 0;
        V.fxQuality = MenuSettings.fxQuality;
        V.farClipPlane = Cam.farClip;
        V.cameraPosition = Camera;
        V.cameraForward = Cam.forward;
        V.timeStep = TimeStep;
        V.windDir = W.windDir;
        V.playerInVehicle = PlayerInVehicle && Vehicle;
        if (V.playerInVehicle)
        {
            const sa::Matrix M = Vehicle->DrawnMatrix(1.f);
            V.vehicleForward = M.forward;
            V.vehiclePosition = M.position;
            V.playerCoors = M.position;
        }
        else
        {
            V.playerCoors = PedPhysics.matrix.position;
        }
        V.skyTopRed = Colours.skyTopRed;
        V.skyTopGreen = Colours.skyTopGreen;
        V.skyTopBlue = Colours.skyTopBlue;
        V.skyBottomRed = Colours.skyBottomRed;
        V.skyBottomGreen = Colours.skyBottomGreen;
        V.skyBottomBlue = Colours.skyBottomBlue;
        S.Volumetric.Render(V, S.RenderRandom, S.VolumetricMeshes);
    }

    // CWaterLevel::PreRenderWater: FindNearestWaterAndItsFlow on frames 29 of 32.
    if (WaterLoaded && sa::CanSeeWaterFromArea(CurrArea) && (Frame & 31u) == 29u)
    {
        S.DistanceToWater = sa::sky::FindNearestWater(Water, Camera.x, Camera.y).distance;
    }

    // CGame::Process: CBirds::Update (0x53C0C6) on the game's rand; CBirds::Render in RenderEffects.
    S.BirdMeshes.clear();
    S.BirdOf.clear();
    if (!S.bNoBirds)
    {
        BirdsInputs Bi;
        Bi.cameraPosition = Camera;
        Bi.cameraForward = Cam.forward;
        Bi.currArea = CurrArea;
        Bi.hours = Clk.hours;
        Bi.frameCounter = Frame;
        Bi.timeInMilliseconds = Timer.State().timeInMilliseconds;
        Bi.timeStep = TimeStep;
        Bi.distanceToWater = S.DistanceToWater;
        Bi.weatherRegion = W.weatherRegion;
        Bi.waterLevel = [this](float X, float Y, float Z, float& Level) {
            return WaterLoaded && Water.GetWaterLevelNoWaves({X, Y, Z}, Level);
        };
        Bi.lineOfSightClear = [this](const sa::Vector3& From, const sa::Vector3& To) {
            sa::CollisionWorld::Query Query;
            Query.buildings = true;
            Query.vehicles = false;
            Query.peds = false;
            Query.objects = false;
            Query.dummies = false;
            sa::ColPoint Point;
            std::int32_t Entity = -1;
            return !Collision.ProcessLineOfSight(From, To, Point, Entity, Query);
        };
        std::array<bool, Birds::kMax> Before{};
        for (int32 I = 0; I < Birds::kMax; ++I)
        {
            Before[I] = S.Flock.birds[I].created;
        }
        S.Flock.Update(Bi, Random);
        for (int32 I = 0; I < Birds::kMax; ++I)
        {
            const Bird& B = S.Flock.birds[I];
            S.BirdPrevious[I] = Before[I] && B.created ? S.BirdCurrent[I] : B.position;
            S.BirdCurrent[I] = B.position;
        }
        S.Flock.Render(Bi, Calc, S.BirdMeshes, &S.BirdOf);
    }

    if (S.bLog && FPlatformTime::Seconds() - S.LastLog > 2.0)
    {
        S.LastLog = FPlatformTime::Seconds();
        int32 Moon = 0, Stars = 0, Low = 0, Rainbow = 0;
        for (const SkySprite& Sp : S.SkySprites)
        {
            Moon += Sp.texture == SkyTexture::CoronaMoon;
            Stars += Sp.texture == SkyTexture::CoronaStar && Sp.heightFactor != 50.f ? 1 : 0;
            Low += Sp.texture == SkyTexture::Cloud1;
            Rainbow += Sp.texture == SkyTexture::CoronaStar && Sp.heightFactor == 50.f ? 1 : 0;
        }
        UE_LOG(LogSaSky, Display, TEXT("Sky: %02u:%02u moon %d, stars %d, low clouds %d, rainbow %d, streak %d, bottom puffs %d, "
            "layer quads %d, volumetric vertices %d, birds %u (distance to water %.1f)."), Clk.hours, Clk.minutes, Moon, Stars,
            Low, Rainbow, static_cast<int32>(S.SkyMeshes.size()), static_cast<int32>(S.BottomSprites.size()),
            S.BottomMeshes.empty() ? 0 : static_cast<int32>(S.BottomMeshes[0].vertices.size() / 4),
            S.VolumetricMeshes.empty() ? 0 : static_cast<int32>(S.VolumetricMeshes[0].vertices.size()), S.Flock.numberOfBirds,
            S.DistanceToWater);
    }
}

void ASaBootstrapGameMode::SkyGunShot(const sa::Vector3& Start, const sa::Vector3& End)
{
    FSkyState& S = State();
    if (S.bInit && !S.bDisabled && !S.bNoBirds)
    {
        // CWeapon::ProcessLineOfSight / FireInstantHit: CBirds::HandleGunShot.
        S.Flock.HandleGunShot(Start, End);
    }
}

void ASaBootstrapGameMode::DrawSky(float Alpha)
{
    FSkyState& S = State();
    UWorld* World = GetWorld();
    if (!S.bInit || S.bDisabled || !World)
    {
        return;
    }
    if (!S.FarMesh.IsValid())
    {
        AActor* NewActor = World->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(NewActor);
        NewActor->SetRootComponent(Root);
        Root->RegisterComponent();
        SaProfileSystems::Register(ESaSystem::Sky, Root);
        for (TWeakObjectPtr<USaImmediateMeshComponent>* Slot : {&S.FarMesh, &S.WorldMesh})
        {
            USaImmediateMeshComponent* Component = NewObject<USaImmediateMeshComponent>(NewActor);
            Component->SetupAttachment(Root);
            // CClouds::Render comes before everything else of the frame: its sprites under every
            // other translucent primitive.
            if (Slot == &S.FarMesh)
            {
                Component->TranslucencySortPriority = -10;
            }
            SaRenderOnly(*Component);
            Component->RegisterComponent();
            Component->SetCastShadow(false);
            *Slot = Component;
        }
        S.Actor = NewActor;
    }
    const sa::Vector3& Origin = GtaOrigin;
    sa::coronas::SpriteCamera Cam;
    Cam.position = GtaCamera(&Cam.forward);
    if (DrawnCameraSet)
    {
        Cam.forward = DrawnCameraForward;
        Cam.up = DrawnCameraUp;
    }
    Cam.right = Cross(Cam.forward, Cam.up);
    const APlayerController* Player = World->GetFirstPlayerController();
    Cam.fovDegrees = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetFOVAngle() : 70.f;
    Cam.viewWindowX = FMath::Tan(FMath::DegreesToRadians(Cam.fovDegrees * 0.5f));
    Cam.viewWindowY = Cam.viewWindowX / DrawAspectRatio();
    Cam.nearClip = DrawNearClip() > 0.f ? DrawNearClip() : GNearClippingPlane / 100.f;
    Cam.farClip = TimeCycleLoaded ? TimeCycle.Current().farClip : 800.f;
    FVector2D Size(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(Size);
    }
    Cam.rasterWidth = static_cast<float>(FMath::Max(1, FMath::FloorToInt(Size.X)));
    Cam.rasterHeight = static_cast<float>(FMath::Max(1, FMath::FloorToInt(Size.Y)));
    const sa::Vector3 Shift{Cam.position.x - S.StepCamera.x, Cam.position.y - S.StepCamera.y, Cam.position.z - S.StepCamera.z};

    // A screen point at a depth along its view ray, in the world.
    const auto ScreenToWorld = [&Cam](float X, float Y, float Depth) {
        const float Rx = (X / Cam.rasterWidth - 0.5f) * 2.f * Cam.viewWindowX * Depth;
        const float Ry = (0.5f - Y / Cam.rasterHeight) * 2.f * Cam.viewWindowY * Depth;
        return Add(Add(Add(Cam.position, Cam.forward, Depth), Cam.right, Rx), Cam.up, Ry);
    };
    // The sky's sprites far out: under the world, as the executable draws them first without the
    // depth test. The levels' sky sphere is 2 km in radius (FollowSky).
    const float FarDepth = FMath::Min(Cam.farClip * 0.95f, 1900.f);

    TMap<UTexture2D*, FSection> Far, Near;
    static const FVector2D Uv[4] = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
    const SkyCamera RollCamera{Cam.position, Cam.right, Cam.forward, Cam.up, true};
    const float Roll = CameraRoll(RollCamera);
    for (const SkySprite& Sp : S.SkySprites)
    {
        if (Sp.texture == SkyTexture::None || Sp.texture == SkyTexture::MoonMask)
        {
            continue;   // both only write the frame's alpha (the moon's phase: Moon above)
        }
        UTexture2D* Tex = Sp.texture == SkyTexture::CoronaMoon ? S.Moon(Clock.State().day) : S.Texture(Sp.texture);
        if (!Tex)
        {
            continue;
        }
        // Placed again from the drawn camera; the low clouds' height is absolute.
        sa::Vector3 P = Add(Sp.point, Shift, 1.f);
        if (Sp.texture == SkyTexture::Cloud1)
        {
            P.z = Sp.point.z;
        }
        const sa::coronas::ScreenPoint Sc = sa::coronas::CalcScreenCoors(Cam, P);
        if (!Sc.ok)
        {
            continue;
        }
        SkySprite Drawn = Sp;
        Drawn.rotation = Sp.call == SkySprite::Call::BufferedRotateDimension ? Roll : 0.f;
        FVector2f Corners[4];
        SpriteCorners(Drawn, Sc.x + Sp.offsetXFactor * Sc.w, Sc.y + Sp.offsetYFactor * Sc.h, Sc.w * Sp.widthFactor,
            Sc.h * Sp.heightFactor, Corners);
        FSection& Section = Far.FindOrAdd(Tex);
        const FColor C = SpriteColour(Sp);
        int32 V[4];
        for (int32 K = 0; K < 4; ++K)
        {
            V[K] = Section.Add(ToUnreal(ScreenToWorld(Corners[K].X, Corners[K].Y, FarDepth), Origin), Uv[K], C);
        }
        Section.Triangle(V[0], V[1], V[2]);
        Section.Triangle(V[0], V[2], V[3]);
    }
    // The shooting star: a line one pixel wide, brought in to the far depth on its view rays.
    if (UTexture2D* White = S.Texture(SkyTexture::None))
    {
        for (const SkyMesh& M : S.SkyMeshes)
        {
            if (M.vertices.size() < 2)
            {
                continue;
            }
            sa::Vector3 A = Add(M.vertices[0].position, Shift, 1.f);
            sa::Vector3 B = Add(M.vertices[1].position, Shift, 1.f);
            const auto Depth = [&Cam](const sa::Vector3& P) {
                return (P.x - Cam.position.x) * Cam.forward.x + (P.y - Cam.position.y) * Cam.forward.y + (P.z - Cam.position.z) * Cam.forward.z;
            };
            const float Da = Depth(A), Db = Depth(B);
            if (Da <= 1.f || Db <= 1.f)
            {
                continue;
            }
            const float K = FarDepth / FMath::Max(Da, Db);
            A = Add(Cam.position, {A.x - Cam.position.x, A.y - Cam.position.y, A.z - Cam.position.z}, K);
            B = Add(Cam.position, {B.x - Cam.position.x, B.y - Cam.position.y, B.z - Cam.position.z}, K);
            const sa::Vector3 Dir{B.x - A.x, B.y - A.y, B.z - A.z};
            const sa::Vector3 Side = Normalised(Cross(Dir, {Cam.position.x - A.x, Cam.position.y - A.y, Cam.position.z - A.z}));
            const float Ha = Depth(A) * Cam.viewWindowX / Cam.rasterWidth, Hb = Depth(B) * Cam.viewWindowX / Cam.rasterWidth;
            FSection& Section = Near.FindOrAdd(White);
            const SkyVertex& Va = M.vertices[0];
            const SkyVertex& Vb = M.vertices[1];
            const FColor Ca(Va.red, Va.green, Va.blue, Va.alpha), Cb(Vb.red, Vb.green, Vb.blue, Vb.alpha);
            const int32 V0 = Section.Add(ToUnreal(Add(A, Side, -Ha), Origin), FVector2D(0.5, 0.5), Ca);
            const int32 V1 = Section.Add(ToUnreal(Add(A, Side, Ha), Origin), FVector2D(0.5, 0.5), Ca);
            const int32 V2 = Section.Add(ToUnreal(Add(B, Side, Hb), Origin), FVector2D(0.5, 0.5), Cb);
            const int32 V3 = Section.Add(ToUnreal(Add(B, Side, -Hb), Origin), FVector2D(0.5, 0.5), Cb);
            Section.Triangle(V0, V1, V2);
            Section.Triangle(V0, V2, V3);
        }
    }
    // The cloud puffs over a high camera: buffered sprites at their world points.
    if (UTexture2D* Mask = S.Texture(SkyTexture::CloudMasked))
    {
        for (const SkySprite& Sp : S.BottomSprites)
        {
            const sa::coronas::ScreenPoint Sc = sa::coronas::CalcScreenCoors(Cam, Sp.point);
            if (!Sc.ok)
            {
                continue;
            }
            FVector2f Corners[4];
            SpriteCorners(Sp, Sc.x, Sc.y, Sc.w * Sp.widthFactor, Sc.h * Sp.heightFactor, Corners);
            FSection& Section = Near.FindOrAdd(Mask);
            const FColor C = SpriteColour(Sp);
            int32 V[4];
            for (int32 K = 0; K < 4; ++K)
            {
                V[K] = Section.Add(ToUnreal(ScreenToWorld(Corners[K].X, Corners[K].Y, Sc.z), Origin), Uv[K], C);
            }
            Section.Triangle(V[0], V[1], V[2]);
            Section.Triangle(V[0], V[2], V[3]);
        }
    }
    // The world meshes: the cloud layer, the volumetric clouds and the birds.
    const auto AddMesh = [&](const SkyMesh& M, const std::vector<std::int32_t>* BirdOf) {
        UTexture2D* Tex = S.Texture(M.texture);
        if (!Tex || M.primitive != SkyMesh::Primitive::TriList)
        {
            return;
        }
        FSection& Section = Near.FindOrAdd(Tex);
        const int32 First = Section.Positions.Num();
        for (std::size_t K = 0; K < M.vertices.size(); ++K)
        {
            const SkyVertex& V = M.vertices[K];
            sa::Vector3 P = V.position;
            if (BirdOf && K < BirdOf->size())
            {
                // Between the last two steps (the bird's flight, not its wings).
                const int32 I = (*BirdOf)[K];
                const sa::Vector3 Back{S.BirdPrevious[I].x - S.BirdCurrent[I].x, S.BirdPrevious[I].y - S.BirdCurrent[I].y,
                    S.BirdPrevious[I].z - S.BirdCurrent[I].z};
                P = Add(P, Back, 1.f - Alpha);
            }
            Section.Add(ToUnreal(P, Origin), FVector2D(V.u, V.v), FColor(V.red, V.green, V.blue, V.alpha));
        }
        for (std::size_t K = 0; K + 2 < M.indices.size(); K += 3)
        {
            Section.Triangle(First + M.indices[K], First + M.indices[K + 1], First + M.indices[K + 2]);
        }
    };
    for (const SkyMesh& M : S.BottomMeshes)
    {
        AddMesh(M, nullptr);
    }
    for (const SkyMesh& M : S.VolumetricMeshes)
    {
        AddMesh(M, nullptr);
    }
    for (const SkyMesh& M : S.BirdMeshes)
    {
        AddMesh(M, &S.BirdOf);
    }

    for (const bool bFar : {true, false})
    {
        USaImmediateMeshComponent* Component = (bFar ? S.FarMesh : S.WorldMesh).Get();
        if (!Component)
        {
            continue;
        }
        // One immediate section per non-empty texture, as the procedural mesh's sections were (bug 254);
        // a texture without a material keeps the slot's material, as SetMaterial was skipped.
        TArray<const FSection*> Filled;
        TArray<UMaterialInterface*> SectionMaterials;
        for (TPair<UTexture2D*, FSection>& Pair : bFar ? Far : Near)
        {
            if (Pair.Value.Positions.Num() == 0)
            {
                continue;
            }
            UMaterialInterface* M = S.Material(Pair.Key, bFar);
            SectionMaterials.Add(M ? M : Component->GetMaterial(SectionMaterials.Num()));
            Filled.Add(&Pair.Value);
        }
        Component->SetSectionMaterials(SectionMaterials);
        TArray<FSaImmediateSection>& Out = Component->BeginGeometry().Sections;
        for (int32 Index = 0; Index < Filled.Num(); ++Index)
        {
            const FSection& Section = *Filled[Index];
            SaAppendProcMeshSection(Out[Index], Section.Positions, Section.Triangles, Section.Uvs, Section.Night0, Section.Night1,
                Section.Colours);
        }
        Component->EndGeometry();
    }
}

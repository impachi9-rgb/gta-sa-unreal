#include "SaBootstrapFx.h"
#include "SaTextureDeband.h"

#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "SaImmediateMeshComponent.h"
#include "UObject/Package.h"
#include "SaRenderOnly.h"
#include "SaScenarioSequence.h"
#include "HAL/PlatformTime.h"
#include "Misc/Parse.h"

#include <bit>
#include <cmath>
#include <string>

DEFINE_LOG_CATEGORY(LogSaFx);

// The world the core's FX code asks: the CRT rand (FMath::Rand here, as the other hosted
// systems), the frustum test of FxFrustumInfo_c::IsCollision against the drawn camera, and the
// log of what is not ported (once each).
struct FSaFxHost::FWorld : sa::fx::FxWorld
{
    sa::Vector3 Position{}, Forward{0.f, 1.f, 0.f}, Up{0.f, 0.f, 1.f};
    float TanHalfX{0.7f}, TanHalfY{0.53f};
    TSet<const void*> Logged;

    std::int32_t Rand() override { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); }

    bool SphereVisible(const sa::Vector3& Centre, float Radius) override
    {
        // FxManager_c::CalcFrustumInfo keeps RenderWare's camera frustum planes; here the drawn
        // camera's view pyramid (no near or far plane), the sphere against each side plane.
        const sa::Vector3 D{Centre.x - Position.x, Centre.y - Position.y, Centre.z - Position.z};
        const sa::Vector3 Right{Forward.y * Up.z - Forward.z * Up.y, Forward.z * Up.x - Forward.x * Up.z,
                                Forward.x * Up.y - Forward.y * Up.x};
        const float Z = D.x * Forward.x + D.y * Forward.y + D.z * Forward.z;
        const float X = D.x * Right.x + D.y * Right.y + D.z * Right.z;
        const float Y = D.x * Up.x + D.y * Up.y + D.z * Up.z;
        const auto Inside = [&](float Lateral, float Tan) {
            // The distance from the side plane through the eye: (tan * z - |lateral|) / sqrt(1 + tan^2).
            return (Tan * Z - FMath::Abs(Lateral)) / FMath::Sqrt(1.f + Tan * Tan) >= -Radius;
        };
        return Z >= -Radius && Inside(X, TanHalfX) && Inside(Y, TanHalfY);
    }

    void Unported(const char* What) override
    {
        if (!Logged.Contains(What))
        {
            Logged.Add(What);
            UE_LOG(LogSaFx, Warning, TEXT("FX: not ported: %hs (logged once)."), What);
        }
    }
};

FSaFxHost::FSaFxHost() : WorldImpl(MakeUnique<FWorld>()) {}

FSaFxHost::~FSaFxHost() = default;

sa::fx::FxWorld& FSaFxHost::World() { return *WorldImpl; }

namespace
{
UTexture2D* LoadPngTexture(const FString& Path); // below
}

bool FSaFxHost::Load(const FString& ContentRoot)
{
    const FString Path = FPaths::Combine(ContentRoot, TEXT("data"), TEXT("effects.fxp"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *Path))
    {
        UE_LOG(LogSaFx, Warning, TEXT("FX: %s is missing; fires and explosions draw no particles."), *Path);
        return false;
    }
    std::string Error;
    const FTCHARToUTF8 Utf8(*Text);
    if (!sa::fx::LoadProject(std::string_view(Utf8.Get(), Utf8.Length()), Project, Error))
    {
        UE_LOG(LogSaFx, Error, TEXT("FX: %s: %hs."), *Path, Error.c_str());
        return false;
    }
    Fx.Init(&Project);
    TextureFolder = FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("effects"));
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(TextureFolder, TEXT("*.png")), true, false);
    for (const FString& File : Files)
    {
        TextureFiles.Add(FPaths::GetBaseFilename(File).ToLower(), File);
    }
    bLoaded = true;
    // Bug 335 (ADR 0190): every effect texture is read and debanded here, behind the loading
    // screen, instead of on the first particle of each (a 20 ms frame for a skid in SF).
    // -SaFxLazyTextures loads each on first use, as before.
    const double PreloadStart = FPlatformTime::Seconds();
    int32 Preloaded = 0;
    if (!FParse::Param(SaCommandLine(), TEXT("SaFxLazyTextures")))
    {
        for (const TPair<FString, FString>& Entry : TextureFiles)
        {
            Preloaded += Texture(TCHAR_TO_UTF8(*FPaths::GetBaseFilename(Entry.Value))) ? 1 : 0;
        }
        // The particle txd's skid marks and blood pools (AlphaMaterialForFile, SaBootstrapExplosions.cpp).
        for (const TCHAR* Name : {TEXT("particleskid.png"), TEXT("bloodpool_64.png")})
        {
            const FString File = FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), Name);
            if (UTexture2D* Tex = LoadPngTexture(File))
            {
                Textures.Add(File, TStrongObjectPtr<UTexture2D>(Tex));
                ++Preloaded;
            }
        }
    }
    UE_LOG(LogSaFx, Display, TEXT("FX: %d systems from %s (version %d), %d textures in %s, %d preloaded in %.0f ms."),
        static_cast<int32>(Project.systems.size()), *Path, Project.version, Files.Num(), *TextureFolder, Preloaded,
        (FPlatformTime::Seconds() - PreloadStart) * 1000.0);
    return true;
}

sa::fx::Handle FSaFxHost::Create(const char* Name, const sa::Vector3& Point, const sa::AnimRwMatrix* Parent, bool bIgnoreBounds)
{
    if (!bLoaded)
    {
        return -1;
    }
    const sa::fx::Handle Handle = Fx.Create(Name, Point, Parent, bIgnoreBounds, *WorldImpl);
    if (Handle >= 0)
    {
        UE_LOG(LogSaFx, Display, TEXT("FX: %hs at %.2f, %.2f, %.2f%s: played."), Name, Point.x, Point.y, Point.z,
            Parent ? TEXT(" (on an entity)") : TEXT(""));
    }
    else
    {
        // A burning engine asks again every step until its system is in the view.
        UE_LOG(LogSaFx, Verbose, TEXT("FX: %hs at %.2f, %.2f, %.2f: not created (outside the view or unknown)."), Name,
            Point.x, Point.y, Point.z);
    }
    return Handle;
}

void FSaFxHost::SetCamera(const sa::Vector3& Position, const sa::Vector3& Forward, const sa::Vector3& Up, float FovDegrees, float Aspect)
{
    WorldImpl->Position = Position;
    WorldImpl->Forward = Forward;
    WorldImpl->Up = Up;
    WorldImpl->TanHalfX = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDegrees, 5.f, 170.f)) * 0.5f);
    WorldImpl->TanHalfY = WorldImpl->TanHalfX / FMath::Max(Aspect, 0.1f);
}

void FSaFxHost::Step(float TimeStep, const sa::fx::Weather& Weather)
{
    if (!bLoaded)
    {
        return;
    }
    Previous = Fx.particles;
    bHasPrevious = true;
    LastTimeStep = TimeStep;
    StepCameraBefore = bHasStepCamera ? StepCamera : WorldImpl->Position;
    StepCamera = WorldImpl->Position;
    bHasStepCamera = true;
    // CGame::Process: g_fx.Update(TheCamera.m_pRwCamera, CTimer::ms_fTimeStep * 0.02).
    Fx.Update(WorldImpl->Position, TimeStep * std::bit_cast<float>(0x3CA3D70Au), Weather, *WorldImpl);
}

namespace
{
// A PNG of the converted content as a transient texture: linear filtering, wrapped, no mip maps
// (the effects' and the particle txd's asset.json). Bug 184: smoke, dust and fog sprites cover
// much of the screen, so the 8-bit steps are smoothed and the texture is kept in half floats of
// linear light (SaTextureDeband.h; -SaExeTextureSteps: the bytes as they are, still half floats).
UTexture2D* LoadPngTexture(const FString& Path)
{
    TArray<uint8> Bytes;
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path) || !Png.IsValid() || !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) ||
        !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return nullptr;
    }
    const int32 Width = static_cast<int32>(Png->GetWidth()), Height = static_cast<int32>(Png->GetHeight());
    return SaMakeDebandedTexture(Raw, Width, Height, true, true);
}
}

UTexture2D* FSaFxHost::Texture(const std::string& Name)
{
    const FString Key(Name.c_str());
    if (const TStrongObjectPtr<UTexture2D>* Found = Textures.Find(Key))
    {
        return Found->Get();
    }
    if (MissingTextures.Contains(Key))
    {
        return nullptr;
    }
    const FString* File = TextureFiles.Find(Key.ToLower());
    UTexture2D* Result = File ? LoadPngTexture(FPaths::Combine(TextureFolder, *File)) : nullptr;
    if (!Result)
    {
        MissingTextures.Add(Key);
        UE_LOG(LogSaFx, Warning, TEXT("FX: texture %s is not in %s; its particles are not drawn."), *Key, *TextureFolder);
        return nullptr;
    }
    Textures.Add(Key, TStrongObjectPtr<UTexture2D>(Result));
    return Result;
}

UMaterialInterface* FSaFxHost::AlphaMaterialForFile(const FString& Path, UObject* Outer)
{
    UTexture2D* Tex = nullptr;
    if (const TStrongObjectPtr<UTexture2D>* Found = Textures.Find(Path))
    {
        Tex = Found->Get();
    }
    else if (!MissingTextures.Contains(Path))
    {
        Tex = LoadPngTexture(Path);
        if (Tex)
        {
            Textures.Add(Path, TStrongObjectPtr<UTexture2D>(Tex));
        }
        else
        {
            MissingTextures.Add(Path);
            UE_LOG(LogSaFx, Warning, TEXT("FX: %s cannot be read."), *Path);
        }
    }
    return Tex ? Material(Tex, false, Outer) : nullptr;
}

UMaterialInterface* FSaFxHost::Material(UTexture2D* Tex, bool bAdditive, UObject* Outer)
{
    if (!bParentsTried)
    {
        bParentsTried = true;
        // tools/ue_fx_materials.py makes the particle materials: the world shader without the
        // building pipeline's ambient term. Without them the world's translucent materials draw
        // the particles, and the time cycle's ambient light is added to their colour.
        AlphaParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha")));
        AdditiveParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Additive.M_GtaFx_Additive")));
        if (!AlphaParent.IsValid() || !AdditiveParent.IsValid())
        {
            bWorldMaterials = true;
            AlphaParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha")));
            AdditiveParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/World/M_GtaWorld_Additive.M_GtaWorld_Additive")));
            UE_LOG(LogSaFx, Warning, TEXT("FX: the particle materials (/Game/SaMaterials/Fx, tools/ue_fx_materials.py) are missing; "
                "the world materials draw the particles with the time cycle's ambient added (a deviation)."));
        }
    }
    const TPair<UTexture2D*, bool> Key(Tex, bAdditive);
    if (const TStrongObjectPtr<UMaterialInstanceDynamic>* Found = Materials.Find(Key))
    {
        return Found->Get();
    }
    UMaterialInterface* Parent = bAdditive ? AdditiveParent.Get() : AlphaParent.Get();
    if (!Parent)
    {
        return nullptr;
    }
    // The instance is cached for the whole session with a strong reference, so it must not belong
    // to the level: outered to the game mode it kept the old world alive when Start New Game
    // reopened the level, and the engine stopped on the world leak.
    UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
    Instance->SetTextureParameterValue(TEXT("BaseColorTexture"), Tex);
    Materials.Add(Key, TStrongObjectPtr<UMaterialInstanceDynamic>(Instance));
    return Instance;
}

void FSaFxHost::Draw(UWorld* World, UObject* Outer, const sa::Vector3& GtaOrigin, float DNBalance, float Alpha)
{
    if (!bLoaded || !World)
    {
        return;
    }
    if (!Mesh.IsValid())
    {
        AActor* Actor = World->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        USaImmediateMeshComponent* Component = NewObject<USaImmediateMeshComponent>(Actor);
        Component->SetupAttachment(Root);
        SaRenderOnly(*Component);
        Component->RegisterComponent();
        Component->SetCastShadow(false);
        SpriteActor = Actor;
        Mesh = Component;
    }
    // RenderWare's camera frame: at forward, up, right = up x at.
    sa::fx::CameraFrame Camera;
    Camera.at = WorldImpl->Forward;
    Camera.up = WorldImpl->Up;
    Camera.right = {Camera.up.y * Camera.at.z - Camera.up.z * Camera.at.y, Camera.up.z * Camera.at.x - Camera.up.x * Camera.at.z,
                    Camera.up.x * Camera.at.y - Camera.up.y * Camera.at.x};
    Camera.position = WorldImpl->Position;
    Camera.previousPosition = {Camera.position.x - (StepCamera.x - StepCameraBefore.x),
        Camera.position.y - (StepCamera.y - StepCameraBefore.y), Camera.position.z - (StepCamera.z - StepCameraBefore.z)};
    Camera.timeStep = LastTimeStep;
    Sprites.clear();
    // FxManager_c::Render: 1 - CCustomBuildingDNPipeline::m_fDNBalanceParam, * 0.6 + 0.4.
    const float Balance = 1.0f - DNBalance;
    Fx.Sprites(Camera, Balance * 0.6f + 0.4f, Sprites, *WorldImpl, bHasPrevious ? &Previous : nullptr, Alpha);

    TMap<TPair<UTexture2D*, bool>, FSection> Sections;
    for (const sa::fx::Sprite& Sprite : Sprites)
    {
        const sa::fx::EmitterBP& Emitter = Project.systems[Sprite.systemBP].prims[Sprite.prim];
        UTexture2D* Tex = Texture(Emitter.textures[0]);
        if (!Tex)
        {
            continue;
        }
        // g_BlendFunctions: SRCBLENDID 4 (source alpha) with DSTBLENDID 1 (one) adds, with 5
        // (inverse source alpha) blends; FX_PRIM_EMITTER_DATA has no other pairs for the
        // ported systems.
        if (!Emitter.alphaOn || Emitter.srcBlend != 4 || (Emitter.dstBlend != 1 && Emitter.dstBlend != 5))
        {
            WorldImpl->Unported("an FX blend mode other than source alpha with one or inverse source alpha");
        }
        FSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, bool>(Tex, Emitter.dstBlend == 1));
        const int32 First = Section.Positions.Num();
        static const FVector2D Uv[4] = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
        const FColor Bytes(Sprite.colour[0], Sprite.colour[1], Sprite.colour[2], Sprite.colour[3]);
        // The world shader reads the day colour as the linear value of the game's byte and the
        // night pair as bytes; both carry the particle's colour so the day and night blend keeps it.
        const FLinearColor Day = FLinearColor::FromSRGBColor(Bytes);
        for (int32 Corner = 0; Corner < 4; ++Corner)
        {
            const sa::Vector3& P = Sprite.corners[Corner];
            Section.Positions.Add(FVector((P.x - GtaOrigin.x) * 100.0, -(P.y - GtaOrigin.y) * 100.0, (P.z - GtaOrigin.z) * 100.0));
            Section.Uvs.Add(Uv[Corner]);
            Section.Colours.Add(Day);
            Section.Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Section.Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        }
        // Both windings: RenderWare draws the immediate-mode triangles without culling.
        Section.Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3,
                                  First, First + 2, First + 1, First, First + 3, First + 2});
    }
    USaImmediateMeshComponent* Component = Mesh.Get();
    {
        // One immediate section per texture and blend, as the procedural mesh's sections were (bug 254); a
        // texture without a material keeps the slot's material.
        TArray<const FSection*> Filled;
        TArray<UMaterialInterface*> SectionMaterials;
        for (TPair<TPair<UTexture2D*, bool>, FSection>& Pair : Sections)
        {
            UMaterialInterface* M = Material(Pair.Key.Key, Pair.Key.Value, Outer);
            SectionMaterials.Add(M ? M : Component->GetMaterial(SectionMaterials.Num()));
            Filled.Add(&Pair.Value);
        }
        Component->SetSectionMaterials(SectionMaterials);
        TArray<FSaImmediateSection>& Out = Component->BeginGeometry().Sections;
        for (int32 Index = 0; Index < Filled.Num(); ++Index)
        {
            const FSection& S = *Filled[Index];
            SaAppendProcMeshSection(Out[Index], S.Positions, S.Triangles, S.Uvs, S.Night0, S.Night1, S.Colours);
        }
        Component->EndGeometry();
    }
}

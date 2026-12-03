// The water (docs/notes/water.ru.md): CWaterLevel::PreRenderWater (0x6EB710), RenderWater
// (0x6EF650) and RenderWaterFog (0x6E7760) from the core (WaterRender.h), drawn every frame
// as procedural meshes with the materials of tools/ue_water_materials.py.
//
// Command line: -SaNoWater draws none; -SaWaterLog logs the drawn batches once a second.
#include "SaBootstrapGameMode.h"
#include "SaProfileSystems.h"
#include "SaReflections.h"
#include "SaScenarioSequence.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "SaImmediateMeshComponent.h"
#include "TextureResource.h"
#include "UObject/Package.h"

#include "SaWaterState.h"
#include "WorldRenderer.h"
#include "SaRenderOnly.h"

#include <array>
#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaWater, Log, All);

namespace
{
// CTimer clamps ms_fTimeStep to 3 (60 ms) per frame.
constexpr float kMaxTimeStep = 3.0f;

// A PNG of the converted particle txd as a transient texture, wrapped as the water's raster
// (RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, rwTEXTUREADDRESSWRAP)). One level, as in the
// TXD, but sampled like every other TXD texture (bug 103): CGame::Init1 (0x5BF8B7) loads
// MODELS\PARTICLE.TXD through CTxdStore::LoadTxd (0x731DD0) -> RwTexDictionaryGtaStreamRead
// (0x730FC0) -> RwTextureGtaStreamRead (0x730E60), which gives each texture the device's
// anisotropy at high effects quality, and RwD3D9SetTexture (0x7FDE70) then filters it
// anisotropically whatever the render state's linear filter. The world group's sampler does
// the same through r.MaxAnisotropy (ASaBootstrapGameMode::ApplyAnisotropy, world-render-bugs.ru.md).
// Bilinear alone aliased the distant water into noise.
UTexture2D* LoadPng(const FString& Path)
{
    TArray<uint8> Bytes;
    TArray<uint8> Raw;
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    if (!FFileHelper::LoadFileToArray(Bytes, *Path) || !Png.IsValid() || !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) ||
        !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return nullptr;
    }
    UTexture2D* Result = UTexture2D::CreateTransient(static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()), PF_B8G8R8A8);
    if (Result)
    {
        Result->Filter = TF_Default;
        Result->LODGroup = TEXTUREGROUP_World;
        Result->AddressX = TA_Wrap;
        Result->AddressY = TA_Wrap;
        Result->SRGB = true;
        Result->NeverStream = true;
        FTexture2DMipMap& Mip = Result->GetPlatformData()->Mips[0];
        FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Raw.GetData(), Raw.Num());
        Mip.BulkData.Unlock();
        Result->UpdateResource();
    }
    return Result;
}

// rwRENDERSTATETEXTURERASTER 0: the fog layers have no texture.
UTexture2D* WhitePixel()
{
    UTexture2D* Result = UTexture2D::CreateTransient(1, 1, PF_B8G8R8A8);
    if (Result)
    {
        Result->SRGB = true;
        Result->NeverStream = true;
        FTexture2DMipMap& Mip = Result->GetPlatformData()->Mips[0];
        FMemory::Memset(Mip.BulkData.Lock(LOCK_READ_WRITE), 0xFF, 4);
        Mip.BulkData.Unlock();
        Result->UpdateResource();
    }
    return Result;
}

// One immediate-mode section of a water mesh (bug 254: the meshes are rebuilt every frame; a
// procedural mesh recreated its scene proxy three times a frame, the immediate mesh component
// refills the buffers of one proxy). The vertices are those UProceduralMeshComponent made of
// CreateMeshSection_LinearColor's arrays: the position in single precision, the colour as
// FLinearColor::ToFColor(false), UV0 and the night pair in UV1 and UV2, the default tangents.
struct FSection
{
    TArray<FDynamicMeshVertex>* Vertices = nullptr;
    TArray<uint32>* Indices = nullptr;

    int32 Num() const { return Vertices->Num(); }

    // One RwIm3DVertex: GTA metres to Unreal centimetres (y mirrored), the ARGB prelight as the
    // FX shader takes it (day colour as the linear value of the byte, the night pair as bytes).
    void Add(const FVector& At, std::uint32_t Argb, float U, float V)
    {
        FDynamicMeshVertex& Vertex = Vertices->Emplace_GetRef(FVector3f(At));
        const FColor Bytes(static_cast<uint8>(Argb >> 16), static_cast<uint8>(Argb >> 8), static_cast<uint8>(Argb),
            static_cast<uint8>(Argb >> 24));
        Vertex.Color = FLinearColor::FromSRGBColor(Bytes).ToFColor(false);
        Vertex.TextureCoordinate[0] = FVector2f(FVector2D(U, V));
        Vertex.TextureCoordinate[1] = FVector2f(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
        Vertex.TextureCoordinate[2] = FVector2f(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
    }

    // Both windings: RenderWare draws immediate-mode triangles without culling (the y mirror
    // of the level would flip a single winding anyway).
    void Triangle(int32 A, int32 B, int32 C)
    {
        if (A == B || A == C || B == C)
        {
            return;  // CreateMeshSection dropped degenerate triangles
        }
        const uint32 X = static_cast<uint32>(A), Y = static_cast<uint32>(B), Z = static_cast<uint32>(C);
        Indices->Append({X, Y, Z, X, Z, Y});
    }
};

USaImmediateMeshComponent* NewMesh(AActor* Actor, int32 SortPriority)
{
    USaImmediateMeshComponent* Component = NewObject<USaImmediateMeshComponent>(Actor);
    Component->SetupAttachment(Actor->GetRootComponent());
    SaRenderOnly(*Component);
    Component->RegisterComponent();
    Component->SetCastShadow(false);
    Component->TranslucencySortPriority = SortPriority;
    return Component;
}

// The mesh's one section, emptied, to fill until Upload.
FSection Begin(USaImmediateMeshComponent* Component, UMaterialInterface* Material)
{
    Component->SetSectionMaterials({Material});
    FSaImmediateSection& Section = Component->BeginGeometry().Sections[0];
    return FSection{&Section.Vertices, &Section.Indices};
}

void Upload(USaImmediateMeshComponent* Component)
{
    Component->EndGeometry();
}
}

void ASaBootstrapGameMode::DrawWater(float Alpha, float DeltaSeconds)
{
    if (!WaterLoaded)
    {
        return;
    }
    if (!WaterState)
    {
        WaterState = MakeUnique<FSaWaterState>();
        WaterState->bDisabled = FParse::Param(SaCommandLine(), TEXT("SaNoWater"));
        WaterState->bLog = FParse::Param(SaCommandLine(), TEXT("SaWaterLog"));
        if (WaterState->bDisabled)
        {
            UE_LOG(LogSaWater, Display, TEXT("Water: -SaNoWater, not drawn."));
        }
    }
    FSaWaterState& State = *WaterState;
    if (State.bDisabled)
    {
        return;
    }
    if (!State.bTried)
    {
        State.bTried = true;
        FString ContentRoot;
        FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot);
        const FString Folder = FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"));
        // WaterLevelInitialise's textures from the particle txd: waterclear256 for the surface,
        // seabd32 for the sea floor at the map edge (waterwake is the boat wakes', not drawn).
        State.ClearTexture.Reset(LoadPng(FPaths::Combine(Folder, TEXT("waterclear256.png"))));
        State.SeabedTexture.Reset(LoadPng(FPaths::Combine(Folder, TEXT("seabd32.png"))));
        State.WhiteTexture.Reset(WhitePixel());
        if (!State.ClearTexture.IsValid() || !State.SeabedTexture.IsValid())
        {
            UE_LOG(LogSaWater, Error, TEXT("Water: waterclear256.png or seabd32.png is missing in %s; the water is not drawn."), *Folder);
            State.bDisabled = true;
            return;
        }
        UMaterialInterface* Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Water/M_GtaWater.M_GtaWater"));
        UMaterialInterface* Seabed = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Water/M_GtaWater_Seabed.M_GtaWater_Seabed"));
        if (!Surface || !Seabed)
        {
            // The particles' material is the same shader; the sea floor then writes no depth.
            UMaterialInterface* Fx = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha"));
            UE_LOG(LogSaWater, Warning, TEXT("Water: /Game/SaMaterials/Water (tools/ue_water_materials.py) is missing; "
                "the FX material draws the water and the sea floor writes no depth."));
            Surface = Surface ? Surface : Fx;
            Seabed = Seabed ? Seabed : Fx;
        }
        if (!Surface || !Seabed)
        {
            UE_LOG(LogSaWater, Error, TEXT("Water: no material to draw with; the water is not drawn."));
            State.bDisabled = true;
            return;
        }
        // Owned by the transient package, not the level (see SaBootstrapFx.cpp's materials).
        const auto Make = [](UMaterialInterface* Parent, UTexture2D* Texture) {
            UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
            Instance->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
            return Instance;
        };
        // ADR 0197: with ray-traced reflections the surface (not the fog layers) is drawn by the
        // lit translucent copy of M_GtaWater, which Lumen's front-layer reflections trace.
        State.SurfaceMaterial.Reset(Make(SaReflections::WaterSurfaceParent(Surface), State.ClearTexture.Get()));
        SaReflections::SetWaterMaterial(*State.SurfaceMaterial);
        State.SeabedMaterial.Reset(Make(Seabed, State.SeabedTexture.Get()));
        State.FogMaterial.Reset(Make(Surface, State.WhiteTexture.Get()));
        AActor* Actor = GetWorld()->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        SaProfileSystems::Register(ESaSystem::Water, Root);
        State.Actor = Actor;
        // RenderWater draws the sea floor, then the surface; RenderWaterFog comes later.
        // Translucency priorities in Game::RenderScene's order (0x53DF40): the blended models under
        // the water (-4, SaWorldStreamer.cpp), the water (-3 .. -1), then everything blended
        // above it (RenderFadingInEntities, the vehicles' glass, the particles: 0).
        State.Seabed = NewMesh(Actor, -3);
        State.Surface = NewMesh(Actor, -2);
        State.FogLayers = NewMesh(Actor, -1);
        UE_LOG(LogSaWater, Display, TEXT("Water: drawing %d quads and %d triangles of water.dat (textures from %s)."),
            static_cast<int32>(Water.Quads().size()), static_cast<int32>(Water.Triangles().size()), *Folder);
    }
    if (!State.Surface.IsValid() || !State.Seabed.IsValid() || !State.FogLayers.IsValid())
    {
        return;
    }
    // CGame::CanSeeWaterFromCurrArea: nothing in the interiors but area 5.
    const bool bVisible = sa::CanSeeWaterFromArea(CurrArea);
    State.Actor->SetActorHiddenInGame(!bVisible);
    if (!bVisible)
    {
        return;
    }

    // TheCamera as drawn this frame.
    sa::Vector3 Forward = DrawnCameraForward, Up = DrawnCameraUp;
    float Fov = CameraCurrent.Fov;
    const APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (Player && Player->PlayerCameraManager)
    {
        Fov = Player->PlayerCameraManager->GetFOVAngle();
        if (!DrawnCameraSet)
        {
            const FRotator Rotation = Player->PlayerCameraManager->GetCameraRotation();
            const FVector F = Rotation.Vector(), U = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Z);
            Forward = {static_cast<float>(F.X), -static_cast<float>(F.Y), static_cast<float>(F.Z)};
            Up = {static_cast<float>(U.X), -static_cast<float>(U.Y), static_cast<float>(U.Z)};
        }
    }
    const sa::Vector3 Camera = GtaCamera(nullptr);
    const sa::Vector3 Right{Forward.y * Up.z - Forward.z * Up.y, Forward.z * Up.x - Forward.x * Up.z, Forward.x * Up.y - Forward.y * Up.x};
    FVector2D Viewport(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(Viewport);
    }
    const float FarClip = TimeCycleLoaded ? TimeCycle.Current().farClip : 800.f;
    const sa::CameraFrustum Frustum = sa::CameraFrustum::Make(Camera, Right, Forward, Up, Fov,
        static_cast<std::int32_t>(Viewport.X), static_cast<std::int32_t>(Viewport.Y), GNearClippingPlane / 100.f, FarClip);
    const sa::WeatherState& Weather = GameWeather.State();

    sa::WaterRenderInputs In;
    In.cameraPosition = Camera;
    // ScanThroughBlocks: the RenderWare camera's view window at the far plane, then its origin.
    const float HalfX = std::tan(FMath::DegreesToRadians(FMath::Clamp(Fov, 5.f, 170.f)) * 0.5f);
    const float HalfY = HalfX * static_cast<float>(Viewport.Y / FMath::Max(Viewport.X, 1.0));
    const float Corner[4][2] = {{-1.f, 1.f}, {1.f, 1.f}, {1.f, -1.f}, {-1.f, -1.f}};
    for (int32 I = 0; I < 4; ++I)
    {
        const float SideX = Corner[I][0] * FarClip * HalfX, SideY = Corner[I][1] * FarClip * HalfY;
        In.frustum[I] = {Camera.x + Forward.x * FarClip + Right.x * SideX + Up.x * SideY,
                         Camera.y + Forward.y * FarClip + Right.y * SideX + Up.y * SideY};
    }
    In.frustum[4] = {Camera.x, Camera.y};
    In.inInterior = CurrArea != 0;
    In.sphereVisible = [&Frustum](const sa::Vector3& Centre, float Radius) { return Frustum.IsSphereVisible(Centre, Radius); };
    In.rand = [&State] {
        // The Microsoft CRT's rand (0x821B1E).
        State.RandSeed = State.RandSeed * 214013u + 2531011u;
        return static_cast<std::int32_t>((State.RandSeed >> 16) & 0x7FFF);
    };
    // The frame's clock between the last two steps; CWaterLevel::m_nWaterTimeOffset stays 0
    // without the SYNC_WATER script command.
    const std::uint32_t StepMs = static_cast<std::uint32_t>(Timer.State().timeStep * 20.0f);
    In.waves = {Timer.State().timeInMilliseconds + static_cast<std::uint32_t>(Alpha * static_cast<float>(StepMs)), 0,
                Weather.wavyness, Weather.sunGlare};
    // RenderWater runs once a frame with the frame's CTimer::ms_fTimeStep.
    In.timeStep = FMath::Clamp(DeltaSeconds * 50.0f, 0.0f, kMaxTimeStep);
    In.frameCounter = Timer.State().frameCounter;
    if (TimeCycleLoaded)
    {
        const auto& Colours = TimeCycle.Current();
        In.waterRed = Colours.waterRed;
        In.waterGreen = Colours.waterGreen;
        In.waterBlue = Colours.waterBlue;
        In.waterAlpha = Colours.waterAlpha;
    }
    In.playerPosition = PedActor ? DrawnPedPosition : Camera;
    State.Renderer.PreRender(Water, In);
    State.Renderer.Render(Water, In);
    if (State.Renderer.DegenerateSkipped() != State.LoggedDegenerate)
    {
        State.LoggedDegenerate = State.Renderer.DegenerateSkipped();
        UE_LOG(LogSaWater, Warning, TEXT("Water: %u high-detail pieces narrower than 2 m skipped (the executable divides by zero there)."),
            State.LoggedDegenerate);
    }

    const auto ToUnreal = [this](float X, float Y, float Z) {
        return FVector((X - GtaOrigin.x) * 100.0, -(Y - GtaOrigin.y) * 100.0, (Z - GtaOrigin.z) * 100.0);
    };
    FSection Surface = Begin(State.Surface.Get(), State.SurfaceMaterial.Get());
    FSection Seabed = Begin(State.Seabed.Get(), State.SeabedMaterial.Get());
    int32 Batches = 0;
    // -SaWaterLog: once, every batch's size, the alphas and the first colour of its vertices.
    if (State.bLog && !State.bLoggedBatches && !State.Renderer.Batches().empty())
    {
        State.bLoggedBatches = true;
        for (const sa::WaterRenderBatch& Batch : State.Renderer.Batches())
        {
            TSet<uint32> Alphas;
            for (const sa::WaterRenderVertex& V : Batch.vertices)
            {
                Alphas.Add(V.color >> 24);
            }
            FString AlphaText;
            for (const uint32 A : Alphas)
            {
                AlphaText += FString::Printf(TEXT(" %u"), A);
            }
            const std::uint32_t C = Batch.vertices.empty() ? 0u : Batch.vertices.front().color;
            UE_LOG(LogSaWater, Display, TEXT("Water batch: pass %d, %d vertices, %d indices, alphas%s, first colour %u %u %u, first at %.1f %.1f %.1f"),
                static_cast<int32>(Batch.pass), static_cast<int32>(Batch.vertices.size()), static_cast<int32>(Batch.indices.size()),
                *AlphaText, (C >> 16) & 0xFF, (C >> 8) & 0xFF, C & 0xFF, Batch.vertices.empty() ? 0.f : Batch.vertices.front().x,
                Batch.vertices.empty() ? 0.f : Batch.vertices.front().y, Batch.vertices.empty() ? 0.f : Batch.vertices.front().z);
        }
    }
    for (const sa::WaterRenderBatch& Batch : State.Renderer.Batches())
    {
        FSection& Section = Batch.pass == sa::WaterRenderPass::Seabed ? Seabed : Surface;
        const int32 First = Section.Num();
        for (const sa::WaterRenderVertex& V : Batch.vertices)
        {
            Section.Add(ToUnreal(V.x, V.y, V.z), V.color, V.u, V.v);
        }
        for (std::size_t I = 0; I + 2 < Batch.indices.size(); I += 3)
        {
            Section.Triangle(First + Batch.indices[I], First + Batch.indices[I + 1], First + Batch.indices[I + 2]);
        }
        ++Batches;
    }
    Upload(State.Seabed.Get());
    Upload(State.Surface.Get());

    const int32 FogBoxes = static_cast<int32>(State.Renderer.FogBoxes().size());
    // RenderWaterFog with CWeather::Update's water fog control of this frame's timecycle.
    State.Fog = sa::CalculateWaterFog(TimeCycleLoaded ? TimeCycle.Current().waterFogAlpha : 0, State.Fog);
    sa::WaterFogInputs FogIn;
    FogIn.underWaterness = CameraUnderWaterness;
    FogIn.waterFogControl = State.Fog.control;
    FogIn.timeStep = In.timeStep;
    const sa::WaterFogOutput Fog = State.Renderer.RenderFog(FogIn);
    FSection FogQuads = Begin(State.FogLayers.Get(), State.FogMaterial.Get());
    for (const sa::WaterFogLayer& Layer : Fog.layers)
    {
        const int32 First = FogQuads.Num();
        const float X0 = Layer.box.minX, X1 = Layer.box.maxX, Y0 = Layer.box.minY, Y1 = Layer.box.maxY;
        FogQuads.Add(ToUnreal(X0, Y0, Layer.z), Fog.layerColor, 0.f, 0.f);
        FogQuads.Add(ToUnreal(X1, Y0, Layer.z), Fog.layerColor, 0.f, 0.f);
        FogQuads.Add(ToUnreal(X1, Y1, Layer.z), Fog.layerColor, 0.f, 0.f);
        FogQuads.Add(ToUnreal(X0, Y1, Layer.z), Fog.layerColor, 0.f, 0.f);
        FogQuads.Triangle(First, First + 1, First + 2);
        FogQuads.Triangle(First, First + 2, First + 3);
    }
    if (Fog.drawScreen)
    {
        // CPostEffects::DrawQuad over the screen: a quad just past the near plane fills the view.
        const std::uint32_t Argb = (static_cast<std::uint32_t>(Fog.screenAlpha) << 24) | (Fog.screenRed << 16) |
            (Fog.screenGreen << 8) | Fog.screenBlue;
        const float Distance = FMath::Max(GNearClippingPlane / 100.f * 2.f, 0.2f);
        const float W = Distance * HalfX * 1.5f, H = Distance * HalfY * 1.5f;
        const int32 First = FogQuads.Num();
        for (const auto& C : {std::array<float, 2>{-1.f, -1.f}, std::array<float, 2>{1.f, -1.f}, std::array<float, 2>{1.f, 1.f},
                              std::array<float, 2>{-1.f, 1.f}})
        {
            FogQuads.Add(ToUnreal(Camera.x + Forward.x * Distance + Right.x * C[0] * W + Up.x * C[1] * H,
                                Camera.y + Forward.y * Distance + Right.y * C[0] * W + Up.y * C[1] * H,
                                Camera.z + Forward.z * Distance + Right.z * C[0] * W + Up.z * C[1] * H), Argb, 0.f, 0.f);
        }
        FogQuads.Triangle(First, First + 1, First + 2);
        FogQuads.Triangle(First, First + 2, First + 3);
    }
    Upload(State.FogLayers.Get());

    if (State.bLog)
    {
        const double Now = FPlatformTime::Seconds();
        if (Now - State.LastLogSeconds >= 1.0)
        {
            State.LastLogSeconds = Now;
            UE_LOG(LogSaWater, Display, TEXT("Water: %d batches, %d surface and %d seabed vertices, %d fog boxes, %d fog layers%s; "
                "camera %.1f, %.1f, %.1f; colour %.0f, %.0f, %.0f, %.0f; wavyness %.2f."),
                Batches, Surface.Num(), Seabed.Num(), FogBoxes,
                static_cast<int32>(Fog.layers.size()), Fog.drawScreen ? TEXT(", inside the fog") : TEXT(""), Camera.x, Camera.y,
                Camera.z, In.waterRed, In.waterGreen, In.waterBlue, In.waterAlpha, Weather.wavyness);
        }
    }
}

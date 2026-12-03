// The visible weather and the procedural plants in the bootstrap game mode
// (docs/notes/weather-fx.ru.md, docs/notes/plants.ru.md). The core's WeatherFx.h and PlantMgr.h
// run on the simulation step in the executable's order (CWeather::AddRain at the end of
// CWeather::Update; the render-side functions once a step, the executable's once a frame at
// 30 FPS); this file feeds them from the game mode and draws what they return:
//   - rain streaks: the executable's 1-pixel lines as thin camera-facing quads (white texture,
//     vertex colour), height / 480 pixels wide (bug 340, ADR 0194; -SaRainStreaksExeWidth: 1 pixel);
//   - splashes, rain haze and sandstorm dust: particles of the FX system (AddVehicleParticle);
//   - moving fog: camera-facing quads with cloudmasked;
//   - wet-road corona reflections: coronareflect sprites without the depth test;
//   - rain grain and heat haze: the post process material M_GtaWeatherPost
//     (tools/ue_weather_materials.py);
//   - plants: the grass0_1..4 models at each plant's frame matrix (shear included) with the
//     txgrass textures, rebuilt when the step's plant list changes, one section per texture of
//     a USaImmediateMeshComponent (-SaPlantsProceduralMesh, diagnostic: the procedural mesh
//     recreated each time, as before bug 152).
// -SaNoWeatherFx and -SaNoPlants switch the two parts off; -SaWeatherFxLog logs the counts.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaTextureDeband.h"

#include "SaImmediateMeshComponent.h"
#include "SaProfile.h"
#include "SaProfileSystems.h"

#include "Async/ParallelFor.h"
#include "Engine/GameViewportClient.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "UObject/StrongObjectPtr.h"

#include "CommonRenderResources.h"
#include "GlobalShader.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ScreenPass.h"
#include "BatchedElements.h"
#include "PipelineStateCache.h"
#include "RHIResourceUtils.h"
#include "ShaderParameterUtils.h"
#include "SimpleElementShaders.h"
#include "SaElementPixelShader.h"

#include "PlantMgr.h"
#include "WorldRenderer.h"
#include "SaVehicle.h"
#include "SaWeaponContent.h"
#include "WeatherFx.h"
#include "SaRenderOnly.h"
#include "FXRenderingUtils.h"  // GetRawViewRectUnsafe

#include <bit>
#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaWeatherFx, Log, All);
// GPU/SaHeatHaze in CSV profiles (-csvGpuStats).
DECLARE_GPU_STAT(SaHeatHaze);

namespace {

using namespace sa::weatherfx;

// bDeband (bug 184): the moving fog's cloudmasked and the wet road's coronareflect are soft
// sprites stretched over much of the screen; their 8-bit steps are smoothed and they are kept in
// half floats of linear light (SaTextureDeband.h; off with -SaExeTextureSteps).
UTexture2D* LoadPngTexture(const FString& Path, bool bWrap, bool bDeband = false)
{
    TArray<uint8> Bytes;
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent) || !Png.IsValid() ||
        !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return nullptr;
    }
    if (bDeband)
    {
        return SaMakeDebandedTexture(Raw, static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()), true, bWrap);
    }
    UTexture2D* Result = UTexture2D::CreateTransient(static_cast<int32>(Png->GetWidth()), static_cast<int32>(Png->GetHeight()),
        PF_B8G8R8A8);
    if (Result)
    {
        Result->Filter = TF_Bilinear;
        Result->AddressX = bWrap ? TA_Wrap : TA_Clamp;
        Result->AddressY = bWrap ? TA_Wrap : TA_Clamp;
        Result->SRGB = true;
        Result->NeverStream = true;
        FTexture2DMipMap& Mip = Result->GetPlatformData()->Mips[0];
        FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Raw.GetData(), Raw.Num());
        Mip.BulkData.Unlock();
        Result->UpdateResource();
    }
    return Result;
}

// A texture the shader reads, uploaded whole each time it changes.
UTexture2D* MakeDataTexture(int32 Width, int32 Height, EPixelFormat Format)
{
    UTexture2D* T = UTexture2D::CreateTransient(Width, Height, Format);
    if (T)
    {
        T->Filter = Format == PF_G8 ? TF_Nearest : TF_Nearest;
        T->AddressX = TA_Wrap;
        T->AddressY = TA_Wrap;
        T->SRGB = false;
        T->NeverStream = true;
        T->UpdateResource();
    }
    return T;
}

void Upload(UTexture2D* T, const void* Data, int32 Width, int32 Height, int32 BytesPerPixel)
{
    if (!T)
    {
        return;
    }
    const int32 Size = Width * Height * BytesPerPixel;
    uint8* Copy = static_cast<uint8*>(FMemory::Malloc(Size));
    FMemory::Memcpy(Copy, Data, Size);
    FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Width, Height);
    T->UpdateTextureRegions(0, 1, Region, Width * BytesPerPixel, BytesPerPixel, Copy,
        [](uint8* SrcData, const FUpdateTextureRegion2D* Regions) {
            FMemory::Free(SrcData);
            delete Regions;
        });
}

// The heat haze quads of one frame, in fractions of the view: where each is drawn and the
// rectangle of the frame copy it samples, with the one alpha all of them share.
struct FHazeDraw
{
    TArray<FVector4f> Screen, Source;
    float Alpha{};
};

// Where a post process pass callback draws: the override output when it is the last pass (the
// frame copied there first), else the scene colour in place. CopyFromSlice copies raw texels:
// with the half-float post process chain (bug 156, r.PostProcessing.PropagateAlpha) the scene
// colour is FloatRGBA and the back buffer A2B10G10R10, so a format change goes through a draw.
FScreenPassTexture PostPassTarget(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
    const FScreenPassTextureSlice Scene = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
    if (Inputs.OverrideOutput.IsValid() && Scene.TextureSRV &&
        Scene.TextureSRV->Desc.Texture->Desc.Format != Inputs.OverrideOutput.Texture->Desc.Format)
    {
        const FScreenPassTexture Source(Scene.TextureSRV->Desc.Texture, Scene.ViewRect);
        AddDrawTexturePass(GraphBuilder, FScreenPassViewInfo(View), Source, Inputs.OverrideOutput);
        return Inputs.OverrideOutput;
    }
    return FScreenPassTexture::CopyFromSlice(GraphBuilder, Scene, Inputs.OverrideOutput);
}

// HeatHazeFX's drawing (0x701780): a copy of the frame, then each quad a rectangle of that copy
// drawn over the frame, white at the quad alpha, source alpha over inverse source alpha. The
// pass runs after the post process materials of BL_SceneColorAfterTonemapping (the colour filter
// and M_GtaWeatherPost's grain, so the copy has the grain as the executable's copy does), in the
// order of CPostEffects::Render. One draw of all quads, each over its own pixels: the material
// loop it replaces tested every pixel against all 180 quads (-SaHeatHazeInMaterial, diagnostic).
class FSaHeatHazeExtension : public FWorldSceneViewExtension
{
public:
    FSaHeatHazeExtension(const FAutoRegister& AutoRegister, UWorld* World)
        : FWorldSceneViewExtension(AutoRegister, World)
    {
    }

    void SetFrame_RenderThread(FHazeDraw&& Frame) { Current = MoveTemp(Frame); }
    // -SaHeatHazeScale=: the frame copy's size relative to the view (1, the executable's: full).
    float Scale{1.0f};

    void SetupViewFamily(FSceneViewFamily&) override {}
    void SetupView(FSceneViewFamily&, FSceneView&) override {}
    void BeginRenderViewFamily(FSceneViewFamily&) override {}

    void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView&,
        FPostProcessingPassDelegateArray& InOutPassCallbacks, bool) override
    {
        // VisualizeDepthOfField's after-pass callbacks run after the after-tonemapping materials.
        if (Pass == EPostProcessingPass::VisualizeDepthOfField && Current.Screen.Num() > 0 && Current.Alpha > 0.0f)
        {
            InOutPassCallbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FSaHeatHazeExtension::Draw_RenderThread));
        }
    }

private:
    FScreenPassTexture Draw_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
    {
        // The frame, in the override output when this is the last pass (a copy then), else in place.
        RDG_EVENT_SCOPE_STAT(GraphBuilder, SaHeatHaze, "SaHeatHaze");
        const FScreenPassTextureSlice Scene = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
        FScreenPassTexture Target = PostPassTarget(GraphBuilder, View, Inputs);
        if (!Target.IsValid())
        {
            return Target;
        }
        // HeatHazeFX samples a copy of the frame (RwRasterRenderFast of the camera raster into
        // pRasterFrontBuffer): one full-frame copy, then the quads. When this pass writes the
        // override output, the scene colour it was copied from is that copy already and is read
        // directly; only a pass in place needs a copy of its own. That one may be smaller
        // (-SaHeatHazeScale=, a deviation: the quads sample a lower resolution frame).
        FRDGTextureRef Copy = nullptr;
        FIntRect CopyRect;
        const FRDGTextureRef SceneTexture = Scene.TextureSRV ? Scene.TextureSRV->Desc.Texture : nullptr;
        if (SceneTexture && SceneTexture != Target.Texture && !SceneTexture->Desc.IsTextureArray() && Scale >= 1.0f)
        {
            Copy = SceneTexture;
            CopyRect = Scene.ViewRect;
        }
        else
        {
            FRDGTextureDesc Desc = Target.Texture->Desc;
            Desc.Flags = TexCreate_ShaderResource | TexCreate_RenderTargetable;
            Desc.NumMips = 1;
            Desc.NumSamples = 1;
            if (Scale < 1.0f)
            {
                const FIntPoint Size(FMath::Max(1, FMath::RoundToInt32(Target.ViewRect.Width() * Scale)),
                    FMath::Max(1, FMath::RoundToInt32(Target.ViewRect.Height() * Scale)));
                Desc.Extent = Size;
                Copy = GraphBuilder.CreateTexture(Desc, TEXT("SaHeatHazeFrameCopy"));
                CopyRect = FIntRect(FIntPoint::ZeroValue, Size);
                AddDrawTexturePass(GraphBuilder, FScreenPassViewInfo(View), Target, FScreenPassRenderTarget(Copy, CopyRect,
                    ERenderTargetLoadAction::ENoAction));
            }
            else
            {
                Copy = GraphBuilder.CreateTexture(Desc, TEXT("SaHeatHazeFrameCopy"));
                CopyRect = Target.ViewRect;
                AddCopyTexturePass(GraphBuilder, Target.Texture, Copy);
            }
        }

        FCopyRectPS::FParameters* Parameters = GraphBuilder.AllocParameters<FCopyRectPS::FParameters>();
        Parameters->InputTexture = Copy;
        Parameters->InputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
        Parameters->RenderTargets[0] = FRenderTargetBinding(Target.Texture, ERenderTargetLoadAction::ELoad);

        const FIntRect Rect = Target.ViewRect;
        const FIntPoint Extent = Target.Texture->Desc.Extent;
        TArray<FSimpleElementVertex> Quads;
        Quads.Reserve(Current.Screen.Num() * 6);
        const FVector2f Size(Rect.Size());
        const auto ToPixels = [&](const FVector4f& R) {
            // The exe's quads are whole pixels of the frame the core was given; the fractions carry
            // them to the view rectangle of this target.
            return FIntRect(Rect.Min.X + FMath::RoundToInt32(R.X * Size.X), Rect.Min.Y + FMath::RoundToInt32(R.Y * Size.Y),
                Rect.Min.X + FMath::RoundToInt32(R.Z * Size.X), Rect.Min.Y + FMath::RoundToInt32(R.W * Size.Y));
        };
        // The sampled frame's rectangle: whole pixels of the copy, as the exe's quads sample
        // whole pixels of pRasterFrontBuffer.
        const FVector2f CopySize(CopyRect.Size());
        const FIntPoint CopyExtent = Copy->Desc.Extent;
        const auto ToCopyPixels = [&](const FVector4f& R) {
            return FIntRect(CopyRect.Min.X + FMath::RoundToInt32(R.X * CopySize.X), CopyRect.Min.Y + FMath::RoundToInt32(R.Y * CopySize.Y),
                CopyRect.Min.X + FMath::RoundToInt32(R.Z * CopySize.X), CopyRect.Min.Y + FMath::RoundToInt32(R.W * CopySize.Y));
        };
        for (int32 K = 0; K < Current.Screen.Num(); ++K)
        {
            const FIntRect Out = ToPixels(Current.Screen[K]);
            const FIntRect In = ToCopyPixels(Current.Source[K]);
            if (Out.Area() <= 0 || In.Area() <= 0)
            {
                continue;
            }
            const auto Corner = [&](int32 X, int32 Y, int32 U, int32 V) {
                Quads.Emplace(FVector4f(X * 2.0f / Extent.X - 1.0f, 1.0f - Y * 2.0f / Extent.Y, 0.0f, 1.0f),
                    FVector2D(static_cast<double>(U) / CopyExtent.X, static_cast<double>(V) / CopyExtent.Y), FLinearColor::White,
                    FColor::Black);
            };
            Corner(Out.Min.X, Out.Min.Y, In.Min.X, In.Min.Y);
            Corner(Out.Max.X, Out.Min.Y, In.Max.X, In.Min.Y);
            Corner(Out.Max.X, Out.Max.Y, In.Max.X, In.Max.Y);
            Corner(Out.Min.X, Out.Min.Y, In.Min.X, In.Min.Y);
            Corner(Out.Max.X, Out.Max.Y, In.Max.X, In.Max.Y);
            Corner(Out.Min.X, Out.Max.Y, In.Min.X, In.Max.Y);
        }
        if (Quads.IsEmpty())
        {
            return Target;
        }
        const ERHIFeatureLevel::Type FeatureLevel = View.GetFeatureLevel();
        GraphBuilder.AddPass(RDG_EVENT_NAME("SaHeatHaze %d quads", Quads.Num() / 6), Parameters, ERDGPassFlags::Raster,
            [Quads = MoveTemp(Quads), Alpha = Current.Alpha, Extent, FeatureLevel, Copy](FRHICommandList& RHICmdList)
            {
                RHICmdList.SetViewport(0.0f, 0.0f, 0.0f, Extent.X, Extent.Y, 1.0f);
                TShaderMapRef<FSimpleElementVS> VertexShader(GetGlobalShaderMap(FeatureLevel));
                TShaderMapRef<FSaElementPS> PixelShader(GetGlobalShaderMap(FeatureLevel));
                FGraphicsPipelineStateInitializer Pso;
                RHICmdList.ApplyCachedRenderTargets(Pso);
                Pso.BoundShaderState.VertexDeclarationRHI = GSimpleElementVertexDeclaration.VertexDeclarationRHI;
                Pso.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
                Pso.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
                Pso.PrimitiveType = PT_TriangleList;
                Pso.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
                Pso.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
                // White at the quad alpha, source alpha over inverse source alpha: the blend factor
                // carries the alpha (the copy's own alpha channel is not the frame's opacity).
                Pso.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_ConstantBlendFactor, BF_InverseConstantBlendFactor>::GetRHI();
                SetGraphicsPipelineState(RHICmdList, Pso, 0);
                RHICmdList.SetBlendFactor(FLinearColor(Alpha, Alpha, Alpha, Alpha));
                SetShaderParametersLegacyVS(RHICmdList, VertexShader, FMatrix::Identity);
                FTexture FrameCopy;
                FrameCopy.TextureRHI = Copy->GetRHI();
                FrameCopy.SamplerStateRHI = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
                SetShaderParametersLegacyPS(RHICmdList, PixelShader, &FrameCopy);
                FBufferRHIRef Buffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
                    RHICmdList, TEXT("SaHeatHazeQuads"), EBufferUsageFlags::Volatile, MakeConstArrayView(Quads));
                RHICmdList.SetStreamSource(0, Buffer, 0);
                RHICmdList.DrawPrimitive(0, Quads.Num() / 3, 1);
            });
        return Target;
    }

    FHazeDraw Current;
};

// The rain streaks of one frame (CWeather::RenderRainStreaks): the two ends of each line in
// Unreal world space with their colours (the executable's bytes / 255, drawn into the encoded
// frame as the executable blends them) and the line's width in output pixels.
struct FStreakDraw
{
    TArray<FVector> Ends;
    TArray<FLinearColor> Colours;
    float Pixels{1.0f};
};

// The rain streaks over the finished frame (bug 340). The executable draws them as a line list
// without antialiasing: z test on, no z write, source alpha over inverse source alpha, one pixel
// wide. Drawn into the scene colour before TSR, lines a pixel or two wide flicker in the jitter and
// TSR's history averages them away. So they are drawn as the executable composes them: after the
// base pass the lines are rasterised into a layer of their own, depth tested against the scene
// depth with the unjittered projection (premultiplied: colour · alpha, coverage in alpha); after
// the upscaler and the tonemapper (EPostProcessingPass::Tonemap's after-pass, before the grain of
// the after-tonemapping materials) the layer goes over the frame, one over inverse source alpha,
// which is the executable's blend of each line over the frame.
class FSaRainStreakExtension : public FWorldSceneViewExtension
{
public:
    FSaRainStreakExtension(const FAutoRegister& AutoRegister, UWorld* World)
        : FWorldSceneViewExtension(AutoRegister, World)
    {
    }

    void SetFrame_RenderThread(FStreakDraw&& Frame) { Current = MoveTemp(Frame); }

    void SetupViewFamily(FSceneViewFamily&) override {}
    void SetupView(FSceneViewFamily&, FSceneView&) override {}
    void BeginRenderViewFamily(FSceneViewFamily&) override {}

    void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& View,
        const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters>) override
    {
        Layer = nullptr;
        LayerBuilder = nullptr;
        if (View.bIsSceneCapture || Current.Ends.Num() < 2)
        {
            return;
        }
        FRDGTextureRef SceneDepth = RenderTargets.DepthStencil.GetTexture();
        if (!SceneDepth || SceneDepth->Desc.NumSamples != 1)
        {
            return;
        }
        const FIntRect Scaled = View.bIsViewInfo ? UE::FXRenderingUtils::GetRawViewRectUnsafe(View) : View.UnscaledViewRect;
        const FIntPoint Extent = SceneDepth->Desc.Extent;
        const FIntRect Rect = Scaled.IsEmpty() ? FIntRect(FIntPoint::ZeroValue, Extent)
                                               : FIntRect(Scaled.Min.ComponentMax(FIntPoint::ZeroValue), Scaled.Max.ComponentMin(Extent));
        if (Rect.Area() <= 0)
        {
            return;
        }
        // The lines in clip space of the unjittered projection, widened in pixels of this
        // rectangle (the output's pixels times the render scale) across their screen direction.
        const FVector PreView = View.ViewMatrices.GetPreViewTranslation();
        const FMatrix ToClip = View.ViewMatrices.GetTranslatedViewMatrix() * View.ViewMatrices.GetProjectionNoAAMatrix();
        const float OutputHeight = static_cast<float>(FMath::Max(1, View.UnscaledViewRect.Height()));
        const float HalfWidth = 0.5f * Current.Pixels * static_cast<float>(Rect.Height()) / OutputHeight;
        const FVector2f Size(Rect.Size());
        TArray<FSimpleElementVertex> Quads;
        Quads.Reserve(Current.Ends.Num() * 3);
        for (int32 I = 0; I + 1 < Current.Ends.Num(); I += 2)
        {
            FVector4 A = ToClip.TransformFVector4(FVector4(Current.Ends[I] + PreView, 1.0));
            FVector4 B = ToClip.TransformFVector4(FVector4(Current.Ends[I + 1] + PreView, 1.0));
            FLinearColor Ca = Current.Colours[I], Cb = Current.Colours[I + 1];
            // The near side of the camera only (the executable's clipper): cut at w = 1 cm.
            constexpr double MinW = 1.0;
            if (A.W < MinW && B.W < MinW)
            {
                continue;
            }
            if (A.W < MinW || B.W < MinW)
            {
                const double T = (MinW - A.W) / (B.W - A.W);
                const FVector4 Cut = A + (B - A) * T;
                const FLinearColor Cc = FMath::Lerp(Ca, Cb, static_cast<float>(T));
                if (A.W < MinW)
                {
                    A = Cut;
                    Ca = Cc;
                }
                else
                {
                    B = Cut;
                    Cb = Cc;
                }
            }
            // Pixels of the rectangle (y down), the line's normal there, back to clip space.
            const FVector2f Pa(static_cast<float>((A.X / A.W * 0.5 + 0.5) * Size.X), static_cast<float>((0.5 - A.Y / A.W * 0.5) * Size.Y));
            const FVector2f Pb(static_cast<float>((B.X / B.W * 0.5 + 0.5) * Size.X), static_cast<float>((0.5 - B.Y / B.W * 0.5) * Size.Y));
            FVector2f Dir = Pb - Pa;
            if (Dir.SizeSquared() < 1.0e-8f)
            {
                Dir = FVector2f(0.0f, 1.0f);
            }
            Dir.Normalize();
            const FVector2f Offset(-Dir.Y * HalfWidth * 2.0f / Size.X, Dir.X * HalfWidth * 2.0f / Size.Y);
            const auto Corner = [&Quads](const FVector4& P, float Sign, const FVector2f& O, const FLinearColor& C) {
                // An offset of O in NDC (y up: the pixel offset's y flips).
                Quads.Emplace(FVector4f(static_cast<float>(P.X + Sign * O.X * P.W), static_cast<float>(P.Y - Sign * O.Y * P.W),
                                  static_cast<float>(P.Z), static_cast<float>(P.W)),
                    FVector2D(0.5, 0.5), C, FColor::Black);
            };
            Corner(A, -1.0f, Offset, Ca);
            Corner(A, 1.0f, Offset, Ca);
            Corner(B, 1.0f, Offset, Cb);
            Corner(A, -1.0f, Offset, Ca);
            Corner(B, 1.0f, Offset, Cb);
            Corner(B, -1.0f, Offset, Cb);
        }
        if (Quads.IsEmpty())
        {
            return;
        }
        RDG_EVENT_SCOPE(GraphBuilder, "SaRainStreaks");
        FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(Extent, PF_FloatRGBA, FClearValueBinding::Transparent,
            TexCreate_ShaderResource | TexCreate_RenderTargetable);
        FRDGTextureRef Target = GraphBuilder.CreateTexture(Desc, TEXT("SaRainStreakLayer"));
        FRenderTargetParameters* Parameters = GraphBuilder.AllocParameters<FRenderTargetParameters>();
        Parameters->RenderTargets[0] = FRenderTargetBinding(Target, ERenderTargetLoadAction::EClear);
        Parameters->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepth, ERenderTargetLoadAction::ELoad,
            ERenderTargetLoadAction::ELoad, FExclusiveDepthStencil::DepthRead_StencilNop);
        const ERHIFeatureLevel::Type FeatureLevel = View.GetFeatureLevel();
        GraphBuilder.AddPass(RDG_EVENT_NAME("SaRainStreaks %d lines", Quads.Num() / 6), Parameters, ERDGPassFlags::Raster,
            [Quads = MoveTemp(Quads), Rect, FeatureLevel](FRHICommandList& RHICmdList)
            {
                RHICmdList.SetViewport(Rect.Min.X, Rect.Min.Y, 0.0f, Rect.Max.X, Rect.Max.Y, 1.0f);
                TShaderMapRef<FSimpleElementVS> VertexShader(GetGlobalShaderMap(FeatureLevel));
                TShaderMapRef<FSaElementPS> PixelShader(GetGlobalShaderMap(FeatureLevel));
                FGraphicsPipelineStateInitializer Pso;
                RHICmdList.ApplyCachedRenderTargets(Pso);
                Pso.BoundShaderState.VertexDeclarationRHI = GSimpleElementVertexDeclaration.VertexDeclarationRHI;
                Pso.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
                Pso.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
                Pso.PrimitiveType = PT_TriangleList;
                Pso.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
                // rwRENDERSTATEZTESTENABLE on, ZWRITEENABLE off.
                Pso.DepthStencilState = TStaticDepthStencilState<false, CF_DepthNearOrEqual>::GetRHI();
                // Source alpha over inverse source alpha into a transparent layer: colour · alpha
                // and the coverage, the same lines over the frame once composited.
                Pso.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha,
                    BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
                SetGraphicsPipelineState(RHICmdList, Pso, 0);
                SetShaderParametersLegacyVS(RHICmdList, VertexShader, FMatrix::Identity);
                SetShaderParametersLegacyPS(RHICmdList, PixelShader, GWhiteTexture);
                FBufferRHIRef Buffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
                    RHICmdList, TEXT("SaRainStreaks"), EBufferUsageFlags::Volatile, MakeConstArrayView(Quads));
                RHICmdList.SetStreamSource(0, Buffer, 0);
                RHICmdList.DrawPrimitive(0, Quads.Num() / 3, 1);
            });
        Layer = Target;
        LayerRect = Rect;
        LayerBuilder = &GraphBuilder;
    }

    void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView&,
        FPostProcessingPassDelegateArray& InOutPassCallbacks, bool) override
    {
        if (Pass == EPostProcessingPass::Tonemap && Current.Ends.Num() >= 2)
        {
            InOutPassCallbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FSaRainStreakExtension::Composite_RenderThread));
        }
    }

private:
    FScreenPassTexture Composite_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
    {
        FScreenPassTexture Target = PostPassTarget(GraphBuilder, View, Inputs);
        if (!Target.IsValid() || !Layer || LayerBuilder != &GraphBuilder)
        {
            return Target;
        }
        // The layer is read in the pass: it is declared as its input so RDG allows the access.
        FCopyRectPS::FParameters* Parameters = GraphBuilder.AllocParameters<FCopyRectPS::FParameters>();
        Parameters->InputTexture = Layer;
        Parameters->InputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
        Parameters->RenderTargets[0] = FRenderTargetBinding(Target.Texture, ERenderTargetLoadAction::ELoad);
        const FIntRect Rect = Target.ViewRect;
        const FIntPoint Extent = Target.Texture->Desc.Extent;
        const FIntPoint LayerExtent = Layer->Desc.Extent;
        const FIntRect Source = LayerRect;
        const auto Corner = [&](int32 X, int32 Y, int32 U, int32 V) {
            return FSimpleElementVertex(FVector4f(X * 2.0f / Extent.X - 1.0f, 1.0f - Y * 2.0f / Extent.Y, 0.0f, 1.0f),
                FVector2D(static_cast<double>(U) / LayerExtent.X, static_cast<double>(V) / LayerExtent.Y), FLinearColor::White,
                FColor::Black);
        };
        TArray<FSimpleElementVertex> Quad = {Corner(Rect.Min.X, Rect.Min.Y, Source.Min.X, Source.Min.Y),
            Corner(Rect.Max.X, Rect.Min.Y, Source.Max.X, Source.Min.Y), Corner(Rect.Max.X, Rect.Max.Y, Source.Max.X, Source.Max.Y),
            Corner(Rect.Min.X, Rect.Min.Y, Source.Min.X, Source.Min.Y), Corner(Rect.Max.X, Rect.Max.Y, Source.Max.X, Source.Max.Y),
            Corner(Rect.Min.X, Rect.Max.Y, Source.Min.X, Source.Max.Y)};
        const ERHIFeatureLevel::Type FeatureLevel = View.GetFeatureLevel();
        FRDGTextureRef LayerTexture = Layer;
        GraphBuilder.AddPass(RDG_EVENT_NAME("SaRainStreaksComposite"), Parameters, ERDGPassFlags::Raster,
            [Quad = MoveTemp(Quad), Extent, FeatureLevel, LayerTexture](FRHICommandList& RHICmdList)
            {
                RHICmdList.SetViewport(0.0f, 0.0f, 0.0f, Extent.X, Extent.Y, 1.0f);
                TShaderMapRef<FSimpleElementVS> VertexShader(GetGlobalShaderMap(FeatureLevel));
                TShaderMapRef<FSaElementPS> PixelShader(GetGlobalShaderMap(FeatureLevel));
                FGraphicsPipelineStateInitializer Pso;
                RHICmdList.ApplyCachedRenderTargets(Pso);
                Pso.BoundShaderState.VertexDeclarationRHI = GSimpleElementVertexDeclaration.VertexDeclarationRHI;
                Pso.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
                Pso.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
                Pso.PrimitiveType = PT_TriangleList;
                Pso.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
                Pso.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
                Pso.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
                SetGraphicsPipelineState(RHICmdList, Pso, 0);
                SetShaderParametersLegacyVS(RHICmdList, VertexShader, FMatrix::Identity);
                FTexture LayerResource;
                LayerResource.TextureRHI = LayerTexture->GetRHI();
                LayerResource.SamplerStateRHI = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
                SetShaderParametersLegacyPS(RHICmdList, PixelShader, &LayerResource);
                FBufferRHIRef Buffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
                    RHICmdList, TEXT("SaRainStreaksComposite"), EBufferUsageFlags::Volatile, MakeConstArrayView(Quad));
                RHICmdList.SetStreamSource(0, Buffer, 0);
                RHICmdList.DrawPrimitive(0, 2, 1);
            });
        return Target;
    }

    FStreakDraw Current;
    FRDGTextureRef Layer{};
    FIntRect LayerRect;
    const FRDGBuilder* LayerBuilder{};
};

struct FSection
{
    TArray<FVector> Positions;
    TArray<int32> Triangles;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;

    // One vertex in the world material's layout (SaBootstrapFx.cpp): the day colour as the linear
    // value of the game's byte, the night pair as bytes.
    int32 Add(const FVector& P, const FVector2D& Uv, const FColor& Bytes)
    {
        Positions.Add(P);
        Uvs.Add(Uv);
        Colours.Add(FLinearColor::FromSRGBColor(Bytes));
        Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
        Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        return Positions.Num() - 1;
    }
    // Both windings: RenderWare's immediate mode draws these without culling.
    void Quad(int32 A, int32 B, int32 C, int32 D)
    {
        Triangles.Append({A, B, C, A, C, D, A, C, B, A, D, C});
    }
};

sa::Vector3 Cross(const sa::Vector3& A, const sa::Vector3& B)
{
    return {A.y * B.z - A.z * B.y, A.z * B.x - A.x * B.z, A.x * B.y - A.y * B.x};
}

sa::Vector3 Normalised(const sa::Vector3& V)
{
    const float L = std::sqrt(V.x * V.x + V.y * V.y + V.z * V.z);
    return L > 1e-6f ? sa::Vector3{V.x / L, V.y / L, V.z / L} : sa::Vector3{1.f, 0.f, 0.f};
}

sa::Vector3 Add(const sa::Vector3& A, const sa::Vector3& B, float K)
{
    return {A.x + B.x * K, A.y + B.y * K, A.z + B.z * K};
}

// The camera matrix of a step from its forward vector: right = forward x z, up = right x forward.
void CameraAxes(const sa::Vector3& Forward, sa::Vector3& Right, sa::Vector3& Up)
{
    Right = Normalised(Cross(Forward, {0.f, 0.f, 1.f}));
    Up = Cross(Right, Forward);
}

// The world the plant manager reads: the collision world's building sectors.
class FPlantWorld final : public sa::plants::PlantWorld
{
public:
    sa::CollisionWorld* Collision{};
    const sa::plants::PlantSurfaces* Surfaces{};
    mutable TMap<int32, bool> FriendlyModels;

    const std::vector<std::int32_t>& SectorBuildings(std::int32_t X, std::int32_t Y) const override
    {
        return Collision->SectorBuildings(X, Y);
    }
    // CPlantColEntEntry's reference: a building the streamer removed has left its sectors.
    bool Exists(std::int32_t Entity) const override
    {
        if (Entity < 0)
        {
            return false;
        }
        const sa::Vector3& P = Collision->BuildingAt(Entity).matrix.position;
        const std::int32_t X = FMath::Clamp(sa::CollisionWorld::SectorX(P.x), 0, sa::CollisionWorld::kSectors - 1);
        const std::int32_t Y = FMath::Clamp(sa::CollisionWorld::SectorY(P.y), 0, sa::CollisionWorld::kSectors - 1);
        for (const std::int32_t E : Collision->SectorBuildings(X, Y))
        {
            if (E == Entity)
            {
                return true;
            }
        }
        return false;
    }
    const sa::ColModel* Col(std::int32_t Entity) const override
    {
        return &Collision->Model(Collision->BuildingAt(Entity).model);
    }
    sa::Matrix EntityMatrix(std::int32_t Entity) const override { return Collision->BuildingAt(Entity).matrix; }
    // Not kept by the collision world: every building counts as the outside world (area 0).
    std::int32_t AreaCode(std::int32_t) const override { return 0; }
    bool IsProcObject(std::int32_t) const override { return false; }
    // The model type is not kept either: every building with a plant or object surface counts
    // as an atomic model (timed objects included).
    bool PlantFriendlyAtomic(std::int32_t Entity) const override
    {
        const int32 Model = Collision->BuildingAt(Entity).model;
        if (const bool* Found = FriendlyModels.Find(Model))
        {
            return *Found;
        }
        const bool Friendly = sa::plants::PlantFriendly(Collision->Model(Model), *Surfaces);
        FriendlyModels.Add(Model, Friendly);
        return Friendly;
    }
};

struct FWeatherFxState
{
    bool bInit{}, bDisabled{}, bNoPlants{}, bLog{};
    // -SaRainStreaksExeWidth: the streaks one pixel wide at any resolution, as the executable's
    // D3D9 line list draws them. By default they are height / 480 pixels wide (bug 340, ADR 0194).
    bool bRainStreaksExeWidth{};
    int32 StreakLogSteps{};
    float StreakPixelsOverride{}; // -SaRainStreakPixels=<n>: a fixed width in pixels (diagnostic)
    // Evidence for the plants' pop-in (-SaPlantsPopLog): the triangles drawn in the last step and
    // what appeared since the start (docs/notes/plants.ru.md).
    bool bPopLog{};
    TMap<uint64, int32> PlantsShown;
    int64 PlantsAppeared{}, PlantsAppearedNear{}, PlantsPopped{}, PlantsPoppedInView{}, PlantSteps{}, PlantStepsPoolFull{};
    double PlantsAppearDistance{};
    int32 PlantPoolMost{};
    // The grass seen (-SaPlantsPopLog, bug 195): the drawn plants inside the drawn camera's own
    // frustum, by 10 m ring of distance, each weighted by its alpha / 255, summed over the steps.
    static constexpr int32 PlantRings = 20;
    double PlantsSeenRing[PlantRings]{};
    double PlantsSeen{}, PlantsSeenDistance{};
    int64 PlantsSeenSteps{};
    // CPlantMgr::Render's TheCamera.IsSphereVisible(centre, radius) per triangle (bug 195): the
    // drawn camera's frustum widened by PlantCullMargin degrees a side for the frames drawn
    // before the next step (deviation: the executable's frustum is the frame's own).
    // -SaPlantsNoCull draws every triangle near the camera, as before.
    bool bPlantsCull{true};
    float PlantCullMargin{25.0f};
    // -SaPlantsEveryStep: the plants built at every step, not once per 30 FPS frame (ADR 0169).
    bool bPlantsEveryStep{};
    FString ContentRoot;
    TSet<FString> Logged;

    Rain RainState;
    RainStreaks Streaks;
    RainGrain Grain;
    HeatHaze Haze;
    MovingFog Fog;
    // rand of the render-side functions: a stream of their own (as SpeedFX): the executable
    // calls the game's rand from the frame's rendering.
    sa::CrtRandom RenderRandom{0x5A17};

    std::vector<LineVertex> Lines;
    std::vector<FogQuad> FogQuads;
    HeatHazeFrame HazeFrame;
    int32 HazeWidth{}, HazeHeight{};
    int32 GrainAlpha{-1};
    TArray<uint8> GrainPixels;
    bool bGrainChanged{};

    sa::plants::PlantMgr Plants;
    sa::plants::PlantSurfaces Surfaces;
    FPlantWorld PlantWorld;
    bool bPlantsLoaded{};
    // The plants in patches (docs/notes/plants.ru.md, bug 195): bucket 0 holds the triangles near
    // the camera (or fading in) and is regenerated every step; buckets 1..N hold the far ones by
    // their loc tri index and one of them is regenerated a step, in turn. A far triangle a bucket
    // holds is drawn from that bucket until the bucket's next turn. Each bucket is its own mesh,
    // uploaded only when its plants changed.
    struct FPlantBucket
    {
        std::vector<sa::plants::PlantInstance> List;
        TSet<uint64> Keys;    // the far patches the bucket holds
        uint32 Hash{};
        bool bDirty{};
        FBox3f Bounds{ForceInit}; // the box of the vertices last uploaded
        TWeakObjectPtr<USaImmediateMeshComponent> Mesh;
    };
    TArray<FPlantBucket> PlantBuckets;
    bool bPlantsSortByDistance{}; // -SaPlantsSortByDistance: each bucket sorted by its own box (before bug 312)
    // -SaPlantsOrderLog (bug 312): the buckets' order as Unreal sorts translucent primitives
    // (distance from the view to the bounds' centre plus the offset), and how often it changed.
    bool bPlantsOrderLog{};
    TArray<int32> PlantOrder;
    int64 PlantOrderFrames{}, PlantOrderChanges{};
    int32 PlantFarBuckets{4};   // -SaPlantsFarEvery=N (0: every triangle every step, as before)
    float PlantNearDist{30.0f}; // -SaPlantsNear=<m>
    uint32 PlantFarTurn{};
    int32 PlantsTotal{};
    bool bPlantsDirty{};        // the procedural mesh diagnostic (bucket 0 only)
    FSaWeaponModel GrassModels[4];
    bool bModelsLoaded[4]{};

    TStrongObjectPtr<UTexture2D> White, CloudMask, Reflect;
    TStrongObjectPtr<UTexture2D> GrassTextures[8];
    TStrongObjectPtr<UMaterialInterface> AlphaParent, OverlayParent;
    TMap<UTexture2D*, TStrongObjectPtr<UMaterialInstanceDynamic>> AlphaMaterials, OverlayMaterials;

    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<USaImmediateMeshComponent> Mesh;
    TWeakObjectPtr<UProceduralMeshComponent> PlantMesh;
    bool bPlantsProcedural{};

    TStrongObjectPtr<UMaterialInstanceDynamic> Post;
    bool bPostTried{};
    TWeakObjectPtr<UWorld> PostAddedTo;
    TStrongObjectPtr<UTexture2D> GrainTexture, HazeTexture;
    int32 LastHazeCount{-1};
    TSharedPtr<FSaHeatHazeExtension, ESPMode::ThreadSafe> HazeExtension;
    // The rain streaks over the finished frame (bug 340); -SaRainStreaksInScene draws them as
    // translucent quads in the scene instead, under TSR, as before (diagnostic).
    TSharedPtr<FSaRainStreakExtension, ESPMode::ThreadSafe> StreakExtension;
    bool bStreaksInScene{};
    bool bStreaksSent{};
    bool bHazeInMaterial{};     // -SaHeatHazeInMaterial: the haze in M_GtaWeatherPost's loop, as before
    float PostWeight{-1.0f};

    void Once(const FString& Key, const FString& Text)
    {
        if (!Logged.Contains(Key))
        {
            Logged.Add(Key);
            UE_LOG(LogSaWeatherFx, Display, TEXT("%s"), *Text);
        }
    }

    UMaterialInterface* Material(UTexture2D* Texture, bool bOverlay)
    {
        if (!AlphaParent.IsValid())
        {
            AlphaParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha"),
                nullptr, LOAD_NoWarn | LOAD_Quiet));
            if (!AlphaParent.IsValid())
            {
                AlphaParent.Reset(LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha"), nullptr, LOAD_NoWarn | LOAD_Quiet));
            }
            OverlayParent.Reset(LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/SaMaterials/Fx/M_GtaCorona_Overlay.M_GtaCorona_Overlay"), nullptr, LOAD_NoWarn | LOAD_Quiet));
            if (!OverlayParent.IsValid())
            {
                Once(TEXT("overlay"), TEXT("Weather FX: M_GtaCorona_Overlay is missing; the wet-road reflections are not drawn."));
            }
        }
        UMaterialInterface* Parent = bOverlay ? OverlayParent.Get() : AlphaParent.Get();
        if (!Parent || !Texture)
        {
            return nullptr;
        }
        auto& Map = bOverlay ? OverlayMaterials : AlphaMaterials;
        if (const TStrongObjectPtr<UMaterialInstanceDynamic>* Found = Map.Find(Texture))
        {
            return Found->Get();
        }
        UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
        M->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
        Map.Add(Texture, TStrongObjectPtr<UMaterialInstanceDynamic>(M));
        return M;
    }
};

FWeatherFxState& State()
{
    static TSaPerRun<FWeatherFxState> S;
    return S.Get();
}

FVector ToUnreal(const sa::Vector3& P, const sa::Vector3& Origin)
{
    return FVector((P.x - Origin.x) * 100.0, -(P.y - Origin.y) * 100.0, (P.z - Origin.z) * 100.0);
}

void Init(FWeatherFxState& S, const sa::SurfaceInfos& Surfaces, sa::CollisionWorld& Collision)
{
    S.bInit = true;
    S.bDisabled = FParse::Param(SaCommandLine(), TEXT("SaNoWeatherFx"));
    S.bNoPlants = FParse::Param(SaCommandLine(), TEXT("SaNoPlants"));
    S.bLog = FParse::Param(SaCommandLine(), TEXT("SaWeatherFxLog"));
    S.bHazeInMaterial = FParse::Param(SaCommandLine(), TEXT("SaHeatHazeInMaterial"));
    S.bRainStreaksExeWidth = FParse::Param(SaCommandLine(), TEXT("SaRainStreaksExeWidth"));
    FParse::Value(SaCommandLine(), TEXT("SaRainStreakPixels="), S.StreakPixelsOverride);
    S.bStreaksInScene = FParse::Param(SaCommandLine(), TEXT("SaRainStreaksInScene"));
    UE_LOG(LogSaWeatherFx, Log, TEXT("Weather FX: rain streaks %s"),
        S.bRainStreaksExeWidth
            ? TEXT("one pixel wide, as the executable's lines (-SaRainStreaksExeWidth)")
            : TEXT("height / 480 pixels wide (deviation, ADR 0194; -SaRainStreaksExeWidth for one pixel)"));
    UE_LOG(LogSaWeatherFx, Log, TEXT("Weather FX: rain streaks %s"),
        S.bStreaksInScene ? TEXT("in the scene under TSR (-SaRainStreaksInScene, diagnostic)")
                          : TEXT("over the finished frame, after the upscaler, depth tested (ADR 0194)"));
    FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), S.ContentRoot);
    if (S.ContentRoot.IsEmpty())
    {
        S.bNoPlants = true;
        return;
    }
    const FString Particle = FPaths::Combine(S.ContentRoot, TEXT("textures"), TEXT("particle"));
    S.White.Reset(LoadPngTexture(FPaths::Combine(Particle, TEXT("white.png")), false));
    S.CloudMask.Reset(LoadPngTexture(FPaths::Combine(Particle, TEXT("cloudmasked.png")), false, true));
    S.Reflect.Reset(LoadPngTexture(FPaths::Combine(Particle, TEXT("coronareflect.png")), false, true));
    if (!S.bNoPlants)
    {
        // CPlantMgr::Initialise: plants.dat, txgrass0_0..1_3 of plant1.txd, grass0_1..grass0_4.
        FString Text;
        std::string Error;
        if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(S.ContentRoot, TEXT("data"), TEXT("plants.dat"))) ||
            !S.Plants.surfProps.Load(TCHAR_TO_UTF8(*Text), &Error))
        {
            UE_LOG(LogSaWeatherFx, Warning, TEXT("Plants: data/plants.dat not read (%hs); no plants."), Error.c_str());
            S.bNoPlants = true;
        }
        else
        {
            S.bPlantsLoaded = true;
            S.Surfaces = sa::plants::PlantSurfaces::From(Surfaces);
            S.PlantWorld.Collision = &Collision;
            S.PlantWorld.Surfaces = &S.Surfaces;
            for (int32 Set = 0; Set < 2; ++Set)
            {
                for (int32 Uv = 0; Uv < 4; ++Uv)
                {
                    S.GrassTextures[Set * 4 + Uv].Reset(LoadPngTexture(FPaths::Combine(S.ContentRoot, TEXT("textures"),
                        TEXT("grass"), FString::Printf(TEXT("txgrass%d_%d.png"), Set, Uv)), true));
                }
            }
            for (int32 M = 0; M < 4; ++M)
            {
                FString ModelError;
                S.bModelsLoaded[M] = SaLoadWeaponModel(FPaths::Combine(S.ContentRoot, TEXT("plants"),
                    FString::Printf(TEXT("grass0_%d.glb"), M + 1)), S.GrassModels[M], ModelError);
                if (!S.bModelsLoaded[M])
                {
                    UE_LOG(LogSaWeatherFx, Warning, TEXT("Plants: plants/grass0_%d.glb not read: %s"), M + 1, *ModelError);
                }
            }
            UE_LOG(LogSaWeatherFx, Display, TEXT("Plants: %d surfaces with plants in plants.dat."), S.Plants.surfProps.allocated);
            // The draw distances: by default a deviation (docs/notes/plants.ru.md) that draws the
            // grass further, keeps more triangles and fades each new triangle in over time;
            // -SaPlantsExe the executable's 60 m (+20 m fade), 100 m and 256 triangles, drawn at once.
            sa::plants::PlantDrawOptions Options;
            const bool bExe = FParse::Param(SaCommandLine(), TEXT("SaPlantsExe"));
            if (!bExe)
            {
                // "Far" of the grass option (ADR 0026, 0168): full to 150 m, gone at 170 m, triangles
                // within 190 m, and a pool big enough for them; thinned from 60 m as before.
                Options.farDist = 150.0f;
                Options.poolDistance = 190.0f;
                Options.poolSize = 2048;
                Options.fadeIn = true;
                Options.thinFrom = 60.0f;
            }
            FParse::Value(SaCommandLine(), TEXT("SaPlantsThin="), Options.thinFrom);
            if (FParse::Value(SaCommandLine(), TEXT("SaPlantsFar="), Options.farDist))
            {
                Options.poolDistance = Options.farDist + 40.0f;
            }
            FParse::Value(SaCommandLine(), TEXT("SaPlantsPool="), Options.poolSize);
            S.Plants.Configure(Options);
            UE_LOG(LogSaWeatherFx, Display,
                TEXT("Plants: %s: full to %.0f m, gone at %.0f m, triangles within %.0f m, a pool of %d, new triangles %s, thinned from %.0f m."),
                bExe ? TEXT("the executable's distances") : TEXT("generous distances (deviation, -SaPlantsExe for the executable's)"),
                S.Plants.Options().farDist, S.Plants.Options().farDist + 20.0f, S.Plants.Options().poolDistance,
                S.Plants.Options().poolSize, S.Plants.Options().fadeIn ? TEXT("fade in") : TEXT("drawn at once"),
                S.Plants.Options().thinFrom);
            S.bPopLog = FParse::Param(SaCommandLine(), TEXT("SaPlantsPopLog"));
            S.bPlantsCull = !FParse::Param(SaCommandLine(), TEXT("SaPlantsNoCull"));
            FParse::Value(SaCommandLine(), TEXT("SaPlantsCullMargin="), S.PlantCullMargin);
            S.PlantCullMargin = FMath::Clamp(S.PlantCullMargin, 0.0f, 60.0f);
            S.bPlantsEveryStep = FParse::Param(SaCommandLine(), TEXT("SaPlantsEveryStep"));
            UE_LOG(LogSaWeatherFx, Display, TEXT("Plants: built %s."), S.bPlantsEveryStep
                ? TEXT("at every step (-SaPlantsEveryStep)")
                : TEXT("once per 30 FPS frame, as Game::RenderScene draws them (deviation from building at every step: -SaPlantsEveryStep)"));
            UE_LOG(LogSaWeatherFx, Display, TEXT("Plants: %s."), S.bPlantsCull
                ? *FString::Printf(TEXT("triangles outside the view not drawn (IsSphereVisible, %.0f degrees of margin a side; -SaPlantsNoCull draws all)"), S.PlantCullMargin)
                : TEXT("every triangle near the camera drawn (-SaPlantsNoCull)"));
            // The plants' upload budget (the executable transformed every plant on the CPU each
            // frame): far patches regenerated one bucket a step (deviation).
            FParse::Value(SaCommandLine(), TEXT("SaPlantsFarEvery="), S.PlantFarBuckets);
            FParse::Value(SaCommandLine(), TEXT("SaPlantsNear="), S.PlantNearDist);
            S.PlantFarBuckets = FParse::Param(SaCommandLine(), TEXT("SaPlantsProceduralMesh")) ? 0 : FMath::Clamp(S.PlantFarBuckets, 0, 16);
            S.PlantBuckets.SetNum(1 + S.PlantFarBuckets);
            UE_LOG(LogSaWeatherFx, Display, TEXT("Plants: patches beyond %.0f m regenerated one bucket of %d a step%s."),
                S.PlantNearDist, S.PlantFarBuckets,
                S.PlantFarBuckets > 0 ? TEXT(" (deviation, -SaPlantsFarEvery=0 for every step)") : TEXT(" (none: every step)"));
        }
    }
}

}

// The plant manager keeps this world's collision and its building indices: a level reopened
// for a new game or a load builds the state again (it crashed in ColEntityCacheUpdate on the
// freed collision world once the old world was no longer leaked, bug 217).
void ASaBootstrapGameMode::ReleaseWeatherFx()
{
    State() = FWeatherFxState();
}

void ASaBootstrapGameMode::StepWeatherRain(const sa::WeatherInputs& Conditions)
{
    FWeatherFxState& S = State();
    if (!S.bInit)
    {
        Init(S, PedSurfaces, Collision);
    }
    // CWeather::AddRain runs once a frame of the executable (the end of CWeather::Update in
    // CGame::Process): once per 30 FPS frame here (StepRate::Tick), not at every step, so that
    // its splashes, haze and StreamAfterRainTimer count as at 30 FPS whatever the step rate
    // (bug 340).
    if (S.bDisabled || !Rate.Tick())
    {
        return;
    }
    const sa::WeatherState& W = GameWeather.State();
    RainInputs In;
    In.camNoRain = Conditions.camNoRain;
    In.playerNoRain = Conditions.playerNoRain;
    In.underWaterness = W.underWaterness;
    In.currArea = CurrArea;
    In.playerAreaCode = CurrArea;
    In.cameraPosition = Conditions.cameraPosition;
    In.cameraForward = Conditions.cameraForward;
    In.cameraOrientation = std::atan2(Conditions.cameraForward.x, Conditions.cameraForward.y);
    // The first person look behind and the car's roof are not ported: false.
    In.rain = W.rain;
    In.wind = W.wind;
    In.windDir = W.windDir;
    In.verticalLine = [this](const sa::Vector3& Origin, float ZEnd, float& HitZ) {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.dummies = true;
        sa::ColPoint Point;
        std::int32_t Entity = -1;
        if (!Collision.ProcessVerticalLine(Origin, ZEnd, Point, Entity, Query))
        {
            return false;
        }
        HitZ = Point.point.z;
        return true;
    };
    std::vector<sa::vehfx::Particle> Particles;
    S.RainState.Add(In, Random, Particles);
    for (const sa::vehfx::Particle& P : Particles)
    {
        AddVehicleParticle(P);
    }
    if (S.bLog && !Particles.empty())
    {
        S.Once(TEXT("rain particles"), FString::Printf(TEXT("Weather FX: AddRain added %d particles (rain %.2f, wind %.2f)."),
            static_cast<int32>(Particles.size()), W.rain, W.wind));
    }
}

void ASaBootstrapGameMode::StepWeatherFx()
{
    FWeatherFxState& S = State();
    if (!S.bInit)
    {
        Init(S, PedSurfaces, Collision);
    }
    const sa::WeatherState& W = GameWeather.State();
    sa::Vector3 Forward{0.f, 1.f, 0.f};
    const sa::Vector3 Camera = StepCameraPosition(&Forward);
    sa::Vector3 Right, Up;
    CameraAxes(Forward, Right, Up);
    // The render-side functions below run once a frame of the executable (Game::RenderScene,
    // RenderEffects, CPostEffects at 30 FPS): once per 30 FPS frame (StepRate::Tick), with that
    // frame's time step, not at every step of the simulation (60 Hz by default; bug 340).
    const float TimeStep = Rate.scaled ? Timer.State().timeStep / Rate.frames : Timer.State().timeStep;
    FVector2D Viewport(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(Viewport);
    }
    if (!S.bDisabled && Rate.Tick())
    {
        // CWeather::RenderRainStreaks (Game::RenderScene).
        RainStreakInputs Streak;
        Streak.rain = W.rain;
        Streak.fogReduction = TimeCycle.FogReduction();
        Streak.camNoRain = Zones.CamNoRain();
        Streak.playerNoRain = Zones.PlayerNoRain();
        Streak.underWaterness = W.underWaterness;
        Streak.currArea = CurrArea;
        Streak.cameraPosition = Camera;
        Streak.cameraForward = Forward;
        Streak.wind = W.wind;
        Streak.windDir = W.windDir;
        S.Lines.clear();
        S.Streaks.Render(Streak, S.RenderRandom, S.Lines);
        // -SaWeatherFxLog, every 60 frames of 30 FPS (2 s): what the streaks are (bug 340).
        if (S.bLog && (++S.StreakLogSteps % 60) == 0)
        {
            int32 MaxAlpha = 0;
            float Near = 1.0e9f, Far = 0.0f;
            for (std::size_t I = 0; I < S.Lines.size(); I += 2)
            {
                const LineVertex& V = S.Lines[I];
                MaxAlpha = FMath::Max<int32>(MaxAlpha, V.alpha);
                const float D = FMath::Sqrt(FMath::Square(V.position.x - Camera.x) + FMath::Square(V.position.y - Camera.y) +
                    FMath::Square(V.position.z - Camera.z));
                Near = FMath::Min(Near, D);
                Far = FMath::Max(Far, D);
            }
            UE_LOG(LogSaWeatherFx, Display,
                TEXT("Weather FX: rain %.2f (frame %u), streak strength %u, fog reduction %d, %d lines, max alpha %d, %.1f..%.1f m from the camera"),
                W.rain, Rate.frameCounter, S.Streaks.currentStrength, Streak.fogReduction, static_cast<int32>(S.Lines.size() / 2), MaxAlpha,
                S.Lines.empty() ? 0.0f : Near, Far);
        }

        // CClouds::MovingFogRender (Game::RenderEffects).
        MovingFogInputs FogIn;
        FogIn.foggynessSf = W.foggynessSf;
        FogIn.currArea = CurrArea;
        FogIn.playerAreaCode = CurrArea;
        FogIn.timeStep = TimeStep;
        FogIn.camNoRain = Zones.CamNoRain();
        FogIn.playerNoRain = Zones.PlayerNoRain();
        FogIn.underWaterness = W.underWaterness;
        FogIn.cameraPosition = Camera;
        FogIn.cameraRight = Right;
        FogIn.cameraUp = Up;
        if (TimeCycleLoaded)
        {
            FogIn.skyBottomRed = TimeCycle.Current().skyBottomRed;
            FogIn.skyBottomGreen = TimeCycle.Current().skyBottomGreen;
            FogIn.skyBottomBlue = TimeCycle.Current().skyBottomBlue;
        }
        S.FogQuads.clear();
        S.Fog.Render(FogIn, S.RenderRandom, S.FogQuads);

        // CPostEffects::Update and Render: the rain grain, then the heat haze.
        S.Grain.Update(W.rain);
        RainGrainInputs GrainIn;
        GrainIn.rain = W.rain;
        GrainIn.camNoRain = Zones.CamNoRain();
        GrainIn.playerNoRain = Zones.PlayerNoRain();
        GrainIn.underWaterness = W.underWaterness;
        GrainIn.currArea = CurrArea;
        GrainIn.cameraZ = Camera.z;
        S.GrainAlpha = S.Grain.Render(GrainIn);
        if (S.GrainAlpha >= 0)
        {
            // CPostEffects::Grain(alpha, true): a new 256 x 256 noise each frame (the executable
            // seeds rand from the clock for it; the port's own stream draws it).
            S.GrainPixels.SetNumUninitialized(256 * 256);
            for (uint8& Pixel : S.GrainPixels)
            {
                Pixel = static_cast<uint8>(S.RenderRandom.Next());
            }
            S.bGrainChanged = true;
        }
        HeatHazeRenderInputs HazeIn;
        HazeIn.scriptHeatHaze = Cheats && Cheats->HeatHaze(); // m_bHeatHazeFX: only the Funhouse cheat sets it here
        HazeIn.heatHaze = W.heatHaze;
        HazeIn.heatHazeFxControl = W.heatHazeFxControl;
        HazeIn.underWaterness = W.underWaterness;
        const HeatHazeCall Call = SelectHeatHaze(HazeIn);
        S.HazeWidth = FMath::Max(1, FMath::FloorToInt(Viewport.X));
        S.HazeHeight = FMath::Max(1, FMath::FloorToInt(Viewport.Y));
        if (Call.call)
        {
            if (Call.alphaMaskMode)
            {
                S.Once(TEXT("mask"), TEXT("Weather FX: not ported: the heat haze's alpha mask mode (FX heat haze emitters)."));
            }
            S.Haze.Render(Call.intensity, S.HazeWidth, S.HazeHeight, TimeStep, S.RenderRandom, S.HazeFrame);
        }
        else
        {
            S.HazeFrame.quads.clear();
        }
        if (S.bLog)
        {
            S.Once(FString::Printf(TEXT("state %d %d %d %d"), S.Lines.empty() ? 0 : 1, S.FogQuads.empty() ? 0 : 1,
                       S.GrainAlpha >= 0 ? 1 : 0, S.HazeFrame.quads.empty() ? 0 : 1),
                FString::Printf(TEXT("Weather FX: %d streak lines, %d fog quads, grain %d, heat haze %d quads alpha %d "
                    "(weather %d->%d, rain %.2f, fog SF %.2f, heat haze %.2f)."),
                    static_cast<int32>(S.Lines.size() / 2), static_cast<int32>(S.FogQuads.size()), S.GrainAlpha,
                    static_cast<int32>(S.HazeFrame.quads.size()), S.HazeFrame.alpha, W.oldWeatherType, W.newWeatherType,
                    W.rain, W.foggynessSf, W.heatHaze));
        }
    }

    // CPlantMgr::Update (CGame::Process) and CPlantMgr::Render (Game::RenderScene).
    if (!S.bNoPlants && S.bPlantsLoaded)
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, PlantsStep);
        SA_SYSTEM_SCOPE(Grass);
        // Deviation (PlantDrawOptions::fadeIn): the new triangles' fade, once per 30 FPS frame.
        if (Rate.Tick())
        {
            S.Plants.StepAppear();
        }
        S.Plants.Update(Camera, S.PlantWorld, S.Surfaces, Timer.State().timeInMilliseconds, W.wind, CurrArea, Random);
        // Fewer rebuilds (bug 195, ADR 0169): CPlantMgr::Render runs once a frame of the executable
        // (Game::RenderScene at 30 FPS), the step at SimHz (60 by default). The plants are built and
        // uploaded once a 30 FPS frame (StepRate::Tick), not at every step: the wind bend and the fades
        // advance as often as the executable draws them. -SaPlantsEveryStep builds them every step.
        if (S.bPlantsEveryStep || Rate.Tick())
        {
            sa::plants::RenderInputs In;
            In.fxQuality = MenuSettings.fxQuality;
            In.dnBalance = DNBalance;
            // CPlantMgr::Render asks TheCamera.IsSphereVisible(centre, radius) of every triangle: the
            // drawn camera's frustum (the one on screen), widened by a margin for the frames drawn
            // with these plants before the next step while the camera turns in real time.
            const APlayerController* ViewPlayer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
            const float ViewFov = ViewPlayer && ViewPlayer->PlayerCameraManager ? ViewPlayer->PlayerCameraManager->GetFOVAngle() : 70.0f;
            const sa::Vector3 ViewForward = DrawnCameraSet ? DrawnCameraForward : Forward;
            const sa::Vector3 ViewUp = DrawnCameraSet ? DrawnCameraUp : Up;
            const sa::Vector3 ViewRight{ViewForward.y * ViewUp.z - ViewForward.z * ViewUp.y,
                ViewForward.z * ViewUp.x - ViewForward.x * ViewUp.z, ViewForward.x * ViewUp.y - ViewForward.y * ViewUp.x};
            const sa::Vector3 ViewPosition = DrawnCameraSet ? GtaCamera(nullptr) : Camera;
            const int32 ViewW = FMath::Max(1, FMath::FloorToInt(Viewport.X)), ViewH = FMath::Max(1, FMath::FloorToInt(Viewport.Y));
            const sa::CameraFrustum CullFrustum = sa::CameraFrustum::Make(ViewPosition, ViewRight, ViewForward, ViewUp,
                FMath::Min(ViewFov + 2.0f * S.PlantCullMargin, 170.0f), ViewW, ViewH, 0.0f, 100000.0f);
            if (S.bPlantsCull)
            {
                In.sphereVisible = [&CullFrustum](const sa::Vector3& Centre, float Radius) { return CullFrustum.IsSphereVisible(Centre, Radius); };
            }
            std::vector<sa::plants::TriPlant> Tris;
            S.Plants.TriPlants(In, Tris);
            if (S.PlantBuckets.IsEmpty())
            {
                S.PlantBuckets.SetNum(1);
                S.PlantFarBuckets = 0;
            }
            // CPlantMgr::Render's batches over the triangles (RenderTris: the same plants and the same
            // generator state); each patch's plants go to its bucket, or nowhere while a far bucket
            // that is not regenerated this step still holds it.
            const int32 FarBuckets = S.PlantFarBuckets;
            const int32 Turn = FarBuckets > 0 ? 1 + static_cast<int32>(S.PlantFarTurn++ % static_cast<uint32>(FarBuckets)) : 0;
            const float NearSq = S.PlantNearDist * S.PlantNearDist;
            std::vector<sa::plants::PlantInstance> NearList, TurnList;
            TSet<uint64> TurnKeys;
            const auto PatchKey = [](const sa::plants::TriPlant& T) {
                return (static_cast<uint64>(static_cast<uint16>(T.locTri)) << 48) ^
                    (static_cast<uint64>(GetTypeHash(T.center.x) ^ GetTypeHash(T.center.y) * 31u) << 16) ^
                    (static_cast<uint64>(T.modelId) << 8) ^ static_cast<uint64>(T.uvOffset);
            };
            S.Plants.RenderTris(In, Tris, S.RenderRandom, [&](std::size_t K) -> std::vector<sa::plants::PlantInstance>* {
                const sa::plants::TriPlant& T = Tris[K];
                if (FarBuckets <= 0 || T.locTri < 0)
                {
                    return &NearList;
                }
                const int32 Bucket = 1 + T.locTri % FarBuckets;
                const uint64 Key = PatchKey(T);
                if (Bucket == Turn)
                {
                    const float Dx = T.center.x - Camera.x, Dy = T.center.y - Camera.y, Dz = T.center.z - Camera.z;
                    // A triangle fading in changes its alpha every 30 FPS frame: it stays near.
                    if (Dx * Dx + Dy * Dy + Dz * Dz >= NearSq && T.alpha == T.baseAlpha)
                    {
                        TurnKeys.Add(Key);
                        return &TurnList;
                    }
                    return &NearList;
                }
                return S.PlantBuckets[Bucket].Keys.Contains(Key) ? nullptr : &NearList;
            });
            const auto Store = [](FWeatherFxState::FPlantBucket& B, std::vector<sa::plants::PlantInstance>&& List) {
                uint32 Hash = static_cast<uint32>(List.size());
                for (const sa::plants::PlantInstance& P : List)
                {
                    Hash = HashCombineFast(Hash, GetTypeHash(P.position.x) ^ GetTypeHash(P.position.y) * 31u);
                    Hash = HashCombineFast(Hash, GetTypeHash(P.bend) ^ (static_cast<uint32>(P.alpha) << 8) ^ P.red);
                }
                if (Hash != B.Hash || List.size() != B.List.size())
                {
                    B.Hash = Hash;
                    B.List = std::move(List);
                    B.bDirty = true;
                }
            };
            Store(S.PlantBuckets[0], std::move(NearList));
            S.bPlantsDirty |= S.PlantBuckets[0].bDirty;
            if (Turn > 0)
            {
                S.PlantBuckets[Turn].Keys = MoveTemp(TurnKeys);
                Store(S.PlantBuckets[Turn], std::move(TurnList));
            }
            S.PlantsTotal = 0;
            for (const FWeatherFxState::FPlantBucket& B : S.PlantBuckets)
            {
                S.PlantsTotal += static_cast<int32>(B.List.size());
            }
            CSV_CUSTOM_STAT(SaUnreal, PlantsNear, static_cast<int32>(S.PlantBuckets[0].List.size()), ECsvCustomStatOp::Set);
            if (S.bPopLog)
            {
                // A triangle's plants appear at the alpha it is first drawn with: low when it comes in
                // through the distance fade (or the fade-in), half its plants.dat alpha or more when it
                // pops in. In view: within
                // 45 degrees of the camera's forward direction.
                // Every triangle near the camera, as without the view test, so that the counts do not
                // depend on where the camera looks.
                std::vector<sa::plants::TriPlant> AllTris;
                if (In.sphereVisible)
                {
                    sa::plants::RenderInputs All = In;
                    All.sphereVisible = nullptr;
                    S.Plants.TriPlants(All, AllTris);
                }
                TMap<uint64, int32> Shown;
                for (const sa::plants::TriPlant& T : In.sphereVisible ? AllTris : Tris)
                {
                    const int32 A = sa::plants::TriPlantAlpha(T, In.fxQuality, Camera, S.Plants.farDist);
                    if (A <= 0)
                    {
                        continue;
                    }
                    const uint64 Key = (static_cast<uint64>(GetTypeHash(T.center.x) ^ GetTypeHash(T.center.y) * 31u) << 32) |
                        (static_cast<uint64>(GetTypeHash(T.center.z)) ^ (static_cast<uint64>(T.modelId) << 16) ^ T.uvOffset);
                    Shown.Add(Key, A);
                    if (S.PlantsShown.Contains(Key))
                    {
                        continue;
                    }
                    const float Dx = T.center.x - Camera.x, Dy = T.center.y - Camera.y, Dz = T.center.z - Camera.z;
                    const float Distance = std::sqrt(Dx * Dx + Dy * Dy + Dz * Dz);
                    const bool InView = Distance > 0.f && (Dx * Forward.x + Dy * Forward.y + Dz * Forward.z) / Distance > 0.7071f;
                    ++S.PlantsAppeared;
                    S.PlantsAppearDistance += Distance;
                    S.PlantsAppearedNear += Distance < S.Plants.farDist ? 1 : 0;
                    // Popped: first drawn at half its plants.dat alpha or more.
                    if (A * 2 >= T.baseAlpha)
                    {
                        ++S.PlantsPopped;
                        S.PlantsPoppedInView += InView ? 1 : 0;
                    }
                }
                S.PlantsShown = MoveTemp(Shown);
                // What is seen: the plants of every bucket (what the meshes hold now) inside the drawn
                // camera's own frustum, alpha-weighted by 10 m ring from the camera.
                const sa::CameraFrustum SeenFrustum = sa::CameraFrustum::Make(ViewPosition, ViewRight, ViewForward, ViewUp,
                    ViewFov, ViewW, ViewH, 0.0f, 100000.0f);
                for (const FWeatherFxState::FPlantBucket& B : S.PlantBuckets)
                {
                    for (const sa::plants::PlantInstance& P : B.List)
                    {
                        if (!SeenFrustum.IsSphereVisible(P.position, 0.5f))
                        {
                            continue;
                        }
                        const float Dx = P.position.x - ViewPosition.x, Dy = P.position.y - ViewPosition.y, Dz = P.position.z - ViewPosition.z;
                        const float Distance = std::sqrt(Dx * Dx + Dy * Dy + Dz * Dz);
                        const double Weight = P.alpha / 255.0;
                        S.PlantsSeenRing[FMath::Clamp(static_cast<int32>(Distance / 10.0f), 0, FWeatherFxState::PlantRings - 1)] += Weight;
                        S.PlantsSeen += Weight;
                        S.PlantsSeenDistance += Weight * Distance;
                    }
                }
                ++S.PlantsSeenSteps;
                ++S.PlantSteps;
                S.PlantStepsPoolFull += S.Plants.unusedLocTri < 0 ? 1 : 0;
                S.PlantPoolMost = FMath::Max(S.PlantPoolMost, S.Plants.UsedLocTris());
                if (S.PlantSteps % 300 == 0)
                {
                    UE_LOG(LogSaWeatherFx, Display,
                        TEXT("Plants pop: %lld triangles appeared (mean %.1f m away, %lld inside the full-alpha distance), %lld at half their alpha or more (%lld in view); pool most %d of %d, full in %lld of %lld steps."),
                        S.PlantsAppeared, S.PlantsAppeared ? S.PlantsAppearDistance / S.PlantsAppeared : 0.0, S.PlantsAppearedNear, S.PlantsPopped,
                        S.PlantsPoppedInView, S.PlantPoolMost, S.Plants.Options().poolSize, S.PlantStepsPoolFull, S.PlantSteps);
                    // The seen grass per step: the mean alpha-weighted plants in view, their mean
                    // distance, the distance within which 90 % and 99 % of them stand, and per ring.
                    FString Rings;
                    double Within = 0.0, D90 = 0.0, D99 = 0.0;
                    for (int32 R = 0; R < FWeatherFxState::PlantRings; ++R)
                    {
                        const double Ring = S.PlantsSeenRing[R] / FMath::Max<int64>(1, S.PlantsSeenSteps);
                        Rings += FString::Printf(TEXT("%s%.0f"), R ? TEXT(" ") : TEXT(""), Ring);
                        const double Before = Within;
                        Within += S.PlantsSeenRing[R];
                        const auto Cross = [&](double Fraction, double& Out) {
                            if (Out == 0.0 && S.PlantsSeen > 0.0 && Within >= Fraction * S.PlantsSeen)
                            {
                                Out = 10.0 * (R + (Fraction * S.PlantsSeen - Before) / FMath::Max(1e-9, S.PlantsSeenRing[R]));
                            }
                        };
                        Cross(0.9, D90);
                        Cross(0.99, D99);
                    }
                    UE_LOG(LogSaWeatherFx, Display,
                        TEXT("Plants seen: %.0f plants in view a step (alpha-weighted), mean %.1f m, 90 %% within %.1f m, 99 %% within %.1f m; per 10 m ring: %s."),
                        S.PlantsSeen / FMath::Max<int64>(1, S.PlantsSeenSteps), S.PlantsSeen > 0.0 ? S.PlantsSeenDistance / S.PlantsSeen : 0.0,
                        D90, D99, *Rings);
                }
            }
        }
        if (S.bLog)
        {
            int32 TriCount = 0;
            for (const std::int16_t Head : S.Plants.closeLocTri)
            {
                for (std::int16_t T = Head; T >= 0; T = S.Plants.locTris[static_cast<std::size_t>(T)].next)
                {
                    ++TriCount;
                }
            }
            S.Once(FString::Printf(TEXT("plants %d"), FMath::Min(TriCount, 10) / 10 + (S.PlantsTotal == 0 ? 0 : 2)),
                FString::Printf(TEXT("Plants: %d triangles, %d plants near %.1f,%.1f,%.1f."), TriCount,
                    S.PlantsTotal, Camera.x, Camera.y, Camera.z));
        }
    }
}

void ASaBootstrapGameMode::DrawWeatherFx(float Alpha)
{
    FWeatherFxState& S = State();
    UWorld* World = GetWorld();
    if (!S.bInit || !World)
    {
        return;
    }
    if (!S.Mesh.IsValid())
    {
        AActor* NewActor = World->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(NewActor);
        NewActor->SetRootComponent(Root);
        Root->RegisterComponent();
        for (const bool bWeather : {true, false})
        {
            // The weather's sprites are rebuilt every frame: an immediate mesh (bug 254); the plants'
            // procedural mesh is only the -SaPlantsProceduralMesh diagnostic.
            UMeshComponent* Component = bWeather ? static_cast<UMeshComponent*>(NewObject<USaImmediateMeshComponent>(NewActor))
                                                 : NewObject<UProceduralMeshComponent>(NewActor);
            Component->SetupAttachment(Root);
            // Game::RenderScene (0x53DF40) draws CPlantMgr::Render before CWeather::RenderRainStreaks,
            // and CClouds::MovingFogRender comes later still (RenderEffects): the weather's streaks and
            // fog quads lie over the grass and over the world's alpha entities in every frame.
            // Unreal sorts translucent primitives of one priority by their bounds' distance, so with
            // the same priority the grass (bounds around the camera) and the fog quads swapped
            // order as the camera moved: the grass flickered between fogged and clear (bug 159).
            // -SaWeatherFxSameSort (diagnostic) keeps the old common priority.
            if (bWeather && !FParse::Param(SaCommandLine(), TEXT("SaWeatherFxSameSort")))
            {
                Component->TranslucencySortPriority = 1;
            }
            SaRenderOnly(*Component);
            Component->RegisterComponent();
            SaProfileSystems::Register(bWeather ? ESaSystem::Weather : ESaSystem::Grass, Component);
            Component->SetCastShadow(false);
            if (bWeather)
            {
                S.Mesh = CastChecked<USaImmediateMeshComponent>(Component);
            }
            else
            {
                UProceduralMeshComponent* Procedural = CastChecked<UProceduralMeshComponent>(Component);
                Procedural->bUseAsyncCooking = false;
                S.PlantMesh = Procedural;
            }
        }
        // CPlantMgr::Render's geometry changes every step the plants move or fade; the procedural
        // mesh could only take it by recreating its scene proxy (docs/notes/frame-time.ru.md).
        S.bPlantsProcedural = FParse::Param(SaCommandLine(), TEXT("SaPlantsProceduralMesh"));
        // The grass's draw order (bug 312). CPlantMgr::Render (0x5DBAE0) draws the plants blended
        // without depth writes, slot by slot in the list's order: the same order every frame.
        // Unreal sorts each bucket's mesh by the distance to its bounds' centre, and the buckets'
        // boxes overlap around the camera, so their order flipped as the camera or the plants
        // moved and the overlapping grass flickered. The buckets now share one box (the union of
        // theirs) and a fixed distance offset each: the far buckets first, the near one last.
        // -SaPlantsSortByDistance (diagnostic) restores the per-bucket sort.
        S.bPlantsSortByDistance = FParse::Param(SaCommandLine(), TEXT("SaPlantsSortByDistance"));
        S.bPlantsOrderLog = FParse::Param(SaCommandLine(), TEXT("SaPlantsOrderLog"));
        for (int32 Index = 0; Index < S.PlantBuckets.Num(); ++Index)
        {
            FWeatherFxState::FPlantBucket& Bucket = S.PlantBuckets[Index];
            USaImmediateMeshComponent* Immediate = NewObject<USaImmediateMeshComponent>(NewActor);
            if (!S.bPlantsSortByDistance)
            {
                // In centimetres beyond the shared centre: bucket N is drawn before bucket N - 1.
                Immediate->TranslucencySortDistanceOffset = static_cast<float>(Index);
            }
            Immediate->SetupAttachment(Root);
            SaRenderOnly(*Immediate);
            Immediate->RegisterComponent();
            SaProfileSystems::Register(ESaSystem::Grass, Immediate);
            Bucket.Mesh = Immediate;
            Bucket.bDirty = true;
        }
        S.Actor = NewActor;
        S.bPlantsDirty = true;
    }
    const sa::Vector3& Origin = GtaOrigin;
    // The drawn camera, as the coronas take it.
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

    TMap<TPair<UTexture2D*, bool>, FSection> Sections;
    if (!S.bDisabled)
    {
        // The rain streaks: the executable's line list, one pixel wide at any resolution (D3D9 lines),
        // which at 640x480 is 1/480 of the screen height. At 1125 lines and more a pixel line of
        // alpha 66 or less nearly vanishes, more so under TSR (bug 340): the quads keep the
        // executable's share of the screen, height / 480 pixels, unless -SaRainStreaksExeWidth.
        const float StreakPixels = S.StreakPixelsOverride > 0.0f ? S.StreakPixelsOverride
            : S.bRainStreaksExeWidth ? 1.0f : FMath::Max(1.0f, Cam.rasterHeight / 480.0f);
        if (!S.bStreaksInScene)
        {
            FStreakDraw Frame;
            Frame.Pixels = StreakPixels;
            Frame.Ends.Reserve(static_cast<int32>(S.Lines.size()));
            Frame.Colours.Reserve(static_cast<int32>(S.Lines.size()));
            for (const LineVertex& V : S.Lines)
            {
                Frame.Ends.Add(ToUnreal(V.position, Origin));
                Frame.Colours.Add(FLinearColor(V.red / 255.0f, V.green / 255.0f, V.blue / 255.0f, V.alpha / 255.0f));
            }
            if (!S.StreakExtension && Frame.Ends.Num() >= 2)
            {
                S.StreakExtension = FSceneViewExtensions::NewExtension<FSaRainStreakExtension>(World);
            }
            if (S.StreakExtension && (Frame.Ends.Num() >= 2 || S.bStreaksSent))
            {
                S.bStreaksSent = Frame.Ends.Num() >= 2;
                ENQUEUE_RENDER_COMMAND(SaRainStreakFrame)(
                    [Extension = S.StreakExtension, Frame = MoveTemp(Frame)](FRHICommandListImmediate&) mutable
                    {
                        Extension->SetFrame_RenderThread(MoveTemp(Frame));
                    });
            }
        }
        else if (S.White.IsValid() && S.Lines.size() >= 2)
        {
            FSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, bool>(S.White.Get(), false));
            for (std::size_t I = 0; I + 1 < S.Lines.size(); I += 2)
            {
                const LineVertex& A = S.Lines[I];
                const LineVertex& B = S.Lines[I + 1];
                const sa::Vector3 Dir{B.position.x - A.position.x, B.position.y - A.position.y, B.position.z - A.position.z};
                const sa::Vector3 Mid = Add(A.position, Dir, 0.5f);
                const sa::Vector3 ToCam{Cam.position.x - Mid.x, Cam.position.y - Mid.y, Cam.position.z - Mid.z};
                const sa::Vector3 Side = Normalised(Cross(Dir, ToCam));
                const auto HalfPixel = [&Cam, StreakPixels](const sa::Vector3& P) {
                    const float Depth = (P.x - Cam.position.x) * Cam.forward.x + (P.y - Cam.position.y) * Cam.forward.y +
                        (P.z - Cam.position.z) * Cam.forward.z;
                    return FMath::Max(Depth, 0.05f) * Cam.viewWindowX / Cam.rasterWidth * StreakPixels;
                };
                const float Ha = HalfPixel(A.position), Hb = HalfPixel(B.position);
                const FColor Ca(A.red, A.green, A.blue, A.alpha), Cb(B.red, B.green, B.blue, B.alpha);
                const int32 V0 = Section.Add(ToUnreal(Add(A.position, Side, -Ha), Origin), FVector2D(0.5, 0.5), Ca);
                const int32 V1 = Section.Add(ToUnreal(Add(A.position, Side, Ha), Origin), FVector2D(0.5, 0.5), Ca);
                const int32 V2 = Section.Add(ToUnreal(Add(B.position, Side, Hb), Origin), FVector2D(0.5, 0.5), Cb);
                const int32 V3 = Section.Add(ToUnreal(Add(B.position, Side, -Hb), Origin), FVector2D(0.5, 0.5), Cb);
                Section.Quad(V0, V1, V2, V3);
            }
        }
        // The moving fog: corners 0..3 with UVs (0,0) (1,0) (1,1) (0,1).
        if (S.CloudMask.IsValid() && !S.FogQuads.empty())
        {
            FSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, bool>(S.CloudMask.Get(), false));
            static const FVector2D Uv[4] = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
            for (const FogQuad& Q : S.FogQuads)
            {
                const FColor C(Q.red, Q.green, Q.blue, Q.alpha);
                int32 V[4];
                for (int32 K = 0; K < 4; ++K)
                {
                    V[K] = Section.Add(ToUnreal(Q.corners[static_cast<std::size_t>(K)], Origin), Uv[K], C);
                }
                Section.Quad(V[0], V[1], V[2], V[3]);
            }
        }
        // CCoronas::RenderReflections (Game::RenderEffects) on the coronas of the last step.
        sa::coronas::Coronas* Coronas = CoronaState();
        if (Coronas && S.Reflect.IsValid())
        {
            ReflectionInputs In;
            In.wetRoads = GameWeather.State().wetRoads;
            In.frameCounter = StepFrameCounter();
            In.cameraPosition = Cam.position;
            In.nearClipPlane = Cam.nearClip;
            In.verticalLine = [this](const sa::Vector3& Origin3, float ZEnd, float& HitZ) {
                sa::CollisionWorld::Query Query;
                Query.buildings = true;
                Query.dummies = true;
                sa::ColPoint Point;
                std::int32_t Entity = -1;
                if (!Collision.ProcessVerticalLine(Origin3, ZEnd, Point, Entity, Query))
                {
                    return false;
                }
                HitZ = Point.point.z;
                return true;
            };
            In.worldPosition = [this, Alpha](const sa::coronas::Corona& C) {
                if (C.attached && C.attachedTo >= 0)
                {
                    const TWeakObjectPtr<ASaVehicle>* Car = PedVehicleEntities.Find(C.attachedTo);
                    if (Car && Car->IsValid())
                    {
                        return sa::TransformPoint((*Car)->DrawnMatrix(Alpha), C.position);
                    }
                }
                return C.position;
            };
            std::vector<sa::Vector3> Points;
            In.calcScreen = [&Cam, &Points](const sa::Vector3& P) {
                Points.push_back(P);
                return sa::coronas::CalcScreenCoors(Cam, P);
            };
            std::vector<ReflectionSprite> Sprites;
            sa::weatherfx::RenderReflections(Coronas->coronas, In, Sprites);
            if (!Sprites.empty())
            {
                FSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, bool>(S.Reflect.Get(), true));
                static const FVector2D Uv[4] = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
                for (const ReflectionSprite& R : Sprites)
                {
                    // The reflected point the sprite was projected from, and the screen size at its depth.
                    const sa::coronas::Corona& C = Coronas->coronas[static_cast<std::size_t>(R.slot)];
                    const sa::Vector3 P0 = In.worldPosition(C);
                    const sa::Vector3 P{P0.x, P0.y, P0.z - (C.heightAboveGround + C.heightAboveGround)};
                    const float HalfX = R.halfWidth * R.z * 2.f * Cam.viewWindowX / Cam.rasterWidth;
                    const float HalfY = R.halfHeight * R.z * 2.f * Cam.viewWindowY / Cam.rasterHeight;
                    const sa::Vector3 Corners[4] = {Add(Add(P, Cam.right, -HalfX), Cam.up, HalfY),
                        Add(Add(P, Cam.right, HalfX), Cam.up, HalfY), Add(Add(P, Cam.right, HalfX), Cam.up, -HalfY),
                        Add(Add(P, Cam.right, -HalfX), Cam.up, -HalfY)};
                    // RenderBufferedOneXLUSprite: colour times intensity 0x80 / 256 (additive).
                    const FColor Colour(static_cast<uint8>((R.red * R.intensity) >> 8),
                        static_cast<uint8>((R.green * R.intensity) >> 8), static_cast<uint8>((R.blue * R.intensity) >> 8), 255);
                    int32 V[4];
                    for (int32 K = 0; K < 4; ++K)
                    {
                        V[K] = Section.Add(ToUnreal(Corners[K], Origin), Uv[K], Colour);
                    }
                    Section.Quad(V[0], V[1], V[2], V[3]);
                }
            }
        }
    }
    CSV_SCOPED_TIMING_STAT(SaUnreal, WeatherFxUpload);
    USaImmediateMeshComponent* Component = S.Mesh.Get();
    {
        // One immediate section per non-empty texture and blend, as the procedural mesh's sections
        // were (bug 254); a texture without a material keeps the slot's material.
        TArray<const FSection*> Filled;
        TArray<UMaterialInterface*> SectionMaterials;
        for (TPair<TPair<UTexture2D*, bool>, FSection>& Pair : Sections)
        {
            if (Pair.Value.Positions.Num() == 0)
            {
                continue;
            }
            UMaterialInterface* M = S.Material(Pair.Key.Key, Pair.Key.Value);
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

    // The plants: each plant's frame matrix rows right (xy, 0, 0), up (0, xy, 0),
    // at (bend, bend, z) applied to the model's vertices.
    CSV_CUSTOM_STAT(SaUnreal, PlantsDrawn, S.PlantsTotal, ECsvCustomStatOp::Set);
    // The dirty buckets: their materials and geometry sets taken on the game thread, the
    // vertices written on worker threads, one task per bucket and txgrass section (each walks the
    // bucket's plants in order and takes those of its texture, so every section is the one the
    // serial loop wrote), then handed over on the game thread (bug 254). -SaPlantsSerial builds
    // them on the game thread (diagnostic).
    constexpr int32 NumTextures = UE_ARRAY_COUNT(S.GrassTextures);
    struct FPlantRebuild
    {
        FWeatherFxState::FPlantBucket* Bucket;
        USaImmediateMeshComponent* Mesh;
        TArray<FSaImmediateSection>* Sections;
    };
    TArray<FPlantRebuild, TInlineAllocator<8>> Rebuilds;
    for (FWeatherFxState::FPlantBucket& Bucket : S.PlantBuckets)
    {
        if (!Bucket.bDirty || S.bPlantsProcedural || !Bucket.Mesh.IsValid())
        {
            continue;
        }
        CSV_CUSTOM_STAT(SaUnreal, PlantsRebuilt, 1, ECsvCustomStatOp::Accumulate);
        CSV_CUSTOM_STAT(SaUnreal, PlantsUploaded, static_cast<int32>(Bucket.List.size()), ECsvCustomStatOp::Accumulate);
        Bucket.bDirty = false;
        TArray<UMaterialInterface*> Materials;
        Materials.Init(nullptr, NumTextures);
        for (int32 Texture = 0; Texture < NumTextures; ++Texture)
        {
            Materials[Texture] = S.GrassTextures[Texture].IsValid() ? S.Material(S.GrassTextures[Texture].Get(), false) : nullptr;
        }
        USaImmediateMeshComponent* Plants = Bucket.Mesh.Get();
        Plants->SetSectionMaterials(Materials);
        Rebuilds.Add({&Bucket, Plants, &Plants->BeginGeometry().Sections});
    }
    if (!Rebuilds.IsEmpty())
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, PlantsRebuild);
        SA_SYSTEM_SCOPE(Grass);
        bool bTextureValid[NumTextures];
        for (int32 Texture = 0; Texture < NumTextures; ++Texture)
        {
            bTextureValid[Texture] = S.GrassTextures[Texture].IsValid();
        }
        static TSaPerRunOnce<bool> SerialOnce;
        const bool bSerial = SerialOnce.Get([] { return FParse::Param(SaCommandLine(), TEXT("SaPlantsSerial")); });
        const FWeatherFxState& Shared = S;
        TArray<FBox3f, TInlineAllocator<16>> TaskBounds;
        TaskBounds.Init(FBox3f(ForceInit), Rebuilds.Num() * NumTextures);
        // The plants: each plant's frame matrix rows right (xy, 0, 0), up (0, xy, 0),
        // at (bend, bend, z) applied to the model's vertices.
        ParallelFor(TEXT("SaPlantsRebuild"), Rebuilds.Num() * NumTextures, 1, [&](int32 Task)
            {
                const FPlantRebuild& Rebuild = Rebuilds[Task / NumTextures];
                const int32 Texture = Task % NumTextures;
                if (!bTextureValid[Texture] || !(*Rebuild.Sections).IsValidIndex(Texture))
                {
                    return;
                }
                // One section per txgrass texture; the vertices as the procedural mesh's proxy made
                // them of FSection's arrays (position, UV0, the night pair in UV1 and UV2, the day
                // colour as the linear value of the byte, the default tangents).
                FSaImmediateSection& Section = (*Rebuild.Sections)[Texture];
                for (const sa::plants::PlantInstance& P : Rebuild.Bucket->List)
                {
                    const int32 Model = P.modelId & 3;
                    if ((P.slot & 1) * 4 + (P.uvOffset & 3) != Texture || !Shared.bModelsLoaded[Model])
                    {
                        continue;
                    }
                    const FColor Bytes(P.red, P.green, P.blue, P.alpha);
                    const FColor Day = FLinearColor::FromSRGBColor(Bytes).ToFColor(false);
                    const FVector2f Night0(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
                    const FVector2f Night1(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
                    for (const FSaWeaponPart& Part : Shared.GrassModels[Model].Parts)
                    {
                        const uint32 First = static_cast<uint32>(Section.Vertices.Num());
                        for (int32 V = 0; V < Part.Positions.Num(); ++V)
                        {
                            const FVector3f& L = Part.Positions[V];
                            const sa::Vector3 W{L.X * P.scaleXY + L.Z * P.bend + P.position.x,
                                L.Y * P.scaleXY + L.Z * P.bend + P.position.y, L.Z * P.scaleZ + P.position.z};
                            const FVector3f Position(ToUnreal(W, Origin));
                            TaskBounds[Task] += Position;
                            FDynamicMeshVertex& Vertex = Section.Vertices.Emplace_GetRef(Position);
                            Vertex.Color = Day;
                            Vertex.TextureCoordinate[0] = Part.Uvs.IsValidIndex(V) ? FVector2f(FVector2D(Part.Uvs[V])) : FVector2f::ZeroVector;
                            Vertex.TextureCoordinate[1] = Night0;
                            Vertex.TextureCoordinate[2] = Night1;
                        }
                        for (int32 T = 0; T + 2 < Part.Triangles.Num(); T += 3)
                        {
                            // Plants are drawn without culling: both windings.
                            const uint32 A = First + Part.Triangles[T], B = First + Part.Triangles[T + 1],
                                         C = First + Part.Triangles[T + 2];
                            Section.Indices.Append({A, B, C, A, C, B});
                        }
                    }
                }
            }, bSerial ? EParallelForFlags::ForceSingleThread : EParallelForFlags::Unbalanced);
        for (int32 Index = 0; Index < Rebuilds.Num(); ++Index)
        {
            // The bounds of the vertices, gathered on the workers (EndGeometry would walk them again).
            FBox3f Bounds(ForceInit);
            for (int32 Texture = 0; Texture < NumTextures; ++Texture)
            {
                Bounds += TaskBounds[Index * NumTextures + Texture];
            }
            Rebuilds[Index].Mesh->EndGeometry(&Bounds);
            Rebuilds[Index].Bucket->Bounds = Bounds;
        }
        if (!S.bPlantsSortByDistance)
        {
            // One box for all buckets (bug 312), widened to a 4 m grid so that it changes, and the
            // buckets' transforms are sent again, only when the grass spreads past it.
            FBox3f Common(ForceInit);
            for (const FWeatherFxState::FPlantBucket& Bucket : S.PlantBuckets)
            {
                if (Bucket.Bounds.IsValid)
                {
                    Common += Bucket.Bounds;
                }
            }
            if (Common.IsValid)
            {
                constexpr float Grid = 400.0f;
                Common = FBox3f(FVector3f(FMath::FloorToFloat(Common.Min.X / Grid), FMath::FloorToFloat(Common.Min.Y / Grid),
                                    FMath::FloorToFloat(Common.Min.Z / Grid)) * Grid,
                    FVector3f(FMath::CeilToFloat(Common.Max.X / Grid), FMath::CeilToFloat(Common.Max.Y / Grid),
                        FMath::CeilToFloat(Common.Max.Z / Grid)) * Grid);
            }
            for (const FWeatherFxState::FPlantBucket& Bucket : S.PlantBuckets)
            {
                if (Bucket.Mesh.IsValid())
                {
                    Bucket.Mesh->SetSharedBounds(Common);
                }
            }
        }
    }
    if (S.bPlantsOrderLog && Player && Player->PlayerCameraManager)
    {
        // UpdateTranslucentMeshSortKeys (SortByDistance): back to front by |origin - view| + offset.
        const FVector View = Player->PlayerCameraManager->GetCameraLocation();
        TArray<TPair<double, int32>> Keys;
        for (int32 Index = 0; Index < S.PlantBuckets.Num(); ++Index)
        {
            const USaImmediateMeshComponent* Mesh = S.PlantBuckets[Index].Mesh.Get();
            if (Mesh && !S.PlantBuckets[Index].List.empty())
            {
                Keys.Add({(Mesh->Bounds.Origin - View).Size() + Mesh->TranslucencySortDistanceOffset, Index});
            }
        }
        Keys.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key > B.Key; });
        TArray<int32> Order;
        for (const TPair<double, int32>& Key : Keys)
        {
            Order.Add(Key.Value);
        }
        ++S.PlantOrderFrames;
        S.PlantOrderChanges += Order.Num() == S.PlantOrder.Num() && Order != S.PlantOrder ? 1 : 0;
        S.PlantOrder = MoveTemp(Order);
        if (S.PlantOrderFrames % 300 == 0)
        {
            UE_LOG(LogSaWeatherFx, Display, TEXT("Plants order: %lld changes of the buckets' draw order in %lld frames (%s)."),
                S.PlantOrderChanges, S.PlantOrderFrames, S.bPlantsSortByDistance ? TEXT("each bucket by its own box") : TEXT("one box, fixed offsets"));
        }
    }
    if (S.bPlantsDirty && S.bPlantsProcedural && S.PlantMesh.IsValid())
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, PlantsRebuild);
        SA_SYSTEM_SCOPE(Grass);
        CSV_CUSTOM_STAT(SaUnreal, PlantsRebuilt, 1, ECsvCustomStatOp::Accumulate);
        S.bPlantsDirty = false;
        UProceduralMeshComponent* Plants = S.PlantMesh.Get();
        Plants->ClearAllMeshSections();
        TMap<int32, FSection> ByTexture;
        for (const sa::plants::PlantInstance& P : S.PlantBuckets[0].List)
        {
            const int32 Model = P.modelId & 3;
            if (!S.bModelsLoaded[Model])
            {
                continue;
            }
            const int32 Texture = (P.slot & 1) * 4 + (P.uvOffset & 3);
            FSection& Section = ByTexture.FindOrAdd(Texture);
            const FColor Colour(P.red, P.green, P.blue, P.alpha);
            for (const FSaWeaponPart& Part : S.GrassModels[Model].Parts)
            {
                const int32 First = Section.Positions.Num();
                for (int32 V = 0; V < Part.Positions.Num(); ++V)
                {
                    const FVector3f& L = Part.Positions[V];
                    const sa::Vector3 W{L.X * P.scaleXY + L.Z * P.bend + P.position.x, L.Y * P.scaleXY + L.Z * P.bend + P.position.y,
                        L.Z * P.scaleZ + P.position.z};
                    Section.Add(ToUnreal(W, Origin), Part.Uvs.IsValidIndex(V) ? FVector2D(Part.Uvs[V]) : FVector2D::ZeroVector, Colour);
                }
                for (int32 T = 0; T + 2 < Part.Triangles.Num(); T += 3)
                {
                    // Plants are drawn without culling: both windings.
                    const int32 A = First + Part.Triangles[T], B = First + Part.Triangles[T + 1], C = First + Part.Triangles[T + 2];
                    Section.Triangles.Append({A, B, C, A, C, B});
                }
            }
        }
        int32 PlantSection = 0;
        for (TPair<int32, FSection>& Pair : ByTexture)
        {
            FSection& Section = Pair.Value;
            UTexture2D* Texture = S.GrassTextures[Pair.Key].Get();
            if (Section.Positions.Num() == 0 || !Texture)
            {
                continue;
            }
            Plants->CreateMeshSection_LinearColor(PlantSection, Section.Positions, Section.Triangles, TArray<FVector>(),
                Section.Uvs, Section.Night0, Section.Night1, TArray<FVector2D>(), Section.Colours, TArray<FProcMeshTangent>(), false);
            if (UMaterialInterface* M = S.Material(Texture, false))
            {
                Plants->SetMaterial(PlantSection, M);
            }
            ++PlantSection;
        }
    }

    // The rain grain and the heat haze: M_GtaWeatherPost in the level's post process volumes.
    if (!S.bPostTried)
    {
        S.bPostTried = true;
        UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/World/M_GtaWeatherPost.M_GtaWeatherPost"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Parent)
        {
            UE_LOG(LogSaWeatherFx, Warning, TEXT("Weather FX: M_GtaWeatherPost is missing (tools/ue_weather_materials.py); "
                "no rain grain or heat haze."));
        }
        else
        {
            S.Post.Reset(UMaterialInstanceDynamic::Create(Parent, GetTransientPackage()));
            S.GrainTexture.Reset(MakeDataTexture(256, 256, PF_G8));
            S.HazeTexture.Reset(MakeDataTexture(HeatHaze::kParticles, 2, PF_A32B32G32R32F));
            S.Post->SetTextureParameterValue(TEXT("GrainTex"), S.GrainTexture.Get());
            S.Post->SetTextureParameterValue(TEXT("HazeTex"), S.HazeTexture.Get());
        }
    }
    if (!S.Post.IsValid())
    {
        return;
    }
    if (S.PostAddedTo.Get() != World)
    {
        S.PostAddedTo = World;
        S.PostWeight = -1.0f;
        int32 Volumes = 0;
        for (TActorIterator<APostProcessVolume> It(World); It; ++It)
        {
            It->Settings.AddBlendable(S.Post.Get(), 1.f);
            ++Volumes;
        }
        UE_LOG(LogSaWeatherFx, Display, TEXT("Weather FX: post material added to %d post process volumes."), Volumes);
    }
    UMaterialInstanceDynamic* Post = S.Post.Get();
    const bool bGrain = !S.bDisabled && S.GrainAlpha > 0;
    if (bGrain && S.bGrainChanged)
    {
        S.bGrainChanged = false;
        Upload(S.GrainTexture.Get(), S.GrainPixels.GetData(), 256, 256, 1);
    }
    Post->SetScalarParameterValue(TEXT("GrainAlpha"), bGrain ? static_cast<float>(S.GrainAlpha) / 255.f : 0.f);
    // CPostEffects::Grain's UVs: u up to 1.5 (times width / 640 above 640 pixels), v by the aspect.
    const float U = Cam.rasterWidth > 640.f ? Cam.rasterWidth * std::bit_cast<float>(0x3ACCCCCDu) * 1.5f : 1.5f;
    Post->SetVectorParameterValue(TEXT("GrainScale"), FLinearColor(U, Cam.rasterHeight / Cam.rasterWidth * U, 0.f, 0.f));
    const int32 Count = S.bDisabled ? 0 : static_cast<int32>(S.HazeFrame.quads.size());
    // The heat haze in the view extension's pass (one draw per quad), unless the diagnostic asks
    // for the material's loop.
    const int32 MaterialCount = S.bHazeInMaterial ? Count : 0;
    {
        FHazeDraw Frame;
        if (!S.bHazeInMaterial && Count > 0)
        {
            const float W = static_cast<float>(FMath::Max(1, S.HazeWidth));
            const float H = static_cast<float>(FMath::Max(1, S.HazeHeight));
            Frame.Screen.Reserve(Count);
            Frame.Source.Reserve(Count);
            for (int32 K = 0; K < Count; ++K)
            {
                const HeatHazeQuad& Q = S.HazeFrame.quads[static_cast<std::size_t>(K)];
                Frame.Screen.Emplace(Q.x0 / W, Q.y0 / H, Q.x1 / W, Q.y1 / H);
                Frame.Source.Emplace(Q.u0, Q.v0, Q.u1, Q.v1);
            }
            Frame.Alpha = static_cast<float>(S.HazeFrame.alpha) / 255.f;
        }
        if (SaProfileSystems::Hidden(ESaSystem::Haze))
        {
            Frame = FHazeDraw(); // -SaProfileSystems' window without the heat haze
        }
        if (!S.HazeExtension && Frame.Screen.Num() > 0)
        {
            S.HazeExtension = FSceneViewExtensions::NewExtension<FSaHeatHazeExtension>(World);
            float Scale = 1.0f;
            if (FParse::Value(SaCommandLine(), TEXT("SaHeatHazeScale="), Scale))
            {
                Scale = FMath::Clamp(Scale, 0.125f, 1.0f);
                UE_LOG(LogSaWeatherFx, Display, TEXT("Weather FX: heat haze samples a frame copy at %.3f of the view (deviation)."), Scale);
            }
            S.HazeExtension->Scale = Scale;
        }
        if (S.HazeExtension)
        {
            ENQUEUE_RENDER_COMMAND(SaHeatHazeFrame)(
                [Extension = S.HazeExtension, Frame = MoveTemp(Frame)](FRHICommandListImmediate&) mutable
                {
                    Extension->SetFrame_RenderThread(MoveTemp(Frame));
                });
        }
    }
    // The material costs a full-screen pass even when it changes nothing: its blendable weight
    // is 0 (the renderer skips it) unless the grain or the material's haze draws.
    const float Weight = (bGrain || MaterialCount > 0) ? 1.f : 0.f;
    if (Weight != S.PostWeight)
    {
        S.PostWeight = Weight;
        for (TActorIterator<APostProcessVolume> It(World); It; ++It)
        {
            for (FWeightedBlendable& Blendable : It->Settings.WeightedBlendables.Array)
            {
                if (Blendable.Object == Post)
                {
                    Blendable.Weight = Weight;
                }
            }
        }
    }
    if (MaterialCount > 0)
    {
        TArray<FLinearColor> Texels;
        Texels.SetNumZeroed(HeatHaze::kParticles * 2);
        const float W = static_cast<float>(FMath::Max(1, S.HazeWidth));
        const float H = static_cast<float>(FMath::Max(1, S.HazeHeight));
        for (int32 K = 0; K < Count; ++K)
        {
            const HeatHazeQuad& Q = S.HazeFrame.quads[static_cast<std::size_t>(K)];
            Texels[K] = FLinearColor(Q.x0 / W, Q.y0 / H, Q.x1 / W, Q.y1 / H);
            Texels[HeatHaze::kParticles + K] = FLinearColor(Q.u0, Q.v0, Q.u1, Q.v1);
        }
        Upload(S.HazeTexture.Get(), Texels.GetData(), HeatHaze::kParticles, 2, sizeof(FLinearColor));
    }
    Post->SetScalarParameterValue(TEXT("HazeCount"), static_cast<float>(MaterialCount));
    Post->SetScalarParameterValue(TEXT("HazeAlpha"), static_cast<float>(S.HazeFrame.alpha) / 255.f);
    if (Count != S.LastHazeCount && (Count == 0 || S.LastHazeCount <= 0))
    {
        S.LastHazeCount = Count;
        UE_LOG(LogSaWeatherFx, Display, TEXT("Weather FX: heat haze %s (alpha %d)."), Count ? TEXT("on") : TEXT("off"),
            S.HazeFrame.alpha);
    }
}

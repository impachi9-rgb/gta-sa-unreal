// Stencil shadows (docs/notes/stencil-shadows.ru.md): CStencilShadows of the executable, the
// shadow volumes of vehicles, buildings and objects with a COL3 shadow mesh. The core keeps
// the pool of 64 (RegisterStencilShadows) and builds the volumes (RenderForObject,
// RenderForVehicle); this file feeds it from the world and draws the volumes the way
// RenderStencilShadows (0x7113B0) does: z-fail into a stencil buffer, then black at
// (shadow strength * 50) >> 8 alpha where the stencil is not zero.
#include "SaBootstrapGameMode.h"
#include "Engine/PostProcessVolume.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SaProfileSystems.h"
#include "SaScenarioSequence.h"
#include "SaSunLight.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GlobalShader.h"
#include "Async/ParallelFor.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "PipelineStateCache.h"
#include "RHIStaticStates.h"
#include "GlobalRenderResources.h"
#include "RenderUtils.h"
#include "ShaderParameterUtils.h"
#include "RHIResourceUtils.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderTargetPool.h"
#include "FXRenderingUtils.h"  // GetRawViewRectUnsafe (bug 337)
#include "SceneTexturesConfig.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "SimpleElementShaders.h"
#include "SaElementPixelShader.h"
#include "BatchedElements.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

#include "PedPhysics.h"
#include "SaVehicle.h"
#include "StencilShadows.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaStencilShadows, Log, All);
// GPU/SaStencilShadows in CSV profiles (-csvGpuStats).
DECLARE_GPU_STAT(SaStencilShadows);
DECLARE_GPU_STAT(SaStencilShadowVolumes);
DECLARE_GPU_STAT(SaStencilShadowShade);

namespace
{
// The reach target's clear value: no volume face behind the pixel (metres, far beyond any extrusion).
constexpr float kNoReach = 1000.0f;

// A vehicle's pool handle: the actor's unique id with the top bit set; world entities (buildings
// and objects of the CollisionWorld) are their index + 1.
constexpr std::uint64_t kVehicleHandle = 1ull << 63;

struct FStencilShadowFrame
{
    TArray<FVector> Vertices;   // Unreal world space, three per triangle
    uint8 Alpha{};
    // "Overlapping shadows: Single" (ADR 0168): the target the frame's stencil shadow screen is
    // copied into for the ped shadow materials and the soft shadows; null with neither.
    FTextureRenderTargetResource* Mask{};
    // "Soft shadows" (bug 322, ADR 0179): each vertex's reach along the light (BuildVolume), the
    // target the nearest reach behind each pixel is copied into, and whether the post process
    // material darkens this frame instead of the shade pass.
    TArray<float> Reach;
    FTextureRenderTargetResource* ReachTarget{};
    bool bSoft{};
};

// Draws the frame's volumes after the base pass (PostRenderBasePassDeferred): the opaque and
// masked world, the peds and the cars are in the scene colour and depth; the translucent world
// and the water come later (a deviation from Game::RenderScene, where the alpha lists and the
// water are drawn before RenderStencilShadows). The volumes are counted in the scene depth's own
// stencil (a copy of the depth came out in broken 8 x 8 tiles), which is zero before and after.
class FSaStencilShadowExtension : public FWorldSceneViewExtension
{
public:
    FSaStencilShadowExtension(const FAutoRegister& AutoRegister, UWorld* World)
        : FWorldSceneViewExtension(AutoRegister, World)
    {
    }

    void SetFrame_RenderThread(FStencilShadowFrame&& Frame)
    {
        // Shared with the frame's pass lambdas, which may run after the next frame's data came.
        Vertices = MakeShared<const TArray<FVector>, ESPMode::ThreadSafe>(MoveTemp(Frame.Vertices));
        Alpha = Frame.Alpha;
        MaskResource = Frame.Mask;
        Reach.Reset();
        if (Frame.Reach.Num() == Vertices->Num())
        {
            Reach = MakeShared<const TArray<float>, ESPMode::ThreadSafe>(MoveTemp(Frame.Reach));
        }
        ReachResource = Frame.ReachTarget;
        bSoft = Frame.bSoft;
    }
    bool bFullScreen{};     // -SaStencilShadowFullScreen: the darkening and the reset over the whole view
    // -SaStencilShadowsSetupOnRenderThread: the volume's vertices and screen bounds made on the
    // render thread while the passes are set up, as before ADR 0165 (diagnostic, A/B runs).
    bool bSetupOnRenderThread{};
    // Bug 254 (ADR 0185), A/B switches of the old passes: -SaStencilShadowScreensCopied (the mask
    // and reach drawn into scene-sized targets and copied) and -SaStencilReachEverywhere.
    bool bCopyShadowScreens{};
    bool bReachEverywhereSwitch{};

    void SetupViewFamily(FSceneViewFamily&) override {}
    void SetupView(FSceneViewFamily&, FSceneView&) override {}
    void BeginRenderViewFamily(FSceneViewFamily&) override {}

    void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& View,
        const FRenderTargetBindingSlots& RenderTargets, TRDGUniformBufferRef<FSceneTextureUniformParameters>) override
    {
        // ADR 0168: the main view's stencil shadow screen for the ped shadow materials, which read
        // it as a texture in the translucent pass of the same frame (external access from here on).
        FRDGTextureRef MaskTarget = nullptr;
        if (MaskResource && !View.bIsSceneCapture)
        {
            if (FRHITexture* MaskRhi = MaskResource->GetRenderTargetTexture())
            {
                MaskTarget = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(MaskRhi, TEXT("SaStencilShadowMask")));
            }
        }
        const auto ClearMask = [&GraphBuilder, MaskTarget]()
        {
            if (MaskTarget)
            {
                AddClearRenderTargetPass(GraphBuilder, MaskTarget, FLinearColor::Black);
                GraphBuilder.UseExternalAccessMode(MaskTarget, ERHIAccess::SRVMask);
            }
        };
        if (!Vertices.IsValid() || Vertices->Num() < 3 || Alpha == 0)
        {
            ClearMask();
            return;
        }
        FRDGTextureRef SceneColor = RenderTargets[0].GetTexture();
        FRDGTextureRef SceneDepth = RenderTargets.DepthStencil.GetTexture();
        if (!SceneColor || !SceneDepth)
        {
            ClearMask();
            return;
        }
        FRDGTextureRef Stencil = SceneDepth;
        RDG_EVENT_SCOPE_STAT(GraphBuilder, SaStencilShadows, "SaStencilShadows");

        // Translated world positions (the view's pre-view translation added in double) and the
        // matching projection, as the batched elements draw them.
        const FVector PreView = View.ViewMatrices.GetPreViewTranslation();
        const FMatrix TranslatedWorldToClip = View.ViewMatrices.GetTranslatedViewProjectionMatrix();
        const FLinearColor Shade(0.0f, 0.0f, 0.0f, Alpha / 255.0f);
        // The view's rectangle in the scene textures: the one the base pass drew, at the render
        // scale (FViewInfo::ViewRect, read through the Renderer's public GetRawViewRectUnsafe, which
        // casts to FViewInfo, hence the bIsViewInfo test; UnscaledViewRect is the output's and
        // overran the scene textures below 100 %, bug 337), clamped to the textures' extent.
        const FIntRect Scaled = View.bIsViewInfo ? UE::FXRenderingUtils::GetRawViewRectUnsafe(View) : View.UnscaledViewRect;
        const FIntRect Rect = Scaled.IsEmpty()
            ? FIntRect(FIntPoint::ZeroValue, SceneColor->Desc.Extent)
            : FIntRect(Scaled.Min.ComponentMax(FIntPoint::ZeroValue), Scaled.Max.ComponentMin(SceneColor->Desc.Extent));
        // ADR 0165: the per-vertex work (~30 000 vertices in downtown Los Santos: the vertex format
        // and the screen bounds) runs in the passes' lambdas, which RDG's parallel execution runs
        // on worker threads, not on the render thread while it sets the frame up. Each lambda
        // reads the frame's shared vertices; the results are those of the setup-time code.
        // -SaStencilShadowsSetupOnRenderThread prepares both here, as before.
        const TSharedRef<FVolumeWork, ESPMode::ThreadSafe> Work = MakeShared<FVolumeWork, ESPMode::ThreadSafe>();
        Work->World = Vertices;
        Work->PreView = PreView;
        Work->ToClip = TranslatedWorldToClip;
        Work->Rect = Rect;
        // Where the volumes can touch the stencil: the screen bounds of their triangles clipped to
        // the near side of the camera. The darkening and the stencil reset cover only that
        // rectangle (a scissor); outside it the stencil is 0 and both change nothing, so the
        // picture is that of the full-screen passes RenderStencilShadows draws. Empty bounds: no
        // triangle reaches the view, the volume pass rasterises nothing and the shade pass is skipped.
        if (bFullScreen)
        {
            Work->Bounds = Rect;
            Work->bBoundsReady = true;
        }
        if (bSetupOnRenderThread)
        {
            Work->Prepare();
            if (Work->Bounds.Area() <= 0)
            {
                ClearMask();
                return;
            }
        }
        const ERHIFeatureLevel::Type FeatureLevel = View.GetFeatureLevel();
        const auto Bind = [&](ERenderTargetLoadAction StencilLoad)
        {
            FRenderTargetParameters* Parameters = GraphBuilder.AllocParameters<FRenderTargetParameters>();
            Parameters->RenderTargets[0] = FRenderTargetBinding(SceneColor, ERenderTargetLoadAction::ELoad);
            Parameters->RenderTargets.DepthStencil = FDepthStencilBinding(Stencil, ERenderTargetLoadAction::ELoad,
                StencilLoad, FExclusiveDepthStencil::DepthRead_StencilWrite);
            return Parameters;
        };
        const auto Setup = [FeatureLevel](FRHICommandList& RHICmdList, FGraphicsPipelineStateInitializer& Pso)
        {
            TShaderMapRef<FSimpleElementVS> VertexShader(GetGlobalShaderMap(FeatureLevel));
            TShaderMapRef<FSaElementPS> PixelShader(GetGlobalShaderMap(FeatureLevel));
            RHICmdList.ApplyCachedRenderTargets(Pso);
            Pso.BoundShaderState.VertexDeclarationRHI = GSimpleElementVertexDeclaration.VertexDeclarationRHI;
            Pso.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
            Pso.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
            Pso.PrimitiveType = PT_TriangleList;
            Pso.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
        };
        const auto Parameters = [FeatureLevel](FRHICommandList& RHICmdList, const FMatrix& Transform)
        {
            TShaderMapRef<FSimpleElementVS> VertexShader(GetGlobalShaderMap(FeatureLevel));
            TShaderMapRef<FSaElementPS> PixelShader(GetGlobalShaderMap(FeatureLevel));
            SetShaderParametersLegacyVS(RHICmdList, VertexShader, Transform);
            SetShaderParametersLegacyPS(RHICmdList, PixelShader, GWhiteTexture);
        };
        const auto DrawScreen = [](FRHICommandList& RHICmdList, const FLinearColor& Colour)
        {
            const FSimpleElementVertex Screen[3] = {
                FSimpleElementVertex(FVector4f(-1.0f, -1.0f, 0.0f, 1.0f), FVector2D::ZeroVector, Colour, FColor::Black),
                FSimpleElementVertex(FVector4f(3.0f, -1.0f, 0.0f, 1.0f), FVector2D::ZeroVector, Colour, FColor::Black),
                FSimpleElementVertex(FVector4f(-1.0f, 3.0f, 0.0f, 1.0f), FVector2D::ZeroVector, Colour, FColor::Black)};
            FBufferRHIRef ScreenBuffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
                RHICmdList, TEXT("SaStencilShadowScreen"), EBufferUsageFlags::Volatile, MakeConstArrayView(Screen));
            RHICmdList.SetStreamSource(0, ScreenBuffer, 0);
            RHICmdList.DrawPrimitive(0, 1, 1);
        };

        {
            // The two Render passes of RenderStencilShadows in one: z test on, no z or colour
            // writes, the stencil always passes; where the depth test fails, faces of one
            // winding increment (D3DSTENCILOP_INCR, wrapping) and of the other decrement. The
            // stencil is cleared to 0 (FClearValueBinding::DepthFar's stencil) for the count.
            RDG_EVENT_SCOPE_STAT(GraphBuilder, SaStencilShadowVolumes, "SaStencilShadowVolumes");
            GraphBuilder.AddPass(RDG_EVENT_NAME("SaStencilShadowVolumes %d triangles", Vertices->Num() / 3),
                Bind(ERenderTargetLoadAction::EClear), ERDGPassFlags::Raster,
                [Work, TranslatedWorldToClip, Rect, Setup, Parameters](FRHICommandList& RHICmdList)
                {
                    TArray<FSimpleElementVertex> Converted;
                    if (!Work->bVolumeReady)
                    {
                        Converted = Work->MakeVolume();
                    }
                    const TArray<FSimpleElementVertex>& Volume = Work->bVolumeReady ? Work->Volume : Converted;
                    RHICmdList.SetViewport(Rect.Min.X, Rect.Min.Y, 0.0f, Rect.Max.X, Rect.Max.Y, 1.0f);
                    FGraphicsPipelineStateInitializer Pso;
                    Setup(RHICmdList, Pso);
                    Pso.BlendState = TStaticBlendState<CW_NONE>::GetRHI();
                    Pso.DepthStencilState = TStaticDepthStencilState<false, CF_DepthNearOrEqual,
                        true, CF_Always, SO_Keep, SO_Increment, SO_Keep,
                        true, CF_Always, SO_Keep, SO_Decrement, SO_Keep, 0xFF, 0xFF>::GetRHI();
                    SetGraphicsPipelineState(RHICmdList, Pso, 0);
                    Parameters(RHICmdList, TranslatedWorldToClip);
                    FBufferRHIRef VolumeBuffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
                        RHICmdList, TEXT("SaStencilShadowVolumes"), EBufferUsageFlags::Volatile, MakeConstArrayView(Volume));
                    RHICmdList.SetStreamSource(0, VolumeBuffer, 0);
                    RHICmdList.DrawPrimitive(0, Volume.Num() / 3, 1);
                });
        }
        // Soft shadows (ADR 0179): the post process material darkens from the mask and the reach;
        // without either target the shade pass darkens as the executable does.
        FRDGTextureRef ReachTarget = nullptr;
        if (bSoft && MaskTarget && Reach.IsValid() && ReachResource && SceneDepth->Desc.NumSamples == 1)
        {
            if (FRHITexture* ReachRhi = ReachResource->GetRenderTargetTexture())
            {
                ReachTarget = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(ReachRhi, TEXT("SaStencilShadowReach")));
            }
        }
        const bool bSoftShade = ReachTarget != nullptr;
        if (MaskTarget && SceneDepth->Desc.NumSamples == 1)
        {
            // Not in the executable (ADR 0168, "Overlapping shadows: Single"): white where the
            // stencil counts a volume, before the shade pass puts it back to 0, into a target of
            // the scene's size; then the view's rectangle is copied into the materials' target.
            // Bug 254 (ADR 0185): when the materials' targets have the scene's size and the view starts at
            // its corner, the passes draw into them directly; otherwise into targets of the scene's size
            // (the depth stencil's), copied.
            const bool bDirect = Rect.Min == FIntPoint::ZeroValue && MaskTarget->Desc.Extent == SceneDepth->Desc.Extent &&
                (!ReachTarget || ReachTarget->Desc.Extent == SceneDepth->Desc.Extent) && !bCopyShadowScreens;
            FRDGTextureRef Full = bDirect ? MaskTarget : GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(SceneDepth->Desc.Extent, PF_G8,
                FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("SaStencilShadowMaskFull"));
            FRenderTargetParameters* MaskParameters = GraphBuilder.AllocParameters<FRenderTargetParameters>();
            MaskParameters->RenderTargets[0] = FRenderTargetBinding(Full, ERenderTargetLoadAction::EClear);
            MaskParameters->RenderTargets.DepthStencil = FDepthStencilBinding(Stencil, ERenderTargetLoadAction::ELoad,
                ERenderTargetLoadAction::ELoad, FExclusiveDepthStencil::DepthRead_StencilRead);
            GraphBuilder.AddPass(RDG_EVENT_NAME("SaStencilShadowMask"), MaskParameters, ERDGPassFlags::Raster,
                [Rect, Setup, Parameters, DrawScreen](FRHICommandList& RHICmdList)
                {
                    RHICmdList.SetViewport(Rect.Min.X, Rect.Min.Y, 0.0f, Rect.Max.X, Rect.Max.Y, 1.0f);
                    FGraphicsPipelineStateInitializer Pso;
                    Setup(RHICmdList, Pso);
                    Pso.BlendState = TStaticBlendState<>::GetRHI();
                    Pso.DepthStencilState = TStaticDepthStencilState<false, CF_Always,
                        true, CF_LessEqual, SO_Keep, SO_Keep, SO_Keep,
                        false, CF_Always, SO_Keep, SO_Keep, SO_Keep, 0xFF, 0x00>::GetRHI();
                    SetGraphicsPipelineState(RHICmdList, Pso, 1);
                    Parameters(RHICmdList, FMatrix::Identity);
                    DrawScreen(RHICmdList, FLinearColor::White);
                });
            FRHICopyTextureInfo Copy;
            Copy.SourcePosition = FIntVector(Rect.Min.X, Rect.Min.Y, 0);
            // Inside both the source (the rectangle lies in the scene's extent) and the target (the
            // viewport's size, at least the view's below 100 % render scale; above it the excess is
            // left out rather than copied out of bounds).
            Copy.Size = FIntVector(FMath::Min(Rect.Width(), MaskTarget->Desc.Extent.X),
                FMath::Min(Rect.Height(), MaskTarget->Desc.Extent.Y), 1);
            if (!bDirect)
            {
                AddCopyTexturePass(GraphBuilder, Full, MaskTarget, Copy);
            }
            GraphBuilder.UseExternalAccessMode(MaskTarget, ERHIAccess::SRVMask);
            if (ReachTarget)
            {
                // Not in the executable (ADR 0179): the volumes once more, colour = each vertex's
                // reach along the light, where they lie behind the scene (the faces the z-fail count
                // meets), the nearest one kept (min blend). At a shadow's edge that face meets the
                // receiver, so its reach is the receiver's distance from the caster along the light.
                FRDGTextureRef ReachFull = bDirect ? ReachTarget : GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(SceneDepth->Desc.Extent, PF_R16F,
                    FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("SaStencilShadowReachFull"));
                AddClearRenderTargetPass(GraphBuilder, ReachFull, FLinearColor(kNoReach, kNoReach, kNoReach, kNoReach));
                FRenderTargetParameters* ReachParameters = GraphBuilder.AllocParameters<FRenderTargetParameters>();
                ReachParameters->RenderTargets[0] = FRenderTargetBinding(ReachFull, ERenderTargetLoadAction::ELoad);
                ReachParameters->RenderTargets.DepthStencil = FDepthStencilBinding(Stencil, ERenderTargetLoadAction::ELoad,
                    ERenderTargetLoadAction::ELoad, FExclusiveDepthStencil::DepthRead_StencilRead);
                // The material reads the reach only where the mask is 1 (M_GtaStencilShadow_Soft: the
                // centre and the ring taps count a reach only with mask > 0.5), so the pass writes only
                // where the stencil counts a volume (bug 254, ADR 0185): the same texels read, the rest
                // stays cleared. -SaStencilReachEverywhere: every texel, as before (A/B).
                const bool bReachEverywhere = bReachEverywhereSwitch;
                GraphBuilder.AddPass(RDG_EVENT_NAME("SaStencilShadowReach"), ReachParameters, ERDGPassFlags::Raster,
                    [Work, Reach = Reach, TranslatedWorldToClip, Rect, Setup, Parameters, bReachEverywhere](FRHICommandList& RHICmdList)
                    {
                        const TArray<FSimpleElementVertex> Volume = Work->MakeVolume(Reach.Get());
                        RHICmdList.SetViewport(Rect.Min.X, Rect.Min.Y, 0.0f, Rect.Max.X, Rect.Max.Y, 1.0f);
                        FGraphicsPipelineStateInitializer Pso;
                        Setup(RHICmdList, Pso);
                        Pso.BlendState = TStaticBlendState<CW_RED, BO_Min, BF_One, BF_One>::GetRHI();
                        Pso.DepthStencilState = bReachEverywhere ? TStaticDepthStencilState<false, CF_DepthFarther>::GetRHI()
                            : TStaticDepthStencilState<false, CF_DepthFarther,
                                  true, CF_LessEqual, SO_Keep, SO_Keep, SO_Keep,
                                  false, CF_Always, SO_Keep, SO_Keep, SO_Keep, 0xFF, 0x00>::GetRHI();
                        SetGraphicsPipelineState(RHICmdList, Pso, 1);
                        Parameters(RHICmdList, TranslatedWorldToClip);
                        FBufferRHIRef VolumeBuffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
                            RHICmdList, TEXT("SaStencilShadowReach"), EBufferUsageFlags::Volatile, MakeConstArrayView(Volume));
                        RHICmdList.SetStreamSource(0, VolumeBuffer, 0);
                        RHICmdList.DrawPrimitive(0, Volume.Num() / 3, 1);
                    });
                if (!bDirect)
                {
                    AddCopyTexturePass(GraphBuilder, ReachFull, ReachTarget, Copy);
                }
                GraphBuilder.UseExternalAccessMode(ReachTarget, ERHIAccess::SRVMask);
            }
        }
        else
        {
            ClearMask();
        }
        {
            // The screen in CRGBA(0, 0, 0, alpha), source alpha over inverse source alpha, where the
            // stencil is at least 1 (rwSTENCILFUNCTIONLESSEQUAL with reference 1). The same pass
            // puts the stencil back to 0 where it shades (SO_Zero on pass); where the test fails
            // the stencil is 0 already. The executable's reset is a separate pass; one pass leaves
            // the same picture and stencil (bug 254: one full-screen multisampled pass less).
            RDG_EVENT_SCOPE_STAT(GraphBuilder, SaStencilShadowShade, "SaStencilShadowShade");
            GraphBuilder.AddPass(RDG_EVENT_NAME("SaStencilShadowShade"),
                Bind(ERenderTargetLoadAction::ELoad), ERDGPassFlags::Raster,
                [Work, Shade, Rect, Setup, Parameters, DrawScreen, bSoftShade](FRHICommandList& RHICmdList)
                {
                    const FIntRect Bounds = Work->bBoundsReady ? Work->Bounds : Work->MakeBounds();
                    if (Bounds.Area() <= 0)
                    {
                        return;
                    }
                    RHICmdList.SetViewport(Rect.Min.X, Rect.Min.Y, 0.0f, Rect.Max.X, Rect.Max.Y, 1.0f);
                    RHICmdList.SetScissorRect(true, Bounds.Min.X, Bounds.Min.Y, Bounds.Max.X, Bounds.Max.Y);
                    FGraphicsPipelineStateInitializer Pso;
                    Setup(RHICmdList, Pso);
                    // Soft shadows: the stencil reset only; M_GtaStencilShadow_Soft darkens later.
                    Pso.BlendState = bSoftShade ? TStaticBlendState<CW_NONE>::GetRHI()
                                                : TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI();
                    Pso.DepthStencilState = TStaticDepthStencilState<false, CF_Always,
                        true, CF_LessEqual, SO_Keep, SO_Keep, SO_Zero,
                        false, CF_Always, SO_Keep, SO_Keep, SO_Keep, 0xFF, 0xFF>::GetRHI();
                    SetGraphicsPipelineState(RHICmdList, Pso, 1);
                    Parameters(RHICmdList, FMatrix::Identity);
                    DrawScreen(RHICmdList, Shade);
                    RHICmdList.SetScissorRect(false, 0, 0, 0, 0);
                });
        }
    }

private:
    // One view's volume: the frame's vertices and what the passes make of them, either while the
    // passes are set up (Prepare, on the render thread) or in their lambdas.
    struct FVolumeWork
    {
        TSharedPtr<const TArray<FVector>, ESPMode::ThreadSafe> World;
        FVector PreView;
        FMatrix ToClip;
        FIntRect Rect;
        TArray<FSimpleElementVertex> Volume;
        FIntRect Bounds;
        bool bVolumeReady{};
        bool bBoundsReady{};

        // The batched elements' vertices: translated world positions rounded to float; with Reach
        // (ADR 0179), each vertex's reach as its colour.
        TArray<FSimpleElementVertex> MakeVolume(const TArray<float>* Reach = nullptr) const
        {
            TArray<FSimpleElementVertex> Out;
            Out.Reserve(World->Num());
            for (int32 I = 0; I < World->Num(); ++I)
            {
                const float R = Reach ? (*Reach)[I] : 1.0f;
                Out.Emplace(FVector4f(FVector3f((*World)[I] + PreView), 1.0f), FVector2D::ZeroVector, FLinearColor(R, R, R, 1.0f),
                    FColor::Black);
            }
            return Out;
        }
        FIntRect MakeBounds() const { return VolumeBounds(*World, PreView, ToClip, Rect); }
        void Prepare()
        {
            Volume = MakeVolume();
            bVolumeReady = true;
            if (!bBoundsReady)
            {
                Bounds = MakeBounds();
                bBoundsReady = true;
            }
        }
    };

    // The pixel rectangle of the view the triangles cover: every vertex in front of the camera
    // projected, and for an edge that crosses the plane w = MinW its point on that plane (a volume
    // that reaches behind the camera widens the rectangle as far as its visible part does).
    static FIntRect VolumeBounds(const TArray<FVector>& Triangles, const FVector& PreView, const FMatrix& ToClip,
        const FIntRect& Rect)
    {
        constexpr double MinW = 1e-3;
        FVector2D Min(TNumericLimits<double>::Max()), Max(-TNumericLimits<double>::Max());
        const auto Add = [&](const FVector4& C)
        {
            const FVector2D P(C.X / C.W, C.Y / C.W);
            Min = FVector2D(FMath::Min(Min.X, P.X), FMath::Min(Min.Y, P.Y));
            Max = FVector2D(FMath::Max(Max.X, P.X), FMath::Max(Max.Y, P.Y));
        };
        for (int32 T = 0; T + 2 < Triangles.Num(); T += 3)
        {
            FVector4 C[3];
            for (int32 K = 0; K < 3; ++K)
            {
                // The position the volume pass draws: translated, rounded to float (MakeVolume).
                const FVector P(FVector3f(Triangles[T + K] + PreView));
                C[K] = ToClip.TransformFVector4(FVector4(P.X, P.Y, P.Z, 1.0));
            }
            for (int32 K = 0; K < 3; ++K)
            {
                const FVector4& A = C[K];
                const FVector4& B = C[(K + 1) % 3];
                if (A.W > MinW)
                {
                    Add(A);
                }
                if ((A.W > MinW) != (B.W > MinW))
                {
                    const double F = (MinW - A.W) / (B.W - A.W);
                    Add(A + (B - A) * F);
                }
            }
        }
        if (Min.X > Max.X)
        {
            return FIntRect();
        }
        // Clip space to pixels (y down), clamped to the view, a pixel of margin for rounding.
        const double W = Rect.Width(), H = Rect.Height();
        const auto Pixel = [](double V, double Size, bool bCeil)
        {
            const double Clamped = FMath::Clamp(V, -1.0, 1.0) * 0.5 + 0.5;
            return bCeil ? FMath::CeilToInt32(Clamped * Size) : FMath::FloorToInt32(Clamped * Size);
        };
        const int32 X0 = FMath::Max(Pixel(Min.X, W, false) - 1, 0);
        const int32 X1 = FMath::Min(Pixel(Max.X, W, true) + 1, Rect.Width());
        const int32 Y0 = FMath::Max(Rect.Height() - Pixel(Max.Y, H, true) - 1, 0);
        const int32 Y1 = FMath::Min(Rect.Height() - Pixel(Min.Y, H, false) + 1, Rect.Height());
        if (X1 <= X0 || Y1 <= Y0)
        {
            return FIntRect();
        }
        return FIntRect(Rect.Min.X + X0, Rect.Min.Y + Y0, Rect.Min.X + X1, Rect.Min.Y + Y1);
    }

    TSharedPtr<const TArray<FVector>, ESPMode::ThreadSafe> Vertices;  // the latest frame's, three per triangle
    uint8 Alpha{};
    FTextureRenderTargetResource* MaskResource{};
    TSharedPtr<const TArray<float>, ESPMode::ThreadSafe> Reach;      // one per vertex (soft shadows)
    FTextureRenderTargetResource* ReachResource{};
    bool bSoft{};

};
}

// One pool entry's volume in DrawStencilShadows.
struct FStencilShadowJob
{
    sa::stencil::ShadowObject* Entry{};
    const FSaVehicleModel* Model{};  // a car's volume to build; null: an object's, built in the step
    sa::Matrix Drawn;
    float Extrusion{};
    int32 First{};                   // its first vertex in the frame
};

struct ASaBootstrapGameMode::FStencilShadowHost
{
    sa::stencil::Pool Pool;
    TSharedPtr<FSaStencilShadowExtension, ESPMode::ThreadSafe> Extension;
    sa::Vector3 Light{0.0f, 0.0f, -1.0f};
    TMap<std::uint64_t, TWeakObjectPtr<ASaVehicle>> Vehicles;  // pool handles of this step's cars
    bool bDisabled{};           // -SaNoStencilShadows
    bool bSerial{};             // -SaStencilShadowsSerial: the volumes built on the game thread
    // -SaShadowsStack ("Overlapping shadows: Original"): a ped shadow inside a volume darkens on top
    // of it, as RenderStoredShadows and RenderStencilShadows do. Without it the volumes' screen is
    // copied into Mask for the ped shadow materials (ADR 0168).
    bool bStack{};
    TStrongObjectPtr<UTextureRenderTarget2D> Mask;
    // "Soft shadows" (bug 322, ADR 0179; -SaStencilShadowsHard turns it off): the post process
    // material that darkens from Mask and Reach, the world it was added to and its weight.
    bool bSoft{};
    bool bSoftTried{};
    TStrongObjectPtr<UMaterialInstanceDynamic> Soft;
    TWeakObjectPtr<UWorld> SoftAddedTo;
    float SoftWeight = -1.0f;
    TStrongObjectPtr<UTextureRenderTarget2D> Reach;
    // -SaSoftShadowPenumbra=<base m>,<m per m of reach>,<largest radius in px at 1080 lines>
    FVector3f Penumbra{0.02f, 0.03f, 16.0f};
    uint8 LastAlpha{};
    TArray<FStencilShadowJob> Jobs;
    double NextDump{};
    bool bLoggedLowFx{}, bLoggedArea{}, bLoggedModelType{};
    double NextLog{};
    int32 VolumeVertices{};
};

void ASaBootstrapGameMode::StepStencilShadows()
{
    if (!StencilShadowHost)
    {
        StencilShadowHost = MakeShared<FStencilShadowHost>();
        StencilShadowHost->bDisabled = FParse::Param(SaCommandLine(), TEXT("SaNoStencilShadows"));
        StencilShadowHost->bSerial = FParse::Param(SaCommandLine(), TEXT("SaStencilShadowsSerial"));
        StencilShadowHost->bStack = FParse::Param(SaCommandLine(), TEXT("SaShadowsStack"));
        StencilShadowHost->bSoft = !FParse::Param(SaCommandLine(), TEXT("SaStencilShadowsHard"));
        FString Penumbra;
        if (FParse::Value(SaCommandLine(), TEXT("SaSoftShadowPenumbra="), Penumbra))
        {
            TArray<FString> Parts;
            Penumbra.ParseIntoArray(Parts, TEXT(","));
            for (int32 I = 0; I < FMath::Min(Parts.Num(), 3); ++I)
            {
                StencilShadowHost->Penumbra[I] = FCString::Atof(*Parts[I]);
            }
        }
        UE_LOG(LogSaStencilShadows, Display, TEXT("Stencil shadows: a ped shadow inside a volume %s (ADR 0168)."),
            StencilShadowHost->bStack ? TEXT("darkens on top of it, as the executable draws them (-SaShadowsStack)")
                                      : TEXT("darkens only beyond it (Overlapping shadows: Single)"));
    }
    FStencilShadowHost& Host = *StencilShadowHost;
    // The Modern sun's cascaded shadows replace the volumes (SaSunLight.h, ADR 0155): no pool work.
    if (Host.bDisabled || !TimeCycleLoaded || SaSunLight::ReplacesExeShadows())
    {
        return;
    }
    // CStencilShadows::Process: nothing below FX quality Medium; a 32-bit frame buffer is assumed
    // (the scene colour here is a float target).
    if (!sa::stencil::Enabled(MenuSettings.fxQuality, 32))
    {
        if (!Host.bLoggedLowFx)
        {
            Host.bLoggedLowFx = true;
            UE_LOG(LogSaStencilShadows, Warning,
                TEXT("Stencil shadows: FX quality %d is Low, where the executable draws the blob shadows of "
                     "CShadows::StoreShadowForVehicle (0x70BDA0) and StoreShadowForPole (0x70C750) instead; they are not ported."),
                MenuSettings.fxQuality);
        }
        Host.Pool.Clear();
        return;
    }
    if (!Host.bLoggedModelType)
    {
        Host.bLoggedModelType = true;
        UE_LOG(LogSaStencilShadows, Display,
            TEXT("Stencil shadows: the area code of buildings (only CObjects carry one here) and the model type test "
                 "(GetModelType() == 1) are not checked; every model with a shadow mesh is an objs line (docs/notes/stencil-shadows.ru.md)."));
    }
    // CGame::Process (0x53C163): RenderBuffer with the stored value's shadow front, then Process.
    const sa::PedShadowValues Front = TimeCycle.PedShadow();
    Host.Light = sa::stencil::LightDirection(Front.frontX, Front.frontY);
    const sa::Vector3 Camera = GtaCamera(nullptr);

    // The cars of the vehicle pool: every car the ped world holds, in entity order.
    Host.Vehicles.Reset();
    // Every car of the level (the ped world holds them only while it exists), in spawn order.
    std::vector<sa::stencil::Candidate> Vehicles;
    for (TActorIterator<ASaVehicle> It(GetWorld()); It; ++It)
    {
        ASaVehicle* Car = *It;
        if (!IsValid(Car))
        {
            continue;
        }
        const std::uint64_t Handle = kVehicleHandle | Car->GetUniqueID();
        Host.Vehicles.Add(Handle, Car);
    }
    const auto VehicleState = [&](std::uint64_t Handle)
    {
        sa::stencil::EntityState S;
        const TWeakObjectPtr<ASaVehicle>* Found = Host.Vehicles.Find(Handle);
        ASaVehicle* Car = Found ? Found->Get() : nullptr;
        if (!IsValid(Car))
        {
            return S;
        }
        S.exists = true;
        S.inArea = true;
        S.shadowTriangles = static_cast<std::int16_t>(Car->Model().ShadowTriangles.size());
        const sa::ColModel& Col = Car->Physics().collision;
        S.measure = sa::stencil::SphereDistanceMeasure(Car->Physics().matrix, Col.sphereCentre, Col.sphereRadius, Camera);
        return S;
    };
    const auto WorldState = [&](std::int32_t Index)
    {
        sa::stencil::EntityState S;
        const sa::CollisionWorld::EntityKind Kind = Collision.KindAt(Index);
        if (Kind != sa::CollisionWorld::EntityKind::Building && Kind != sa::CollisionWorld::EntityKind::Object)
        {
            return S;  // a dummy again (CPopulation::ConvertToDummyObject deleted the CObject)
        }
        const sa::CollisionWorld::Building& B = Collision.BuildingAt(Index);
        const sa::ColModel& Col = Collision.Model(B.model);
        S.exists = true;
        S.inArea = true;
        S.isObject = Kind == sa::CollisionWorld::EntityKind::Object;
        if (S.isObject && PedPhysicsWorld)
        {
            // bIsVisible: the core never sets PedEntityFlag::kIsVisible on its objects (it only
            // clears it when ObjectDamage smashes one); the host's HiddenObjects is that state.
            const sa::PedPhysicsObject& Object = PedPhysicsWorld->Object(Index);
            S.objectHidden = HiddenObjects.Contains(Index) ||
                (Object.objectFlags & (sa::PedObjectFlag::kIsExploded | sa::PedObjectFlag::kIsBroken)) != 0;
        }
        S.shadowTriangles = static_cast<std::int16_t>(Col.shadowTriangles.size());
        S.measure = sa::stencil::SphereDistanceMeasure(B.matrix, Col.sphereCentre, Col.sphereRadius, Camera);
        return S;
    };
    const auto State = [&](std::uint64_t Handle)
    {
        return (Handle & kVehicleHandle) ? VehicleState(Handle) : WorldState(static_cast<std::int32_t>(Handle - 1));
    };

    std::vector<sa::stencil::Candidate> SectorEntities;
    if (Host.Pool.NextIsFull())
    {
        for (const TPair<std::uint64_t, TWeakObjectPtr<ASaVehicle>>& Pair : Host.Vehicles)
        {
            const ASaVehicle* Car = Pair.Value.Get();
            sa::stencil::Candidate C;
            C.entity = Pair.Key;
            C.eligible = IsValid(Car) && !Car->IsHidden();  // a used pool slot with an RwObject
            C.state = VehicleState(Pair.Key);
            Vehicles.push_back(C);
        }
        for (const std::int32_t Index : sa::stencil::SectorEntities(Collision, Camera))
        {
            sa::stencil::Candidate C;
            C.entity = static_cast<std::uint64_t>(Index) + 1;
            C.eligible = true;
            C.state = WorldState(Index);
            SectorEntities.push_back(C);
        }
    }
    const std::vector<int> Rebuilt = Host.Pool.Process(State, Vehicles, SectorEntities);
    // RenderForObject for one object in four; the cars' volumes follow their drawn matrix
    // (DrawStencilShadows).
    for (const int Index : Rebuilt)
    {
        sa::stencil::ShadowObject& Entry = Host.Pool.Entry(Index);
        if (Entry.kind != sa::stencil::Kind::Object)
        {
            continue;
        }
        const std::int32_t World = static_cast<std::int32_t>(Entry.entity - 1);
        const sa::CollisionWorld::Building& B = Collision.BuildingAt(World);
        const sa::ColModel& Col = Collision.Model(B.model);
        if (static_cast<std::int16_t>(Col.shadowTriangles.size()) != Entry.triangleCount)
        {
            continue;  // RenderForObject's count test: the volume stays as it was
        }
        sa::stencil::BuildVolume({&Col.shadowVertices, &Col.shadowTriangles}, B.matrix, Host.Light,
            sa::stencil::kObjectExtrusion, Entry.volume, Host.bSoft ? &Entry.reach : nullptr);
    }
}

void ASaBootstrapGameMode::DrawStencilShadows()
{
    if (!StencilShadowHost || StencilShadowHost->bDisabled || !TimeCycleLoaded || !GetWorld())
    {
        return;
    }
    FStencilShadowHost& Host = *StencilShadowHost;
    if (!Host.Extension)
    {
        Host.Extension = FSceneViewExtensions::NewExtension<FSaStencilShadowExtension>(GetWorld());
        Host.Extension->bFullScreen = FParse::Param(SaCommandLine(), TEXT("SaStencilShadowFullScreen"));
        Host.Extension->bSetupOnRenderThread = FParse::Param(SaCommandLine(), TEXT("SaStencilShadowsSetupOnRenderThread"));
        Host.Extension->bCopyShadowScreens = FParse::Param(SaCommandLine(), TEXT("SaStencilShadowScreensCopied"));
        Host.Extension->bReachEverywhereSwitch = FParse::Param(SaCommandLine(), TEXT("SaStencilReachEverywhere"));
    }
    // The soft shadow material's blendable weight in the level's post process volumes (ADR 0179).
    const auto SetSoftShadowWeight = [](FStencilShadowHost& Host, UWorld* World, float Weight)
    {
        UMaterialInstanceDynamic* Soft = Host.Soft.Get();
        if (!Soft || !World || Weight == Host.SoftWeight)
        {
            return;
        }
        Host.SoftWeight = Weight;
        for (TActorIterator<APostProcessVolume> It(World); It; ++It)
        {
            for (FWeightedBlendable& Blendable : It->Settings.WeightedBlendables.Array)
            {
                if (Blendable.Object == Soft)
                {
                    Blendable.Weight = Weight;
                }
            }
        }
    };
    FStencilShadowFrame Frame;
    if (SaSunLight::ReplacesExeShadows())
    {
        // An empty frame: nothing is counted in the stencil and nothing darkened.
        SetSoftShadowWeight(Host, GetWorld(), 0.0f);
        ENQUEUE_RENDER_COMMAND(SaStencilShadowFrame)(
            [Extension = Host.Extension, Frame = MoveTemp(Frame)](FRHICommandListImmediate&) mutable
            {
                Extension->SetFrame_RenderThread(MoveTemp(Frame));
            });
        return;
    }
    const sa::ColourSet& Colours = TimeCycle.Current();
    Frame.Alpha = sa::stencil::DarkeningAlpha(Colours.shadowStrength, Colours.lightShadowStrength);
    Host.LastAlpha = sa::stencil::Enabled(MenuSettings.fxQuality, 32) ? Frame.Alpha : 0;
    if (Host.bSoft && !Host.bSoftTried)
    {
        Host.bSoftTried = true;
        UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/Shadows/M_GtaStencilShadow_Soft.M_GtaStencilShadow_Soft"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (Parent)
        {
            Host.Soft.Reset(UMaterialInstanceDynamic::Create(Parent, GetTransientPackage()));
        }
        UE_LOG(LogSaStencilShadows, Display, TEXT("Stencil shadows: %s (ADR 0179)."),
            Parent ? *FString::Printf(TEXT("soft edges, penumbra %.3f m + %.3f per metre from the caster, at most %.0f px at 1080 lines"),
                         Host.Penumbra.X, Host.Penumbra.Y, Host.Penumbra.Z)
                   : TEXT("hard edges: M_GtaStencilShadow_Soft is missing (tools/ue_stencil_shadow_materials.py)"));
    }
    const bool bSoft = Host.Soft.IsValid();
    if (bSoft && Host.SoftAddedTo.Get() != GetWorld())
    {
        Host.SoftAddedTo = GetWorld();
        Host.SoftWeight = -1.0f;
        for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
        {
            It->Settings.AddBlendable(Host.Soft.Get(), 0.0f);
        }
    }
    // The viewport-sized copies of this frame's screens (the view's rectangle is at most that:
    // the render scale only lowers it): the stencil shadow mask for the ped shadow materials
    // ("Overlapping shadows: Single") and the soft shadows, the reach for the soft shadows.
    const auto ViewportTarget = [](TStrongObjectPtr<UTextureRenderTarget2D>& Target, ETextureRenderTargetFormat Format,
                                    const FLinearColor& Clear, const FIntPoint& Size)
    {
        if (!Target.IsValid())
        {
            UTextureRenderTarget2D* Made = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
            Made->RenderTargetFormat = Format;
            Made->ClearColor = Clear;
            Made->Filter = TF_Nearest;
            Made->InitAutoFormat(Size.X, Size.Y);
            Made->UpdateResourceImmediate(true);
            Target.Reset(Made);
        }
        else if (Target->SizeX != Size.X || Target->SizeY != Size.Y)
        {
            Target->ResizeTarget(Size.X, Size.Y);
        }
        return Target->GameThread_GetRenderTargetResource();
    };
    if ((!Host.bStack || bSoft) && GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
    {
        const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
        if (Size.X > 0 && Size.Y > 0)
        {
            Frame.Mask = ViewportTarget(Host.Mask, RTF_R8, FLinearColor::Black, Size);
            if (bSoft)
            {
                Frame.ReachTarget = ViewportTarget(Host.Reach, RTF_R16f, FLinearColor(kNoReach, kNoReach, kNoReach, kNoReach), Size);
                Frame.bSoft = true;
            }
        }
    }
    const auto ToUnreal = [Origin = GtaOrigin](const sa::Vector3& P)
    {
        return FVector((P.x - Origin.x) * 100.0, -(P.y - Origin.y) * 100.0, (P.z - Origin.z) * 100.0);
    };
    if (sa::stencil::Enabled(MenuSettings.fxQuality, 32))
    {
        // The pool's volumes in list order. The game thread reads the cars (their drawn matrix
        // and model); the volumes are built and moved to Unreal space on worker threads, each
        // entry into its own slice of the frame's array, so the array is the one the serial loop
        // made (bug 254). -SaStencilShadowsSerial builds them on the game thread (diagnostic).
        using FJob = FStencilShadowJob;
        TArray<FJob>& Jobs = Host.Jobs;
        Jobs.Reset();
        for (const int Index : Host.Pool.List())
        {
            sa::stencil::ShadowObject& Entry = Host.Pool.Entry(Index);
            FJob& Job = Jobs.AddDefaulted_GetRef();
            Job.Entry = &Entry;
            if (Entry.kind == sa::stencil::Kind::Vehicle)
            {
                const TWeakObjectPtr<ASaVehicle>* Found = Host.Vehicles.Find(Entry.entity);
                const ASaVehicle* Car = Found ? Found->Get() : nullptr;
                if (!IsValid(Car) || static_cast<std::int16_t>(Car->Model().ShadowTriangles.size()) != Entry.triangleCount)
                {
                    Jobs.Pop(EAllowShrinking::No);
                    continue;
                }
                // RenderForVehicle with the matrix the car is drawn with this frame (a bike's lean
                // matrix included): the chassis transform back in GTA axes.
                const FMatrix M = Car->DrawnChassis().ToMatrixNoScale();
                const FVector X = M.GetScaledAxis(EAxis::X), Y = M.GetScaledAxis(EAxis::Y), Z = M.GetScaledAxis(EAxis::Z);
                const FVector T = M.GetOrigin();
                sa::Matrix Drawn;
                Drawn.right = {static_cast<float>(X.X), static_cast<float>(-X.Y), static_cast<float>(X.Z)};
                Drawn.forward = {static_cast<float>(-Y.X), static_cast<float>(Y.Y), static_cast<float>(-Y.Z)};
                Drawn.up = {static_cast<float>(Z.X), static_cast<float>(-Z.Y), static_cast<float>(Z.Z)};
                Drawn.position = {static_cast<float>(T.X / 100.0 + GtaOrigin.x), static_cast<float>(-T.Y / 100.0 + GtaOrigin.y),
                    static_cast<float>(T.Z / 100.0 + GtaOrigin.z)};
                std::int32_t SubType = 0;
                switch (Car->Physics().kind)
                {
                case sa::VehicleKind::Heli: SubType = 3; break;
                case sa::VehicleKind::Plane: SubType = 4; break;
                default: break;
                }
                Job.Model = &Car->Model();
                Job.Drawn = Drawn;
                Job.Extrusion = sa::stencil::VehicleExtrusion(SubType);
            }
        }
        const sa::Vector3 Light = Host.Light;
        const EParallelForFlags Flags = Host.bSerial ? EParallelForFlags::ForceSingleThread : EParallelForFlags::Unbalanced;
        const bool bReach = Host.bSoft;
        ParallelFor(TEXT("SaStencilShadowVolumes"), Jobs.Num(), 1, [&Jobs, Light, bReach](int32 J)
            {
                FJob& Job = Jobs[J];
                if (Job.Model)
                {
                    sa::stencil::BuildVolume({&Job.Model->ShadowVertices, &Job.Model->ShadowTriangles}, Job.Drawn, Light,
                        Job.Extrusion, Job.Entry->volume, bReach ? &Job.Entry->reach : nullptr);
                }
            }, Flags);
        int32 Total = 0;
        for (FJob& Job : Jobs)
        {
            Job.First = Total;
            Total += static_cast<int32>(Job.Entry->volume.size());
        }
        Frame.Vertices.SetNumUninitialized(Total);
        FVector* Out = Frame.Vertices.GetData();
        if (bReach)
        {
            Frame.Reach.SetNumUninitialized(Total);
        }
        float* ReachOut = bReach ? Frame.Reach.GetData() : nullptr;
        ParallelFor(TEXT("SaStencilShadowVertices"), Jobs.Num(), 1, [&Jobs, Out, ReachOut, &ToUnreal](int32 J)
            {
                const FJob& Job = Jobs[J];
                FVector* To = Out + Job.First;
                for (const sa::Vector3& V : Job.Entry->volume)
                {
                    *To++ = ToUnreal(V);
                }
                if (ReachOut)
                {
                    // An object's volume rebuilt before soft shadows were on has no reach: the
                    // extrusion's far end for all of it (the widest penumbra) until it is rebuilt.
                    const std::vector<float>& Reach = Job.Entry->reach;
                    const bool bHas = Reach.size() == Job.Entry->volume.size();
                    for (std::size_t I = 0; I < Job.Entry->volume.size(); ++I)
                    {
                        ReachOut[Job.First + static_cast<int32>(I)] = bHas ? Reach[I] : sa::stencil::kObjectExtrusion;
                    }
                }
            }, Flags);
    }
    Host.VolumeVertices = Frame.Vertices.Num();
    // -SaStencilShadowDump=<file> (diagnostic, bug 289): the frame's volumes in GTA metres, one
    // block per pool entry (kind, entity, position, triangles of the shadow mesh), rewritten twice
    // a second; tools/stencil_volume_overlay.py draws them over a capture.
    FString DumpPath;
    if (FParse::Value(SaCommandLine(), TEXT("SaStencilShadowDump="), DumpPath) && FPlatformTime::Seconds() >= Host.NextDump)
    {
        Host.NextDump = FPlatformTime::Seconds() + 0.5;
        FString Text = FString::Printf(TEXT("# light %.6f %.6f %.6f camera %.4f %.4f %.4f\n"), Host.Light.x, Host.Light.y,
            Host.Light.z, GtaCamera(nullptr).x, GtaCamera(nullptr).y, GtaCamera(nullptr).z);
        for (const int Index : Host.Pool.List())
        {
            const sa::stencil::ShadowObject& Entry = Host.Pool.Entry(Index);
            Text += FString::Printf(TEXT("entry %d kind %d entity %lld triangles %d vertices %d\n"), Index,
                static_cast<int32>(Entry.kind), static_cast<long long>(Entry.entity), static_cast<int32>(Entry.triangleCount),
                static_cast<int32>(Entry.volume.size()));
            for (const sa::Vector3& V : Entry.volume)
            {
                Text += FString::Printf(TEXT("%.4f %.4f %.4f\n"), V.x, V.y, V.z);
            }
        }
        FFileHelper::SaveStringToFile(Text, *DumpPath);
    }
    const double Now = FPlatformTime::Seconds();
    if (Now >= Host.NextLog)
    {
        Host.NextLog = Now + 5.0;
        int32 Objects = 0, Cars = 0;
        for (const int Index : Host.Pool.List())
        {
            (Host.Pool.Entry(Index).kind == sa::stencil::Kind::Vehicle ? Cars : Objects) += 1;
        }
        UE_LOG(LogSaStencilShadows, Display,
            TEXT("Stencil shadows: fx %d, %d objects and %d cars in the pool, %d volume vertices, alpha %u (strength %d), light %.3f %.3f %.3f."),
            MenuSettings.fxQuality, Objects, Cars, Frame.Vertices.Num(), static_cast<unsigned>(Frame.Alpha),
            static_cast<int32>(Colours.shadowStrength), Host.Light.x, Host.Light.y, Host.Light.z);
        // -SaStencilShadowsLog: each pool entry, as FrameCapture logs the original's.
        const bool bList = SaRunParam(TEXT("SaStencilShadowsLog"));
        for (const int Index : bList ? Host.Pool.List() : std::vector<int>{})
        {
            const sa::stencil::ShadowObject& Entry = Host.Pool.Entry(Index);
            sa::Vector3 P{};
            if (Entry.kind == sa::stencil::Kind::Object)
            {
                P = Collision.BuildingAt(static_cast<std::int32_t>(Entry.entity - 1)).matrix.position;
            }
            else if (const TWeakObjectPtr<ASaVehicle>* Found = Host.Vehicles.Find(Entry.entity); Found && Found->IsValid())
            {
                P = (*Found)->Physics().matrix.position;
            }
            UE_LOG(LogSaStencilShadows, Display, TEXT("Stencil shadow %d at %.1f %.1f %.1f, %d triangles, %d vertices."),
                static_cast<int32>(Entry.kind), P.x, P.y, P.z, static_cast<int32>(Entry.triangleCount),
                static_cast<int32>(Entry.volume.size()));
        }
    }
    if (SaProfileSystems::Hidden(ESaSystem::Shadows))
    {
        Frame.Vertices.Reset(); // -SaProfileSystems' window without stencil shadows
        Frame.Reach.Reset();
    }
    if (UMaterialInstanceDynamic* Soft = Host.Soft.Get())
    {
        // The material's full-screen pass only while volumes darken this frame; at weight 0 the
        // renderer skips it (the shade pass then darkens nothing: there is nothing to darken).
        const bool bDarkens = Frame.bSoft && Frame.Alpha > 0 && Frame.Vertices.Num() >= 3;
        SetSoftShadowWeight(Host, GetWorld(), bDarkens ? 1.0f : 0.0f);
        if (!bDarkens)
        {
            Frame.bSoft = false;  // the shade pass darkens (nothing), the material is off
        }
        Soft->SetTextureParameterValue(TEXT("ShadowMask"), Host.Mask.Get());
        Soft->SetTextureParameterValue(TEXT("ShadowReach"), Host.Reach.Get());
        Soft->SetScalarParameterValue(TEXT("ShadeAlpha"), static_cast<float>(Frame.Alpha) / 255.0f);
        Soft->SetScalarParameterValue(TEXT("PenumbraBase"), Host.Penumbra.X);
        Soft->SetScalarParameterValue(TEXT("PenumbraPerMetre"), Host.Penumbra.Y);
        Soft->SetScalarParameterValue(TEXT("PenumbraMaxPixels"), Host.Penumbra.Z);
    }
    ENQUEUE_RENDER_COMMAND(SaStencilShadowFrame)(
        [Extension = Host.Extension, Frame = MoveTemp(Frame)](FRHICommandListImmediate&) mutable
        {
            Extension->SetFrame_RenderThread(MoveTemp(Frame));
        });
}

uint8 ASaBootstrapGameMode::StencilShadowAlpha() const
{
    if (!StencilShadowHost || StencilShadowHost->bDisabled || SaSunLight::ReplacesExeShadows())
    {
        return 0;
    }
    return StencilShadowHost->LastAlpha;
}

UTexture* ASaBootstrapGameMode::StencilShadowStackMask(float& OutShade) const
{
    OutShade = 1.0f;
    if (!StencilShadowHost || StencilShadowHost->bDisabled || StencilShadowHost->bStack || !StencilShadowHost->Mask.IsValid() ||
        StencilShadowHost->LastAlpha == 0 || SaSunLight::ReplacesExeShadows())
    {
        return nullptr;
    }
    // The shade pass: black at alpha / 255 over the scene, the scene times 1 - alpha / 255.
    OutShade = 1.0f - static_cast<float>(StencilShadowHost->LastAlpha) / 255.0f;
    return StencilShadowHost->Mask.Get();
}

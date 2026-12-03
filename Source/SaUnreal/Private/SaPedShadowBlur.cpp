// The real-time ped shadow's blur on the render thread (bug 254, ADR 0195; SaPedShadowBlur.h).
#include "SaPedShadowBlur.h"

#include "BatchedElements.h"
#include "GlobalShader.h"
#include "PipelineStateCache.h"
#include "RenderingThread.h"
#include "RHIResourceUtils.h"
#include "RHIStaticStates.h"
#include "SaElementPixelShader.h"
#include "ShaderParameterUtils.h"
#include "SimpleElementShaders.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPedShadowBlur, Log, All);

namespace
{
// A render target's RHI texture with the sampler a pass reads it with (FSimpleElementPS takes an
// FTexture; this one is never initialised as a resource).
class FBlurSource : public FTexture
{
public:
    FBlurSource(FRHITexture* Texture, FRHISamplerState* Sampler)
    {
        TextureRHI = Texture;
        SamplerStateRHI = Sampler;
    }
};

struct FQuad
{
    float Y0, Y1;          // pixel rows of the target the quad covers
    FLinearColor Top, Bottom;
};

// One draw of Source into the whole of Target (Size pixels square), texture coordinates shifted
// by Shift texels of the source (SourceSize pixels), each quad's colour interpolated from its top
// edge to its bottom edge and multiplied with the sample (FSimpleElementPS). Scissor: the
// rectangle drawn after the target was cleared to 0 (the other pixels stay 0). bAdd: the quads
// are added (each output saturated by an 8-bit target first).
void Draw(FRHICommandListImmediate& RHICmdList, FRHITexture* Source, FRHISamplerState* Sampler, int32 SourceSize,
    FRHITexture* Target, int32 Size, float Shift, TConstArrayView<FQuad> Quads, const FIntRect* Scissor, bool bAdd = false)
{
    RHICmdList.Transition({FRHITransitionInfo(Source, ERHIAccess::Unknown, ERHIAccess::SRVGraphics),
        FRHITransitionInfo(Target, ERHIAccess::Unknown, ERHIAccess::RTV)});
    FRHIRenderPassInfo Pass(Target, Scissor ? ERenderTargetActions::Clear_Store : ERenderTargetActions::DontLoad_Store);
    RHICmdList.BeginRenderPass(Pass, TEXT("SaPedShadowBlur"));
    RHICmdList.SetViewport(0.0f, 0.0f, 0.0f, static_cast<float>(Size), static_cast<float>(Size), 1.0f);
    if (Scissor)
    {
        RHICmdList.SetScissorRect(true, Scissor->Min.X, Scissor->Min.Y, Scissor->Max.X, Scissor->Max.Y);
    }
    const ERHIFeatureLevel::Type FeatureLevel = GMaxRHIFeatureLevel;
    TShaderMapRef<FSimpleElementVS> VertexShader(GetGlobalShaderMap(FeatureLevel));
    TShaderMapRef<FSaElementPS> PixelShader(GetGlobalShaderMap(FeatureLevel));
    FGraphicsPipelineStateInitializer Pso;
    RHICmdList.ApplyCachedRenderTargets(Pso);
    Pso.BoundShaderState.VertexDeclarationRHI = GSimpleElementVertexDeclaration.VertexDeclarationRHI;
    Pso.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
    Pso.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
    Pso.PrimitiveType = PT_TriangleList;
    Pso.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
    Pso.BlendState = bAdd ? TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_One, BO_Add, BF_One, BF_One>::GetRHI()
                          : TStaticBlendState<>::GetRHI();
    Pso.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
    SetGraphicsPipelineState(RHICmdList, Pso, 0);
    SetShaderParametersLegacyVS(RHICmdList, VertexShader, FMatrix::Identity);
    const FBlurSource Texture(Source, Sampler);
    SetShaderParametersLegacyPS(RHICmdList, PixelShader, static_cast<const FTexture*>(&Texture));

    // The target's pixel (x, y) samples the source at ((x + 0.5) / Size + Shift / SourceSize, ...).
    TArray<FSimpleElementVertex, TInlineAllocator<12>> Vertices;
    const float S = static_cast<float>(Size);
    const float Offset = Shift / static_cast<float>(SourceSize);
    const auto Vertex = [&](float X, float Y, const FLinearColor& Colour)
    {
        Vertices.Emplace(FVector4f(2.0f * X / S - 1.0f, 1.0f - 2.0f * Y / S, 0.0f, 1.0f),
            FVector2f(X / S + Offset, Y / S + Offset), Colour, FColor::Black);
    };
    for (const FQuad& Q : Quads)
    {
        Vertex(0.0f, Q.Y0, Q.Top);
        Vertex(S, Q.Y0, Q.Top);
        Vertex(0.0f, Q.Y1, Q.Bottom);
        Vertex(S, Q.Y0, Q.Top);
        Vertex(S, Q.Y1, Q.Bottom);
        Vertex(0.0f, Q.Y1, Q.Bottom);
    }
    FBufferRHIRef Buffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(
        RHICmdList, TEXT("SaPedShadowBlur"), EBufferUsageFlags::Volatile, MakeConstArrayView(Vertices));
    RHICmdList.SetStreamSource(0, Buffer, 0);
    RHICmdList.DrawPrimitive(0, Vertices.Num() / 3, 1);
    if (Scissor)
    {
        RHICmdList.SetScissorRect(false, 0, 0, 0, 0);
    }
    RHICmdList.EndRenderPass();
}

void Blur(FRHICommandListImmediate& RHICmdList, FRHITexture* Capture, FRHITexture* Binary, FRHITexture* A, FRHITexture* B,
    FRHITexture* Out)
{
    constexpr int32 kRaster = 128, kBlurred = 64;
    FRHISamplerState* Point = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
    FRHISamplerState* Linear = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
    const FLinearColor White(1.0f, 1.0f, 1.0f, 1.0f);
    const FQuad Whole[] = {{0.0f, static_cast<float>(kBlurred), White, White}};

    // The ped's texels: the cleared far plane is exactly 0, the ped's device depth is not (with the
    // capture's orthographic planes about -3e-11): the depth times +10^30 and times -10^30, each
    // saturated by the 8-bit target, added. The border texels stay 0 (DrawBorderAroundTexture:
    // the scissor leaves them as cleared).
    const FLinearColor Up(1.0e30f, 1.0e30f, 1.0e30f, 1.0e30f), Down(-1.0e30f, -1.0e30f, -1.0e30f, -1.0e30f);
    const FQuad Mask[] = {{0.0f, static_cast<float>(kRaster), Up, Up}, {0.0f, static_cast<float>(kRaster), Down, Down}};
    const FIntRect Inside(1, 1, kRaster - 1, kRaster - 1);
    Draw(RHICmdList, Capture, Point, kRaster, Binary, kRaster, 0.0f, Mask, &Inside, true);
    // RasterResample: each 64 px texel samples the 128 px raster linearly at the corner its 2 x 2
    // block shares, their mean.
    Draw(RHICmdList, Binary, Linear, kRaster, A, kBlurred, 0.0f, Whole, nullptr);
    // Four RasterBlur passes, each drawing the raster onto the other half a texel off and back:
    // every draw samples linearly between 2 x 2 texels (clamped at the edges), eight draws the
    // kernel 1 8 28 56 70 56 28 8 1 / 256 per axis. The last one multiplies by
    // DrawBlurryRaster2's gradient: row 0 128 / 255, row y >= 1 (128.5 - y) / 255 (between rows
    // y - 1 and y of MakeGradientRaster's 128 - r).
    const FQuad Gradient[] = {
        {0.0f, 1.0f, FLinearColor(128.0f / 255.0f, 0.0f, 0.0f, 1.0f), FLinearColor(128.0f / 255.0f, 0.0f, 0.0f, 1.0f)},
        {1.0f, static_cast<float>(kBlurred), FLinearColor(128.0f / 255.0f, 0.0f, 0.0f, 1.0f),
            FLinearColor(65.0f / 255.0f, 0.0f, 0.0f, 1.0f)}};
    FRHITexture* From = A;
    for (int32 Pass = 0; Pass < 8; ++Pass)
    {
        const bool bLast = Pass == 7;
        FRHITexture* To = bLast ? Out : (From == A ? B : A);
        Draw(RHICmdList, From, Linear, kBlurred, To, kBlurred, Pass % 2 == 0 ? 0.5f : -0.5f,
            bLast ? TConstArrayView<FQuad>(Gradient) : TConstArrayView<FQuad>(Whole), nullptr);
        From = To;
    }
    RHICmdList.Transition({FRHITransitionInfo(Out, ERHIAccess::RTV, ERHIAccess::SRVMask),
        FRHITransitionInfo(Capture, ERHIAccess::SRVGraphics, ERHIAccess::SRVMask)});
}
}

void SaPedShadowBlur::Enqueue(TArray<FTargets>&& Captures)
{
    if (Captures.IsEmpty())
    {
        return;
    }
    ENQUEUE_RENDER_COMMAND(SaPedShadowBlur)(
        [Captures = MoveTemp(Captures)](FRHICommandListImmediate& RHICmdList)
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(SaPedShadowBlur);
            for (const FTargets& T : Captures)
            {
                FRHITexture* Capture = T.Capture ? T.Capture->GetRenderTargetTexture() : nullptr;
                FRHITexture* Binary = T.Binary ? T.Binary->GetRenderTargetTexture() : nullptr;
                FRHITexture* A = T.PingA ? T.PingA->GetRenderTargetTexture() : nullptr;
                FRHITexture* B = T.PingB ? T.PingB->GetRenderTargetTexture() : nullptr;
                FRHITexture* Out = T.Out ? T.Out->GetRenderTargetTexture() : nullptr;
                if (Capture && Binary && A && B && Out)
                {
                    Blur(RHICmdList, Capture, Binary, A, B, Out);
                    if (T.bDump)
                    {
                        FString Line;
                        for (FRHITexture* Texture : {Capture, Binary, A, Out})
                        {
                            const FIntPoint Size = Texture->GetSizeXY();
                            TArray<FLinearColor> Data;
                            if (Texture == Binary)
                            {
                                TArray<FColor> Bytes;
                                RHICmdList.ReadSurfaceData(Texture, FIntRect(0, 0, Size.X, Size.Y), Bytes, FReadSurfaceDataFlags());
                                for (const FColor& C : Bytes)
                                {
                                    Data.Add(FLinearColor(C.R / 255.0f, 0.0f, 0.0f, 1.0f));
                                }
                            }
                            else
                            {
                                RHICmdList.ReadSurfaceData(Texture, FIntRect(0, 0, Size.X, Size.Y), Data, FReadSurfaceDataFlags(RCM_MinMax));
                            }
                            float Min = TNumericLimits<float>::Max(), Max = -Min;
                            double Sum = 0.0;
                            int32 NonZero = 0;
                            for (const FLinearColor& C : Data)
                            {
                                Min = FMath::Min(Min, C.R);
                                Max = FMath::Max(Max, C.R);
                                Sum += C.R;
                                NonZero += C.R != 0.0f ? 1 : 0;
                            }
                            Line += FString::Printf(TEXT(" [%dx%d min %g max %g sum %g nonzero %d]"), Size.X, Size.Y, Min, Max, Sum, NonZero);
                        }
                        UE_LOG(LogSaPedShadowBlur, Display, TEXT("Ped shadow blur: capture, coverage, resample, out:%s"), *Line);
                    }
                }
            }
        });
}

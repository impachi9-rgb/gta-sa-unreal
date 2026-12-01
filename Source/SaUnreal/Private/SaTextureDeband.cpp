#include "SaTextureDeband.h"

#include "SaScenarioSequence.h"

#include "Engine/Texture2D.h"
#include "TextureResource.h"

#include "TextureDeband.h"

#include <cmath>
#include <span>

DEFINE_LOG_CATEGORY_STATIC(LogSaTextureDeband, Log, All);

bool SaDebandTextures()
{
    const bool bExe = SaRunParam(TEXT("SaExeTextureSteps"));
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaTextureDeband, Display, TEXT("Textures: clouds, particles, fog and blob shadows %s."),
            bExe ? TEXT("with their 8-bit steps, as the executable (-SaExeTextureSteps)")
                 : TEXT("with their 8-bit steps smoothed, in half floats (bug 184)"));
    }
    return !bExe;
}

namespace {

float SrgbToLinear(float Code)
{
    const float S = Code / 255.f;
    return S <= 0.04045f ? S / 12.92f : std::pow((S + 0.055f) / 1.055f, 2.4f);
}

} // namespace

void SaDecodeDebanded(const TArray<uint8>& Bgra, int32 Width, int32 Height, bool bSrgb, bool bWrap, TArray<FLinearColor>& Out)
{
    const int32 Count = Width * Height;
    Out.SetNumUninitialized(FMath::Max(Count, 0));
    if (Count <= 0 || Bgra.Num() != Count * 4)
    {
        Out.Reset();
        return;
    }
    if (!SaDebandTextures())
    {
        // The bytes as they are; the same values an 8-bit texture of these bytes is sampled with.
        for (int32 I = 0; I < Count; ++I)
        {
            const FColor Byte(Bgra[I * 4 + 2], Bgra[I * 4 + 1], Bgra[I * 4 + 0], Bgra[I * 4 + 3]);
            FLinearColor C = bSrgb ? FLinearColor::FromSRGBColor(Byte) : FLinearColor(Byte.R / 255.f, Byte.G / 255.f, Byte.B / 255.f);
            C.A = Byte.A / 255.f;
            Out[I] = C;
        }
        return;
    }
    const std::vector<float> Smooth = sa::texdeband::Deband(std::span<const std::uint8_t>(Bgra.GetData(), static_cast<std::size_t>(Bgra.Num())),
        Width, Height, bWrap ? sa::texdeband::Address::Wrap : sa::texdeband::Address::Clamp);
    for (int32 I = 0; I < Count; ++I)
    {
        const float* T = Smooth.data() + static_cast<std::size_t>(I) * 4u; // B G R A codes
        Out[I] = bSrgb ? FLinearColor(SrgbToLinear(T[2]), SrgbToLinear(T[1]), SrgbToLinear(T[0]), T[3] / 255.f)
                       : FLinearColor(T[2] / 255.f, T[1] / 255.f, T[0] / 255.f, T[3] / 255.f);
    }
}

UTexture2D* SaMakeHalfFloatTexture(const TArray<FLinearColor>& Texels, int32 Width, int32 Height, bool bWrap)
{
    if (Width <= 0 || Height <= 0 || Texels.Num() != Width * Height)
    {
        return nullptr;
    }
    UTexture2D* T = UTexture2D::CreateTransient(Width, Height, PF_FloatRGBA);
    if (!T)
    {
        return nullptr;
    }
    T->Filter = TF_Bilinear;
    T->AddressX = bWrap ? TA_Wrap : TA_Clamp;
    T->AddressY = bWrap ? TA_Wrap : TA_Clamp;
    T->SRGB = false; // the values are already linear (or raw codes / 255)
    T->NeverStream = true;
    FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
    FFloat16Color* Dest = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
    for (int32 I = 0; I < Width * Height; ++I)
    {
        Dest[I] = FFloat16Color(Texels[I]);
    }
    Mip.BulkData.Unlock();
    T->UpdateResource();
    return T;
}

UTexture2D* SaMakeDebandedTexture(const TArray<uint8>& Bgra, int32 Width, int32 Height, bool bSrgb, bool bWrap)
{
    TArray<FLinearColor> Texels;
    SaDecodeDebanded(Bgra, Width, Height, bSrgb, bWrap, Texels);
    return SaMakeHalfFloatTexture(Texels, Width, Height, bWrap);
}

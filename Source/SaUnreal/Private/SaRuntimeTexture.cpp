#include "SaRuntimeTexture.h"

#include "SaScenarioSequence.h"

#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Parse.h"
#include "TextureResource.h"

#include "TextureMips.h"

#include <span>

DEFINE_LOG_CATEGORY_STATIC(LogSaRuntimeTexture, Log, All);

namespace {

struct FSourceCount
{
    int32 WithChain = 0;
    int32 SingleLevel = 0;
    int64 ChainBytes = 0;
};

TMap<FString, FSourceCount>& Counts()
{
    static TSaPerRun<TMap<FString, FSourceCount>> Map;
    return Map;
}

FAutoConsoleCommand DumpCommand(TEXT("sa.RuntimeTextureMips"),
    TEXT("Logs how many run-time textures each source made with a mip chain and with one level."),
    FConsoleCommandDelegate::CreateLambda([]
    {
        int32 With = 0, Single = 0;
        for (const TPair<FString, FSourceCount>& Pair : Counts())
        {
            UE_LOG(LogSaRuntimeTexture, Display, TEXT("Runtime textures %-16s: %5d with a chain (%.1f MiB of lower levels), %5d one level."),
                *Pair.Key, Pair.Value.WithChain, Pair.Value.ChainBytes / (1024.0 * 1024.0), Pair.Value.SingleLevel);
            With += Pair.Value.WithChain;
            Single += Pair.Value.SingleLevel;
        }
        UE_LOG(LogSaRuntimeTexture, Display, TEXT("Runtime textures in all: %d with a chain, %d one level (-SaRuntimeMips=%s)."),
            With, Single, SaRuntimeTextureMips() ? TEXT("on") : TEXT("off"));
    }));

} // namespace

bool SaRuntimeTextureMips()
{
    FString Mode;
    FParse::Value(SaCommandLine(), TEXT("SaRuntimeMips="), Mode);
    const bool bOn = !Mode.Equals(TEXT("off"), ESearchCase::IgnoreCase);
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaRuntimeTexture, Display, TEXT("Runtime textures: %s."),
            bOn ? TEXT("full mip chains built on the CPU, sampled as the world textures (ADR 0031; -SaRuntimeMips=off: one level)")
                : TEXT("one level each with its own filter, as the converted data stores them (-SaRuntimeMips=off)"));
    }
    return bOn;
}

namespace {

UTexture2D* MakeTexture(const uint8* Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options,
    const std::vector<sa::texmips::Level>* Prebuilt)
{
    if (!Bgra || Width <= 0 || Height <= 0 || Width > 0xFFFF || Height > 0xFFFF)
    {
        return nullptr;
    }
    UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
    if (!Texture)
    {
        return nullptr;
    }
    const int64 Bytes = int64{Width} * Height * 4;
    Texture->SRGB = Options.bSrgb;
    Texture->AddressX = Options.AddressX;
    Texture->AddressY = Options.AddressY;
    Texture->NeverStream = true;
    FTexturePlatformData* Data = Texture->GetPlatformData();
    FMemory::Memcpy(Data->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Bgra, Bytes);
    Data->Mips[0].BulkData.Unlock();
    FSourceCount& Count = Counts().FindOrAdd(Options.Source);
    if (Options.bMips && SaRuntimeTextureMips() && (Width > 1 || Height > 1))
    {
        std::vector<sa::texmips::Level> Built;
        if (!Prebuilt || Prebuilt->empty())
        {
            Built = sa::texmips::BuildChain(
                std::span<const std::uint8_t>(Bgra, static_cast<std::size_t>(Bytes)), Width, Height, Options.bSrgb, Options.AlphaReference);
        }
        const std::vector<sa::texmips::Level>& Chain = Prebuilt && !Prebuilt->empty() ? *Prebuilt : Built;
        for (const sa::texmips::Level& Level : Chain)
        {
            FTexture2DMipMap* Mip = new FTexture2DMipMap(Level.width, Level.height, 1);
            Data->Mips.Add(Mip);
            Mip->BulkData.Lock(LOCK_READ_WRITE);
            FMemory::Memcpy(Mip->BulkData.Realloc(static_cast<int64>(Level.bgra.size())), Level.bgra.data(), Level.bgra.size());
            Mip->BulkData.Unlock();
            Count.ChainBytes += static_cast<int64>(Level.bgra.size());
        }
        // The World group: anisotropic minification and magnification, linear between levels,
        // r.MaxAnisotropy from the menu (ASaBootstrapGameMode::ApplyAnisotropy), as the world.
        Texture->Filter = TF_Default;
        Texture->LODGroup = TEXTUREGROUP_World;
        ++Count.WithChain;
    }
    else
    {
        Texture->Filter = Options.SingleLevelFilter;
        ++Count.SingleLevel;
    }
    Texture->UpdateResource();
    return Texture;
}

} // namespace

UTexture2D* SaMakeRuntimeTexture(const uint8* Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options)
{
    return MakeTexture(Bgra, Width, Height, Options, nullptr);
}

UTexture2D* SaMakeRuntimeTexture(const TArray<uint8>& Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options,
    const std::vector<sa::texmips::Level>& Chain)
{
    if (int64{Bgra.Num()} != int64{Width} * Height * 4)
    {
        return nullptr;
    }
    return MakeTexture(Bgra.GetData(), Width, Height, Options, &Chain);
}

UTexture2D* SaMakeRuntimeTexture(const TArray<uint8>& Bgra, int32 Width, int32 Height, const FSaRuntimeTextureOptions& Options)
{
    if (int64{Bgra.Num()} != int64{Width} * Height * 4)
    {
        return nullptr;
    }
    return SaMakeRuntimeTexture(Bgra.GetData(), Width, Height, Options);
}

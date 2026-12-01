#include "SaShaderWarmup.h"

#include "SaScenarioSequence.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "Misc/Parse.h"
#include "PipelineFileCache.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "Shader.h"
#include "ShaderPipelineCache.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaShaderWarmup, Log, All);

namespace {

// The warmed materials stay loaded for the run: a collected material would release its shader
// map, and the next load would create the shaders again.
TSaPerRun<TArray<TStrongObjectPtr<UMaterialInterface>>> GWarmed;
TSaPerRun<bool> GBackground;

bool Recording()
{
    return FParse::Param(SaCommandLine(), TEXT("logPSO"));
}

}

namespace SaShaderWarmup
{

void Start()
{
    // Once, what this RHI can do: the PSO cache and precaching exist on D3D12 only.
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaShaderWarmup, Display,
            TEXT("Shaders: RHI %s; PSO file cache %s (supported %d), PSO precaching %s, %u PSOs to precompile%s; r.CreateShadersOnLoad %d."),
            GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none"),
            FPipelineFileCacheManager::IsPipelineFileCacheEnabled() ? TEXT("on") : TEXT("off"), GRHISupportsPipelineFileCache ? 1 : 0,
            GRHISupportsPSOPrecaching ? TEXT("supported") : TEXT("not supported"), FShaderPipelineCache::NumPrecompilesRemaining(),
            Recording() ? TEXT(", recording (-logPSO)") : TEXT(""),
            IConsoleManager::Get().FindConsoleVariable(TEXT("r.CreateShadersOnLoad"))
                ? IConsoleManager::Get().FindConsoleVariable(TEXT("r.CreateShadersOnLoad"))->GetInt() : -1);
    }
    // The bundled cache precompiles in batches of r.ShaderPipelineCache.BatchSize while the
    // loading screen shows (r.ShaderPipelineCache.StartupMode=1 starts there already).
    FShaderPipelineCache::SetBatchMode(FShaderPipelineCache::BatchMode::Fast);
    GBackground = false;
    if (SaRunParam(TEXT("SaNoShaderWarmup")) || !GWarmed.Get().IsEmpty())
    {
        return;
    }
    const double Begin = FPlatformTime::Seconds();
    TArray<FAssetData> Assets;
    IAssetRegistry::GetChecked().GetAssetsByPath(FName(TEXT("/Game/SaMaterials")), Assets, true);
    int32 Materials = 0, Shaders = 0, Missing = 0;
    const EShaderPlatform Platform = GMaxRHIShaderPlatform;
    for (const FAssetData& Asset : Assets)
    {
        if (Asset.AssetClassPath != UMaterial::StaticClass()->GetClassPathName())
        {
            continue;
        }
        UMaterialInterface* Material = Cast<UMaterialInterface>(Asset.GetAsset());
        if (!Material)
        {
            continue;
        }
        GWarmed.Get().Emplace(Material);
        ++Materials;
        // With r.CreateShadersOnLoad the shader map created its shaders when it registered; here
        // also without it (an older config), on the render thread before the game's first frame.
        const FMaterialResource* Resource = Material->GetMaterialResource(Platform);
        const FMaterialShaderMap* Map = Resource ? Resource->GetGameThreadShaderMap() : nullptr;
        FShaderMapResource* ShaderResource = Map ? Map->GetResource() : nullptr;
        if (!ShaderResource || ShaderResource->GetPlatform() != Platform)
        {
            ++Missing;
            continue;
        }
        Shaders += ShaderResource->GetNumShaders();
        ShaderResource->BeginCreateAllShaders();
    }
    UE_LOG(LogSaShaderWarmup, Display,
        TEXT("Shader warm-up: %d materials of /Game/SaMaterials, %d shaders created on the render thread (%d without a shader map), %.0f ms on the game thread."),
        Materials, Shaders, Missing, (FPlatformTime::Seconds() - Begin) * 1000.0);
}

void LoadingScreenDone()
{
    if (GBackground)
    {
        return;
    }
    GBackground = true;
    const uint32 Remaining = FShaderPipelineCache::NumPrecompilesRemaining();
    FShaderPipelineCache::SetBatchMode(FShaderPipelineCache::BatchMode::Background);
    UE_LOG(LogSaShaderWarmup, Display, TEXT("Shaders: loading screen done, %u PSOs left to precompile in the background."), Remaining);
}

void Finish()
{
    // Released at the end of the run, not at static destruction after the UObject system is gone.
    GWarmed.Get().Empty();
    if (!Recording())
    {
        return;
    }
    // The engine's periodic save is off (r.ShaderPipelineCache.AutoSaveTimeBoundPSO, broken in
    // 5.x): the recording of this run is written here, Saved/CollectedPSOs/*.rec.upipelinecache.
    const bool bSaved = FShaderPipelineCache::SavePipelineFileCache(FPipelineFileCacheManager::SaveMode::BoundPSOsOnly);
    UE_LOG(LogSaShaderWarmup, Display, TEXT("Shaders: PSO recording %s (Saved/CollectedPSOs)."), bSaved ? TEXT("saved") : TEXT("NOT saved"));
}

}

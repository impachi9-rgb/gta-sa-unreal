#pragma once

#include "CoreMinimal.h"

// Shader warm-up and the PSO cache (bug 168, docs/notes/frame-hitches.ru.md). The executable
// compiles nothing while it runs; the first draw of a material in Unreal creates its shaders
// (and, on D3D12, its pipeline state), a hitch of the host that the game never had.
//
// - D3D11 (the default RHI) has no pipeline state objects and Unreal's PSO cache and PSO
//   precaching do nothing there (GRHISupportsPipelineFileCache, GRHISupportsPSOPrecaching are
//   false). With r.CreateShadersOnLoad=1 (Config/DefaultEngine.ini) a material's shaders are
//   created when its shader map loads; Start loads every material under /Game/SaMaterials before
//   the game, so their shader maps load behind the loading screen and not at a first draw.
// - D3D12 (-d3d12): the bundled PSO cache (Content/PipelineCaches, built from recordings by
//   tools\record_pso.ps1 and tools\package.ps1) precompiles in the fast mode while the loading
//   screen shows and in the background after it; PSO precaching (the engine default) covers what
//   the recordings missed. -logPSO records the PSOs this run binds; the recording is saved at the
//   end of the run.
// -SaNoShaderWarmup skips the warm-up (diagnostic).
namespace SaShaderWarmup
{
// Before the loading screen: the warm-up and the PSO cache's fast mode.
SAUNREAL_API void Start();
// The loading screen is gone: the PSO cache precompiles in the background from here.
SAUNREAL_API void LoadingScreenDone();
// The end of the run: releases the warmed materials and saves the -logPSO recording.
SAUNREAL_API void Finish();
}

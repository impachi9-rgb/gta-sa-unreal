#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "UObject/GCObject.h"

#include "WorldHlod.h"
#include "WorldSlod.h"

class AActor;
class UInstancedStaticMeshComponent;
class UStaticMesh;

// The far proxies of the world (bug 188 stage B, docs/notes/world-hlod.ru.md; a deviation of the
// generous streaming, off with -SaStreamExe or -SaNoHlod). sa::WorldHlod decides the fades; this
// host loads the merged meshes of Content/World/Hlod (tools/ue_world_hlod.py) asynchronously
// within -SaHlodLoad metres (3000) of the camera and draws each as a one-instance component with
// the world materials, whose opaque variant dithers the fade (per-instance custom data 0).
//
// The LOD chain (docs/notes/world-slod.ru.md, a deviation; on by default, -SaOriginalLods for SA's
// LOD models as before): the proxies are the chain's LOD level from -SaHlodDistance (300 m), SA's
// LOD models are not drawn, and the SLOD cells of Content/World/Slod (tools/ue_world_slod.py,
// sa::WorldSlod) are drawn the same way, a shell and a cutout mesh per cell, each covering the
// finer cells under it once opaque.
class SAUNREAL_API FSaWorldHlod
{
public:
    // Reads the registry; false (logged) when it is missing, empty or off. A proxy starts to fade
    // in at -SaHlodDistance= metres (400) over -SaHlodBand= (50). bSaLodMeshes: the converted content
    // has meshes of SA's LOD models (tools/drop_sa_lods.py removes them, docs/adr); without them
    // -SaOriginalLods has nothing to draw and the chain stays on. ModelName names a model id in the
    // log of the chain's gaps.
    bool Initialise(AActor* Root, bool bSaLodMeshes, TFunction<FString(int32)> ModelName);
    bool IsActive() const { return bActive; }
    void SetInstant(bool bOn) { bInstant = bOn; }
    // Once per drawn frame, after the render lists: proxy loads and fades, and the fade of the
    // entities an opaque proxy replaces set to 0.
    void Draw(const sa::Vector3& Camera, float FarClip, const std::vector<sa::RenderEntity>& Entities, TArray<float>& Fade);
    void Forget(int32 Entity) { Core.Forget(Entity); }
    void AddReferencedObjects(FReferenceCollector& Collector);

    int32 DrawnProxies() const { return Drawn; }
    int32 LoadedProxies() const { return Loaded; }
    int32 HiddenEntities() const { return Hidden; }
    int32 MatchedInstances() const { return Core.MatchedInstances(); }
    int32 MatchedLods() const { return Core.MatchedLods(); }
    // Entities drawn (fade above 0 after Hide) farther than reach + band: what the proxies do
    // not replace (diagnostics).
    int32 DrawnBeyond() const { return Beyond; }
    // Bug 291: the draw radius the renderer keeps for entities the proxies hold (sa::WorldHlod::
    // Reaches), as of the last Draw; empty when inactive or with -SaHlodNoReach. The core's array:
    // it moves when the entities grow, so a caller copies it.
    TConstArrayView<float> Reaches() const
    {
        return bActive && Core.ExtendReach() && Core.Reaches()
            ? TConstArrayView<float>(Core.Reaches(), static_cast<int32>(Core.ReachCount())) : TConstArrayView<float>();
    }
    int32 ExtendedEntities() const { return Core.Extended(); }
    bool IsChain() const { return bActive && Core.Chain(); }
    int32 SlodCells() const { return bSlod ? static_cast<int32>(Slod.Cells().size()) : 0; }
    int32 DrawnSlods() const { return DrawnSlod; }
    int32 LoadedSlods() const { return LoadedSlod; }
    int32 CoveredLodCells() const { return bSlod ? Slod.CoveredLodCells() : 0; }
    int32 ChainHiddenLods() const { return Core.ChainHiddenLods(); }
    // The proxies' meshes, for FSaWorldStreamer::StartPreload.
    void CollectMeshPaths(TArray<FSoftObjectPath>& Paths) const;

private:
    struct FProxy
    {
        TSharedPtr<FStreamableHandle> Handle;
        TObjectPtr<UStaticMesh> Mesh;
        TObjectPtr<UInstancedStaticMeshComponent> Component;
        float ShownFade{-1.f};
        bool bFailed{};
    };
    void Release(FProxy& Proxy);
    // Loads and creates the proxy of one mesh in load range; true once it can be drawn (or when the
    // cell has no such mesh). Releases it out of range.
    bool Prepare(FProxy& Proxy, const std::string& Mesh, const sa::Vector3& Pivot, float Distance, float Fade, int32& Created);
    void Show(FProxy& Proxy, float Value);
    void InitialiseSlod();
    // Logs once per model each HD instance with an SA LOD in no LOD cell (sa::WorldHlod::TakeUncovered).
    void LogGaps(const std::vector<sa::RenderEntity>& Entities);

    sa::WorldHlod Core;
    TArray<FProxy> Proxies; // per sa::WorldHlod cell
    sa::WorldSlod Slod;
    TArray<FProxy> SlodShells; // per sa::WorldSlod cell
    TArray<FProxy> SlodCutouts;
    bool bSlod{};
    int32 DrawnSlod{};
    int32 LoadedSlod{};
    TWeakObjectPtr<AActor> Root;
    FStreamableManager Loader;
    float LoadRadius{3000.f};
    // Bugs 20 and 168: proxy components created per drawn frame (-SaHlodCreatesPerFrame=, 0 = any);
    // a cell whose proxy waits keeps its entities, as one whose mesh has not loaded.
    int32 CreatesPerFrame{2};
    // Bug 235: in a cutscene a proxy in reach is waited for and created without the frame budget.
    bool bInstant{};
    bool bActive{};
    TFunction<FString(int32)> ModelName;
    TSet<int32> GapModels; // models whose gap was logged
    int32 GapInstances{};
    int32 Drawn{};
    int32 Loaded{};
    int32 Hidden{};
    int32 Beyond{};
};

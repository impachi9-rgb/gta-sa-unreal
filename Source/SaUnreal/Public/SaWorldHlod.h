#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "UObject/GCObject.h"

#include "WorldHlod.h"

class AActor;
class UInstancedStaticMeshComponent;
class UStaticMesh;

// The far proxies of the world (bug 188 stage B, docs/notes/world-hlod.ru.md; a deviation of the
// generous streaming, off with -SaStreamExe or -SaNoHlod). sa::WorldHlod decides the fades; this
// host loads the merged meshes of Content/World/Hlod (tools/ue_world_hlod.py) asynchronously
// within -SaHlodLoad metres (3000) of the camera and draws each as a one-instance component with
// the world materials, whose opaque variant dithers the fade (per-instance custom data 0).
class SAUNREAL_API FSaWorldHlod
{
public:
    // Reads the registry; false (logged) when it is missing, empty or off. A proxy starts to fade
    // in at -SaHlodDistance= metres (400) over -SaHlodBand= (50).
    bool Initialise(AActor* Root);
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

    sa::WorldHlod Core;
    TArray<FProxy> Proxies; // per sa::WorldHlod cell
    TWeakObjectPtr<AActor> Root;
    FStreamableManager Loader;
    float LoadRadius{3000.f};
    // Bugs 20 and 168: proxy components created per drawn frame (-SaHlodCreatesPerFrame=, 0 = any);
    // a cell whose proxy waits keeps its entities, as one whose mesh has not loaded.
    int32 CreatesPerFrame{2};
    // Bug 235: in a cutscene a proxy in reach is waited for and created without the frame budget.
    bool bInstant{};
    bool bActive{};
    int32 Drawn{};
    int32 Loaded{};
    int32 Hidden{};
    int32 Beyond{};
};

#include "SaWorldHlod.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"
#include "SaProfileSystems.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SaRenderOnly.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaHlod, Log, All);

bool FSaWorldHlod::Initialise(AActor* InRoot)
{
    bActive = false;
    Root = InRoot;
    if (FParse::Param(SaCommandLine(), TEXT("SaNoHlod")))
    {
        UE_LOG(LogSaHlod, Display, TEXT("Far proxies: off (-SaNoHlod)."));
        return false;
    }
    const FString Directory = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("World"), TEXT("Hlod"));
    FString Registry;
    FString Lods;
    if (!FFileHelper::LoadFileToString(Registry, *FPaths::Combine(Directory, TEXT("HlodRegistry.txt"))))
    {
        UE_LOG(LogSaHlod, Display, TEXT("Far proxies: none (Content/World/Hlod/HlodRegistry.txt is missing; tools/ue_world_hlod.py builds it)."));
        return false;
    }
    FFileHelper::LoadFileToString(Lods, *FPaths::Combine(Directory, TEXT("HlodLods.txt")));
    std::string Error;
    if (!Core.Load(TCHAR_TO_UTF8(*Registry), TCHAR_TO_UTF8(*Lods), &Error))
    {
        UE_LOG(LogSaHlod, Error, TEXT("Far proxies: %hs."), Error.c_str());
        return false;
    }
    if (Core.Empty())
    {
        UE_LOG(LogSaHlod, Display, TEXT("Far proxies: the registry lists no cell."));
        return false;
    }
    // 400 m: within the far clip plane of every hour and weather of the timecycle's clear skies
    // (800 m at noon in Los Santos), where the proxy replaces drawn HD models and SA's LODs. At the
    // HD reach (800 m) it would start where the world material already clips every pixel.
    float Reach = 400.f;
    float Band = 50.f;
    FParse::Value(SaCommandLine(), TEXT("SaHlodDistance="), Reach);
    FParse::Value(SaCommandLine(), TEXT("SaHlodBand="), Band);
    FParse::Value(SaCommandLine(), TEXT("SaHlodLoad="), LoadRadius);
    FParse::Value(SaCommandLine(), TEXT("SaHlodCreatesPerFrame="), CreatesPerFrame);
    Core.SetReach(Reach, Band);
    // Bug 291: entities the proxies hold are drawn until their proxy is opaque again (a deviation,
    // docs/adr); -SaHlodNoReach keeps their own draw distances, as before.
    Core.SetExtendReach(!FParse::Param(SaCommandLine(), TEXT("SaHlodNoReach")));
    Proxies.SetNum(static_cast<int32>(Core.Cells().size()));
    int32 Sections = 0;
    int64 Triangles = 0;
    for (const sa::HlodCell& Cell : Core.Cells())
    {
        Sections += Cell.sections;
        Triangles += Cell.triangles;
    }
    // The triangle total tells which LOD the proxies were merged from (bug 278): ~4.5 million from
    // LOD0 (tools/ue_world_hlod.py default), ~2.5 million from the old LargeProp LOD3 merge.
    UE_LOG(LogSaHlod, Display, TEXT("Far proxies (deviation, -SaNoHlod / -SaStreamExe for none): %d cells, %d sections, %lld triangles; "
        "fade in from %.0f m over %.0f m, loaded within %.0f m, %d new a frame; held entities drawn until their proxy is opaque %s."),
        Proxies.Num(), Sections, Triangles, Reach, Band, LoadRadius, CreatesPerFrame,
        Core.ExtendReach() ? TEXT("on (bug 291, -SaHlodNoReach for off)") : TEXT("off"));
    bActive = true;
    return true;
}

void FSaWorldHlod::CollectMeshPaths(TArray<FSoftObjectPath>& Paths) const
{
    if (!bActive)
    {
        return;
    }
    for (const sa::HlodCell& Cell : Core.Cells())
    {
        Paths.Emplace(FString(UTF8_TO_TCHAR(Cell.mesh.c_str())));
    }
}

void FSaWorldHlod::Release(FProxy& Proxy)
{
    if (Proxy.Component)
    {
        Proxy.Component->DestroyComponent();
        Proxy.Component = nullptr;
    }
    if (Proxy.Handle)
    {
        Proxy.Handle->ReleaseHandle();
        Proxy.Handle.Reset();
    }
    Proxy.Mesh = nullptr;
    Proxy.ShownFade = -1.f;
}

void FSaWorldHlod::Draw(const sa::Vector3& Camera, float FarClip, const std::vector<sa::RenderEntity>& Entities, TArray<float>& Fade)
{
    if (!bActive)
    {
        return;
    }
    CSV_SCOPED_TIMING_STAT(SaUnreal, HlodDraw);
    SA_SYSTEM_SCOPE(Hlod);
    Core.UpdateFades(Camera, FarClip);
    Drawn = 0;
    Loaded = 0;
    int32 Created = 0;
    for (int32 Index = 0; Index < Proxies.Num(); ++Index)
    {
        FProxy& Proxy = Proxies[Index];
        const sa::HlodCell& Cell = Core.Cells()[static_cast<std::size_t>(Index)];
        const float Distance = Core.CellDistance(static_cast<std::size_t>(Index), Camera);
        if (Distance > LoadRadius + 250.f)
        {
            if (Proxy.Handle || Proxy.Component)
            {
                Release(Proxy);
            }
            continue;
        }
        if (!Proxy.Handle && Distance < LoadRadius)
        {
            Proxy.Handle = Loader.RequestAsyncLoad(FSoftObjectPath(FString(UTF8_TO_TCHAR(Cell.mesh.c_str()))),
                FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority - 1);
        }
        if (bInstant && !Proxy.Component && !Proxy.bFailed && Proxy.Handle && !Proxy.Handle->HasLoadCompleted() &&
            Core.CellFade(static_cast<std::size_t>(Index)) > 0.f)
        {
            // Bug 235: a proxy the cutscene's view draws is there in the frame, not later.
            Proxy.Handle->WaitUntilComplete();
        }
        if (!Proxy.Component && !Proxy.bFailed && Proxy.Handle && Proxy.Handle->HasLoadCompleted() && Root.IsValid() &&
            (bInstant || CreatesPerFrame <= 0 || Created < CreatesPerFrame))
        {
            ++Created;
            Proxy.Mesh = Cast<UStaticMesh>(Proxy.Handle->GetLoadedAsset());
            if (!Proxy.Mesh)
            {
                UE_LOG(LogSaHlod, Warning, TEXT("Far proxies: %hs did not load."), Cell.mesh.c_str());
                Proxy.bFailed = true; // logged once; the cell keeps its entities
                continue;
            }
            UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(Root.Get());
            Component->SetMobility(EComponentMobility::Movable);
            Component->SetStaticMesh(Proxy.Mesh);
            Component->SetNumCustomDataFloats(1);
            Component->SetupAttachment(Root->GetRootComponent());
            SaRenderOnly(*Component);
            Component->RegisterComponent();
            // The mesh's vertices are relative to the cell's pivot (GTA metres, y mirrored as
            // everywhere in the world: tools/world_coordinates.py gta_position_to_unreal).
            Component->AddInstance(FTransform(FVector(Cell.pivot.x * 100.0, -Cell.pivot.y * 100.0, Cell.pivot.z * 100.0)), true);
            Component->SetVisibility(false);
            SaProfileSystems::Register(ESaSystem::Hlod, Component);
            Proxy.Component = Component;
            SaProfileSystems::NoteComponentsCreated(1);
        }
        if (!Proxy.Component)
        {
            continue;
        }
        ++Loaded;
        const float Value = Core.CellFade(static_cast<std::size_t>(Index));
        if (FMath::Abs(Value - Proxy.ShownFade) >= 1.f / 255.f || (Value <= 0.f) != (Proxy.ShownFade <= 0.f))
        {
            if (Proxy.Component->GetVisibleFlag() != (Value > 0.f))
            {
                Proxy.Component->SetVisibility(Value > 0.f);
            }
            if (Value > 0.f)
            {
                // Bug 280: the fade goes to the scene as the instance's custom data. Marking the
                // render state dirty here rebuilt the cell's proxy and re-cached the draw commands
                // of every section of its merged mesh (2-3 ms of the render thread's visibility
                // wait per cell) on each fade step. -SaHlodFadeRenderState keeps the old way.
                const bool bRecreate = SaRunParam(TEXT("SaHlodFadeRenderState"));
                Proxy.Component->SetCustomDataValue(0, 0, Value, bRecreate);
                if (!bRecreate)
                {
                    Proxy.Component->MarkRenderInstancesDirty();
                }
            }
            Proxy.ShownFade = Value;
        }
        Drawn += Value > 0.f ? 1 : 0;
    }
    // A proxy hides its entities only once it is opaque, and only if it is drawn: a cell whose
    // mesh has not loaded yet keeps its entities.
    for (int32 Index = 0; Index < Proxies.Num(); ++Index)
    {
        if (!Proxies[Index].Component)
        {
            Core.ClearFade(static_cast<std::size_t>(Index));
        }
    }
    Hidden = Core.Hide(Entities, Fade.GetData(), static_cast<std::size_t>(Fade.Num()));
    Beyond = 0;
    const float Far = Core.Reach() + Core.Band();
    for (int32 E = 0; E < Fade.Num() && E < static_cast<int32>(Entities.size()); ++E)
    {
        const sa::Vector3& P = Entities[static_cast<std::size_t>(E)].position;
        if (Fade[E] > 0.f && (P.x - Camera.x) * (P.x - Camera.x) + (P.y - Camera.y) * (P.y - Camera.y) > Far * Far)
        {
            ++Beyond;
        }
    }
    CSV_CUSTOM_STAT(SaUnreal, HlodProxiesDrawn, Drawn, ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, HlodEntitiesHidden, Hidden, ECsvCustomStatOp::Set);
}

void FSaWorldHlod::AddReferencedObjects(FReferenceCollector& Collector)
{
    for (FProxy& Proxy : Proxies)
    {
        Collector.AddReferencedObject(Proxy.Mesh);
        Collector.AddReferencedObject(Proxy.Component);
    }
}

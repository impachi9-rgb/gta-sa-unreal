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

bool FSaWorldHlod::Initialise(AActor* InRoot, bool bSaLodMeshes, TFunction<FString(int32)> InModelName)
{
    bActive = false;
    Root = InRoot;
    ModelName = MoveTemp(InModelName);
    if (!bSaLodMeshes)
    {
        UE_LOG(LogSaHlod, Display, TEXT("SA's LOD models are not in the converted content (dropped by the converter, docs/adr; "
            "tools/setup_content.ps1 -KeepSaLods keeps them): beyond its own draw distance an HD model only the LOD chain draws."));
    }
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
    // The LOD chain (docs/notes/world-slod.ru.md): SA's LOD models are not drawn; the HD models are
    // drawn until their cell's proxy (the chain's LOD level, merged from the same HD models) is
    // opaque, from 300 m. -SaOriginalLods: SA's LODs as before, proxies from 400 m.
    // Without SA's LOD meshes -SaOriginalLods would draw nothing beyond the HD models' distances.
    bool bChain = !FParse::Param(SaCommandLine(), TEXT("SaOriginalLods"));
    if (!bChain && !bSaLodMeshes)
    {
        UE_LOG(LogSaHlod, Warning, TEXT("-SaOriginalLods: the converted content has no SA LOD models (reconvert with "
            "tools/setup_content.ps1 -KeepSaLods); the LOD chain stays on."));
        bChain = true;
    }
    float Reach = bChain ? 300.f : 400.f;
    float Band = 50.f;
    FParse::Value(SaCommandLine(), TEXT("SaHlodDistance="), Reach);
    FParse::Value(SaCommandLine(), TEXT("SaHlodBand="), Band);
    FParse::Value(SaCommandLine(), TEXT("SaHlodLoad="), LoadRadius);
    FParse::Value(SaCommandLine(), TEXT("SaHlodCreatesPerFrame="), CreatesPerFrame);
    Core.SetReach(Reach, Band);
    // Bug 291: entities the proxies hold are drawn until their proxy is opaque again (a deviation,
    // docs/adr); -SaHlodNoReach keeps their own draw distances, as before.
    Core.SetExtendReach(!FParse::Param(SaCommandLine(), TEXT("SaHlodNoReach")));
    Core.SetChain(bChain);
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
    UE_LOG(LogSaHlod, Display, TEXT("LOD chain (deviation): %s."), bChain
        ? TEXT("on, SA's LOD models are not drawn where the LOD cells hold their children; HD models are drawn until their LOD cell is opaque (-SaOriginalLods for SA's LODs)")
        : TEXT("off (-SaOriginalLods): SA's LOD models are drawn as in the exe"));
    bActive = true;
    if (bChain)
    {
        InitialiseSlod();
    }
    return true;
}

void FSaWorldHlod::LogGaps(const std::vector<sa::RenderEntity>& Entities)
{
    for (const std::int32_t E : Core.TakeUncovered())
    {
        if (E < 0 || static_cast<std::size_t>(E) >= Entities.size())
        {
            continue;
        }
        const sa::RenderEntity& Entity = Entities[static_cast<std::size_t>(E)];
        ++GapInstances;
        if (GapModels.Contains(Entity.model))
        {
            continue;
        }
        GapModels.Add(Entity.model);
        UE_LOG(LogSaHlod, Warning, TEXT("LOD chain gap: %s (%d) at (%.1f, %.1f, %.1f) has an SA LOD but is in no LOD cell; "
            "beyond its own draw distance nothing draws it (%d models, %d instances so far; tools/ue_world_hlod.py)."),
            ModelName ? *ModelName(Entity.model) : TEXT("?"), Entity.model, Entity.position.x, Entity.position.y,
            Entity.position.z, GapModels.Num(), GapInstances);
    }
}

void FSaWorldHlod::InitialiseSlod()
{
    bSlod = false;
    FString Registry;
    const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("World"), TEXT("Slod"), TEXT("SlodRegistry.txt"));
    if (!FFileHelper::LoadFileToString(Registry, *Path))
    {
        UE_LOG(LogSaHlod, Display, TEXT("LOD chain: no SLOD cells (Content/World/Slod/SlodRegistry.txt is missing; tools/ue_world_slod.py builds it)."));
        return;
    }
    std::string Error;
    if (!Slod.Load(TCHAR_TO_UTF8(*Registry), &Error))
    {
        UE_LOG(LogSaHlod, Error, TEXT("LOD chain: %hs."), Error.c_str());
        return;
    }
    if (Slod.Empty())
    {
        return;
    }
    Slod.Bind(Core.Cells());
    // SLOD1 from 650 m (a 500 m cell of 2048-texel albedo is ~0.3 m a texel, about a pixel at
    // 1080p there), SLOD2 from 1300 m; both only within the far clip plane (800 m at noon in Los
    // Santos, 1500 m at most in the timecycle).
    for (int32 Level = 1; Level <= sa::WorldSlod::kLevels; ++Level)
    {
        float Reach = Slod.Reach(Level);
        float Band = Slod.Band(Level);
        FParse::Value(SaCommandLine(), *FString::Printf(TEXT("SaSlodDistance%d="), Level), Reach);
        FParse::Value(SaCommandLine(), *FString::Printf(TEXT("SaSlodBand%d="), Level), Band);
        Slod.SetReach(Level, Reach, Band);
    }
    SlodShells.SetNum(static_cast<int32>(Slod.Cells().size()));
    SlodCutouts.SetNum(static_cast<int32>(Slod.Cells().size()));
    int32 Count[sa::WorldSlod::kLevels]{};
    int64 Triangles[sa::WorldSlod::kLevels]{};
    int64 TextureKb[sa::WorldSlod::kLevels]{};
    for (const sa::SlodCell& Cell : Slod.Cells())
    {
        ++Count[Cell.level - 1];
        Triangles[Cell.level - 1] += Cell.shellTriangles + Cell.cutoutTriangles;
        TextureKb[Cell.level - 1] += Cell.textureKb;
    }
    UE_LOG(LogSaHlod, Display, TEXT("LOD chain: SLOD1 %d cells (%lld triangles, %lld k texels of baked maps) from %.0f m over %.0f m; "
        "SLOD2 %d cells (%lld triangles, %lld k texels) from %.0f m over %.0f m (-SaSlodDistance1/2=, -SaSlodBand1/2=)."),
        Count[0], Triangles[0], TextureKb[0], Slod.Reach(1), Slod.Band(1), Count[1], Triangles[1], TextureKb[1],
        Slod.Reach(2), Slod.Band(2));
    bSlod = true;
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
    if (bSlod)
    {
        for (const sa::SlodCell& Cell : Slod.Cells())
        {
            for (const std::string* Mesh : {&Cell.shell, &Cell.cutouts})
            {
                if (!Mesh->empty())
                {
                    Paths.Emplace(FString(UTF8_TO_TCHAR(Mesh->c_str())));
                }
            }
        }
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

bool FSaWorldHlod::Prepare(FProxy& Proxy, const std::string& Mesh, const sa::Vector3& Pivot, float Distance, float Fade, int32& Created)
{
    if (Mesh.empty())
    {
        return true;
    }
    if (Distance > LoadRadius + 250.f)
    {
        if (Proxy.Handle || Proxy.Component)
        {
            Release(Proxy);
        }
        return false;
    }
    if (!Proxy.Handle && Distance < LoadRadius)
    {
        Proxy.Handle = Loader.RequestAsyncLoad(FSoftObjectPath(FString(UTF8_TO_TCHAR(Mesh.c_str()))),
            FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority - 1);
    }
    if (bInstant && !Proxy.Component && !Proxy.bFailed && Proxy.Handle && !Proxy.Handle->HasLoadCompleted() && Fade > 0.f)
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
            UE_LOG(LogSaHlod, Warning, TEXT("Far proxies: %hs did not load."), Mesh.c_str());
            Proxy.bFailed = true; // logged once; the cell keeps what it would replace
            return false;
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
        Component->AddInstance(FTransform(FVector(Pivot.x * 100.0, -Pivot.y * 100.0, Pivot.z * 100.0)), true);
        Component->SetVisibility(false);
        SaProfileSystems::Register(ESaSystem::Hlod, Component);
        Proxy.Component = Component;
        SaProfileSystems::NoteComponentsCreated(1);
    }
    return Proxy.Component != nullptr;
}

void FSaWorldHlod::Show(FProxy& Proxy, float Value)
{
    if (!Proxy.Component)
    {
        return;
    }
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
    DrawnSlod = 0;
    LoadedSlod = 0;
    int32 Created = 0;
    // A proxy hides its entities only once it is opaque, and only if it is drawn: a cell whose
    // mesh has not loaded yet keeps its entities.
    for (int32 Index = 0; Index < Proxies.Num(); ++Index)
    {
        const sa::HlodCell& Cell = Core.Cells()[static_cast<std::size_t>(Index)];
        const float Distance = Core.CellDistance(static_cast<std::size_t>(Index), Camera);
        if (Prepare(Proxies[Index], Cell.mesh, Cell.pivot, Distance, Core.CellFade(static_cast<std::size_t>(Index)), Created))
        {
            ++Loaded;
        }
        else
        {
            Core.ClearFade(static_cast<std::size_t>(Index));
        }
    }
    if (bSlod)
    {
        // The same for the SLOD cells: one that is not ready (either mesh) covers nothing.
        Slod.UpdateFades(Camera, FarClip);
        for (int32 Index = 0; Index < SlodShells.Num(); ++Index)
        {
            const sa::SlodCell& Cell = Slod.Cells()[static_cast<std::size_t>(Index)];
            const float Distance = Slod.CellDistance(static_cast<std::size_t>(Index), Camera);
            const float Value = Slod.CellFade(static_cast<std::size_t>(Index));
            const bool bShell = Prepare(SlodShells[Index], Cell.shell, Cell.pivot, Distance, Value, Created);
            const bool bCutouts = Prepare(SlodCutouts[Index], Cell.cutouts, Cell.pivot, Distance, Value, Created);
            if (bShell && bCutouts)
            {
                ++LoadedSlod;
            }
            else
            {
                Slod.ClearFade(static_cast<std::size_t>(Index));
            }
        }
        Slod.Resolve(Core.Cells().size());
        for (int32 Index = 0; Index < SlodShells.Num(); ++Index)
        {
            const float Value = Slod.DrawnFade(static_cast<std::size_t>(Index));
            Show(SlodShells[Index], Value);
            Show(SlodCutouts[Index], Value);
            DrawnSlod += Value > 0.f ? 1 : 0;
        }
    }
    for (int32 Index = 0; Index < Proxies.Num(); ++Index)
    {
        // An LOD cell under an opaque SLOD cell is not drawn and hides its entities.
        const bool bCovered = bSlod && Slod.LodCovered(static_cast<std::size_t>(Index));
        if (bCovered)
        {
            Core.SetCovered(static_cast<std::size_t>(Index), true);
        }
        const float Value = bCovered ? 0.f : Core.CellFade(static_cast<std::size_t>(Index));
        Show(Proxies[Index], Value);
        Drawn += Proxies[Index].Component && Value > 0.f ? 1 : 0;
    }
    Hidden = Core.Hide(Entities, Fade.GetData(), static_cast<std::size_t>(Fade.Num()));
    LogGaps(Entities);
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
    CSV_CUSTOM_STAT(SaUnreal, SlodCellsDrawn, DrawnSlod, ECsvCustomStatOp::Set);
}

void FSaWorldHlod::AddReferencedObjects(FReferenceCollector& Collector)
{
    for (TArray<FProxy>* Set : {&Proxies, &SlodShells, &SlodCutouts})
    {
        for (FProxy& Proxy : *Set)
        {
            Collector.AddReferencedObject(Proxy.Mesh);
            Collector.AddReferencedObject(Proxy.Component);
        }
    }
}

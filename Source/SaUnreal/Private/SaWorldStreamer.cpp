#include "SaWorldStreamer.h"
#include "SaRenderOnly.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"
#include "StencilShadows.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "Misc/App.h"
#include "RenderingThread.h"
#include "HAL/PlatformTime.h"
#include "RHI.h"
#include "RHIStats.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "SaProfileSystems.h"

#include "ColModel.h"
#include "GraphicsSettings.h"
#include "MapData.h"
#include "ObjectData.h"
#include "SaSunLight.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaStreaming, Log, All);

namespace {

bool ReadContent(const FString& Root, const FString& Logical, TArray<uint8>& Bytes)
{
    return FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Root, Logical), FILEREAD_Silent);
}

std::string ToText(const TArray<uint8>& Bytes)
{
    return std::string(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
}

// GTA (x, y, z) metres in this level's origin (0, 0, 0) -> Unreal centimetres, y mirrored.
FTransform EntityTransform(const sa::Matrix& M)
{
    // The axes of a right-handed GTA matrix, mirrored in y, form a left-handed Unreal basis.
    const FVector X(M.right.x, -M.right.y, M.right.z);
    const FVector Y(-M.forward.x, M.forward.y, -M.forward.z);
    const FVector Z(M.up.x, -M.up.y, M.up.z);
    FMatrix Basis(X, Y, Z, FVector(M.position.x * 100.0, -M.position.y * 100.0, M.position.z * 100.0));
    // The mesh is imported with the same y mirror, so the Unreal rotation is M R M with
    // M = diag(1, -1, 1): rows are the images of the local x, y and z axes.
    return FTransform(Basis);
}

// An instance the renderer does not draw this frame (fade 0) keeps its place in the component
// with a zero scale: its triangles are degenerate, so it is drawn in no pass. The material's
// fade mask alone hid it in the base pass, but the depth prepass of the masked world material
// still wrote its depth: a hidden LOD then covered its drawn children wherever its surface lay
// nearer (stripes along the line where the two planes cross, bugs 79, 87, 93). The executable
// does not draw an entity the renderer leaves out of its lists at all.
// -SaHiddenInstancesKeepScale keeps the old way (diagnostic).
FTransform DrawnTransform(FTransform Transform, float Fade)
{
    const bool bKeepScale = SaRunParam(TEXT("SaHiddenInstancesKeepScale"));
    if (Fade <= 0.f && !bKeepScale)
    {
        Transform.SetScale3D(FVector::ZeroVector);
    }
    return Transform;
}

}

bool FSaWorldStreamer::Initialise(UWorld* InWorld, const FString& ContentRoot, sa::CollisionWorld* InCollision,
    float LodDistMultiplier)
{
    World = InWorld;
    Collision = InCollision;
    const double Start = FPlatformTime::Seconds();

    // Content/World/WorldRegistry.txt: model id, mesh object path, streamed size of the model
    // alone (its textures are its texture dictionary's, TxdRegistry.txt).
    FString RegistryText;
    if (!FFileHelper::LoadFileToString(RegistryText,
            *FPaths::Combine(FPaths::ProjectContentDir(), TEXT("World"), TEXT("WorldRegistry.txt"))))
    {
        UE_LOG(LogSaStreaming, Error, TEXT("Content/World/WorldRegistry.txt is missing; run tools/world_registry.py."));
        return false;
    }
    TMap<int32, uint32> Sizes;
    TArray<FString> Lines;
    RegistryText.ParseIntoArrayLines(Lines);
    for (const FString& Line : Lines)
    {
        TArray<FString> Fields;
        if (Line.ParseIntoArray(Fields, TEXT("\t")) == 3)
        {
            const int32 Id = FCString::Atoi(*Fields[0]);
            MeshPaths.Add(Id, FSoftObjectPath(Fields[1]));
            Sizes.Add(Id, static_cast<uint32>(FCString::Atoi64(*Fields[2])));
        }
    }

    // CFileLoader::LoadLevel: default.dat, then gta.dat; IDE files first.
    std::vector<sa::LevelDirective> Directives;
    for (const TCHAR* Level : {TEXT("maps/default.dat"), TEXT("maps/gta.dat")})
    {
        TArray<uint8> Bytes;
        if (!ReadContent(ContentRoot, Level, Bytes))
        {
            UE_LOG(LogSaStreaming, Error, TEXT("Level file %s is missing in %s."), Level, *ContentRoot);
            return false;
        }
        auto Parsed = sa::ParseLevelFile(ToText(Bytes));
        Directives.insert(Directives.end(), Parsed.begin(), Parsed.end());
    }
    std::vector<sa::IdeModel> Models;
    for (const auto& Directive : Directives)
    {
        TArray<uint8> Bytes;
        if (Directive.keyword == "IDE" && ReadContent(ContentRoot, UTF8_TO_TCHAR(Directive.path.c_str()), Bytes))
        {
            sa::ParseIde(ToText(Bytes), Models);
        }
    }
    sa::LinkTimeModels(Models);
    Core.SetHost(this);
    Core.RegisterModels(Models);

    // data/object.dat: models whose instances are CDummyObjects.
    TArray<uint8> ObjectBytes;
    if (ReadContent(ContentRoot, TEXT("data/object.dat"), ObjectBytes))
    {
        const auto Rows = sa::LoadObjectData(ToText(ObjectBytes));
        for (const auto& Model : Models)
        {
            std::string Lower = Model.name;
            for (auto& C : Lower)
            {
                C = static_cast<char>(FChar::ToLower(C));
            }
            const auto Row = Rows.find(Lower);
            if (Model.id >= 0 && Model.id < sa::kResourceTxd && Row != Rows.end())
            {
                Core.MarkObjectModel(Model.id);
                ObjectInfos.Add(Model.id, Row->second);
            }
        }
    }

    // CColStore::LoadAllBoundingBoxes: every collision file, the first record of a name wins.
    TArray<FString> ColFiles;
    const FString ColFolder = FPaths::Combine(ContentRoot, TEXT("collision"));
    IFileManager::Get().FindFiles(ColFiles, *FPaths::Combine(ColFolder, TEXT("*.col")), true, false);
    ColFiles.Sort();
    for (const FString& File : ColFiles)
    {
        TArray<uint8> Bytes;
        std::vector<sa::ColFileEntry> Entries;
        if (!FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(ColFolder, File)) ||
            !sa::LoadCollisionFile(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), Entries, nullptr))
        {
            continue;
        }
        for (auto& Entry : Entries)
        {
            const FString Name = FString(UTF8_TO_TCHAR(Entry.name.c_str())).ToUpper();
            if (!ColModelByName.Contains(Name))
            {
                ColModelByName.Add(Name, ColModels.Add(std::move(Entry.model)));
            }
        }
    }
    // Bug 289 (a deviation, docs/adr/0035): open shadow meshes closed, so their stencil volumes are
    // closed; -SaStencilExeMeshes keeps the executable's meshes.
    if (!FParse::Param(SaCommandLine(), TEXT("SaStencilExeMeshes")))
    {
        int32 Closed = 0, Added = 0;
        for (sa::ColModel& Col : ColModels)
        {
            const std::int32_t N = sa::stencil::CloseShadowMeshHoles(Col.shadowTriangles);
            Closed += N > 0 ? 1 : 0;
            Added += N;
        }
        UE_LOG(LogSaStreaming, Display, TEXT("Stencil shadow meshes: %d open ones closed with %d triangles (bug 289, -SaStencilExeMeshes keeps them open)."),
            Closed, Added);
    }
    int32 WithCollision = 0;
    for (const auto& Model : Models)
    {
        if (Model.id < 0 || Model.id >= sa::kResourceTxd)
        {
            continue;
        }
        sa::StreamingModelData Data;
        if (const int32* Col = ColModelByName.Find(FString(UTF8_TO_TCHAR(Model.name.c_str())).ToUpper()))
        {
            const sa::ColModel& C = ColModels[*Col];
            Data.boxMin = C.boxMin;
            Data.boxMax = C.boxMax;
            Data.sphereCentre = C.sphereCentre;
            Data.sphereRadius = C.sphereRadius;
            Data.hasCollision = true;
            Data.hasCollisionVolumes = C.hasCollisionVolumes;
            ++WithCollision;
        }
        if (const uint32* Size = Sizes.Find(Model.id))
        {
            Data.sizeBytes = *Size;
        }
        Core.SetModelData(Model.id, Data);
    }

    // The IMG directory registers each stream IPL slot (maps/streaming.json resource order).
    TArray<uint8> StreamBytes;
    FString StreamText;
    if (ReadContent(ContentRoot, TEXT("maps/streaming.json"), StreamBytes))
    {
        FFileHelper::BufferToString(StreamText, StreamBytes.GetData(), StreamBytes.Num());
    }
    TArray<FString> Resources;
    StreamText.ParseIntoArray(Resources, TEXT("\""));
    int32 StreamIpls = 0;
    for (const FString& Resource : Resources)
    {
        if (!Resource.EndsWith(TEXT(".ipl"), ESearchCase::IgnoreCase))
        {
            continue;
        }
        TArray<uint8> Bytes;
        sa::IplFile File;
        std::string Error;
        if (!ReadContent(ContentRoot, Resource, Bytes) ||
            !sa::ParseIpl(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), File, &Error))
        {
            UE_LOG(LogSaStreaming, Warning, TEXT("Stream IPL %s: %hs"), *Resource, Error.c_str());
            continue;
        }
        Core.AddIplSlot(TCHAR_TO_UTF8(*Resource), std::move(File));
        ++StreamIpls;
    }

    // Spawn the root actor that owns the instance components.
    FActorSpawnParameters Parameters;
    Parameters.Name = TEXT("SaStreamedWorld");
    Root = InWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Parameters);
    USceneComponent* RootComponent = NewObject<USceneComponent>(Root.Get(), TEXT("Root"));
    RootComponent->SetMobility(EComponentMobility::Static);
    Root->SetRootComponent(RootComponent);
    RootComponent->RegisterComponent();

    // CFileLoader::LoadScene for each base IPL in level order.
    int32 BaseIpls = 0;
    for (const auto& Directive : Directives)
    {
        TArray<uint8> Bytes;
        if (Directive.keyword != "IPL" || !ReadContent(ContentRoot, UTF8_TO_TCHAR(Directive.path.c_str()), Bytes))
        {
            continue;
        }
        sa::IplFile File;
        if (sa::ParseIpl(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), File))
        {
            Core.LoadSceneIpl(Directive.path, File, LodDistMultiplier);
            ++BaseIpls;
        }
    }
    // Content/World/TxdRegistry.txt: texture dictionary name, streamed size (tools/world_registry.py).
    FString TxdText;
    if (FFileHelper::LoadFileToString(TxdText,
            *FPaths::Combine(FPaths::ProjectContentDir(), TEXT("World"), TEXT("TxdRegistry.txt"))))
    {
        TArray<FString> TxdLines;
        TxdText.ParseIntoArrayLines(TxdLines);
        for (const FString& Line : TxdLines)
        {
            TArray<FString> Fields;
            if (Line.ParseIntoArray(Fields, TEXT("\t")) == 2)
            {
                Core.SetTxdSize(TCHAR_TO_UTF8(*Fields[0]), static_cast<std::uint32_t>(FCString::Atoi64(*Fields[1])));
            }
        }
    }
    else
    {
        UE_LOG(LogSaStreaming, Warning, TEXT("Content/World/TxdRegistry.txt is missing; texture dictionaries count one sector each."));
    }
    Core.SetCdLayout();
    // Deviations (docs/notes/streaming.ru.md):
    // - bug 151, the default: the generous streaming (sa::GenerousStreamingOptions: the preload
    //   ring around the camera and ahead of the player's car, LODs all around), a raised draw
    //   distance and a streaming budget of
    //   sa::kGenerousStreamingMemory. -SaStreamExe keeps the executable's distances, budget and
    //   requests for comparisons;
    // - visible and near requests read first, wider reads, both channels each step (with or
    //   without -SaStreamExe). -SaStreamExeOrder keeps the executable's CD order; both switches
    //   together give the executable's streaming.
    bGenerous = !FParse::Param(SaCommandLine(), TEXT("SaStreamExe"));
    sa::StreamingOptions Options;
    if (bGenerous)
    {
        Options = sa::GenerousStreamingOptions();
        DrawBoost = sa::kGenerousDrawDistanceBoost;
        FParse::Value(SaCommandLine(), TEXT("SaDrawBoost="), DrawBoost);
        // -SaHdDistance=<m>: the reach of HD models (300 = the exe's); the ring follows it.
        if (FParse::Value(SaCommandLine(), TEXT("SaHdDistance="), Options.hdMaxDistance))
        {
            Options.preloadRadius = FMath::Max(Options.hdMaxDistance, 300.f) + Options.preloadMargin;
            Options.iplMargin = FMath::Max(Options.hdMaxDistance, 300.f) + 50.f - 350.f;
        }
        FParse::Value(SaCommandLine(), TEXT("SaStreamPreload="), Options.preloadRadius);
        Core.SetMemoryAvailable(sa::kGenerousStreamingMemory);
    }
    Options.nearVisibleFirst = !FParse::Param(SaCommandLine(), TEXT("SaStreamExeOrder"));
    // docs/plan-streaming.ru.md stage 1 (sa::StreamingOptions::entityFade, a deviation on with the
    // generous streaming): each entity fades in and out by itself. -SaLodFadeExe keeps the
    // executable's fade per model.
    if (FParse::Param(SaCommandLine(), TEXT("SaLodFadeExe")))
    {
        Options.entityFade = false;
    }
    // Bug 293 (docs/adr/0114-entity-fade-hold.ru.md): seconds an entity the camera looked away from
    // keeps its fade; -SaFadeHold=0 fades it in again over its LOD when the camera looks back.
    FParse::Value(SaCommandLine(), TEXT("SaFadeHold="), Options.entityFadeHoldSeconds);
    Core.SetOptions(Options);
    // Bugs 20 and 168: new components per drawn frame within a time budget (host only).
    FParse::Value(SaCommandLine(), TEXT("SaComponentBudgetMs="), ComponentBudgetMs);
    FParse::Value(SaCommandLine(), TEXT("SaHideComponentDelay="), HideComponentDelay);
    FParse::Value(SaCommandLine(), TEXT("SaComponentQueueMax="), ComponentQueueMax);
    FParse::Value(SaCommandLine(), TEXT("SaComponentDrainMs="), ComponentDrainMs);
    UE_LOG(LogSaStreaming, Display, TEXT("Streaming: new world components take at most %s of game thread a frame (-SaComponentBudgetMs=)."),
        ComponentBudgetMs > 0.0 ? *FString::Printf(TEXT("%.2f ms"), ComponentBudgetMs) : TEXT("any time"));
    // Bug 188 stage B (a deviation of the generous streaming): far proxies beyond the HD reach.
    if (bGenerous)
    {
        // SA's LOD models (the LOD instances of the IPLs) with a mesh: none once the converter
        // dropped them (docs/adr, tools/drop_sa_lods.py).
        const auto& Placed = Core.Renderer().Entities();
        bool bSaLodMeshes = false;
        for (const sa::RenderEntity& Entity : Placed)
        {
            if (Entity.lod >= 0 && static_cast<std::size_t>(Entity.lod) < Placed.size() &&
                MeshPaths.Contains(Placed[static_cast<std::size_t>(Entity.lod)].model))
            {
                bSaLodMeshes = true;
                break;
            }
        }
        Proxies.Initialise(Root.Get(), bSaLodMeshes, [this](int32 Model)
        {
            const sa::IdeModel* Ide = Core.Model(Model);
            return Ide ? FString(UTF8_TO_TCHAR(Ide->name.c_str())) : FString(TEXT("?"));
        });
    }
    if (Options.entityFade)
    {
        UE_LOG(LogSaStreaming, Display, TEXT("Streaming: an entity the camera looked away from keeps its fade for %.1f s (deviation, bug 293; -SaFadeHold=0 for none)."),
            Options.entityFadeHoldSeconds);
    }
    UE_LOG(LogSaStreaming, Display, TEXT("Streaming: %s; order %s; fade %s; draw distance x%.2f; HD models to %.0f m; stream IPLs kept %.0f m farther; budget %u KB; preload %.0f m."),
        bGenerous ? TEXT("generous (deviation, -SaStreamExe for the executable's)") : TEXT("the executable's distances and budget"),
        Options.nearVisibleFirst ? TEXT("visible and near first (deviation)") : TEXT("the executable's CD order"),
        Options.entityFade ? TEXT("per entity (deviation, -SaLodFadeExe for the executable's)") : TEXT("per model (the executable's)"),
        DrawBoost, Options.hdMaxDistance > 0.f ? Options.hdMaxDistance : 300.f, Options.iplMargin, Core.MemoryAvailable() / 1024u,
        Options.preloadRadius);
    // Models drawn without bounds (CEntity::GetIsOnScreen tests a sphere of radius 0 at the
    // model origin, so they vanish as the origin leaves the picture): their count and a few.
    {
        int32 NoBounds = 0;
        FString Examples;
        for (const auto& Pair : MeshPaths)
        {
            const auto& Render = Core.Renderer().Models();
            if (Pair.Key < static_cast<int32>(Render.size()) && Render[Pair.Key].boundRadius <= 0.f)
            {
                if (++NoBounds <= 25)
                {
                    const sa::IdeModel* Ide = Core.Model(Pair.Key);
                    Examples += FString::Printf(TEXT(" %hs"), Ide ? Ide->name.c_str() : "?");
                }
            }
        }
        UE_LOG(LogSaStreaming, Display, TEXT("World: %d models with meshes have no bounding sphere:%s"), NoBounds, *Examples);
    }
    UE_LOG(LogSaStreaming, Display,
        TEXT("World: %d IDE models (%d with collision, %d meshes), %d base IPLs, %d stream IPLs, %d entries/exits, %d car generators, %d entities at start; %.0f ms."),
        static_cast<int32>(Models.size()), WithCollision, MeshPaths.Num(), BaseIpls, StreamIpls,
        static_cast<int32>(Core.EntryExits().size()), static_cast<int32>(Core.CarGenerators().size()),
        static_cast<int32>(Core.Renderer().Entities().size()), (FPlatformTime::Seconds() - Start) * 1000.0);
    ApplyWorldRegion();
    return true;
}

// Deviation (docs/notes/dev-region.ru.md): -SaWorldRegion=<name> keeps only the meshes of the
// models listed in Content/World/Regions/<name>.txt (tools/region_manifest.py), so a development
// package that cooks one area never requests the packages it does not have. The other models
// still stream, count their sizes and create their entities as before; they draw nothing, like
// a model without an imported mesh.

void FSaWorldStreamer::ApplyWorldRegion()
{
    FString Region;
    if (!FParse::Value(SaCommandLine(), TEXT("-SaWorldRegion="), Region) || Region.IsEmpty())
    {
        return;
    }
    const FString File = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("World"), TEXT("Regions"), Region + TEXT(".txt"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *File))
    {
        UE_LOG(LogSaStreaming, Error, TEXT("-SaWorldRegion=%s: %s is missing; run tools/region_manifest.py. All meshes stay requested."),
            *Region, *File);
        return;
    }
    TSet<int32> Kept;
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    for (const FString& Line : Lines)
    {
        FString Id;
        Kept.Add(FCString::Atoi(*(Line.Split(TEXT("\t"), &Id, nullptr) ? Id : Line)));
    }
    const int32 Before = MeshPaths.Num();
    for (auto It = MeshPaths.CreateIterator(); It; ++It)
    {
        if (!Kept.Contains(It.Key()))
        {
            It.RemoveCurrent();
        }
    }
    UE_LOG(LogSaStreaming, Display,
        TEXT("-SaWorldRegion=%s (deviation): %d of %d models with meshes are outside the region's list and are not requested; they load and draw nothing."),
        *Region, Before - MeshPaths.Num(), Before);
}

// --- Preloading ---

void FSaWorldStreamer::StartPreload()
{
    if (PreloadHandle.IsValid())
    {
        return;
    }
    TArray<FSoftObjectPath> Paths;
    Paths.Reserve(MeshPaths.Num() + 512);
    for (const TPair<int32, FSoftObjectPath>& Pair : MeshPaths)
    {
        Paths.Add(Pair.Value);
    }
    const int32 WorldMeshes = Paths.Num();
    Proxies.CollectMeshPaths(Paths);
    PreloadRequested = Paths.Num();
    PreloadStart = FPlatformTime::Seconds();
    PreloadMemoryBefore = FPlatformMemory::GetStats().UsedPhysical;
    bPreloadLogged = false;
    // Below the reads' priority: a read CStreaming makes meanwhile (LoadScene) goes first.
    PreloadHandle = Loader.RequestAsyncLoad(MoveTemp(Paths), FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority);
    UE_LOG(LogSaStreaming, Display, TEXT("Preload: %d world meshes and %d far proxies requested (-SaNoPreload for none)."),
        WorldMeshes, PreloadRequested - WorldMeshes);
    if (!PreloadHandle.IsValid())
    {
        bPreloadLogged = true;
    }
}

bool FSaWorldStreamer::IsPreloadPending()
{
    if (!PreloadHandle.IsValid())
    {
        return false;
    }
    if (!PreloadHandle->HasLoadCompleted() && !PreloadHandle->WasCanceled())
    {
        return true;
    }
    LogPreload();
    return false;
}

void FSaWorldStreamer::PreloadProgress(int32& Loaded, int32& Requested) const
{
    Loaded = 0;
    Requested = 0;
    if (PreloadHandle.IsValid())
    {
        PreloadHandle->GetLoadedCount(Loaded, Requested);
    }
}

void FSaWorldStreamer::WaitForPreload()
{
    if (PreloadHandle.IsValid() && !PreloadHandle->HasLoadCompleted())
    {
        PreloadHandle->WaitUntilComplete();
    }
    LogPreload();
}

void FSaWorldStreamer::LogPreload()
{
    if (bPreloadLogged || !PreloadHandle.IsValid())
    {
        return;
    }
    bPreloadLogged = true;
    TArray<UObject*> Loaded;
    PreloadHandle->GetLoadedAssets(Loaded);
    const uint64 Used = FPlatformMemory::GetStats().UsedPhysical;
    FTextureMemoryStats Textures;
    if (GDynamicRHI)
    {
        RHIGetTextureMemoryStats(Textures);
    }
    UE_LOG(LogSaStreaming, Display,
        TEXT("Preload: %d of %d meshes loaded in %.1f s; process memory %.0f -> %.0f MB; textures in video memory %.0f MB streamed + %.0f MB not streamed, pool %.0f MB, dedicated video memory %.0f MB."),
        Loaded.Num(), PreloadRequested, FPlatformTime::Seconds() - PreloadStart,
        PreloadMemoryBefore / 1048576.0, Used / 1048576.0, Textures.StreamingMemorySize / 1048576.0,
        Textures.NonStreamingMemorySize / 1048576.0, Textures.TexturePoolSize / 1048576.0, Textures.DedicatedVideoMemory / 1048576.0);
}

// --- CdStream through Unreal async loading ---

void FSaWorldStreamer::StartRead(std::int32_t Channel, std::span<const std::int32_t> Models)
{
    ++TraceReads;
    TArray<FSoftObjectPath> Paths;
    for (const std::int32_t Model : Models)
    {
        if (const FSoftObjectPath* Path = MeshPaths.Find(Model))
        {
            Paths.Add(*Path);
        }
    }
    Reads[Channel].Reset();
    if (!Paths.IsEmpty())
    {
        // Texture dictionaries in the read have no asset of their own: their textures are cooked
        // with the meshes that use them.
        Reads[Channel] = Loader.RequestAsyncLoad(Paths, FStreamableDelegate(), FStreamableManager::AsyncLoadHighPriority);
        for (const std::int32_t Model : Models)
        {
            if (MeshPaths.Contains(Model))
            {
                Pending.Add(Model, Reads[Channel]);
            }
        }
    }
}

bool FSaWorldStreamer::IsReadDone(std::int32_t Channel)
{
    return !Reads[Channel].IsValid() || Reads[Channel]->HasLoadCompleted() || Reads[Channel]->WasCanceled();
}

void FSaWorldStreamer::SyncRead(std::int32_t Channel)
{
    if ((bBlockingAllowed || bInstantScene) && Reads[Channel].IsValid() && !Reads[Channel]->HasLoadCompleted())
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, SyncReadWait);
        const double Start = FPlatformTime::Seconds();
        Reads[Channel]->WaitUntilComplete();
        LongestSync = FMath::Max(LongestSync, (FPlatformTime::Seconds() - Start) * 1000.0);
    }
}

namespace
{
// CRenderer::RenderEverythingBarRoads (0x553AA0) draws the models that are not draw-last, additive or
// noZBufferWrite in the opaque lists, depth written, their alpha tested at 140/255 outside interiors;
// tools/ue_world_blend_modes.py gives their alpha materials M_GtaWorld_AlphaTestOpaque. A mesh of
// such a model still on the translucent M_GtaWorld_Alpha writes no depth and Unreal does not sort its
// triangles: the far lattice cone of the Watts towers drew over the near one (bugs 183, 344, a
// Content/ imported before the rule). Logged once per run, for the first such model; the scenario
// watts-towers-lattice-344 forbids the line.
void CheckOpaqueListAlpha(const sa::IdeModel* Ide, const UStaticMesh& Mesh)
{
    if (!Ide || (Ide->flags & (sa::kIdeDrawLast | sa::kIdeAdditive | sa::kIdeNoZBufferWrite)) != 0)
    {
        return;
    }
    for (int32 Slot = 0; Slot < Mesh.GetStaticMaterials().Num(); ++Slot)
    {
        const UMaterialInterface* Source = Mesh.GetMaterial(Slot);
        const UMaterial* Base = Source ? Source->GetMaterial() : nullptr;
        if (Base && Base->GetName() == TEXT("M_GtaWorld_Alpha"))
        {
            static TSaPerRun<bool> bLogged;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogSaStreaming, Warning, TEXT("Opaque-list alpha: model %hs (flags 0x%x) draws its alpha material "
                    "%s translucent without depth; the executable tests it at 140/255 with depth (bug 183, "
                    "tools/ue_world_blend_modes.py has not run on this Content/)."),
                    Ide->name.c_str(), Ide->flags, *Source->GetName());
            }
            return;
        }
    }
}
}

bool FSaWorldStreamer::CreateModel(std::int32_t Model)
{
    CSV_CUSTOM_STAT(SaUnreal, ModelsCreated, 1, ECsvCustomStatOp::Accumulate);
    // ConvertBufferToObject: the mesh the read loaded. A model without an imported mesh still
    // loads (it draws nothing), as the exe would not request a model missing from its IMG.
    TSharedPtr<FStreamableHandle> Handle;
    Pending.RemoveAndCopyValue(Model, Handle);
    if (const FSoftObjectPath* Path = MeshPaths.Find(Model))
    {
        if (UStaticMesh* Mesh = Cast<UStaticMesh>(Path->ResolveObject()))
        {
            Meshes.Add(Model, Mesh);
            CheckOpaqueListAlpha(Core.Model(Model), *Mesh);
        }
    }
    return true;
}

void FSaWorldStreamer::DeleteModel(std::int32_t Model)
{
    CSV_SCOPED_TIMING_STAT(SaUnreal, DeleteModel);
    CSV_CUSTOM_STAT(SaUnreal, ModelsDeleted, 1, ECsvCustomStatOp::Accumulate);
    ++TraceModelsDeleted;
    Meshes.Remove(Model);
    // CStreaming::RemoveModel deletes the entities' RW objects first; an entity still waiting for
    // its component would otherwise get one of a mesh that is gone.
    const auto& Entities = Core.Renderer().Entities();
    DeferredCreates.RemoveAll([&Entities, Model](int32 Entity) { return Entities[static_cast<std::size_t>(Entity)].model == Model; });
    if (FModelComponent* Entry = Components.Find(Model))
    {
        for (FInstanceSet& Set : Entry->Sets)
        {
            for (const int32 Entity : Set.Entities)
            {
                Instances.Remove(Entity);
            }
            if (Set.Component)
            {
                Set.Component->DestroyComponent();
            }
        }
        Components.Remove(Model);
    }
    // The keyed components of the model's placements (SetLayerAlpha).
    TArray<int32> Keyed;
    for (const auto& Pair : Components)
    {
        if (Pair.Key < 0 && KeyModel(Pair.Key) == Model)
        {
            Keyed.Add(Pair.Key);
        }
    }
    for (const int32 Key : Keyed)
    {
        for (FInstanceSet& Set : Components[Key].Sets)
        {
            for (const int32 Entity : Set.Entities)
            {
                Instances.Remove(Entity);
            }
            if (Set.Component)
            {
                Set.Component->DestroyComponent();
            }
        }
        Components.Remove(Key);
    }
}

void FSaWorldStreamer::AddReferencedObjects(FReferenceCollector& Collector)
{
    Collector.AddReferencedObjects(Meshes);
    for (TPair<int32, FModelComponent>& Entry : Components)
    {
        for (FInstanceSet& Set : Entry.Value.Sets)
        {
            Collector.AddReferencedObject(Set.Component);
        }
    }
    for (TPair<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>>& Entry : FadeMaterials)
    {
        Collector.AddReferencedObject(Entry.Key);
        Collector.AddReferencedObject(Entry.Value);
    }
    Collector.AddReferencedObject(BlendedParent);
    for (TPair<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>>& Entry : InteriorMaterials)
    {
        Collector.AddReferencedObject(Entry.Key);
        Collector.AddReferencedObject(Entry.Value);
    }
    Collector.AddReferencedObject(DitherParent);
    Proxies.AddReferencedObjects(Collector);
}

// --- Entities ---

int32 FSaWorldStreamer::KeyModel(int32 Key) const
{
    return Key >= 0 ? Key : Core.Renderer().Entities()[static_cast<std::size_t>(-2 - Key)].model;
}

UInstancedStaticMeshComponent* FSaWorldStreamer::ComponentFor(int32 Model, int32 SetIndex, bool bUnderwater)
{
    FInstanceSet& Set = Components.FindOrAdd(Model).Sets[SetIndex];
    if (!Set.Component)
    {
        const TObjectPtr<UStaticMesh>* Mesh = Meshes.Find(KeyModel(Model));
        if (!Mesh || !Root.IsValid())
        {
            return nullptr;
        }
        CSV_SCOPED_TIMING_STAT(SaUnreal, CreateComponent);
        CSV_CUSTOM_STAT(SaUnreal, ComponentsCreated, 1, ECsvCustomStatOp::Accumulate);
        const double CreateStart = FPlatformTime::Seconds();
        ON_SCOPE_EXIT
        {
            FrameCreateMs += (FPlatformTime::Seconds() - CreateStart) * 1000.0;
            ++FrameCreates;
            SaProfileSystems::NoteComponentsCreated(1);
        };
        UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(Root.Get());
        Component->SetMobility(EComponentMobility::Movable);
        SaRenderOnly(*Component);
        Component->SetStaticMesh(*Mesh);
        Component->SetNumCustomDataFloats(1);
        // Removal moves the last instance into the hole (RemoveInstance below). The ordered removal
        // of UE 5.8 shifts FInstanceAttributeTracker's packed masks (six 5-bit masks per 32-bit
        // word) and carries the two padding bits into a neighbour's mask as flags its counters
        // never saw; the next proxy creation then fails the check in TDeltaSetup::FWriter::Gather
        // (InstanceUpdateChangeSet.h:106). Instances moving between sets for the fade per entity
        // (docs/plan-streaming.ru.md stage 1) made that a crash within minutes.
        Component->SetRemoveSwap();
        if (SetIndex == SetFading)
        {
            for (int32 Slot = 0; Slot < (*Mesh)->GetStaticMaterials().Num(); ++Slot)
            {
                UMaterialInterface* Source = (*Mesh)->GetMaterial(Slot);
                UMaterialInterface* Blended = FadeMaterial(Source);
                if (Blended != Source)
                {
                    Component->SetMaterial(Slot, Blended);
                }
            }
        }
        // Game::RenderScene (0x53DF40) draws CRenderer::RenderFadingInUnderwaterEntities, then
        // CWaterLevel::RenderWater, then RenderFadingInEntities: the blended models under the
        // water sort before it (SaBootstrapWater.cpp: seabed -3, surface -2, fog -1), the others
        // after it with the rest of the translucency (priority 0, by distance). By distance alone
        // a big seabed tile could sort after the water and show through it (bug 102).
        Component->TranslucencySortPriority = bUnderwater ? -4 : 0;
        if (Model < 0)
        {
            ApplyLayerAlpha(*Component, Model);
        }
        // The Modern sun (SaSunLight.h): the drawn set takes the lit copies of its materials while
        // the option is on; the fading set keeps its blended unlit ones.
        if (SetIndex != SetFading)
        {
            if (bInteriorBlend)
            {
                ApplyInteriorBlend(*Component, true);
            }
            // Bug 350: models the executable casts no shadow onto (IDE flag 0x80) stay unlit.
            const sa::IdeModel* Ide = Core.Model(KeyModel(Model));
            if (SaSunLight::WorldModelTakesSun(Ide ? Ide->flags : 0u))
            {
                SaSunLight::Track(*Component);
            }
        }
        Component->SetupAttachment(Root->GetRootComponent());
        Component->RegisterComponent();
        Set.Component = Component;
        // Bug 280 (docs/adr/0130-component-queue-drain.ru.md): the model's blended component for
        // the fade comes with its drawn one, inside the same budget. Made when the first instance
        // starts to fade (Draw's Moves, not budgeted), it was hundreds of creations in one frame
        // after a teleport (254 in 21 ms). An empty instanced component has no scene proxy.
        // -SaNoFadingPrecreate makes it on the first fade, as before.
        // While the fade dithers (ADR 0162) a model whose materials dither it needs no blended
        // component; if the anti-aliasing turns non-temporal later, it is made on its first fade.
        if (SetIndex == SetDrawn && Model >= 0 && !SaRunParam(TEXT("SaNoFadingPrecreate")) &&
            !(bFadeDither && ModelDithersFade(Model)))
        {
            ComponentFor(Model, SetFading, bUnderwater);
        }
    }
    return Components[Model].Sets[SetIndex].Component;
}

bool FSaWorldStreamer::ModelDithersFade(int32 Key)
{
    // M_GtaWorld's mask dithers the fade (ue_world_import.py, FAR_CLIP_DITHER_SHADER);
    // M_GtaWorld_Alpha and M_GtaWorld_Additive blend it. The alpha-tested parents
    // (ue_world_blend_modes.py) multiply the fade into the alpha they test against 100/255 or
    // 140/255: a fading fence or tree would lose its coverage and vanish below that fade instead
    // of dithering, so such a model fades blended, unless tools/ue_world_alphatest_dither.py made
    // its parent dither the clip and test the alpha without the fade (BaseDithersClip). Asked only
    // while the fade dithers (FadesDither).
    const int32 Model = KeyModel(Key);
    if (const bool* Known = DitherModels.Find(Model))
    {
        return *Known;
    }
    const TObjectPtr<UStaticMesh>* Mesh = Meshes.Find(Model);
    if (!Mesh || !*Mesh)
    {
        return true; // nothing drawn yet; asked again once the mesh is there
    }
    bool bDithers = true;
    bool bAlphaTested = false;
    for (int32 Slot = 0; Slot < (*Mesh)->GetStaticMaterials().Num(); ++Slot)
    {
        const UMaterialInterface* Source = (*Mesh)->GetMaterial(Slot);
        const UMaterial* Base = Source ? Source->GetMaterial() : nullptr;
        const FString BaseName = Base ? Base->GetName() : FString();
        // M_GtaWorld_Wire (tools/ue_world_wire_aa.py, ADR 0203) is a copy of M_GtaWorld_Alpha with
        // its fade parameters.
        if (BaseName == TEXT("M_GtaWorld") || BaseName == TEXT("M_GtaWorld_Alpha") || BaseName == TEXT("M_GtaWorld_Additive") ||
            BaseName == TEXT("M_GtaWorld_Wire"))
        {
            continue;
        }
        if (Base && (BaseName == TEXT("M_GtaWorld_AlphaTest") || BaseName == TEXT("M_GtaWorld_AlphaTestOpaque")) &&
            BaseDithersClip(*Base))
        {
            bAlphaTested = true;
            continue;
        }
        bDithers = false;
        static TSaPerRun<bool> bLoggedBlended;
        const sa::IdeModel* Ide = Core.Model(Model);
        UE_CLOG(!bLoggedBlended, LogSaStreaming, Log, TEXT("World fade: model %hs fades blended "
            "(alpha-tested material, base %s)."), Ide ? Ide->name.c_str() : "?", *BaseName);
        bLoggedBlended = true;
        break;
    }
    if (bDithers)
    {
        static TSaPerRun<bool> bLoggedDithered;
        static TSaPerRun<bool> bLoggedClip;
        TSaPerRun<bool>& bLogged = bAlphaTested ? bLoggedClip : bLoggedDithered;
        const sa::IdeModel* Ide = Core.Model(Model);
        UE_CLOG(!bLogged, LogSaStreaming, Log, TEXT("World fade: model %hs dithers its fade (%s)."),
            Ide ? Ide->name.c_str() : "?", bAlphaTested ? TEXT("alpha-tested, dithered clip") : TEXT("its own materials"));
        bLogged = true;
    }
    DitherModels.Add(Model, bDithers);
    return bDithers;
}

bool FSaWorldStreamer::FadesDither()
{
    // per-process: a console variable lives as long as the process.
    static IConsoleVariable* const Method = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"));
    const int32 EngineMethod = Method ? Method->GetInt() : 0;
    const bool bDitherSwitch = SaRunParam(TEXT("SaFadeDither"));
    const bool bAlphaSwitch = SaRunParam(TEXT("SaFadeAlpha"));
    const sa::gfx::WorldFade Choice = sa::gfx::ChooseWorldFade(bDitherSwitch, bAlphaSwitch, EngineMethod);
    const bool bDither = Choice == sa::gfx::WorldFade::Dither;
    if (LoggedFadeDither != static_cast<int32>(bDither))
    {
        UE_LOG(LogSaStreaming, Log, TEXT("World fade: %hs (%s, r.AntiAliasingMethod %d)."), sa::gfx::WorldFadeName(Choice),
            bDitherSwitch ? TEXT("-SaFadeDither")
            : bAlphaSwitch ? TEXT("-SaFadeAlpha, the executable's")
            : bDither ? TEXT("temporal anti-aliasing, deviation; -SaFadeAlpha blends")
            : TEXT("no temporal anti-aliasing, the executable's"), EngineMethod);
        LoggedFadeDither = static_cast<int32>(bDither);
    }
    return bDither;
}

bool FSaWorldStreamer::BaseDithersClip(const UMaterial& Base)
{
    const FString Name = Base.GetName();
    if (const bool* Known = DitherClipBases.Find(Name))
    {
        return *Known;
    }
    float Value = 0.f;
    const bool bDithers = Base.GetScalarParameterValue(FName(TEXT("SaFadeDithers")), Value) && Value > 0.5f;
    UE_LOG(LogSaStreaming, Log, TEXT("World fade: %s %s."), *Name, bDithers
        ? TEXT("dithers its clip (tools/ue_world_alphatest_dither.py)")
        : TEXT("tests the faded alpha, its models fade blended (tools/ue_world_alphatest_dither.py dithers the clip)"));
    DitherClipBases.Add(Name, bDithers);
    return bDithers;
}

UMaterialInterface* FSaWorldStreamer::FadeMaterial(UMaterialInterface* Source)
{
    // CVisibilityPlugins::RenderEntity (0x732B40) draws a fading entity alpha-blended with alpha
    // reference 0, its materials' alpha scaled by the entity alpha (CalculateFadingAtomicAlpha,
    // RenderFadingAtomic / RenderFadingClump). The opaque world material (M_GtaWorld) and the
    // alpha-tested ones (M_GtaWorld_AlphaTest, M_GtaWorld_AlphaTestOpaque) cannot blend; their instances draw with
    // M_GtaWorld_Alpha, built by the same tools/ue_world_import.py with the same parameters, whose
    // opacity is texture alpha times material alpha times prelight alpha times the fade.
    // M_GtaWorld_Alpha, M_GtaWorld_Additive and M_GtaWorld_Wire (a copy of M_GtaWorld_Alpha, ADR
    // 0203) already blend the fade and keep their material.
    if (!Source)
    {
        return Source;
    }
    if (const TObjectPtr<UMaterialInterface>* Known = FadeMaterials.Find(Source))
    {
        return *Known;
    }
    UMaterialInterface* Result = Source;
    const UMaterial* Base = Source->GetMaterial();
    const FString BaseName = Base ? Base->GetName() : FString();
    UMaterialInstance* Instance = Cast<UMaterialInstance>(Source);
    if (Instance && (BaseName == TEXT("M_GtaWorld") || BaseName == TEXT("M_GtaWorld_AlphaTest") ||
        BaseName == TEXT("M_GtaWorld_AlphaTestOpaque")))
    {
        if (!BlendedParent)
        {
            BlendedParent = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha"));
        }
        if (BlendedParent)
        {
            UMaterialInstanceDynamic* Blended = UMaterialInstanceDynamic::Create(BlendedParent, Root.Get());
            Blended->CopyParameterOverrides(Instance);
            Result = Blended;
        }
        else
        {
            static TSaPerRun<bool> bLogged;
            UE_CLOG(!bLogged, LogSaStreaming, Warning,
                TEXT("M_GtaWorld_Alpha is missing: fading world models keep the dithered fade of their material."));
            bLogged = true;
        }
    }
    else if (BaseName != TEXT("M_GtaWorld_Alpha") && BaseName != TEXT("M_GtaWorld_Additive") &&
             BaseName != TEXT("M_GtaWorld_Wire"))
    {
        static TSaPerRun<bool> bLogged;
        UE_CLOG(!bLogged, LogSaStreaming, Warning,
            TEXT("World material %s (base %s) has no blended fade; it fades as its material does."),
            *Source->GetPathName(), *BaseName);
        bLogged = true;
    }
    FadeMaterials.Add(Source, Result);
    return Result;
}

int32 FSaWorldStreamer::ApplyInteriorBlend(UInstancedStaticMeshComponent& Component, bool bInterior)
{
    const UStaticMesh* Mesh = Component.GetStaticMesh();
    if (!Mesh)
    {
        return 0;
    }
    int32 Skipped = 0;
    for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
    {
        UMaterialInterface* Source = Mesh->GetMaterial(Slot);
        const UMaterial* Base = Source ? Source->GetMaterial() : nullptr;
        if (!Base || Base->GetName() != TEXT("M_GtaWorld_AlphaTest"))
        {
            continue;
        }
        UMaterialInterface* Blended = InteriorMaterial(Source);
        if (Blended == Source)
        {
            continue;
        }
        UMaterialInterface* Current = Component.GetMaterial(Slot);
        UMaterialInterface* Wanted = bInterior ? Blended : Source;
        if (Current == Wanted)
        {
            continue;
        }
        if (Current != Source && Current != Blended)
        {
            ++Skipped;
            continue;
        }
        Component.SetMaterial(Slot, Wanted);
    }
    return Skipped;
}

UMaterialInterface* FSaWorldStreamer::InteriorMaterial(UMaterialInterface* Source)
{
    if (const TObjectPtr<UMaterialInterface>* Known = InteriorMaterials.Find(Source))
    {
        return *Known;
    }
    if (!bDitherParentTried)
    {
        bDitherParentTried = true;
        DitherParent = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SaMaterials/World/M_GtaWorld_AlphaDither.M_GtaWorld_AlphaDither"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        UE_CLOG(!DitherParent, LogSaStreaming, Warning, TEXT("Draw-last alpha: M_GtaWorld_AlphaDither is missing "
            "(tools/ue_world_interior_alpha.py); interiors keep the alpha test at 100/255 (bug 324)."));
    }
    UMaterialInterface* Result = Source;
    if (UMaterialInstance* Instance = Cast<UMaterialInstance>(Source); Instance && DitherParent)
    {
        UMaterialInstanceDynamic* Dithered = UMaterialInstanceDynamic::Create(DitherParent, Root.Get());
        Dithered->CopyParameterOverrides(Instance);
        Result = Dithered;
    }
    InteriorMaterials.Add(Source, Result);
    return Result;
}

void FSaWorldStreamer::AddInstance(int32 Entity, int32 ModelOrKey, int32 SetIndex, float Fade)
{
    const int32 Model = KeyFor(Entity, KeyModel(ModelOrKey));
    const bool bUnderwater = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)].underwater;
    UInstancedStaticMeshComponent* Component = ComponentFor(Model, SetIndex, bUnderwater);
    if (!Component)
    {
        return;
    }
    if ((Component->TranslucencySortPriority < 0) != bUnderwater)
    {
        // One component draws every instance of a model in a set: a model placed both under and
        // above the water takes the order of its first instance.
        static TSaPerRun<bool> bLogged;
        UE_CLOG(!bLogged, LogSaStreaming, Warning, TEXT("Model %d has instances under and above the water; "
            "its blended instances sort as its first one."), Model);
        bLogged = true;
    }
    const int32 Index = Component->AddInstance(DrawnTransform(EntityTransform(Core.EntityMatrix(Entity)), Fade), true);
    Component->SetCustomDataValue(Index, 0, Fade, false);
    FInstanceSet& Set = Components[Model].Sets[SetIndex];
    Set.Entities.SetNum(Index + 1);
    Set.Entities[Index] = Entity;
    Set.Dirty = true;
    Instances.Add(Entity, {Model, SetIndex, Index});
}

int32 FSaWorldStreamer::ComponentCount() const
{
    int32 Count = 0;
    for (const auto& [Model, ModelSets] : Components)
    {
        for (const FInstanceSet& Entry : ModelSets.Sets)
        {
            Count += Entry.Component ? 1 : 0;
        }
    }
    return Count;
}

void FSaWorldStreamer::RemoveInstance(const FInstanceRef& Instance)
{
    FModelComponent* Entry = Components.Find(Instance.Model);
    if (!Entry || !Entry->Sets[Instance.Set].Component)
    {
        return;
    }
    // The components remove with a swap (SetRemoveSwap): the last instance takes the hole.
    FInstanceSet& Set = Entry->Sets[Instance.Set];
    Set.Component->RemoveInstance(Instance.Index);
    Set.Entities.RemoveAtSwap(Instance.Index, EAllowShrinking::No);
    Set.Dirty = true;
    if (Instance.Index < Set.Entities.Num())
    {
        Instances[Set.Entities[Instance.Index]].Index = Instance.Index;
    }
    if (Instance.Model < 0 && Set.Entities.IsEmpty())
    {
        // A keyed component holds one entity: it goes with its instance.
        Set.Component->DestroyComponent();
        Set.Component = nullptr;
        if (!Entry->Sets[SetDrawn].Component && !Entry->Sets[SetFading].Component)
        {
            Components.Remove(Instance.Model);
        }
    }
}

void FSaWorldStreamer::ApplyLayerAlpha(UInstancedStaticMeshComponent& Component, int32 Key)
{
    const float* Alpha = EntityLayerAlpha.Find(-2 - Key);
    if (!Alpha)
    {
        return;
    }
    if (Component.GetNumMaterials() < 2)
    {
        static TSaPerRun<bool> bLogged;
        UE_CLOG(!bLogged, LogSaStreaming, Warning, TEXT("Layer alpha: model %d has no second material."), KeyModel(Key));
        bLogged = true;
        return;
    }
    UMaterialInstanceDynamic* Layer = Cast<UMaterialInstanceDynamic>(Component.GetMaterial(1));
    if (!Layer || Layer->GetOuter() != &Component)
    {
        UMaterialInterface* Source = Component.GetMaterial(1);
        const UMaterial* Base = Source ? Source->GetMaterial() : nullptr;
        if (!Base || (Base->GetName() != TEXT("M_GtaWorld_Alpha") && Base->GetName() != TEXT("M_GtaWorld_Additive")))
        {
            static TSaPerRun<bool> bLogged;
            UE_CLOG(!bLogged, LogSaStreaming, Warning, TEXT("Layer alpha: model %d's second material (base %s) does not "
                "blend; its alpha only clips."), KeyModel(Key), Base ? *Base->GetName() : TEXT("none"));
            bLogged = true;
        }
        Layer = UMaterialInstanceDynamic::Create(Source, &Component);
        Component.SetMaterial(1, Layer);
    }
    // The world material's opacity is texture alpha x BaseColorFactor alpha x prelight alpha x fade.
    FLinearColor Colour(1.f, 1.f, 1.f, 1.f);
    if (Layer->Parent)
    {
        Layer->Parent->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColorFactor")), Colour);
    }
    Colour.A *= *Alpha;
    Layer->SetVectorParameterValue(TEXT("BaseColorFactor"), Colour);
}

void FSaWorldStreamer::SetEntityLayer(int32 Entity, float Alpha)
{
    const float* Known = EntityLayerAlpha.Find(Entity);
    if (Known && *Known == Alpha)
    {
        return;
    }
    EntityLayerAlpha.Add(Entity, Alpha);
    const FInstanceRef* Instance = Instances.Find(Entity);
    if (!Instance)
    {
        return; // AddInstance keys it when its RW object is made
    }
    if (Instance->Model < 0)
    {
        if (FModelComponent* Entry = Components.Find(Instance->Model); Entry && Entry->Sets[Instance->Set].Component)
        {
            ApplyLayerAlpha(*Entry->Sets[Instance->Set].Component, Instance->Model);
        }
        return;
    }
    // From the model's shared component to one of its own.
    const FInstanceRef Shared = *Instance;
    RemoveInstance(Shared);
    Instances.Remove(Entity);
    AddInstance(Entity, Shared.Model, Shared.Set, EntityFade.IsValidIndex(Entity) ? EntityFade[Entity] : 0.f);
}

void FSaWorldStreamer::SetLayerAlpha(int32 Model, const sa::Vector3& Position, float Alpha)
{
    for (FLayerSpot& Spot : LayerSpots)
    {
        if (Spot.Model == Model && FMath::Abs(Spot.Position.x - Position.x) < 0.01f &&
            FMath::Abs(Spot.Position.y - Position.y) < 0.01f && FMath::Abs(Spot.Position.z - Position.z) < 0.01f)
        {
            Spot.Alpha = Alpha;
            if (Spot.Entity >= 0)
            {
                SetEntityLayer(Spot.Entity, Alpha);
            }
            return;
        }
    }
    LayerSpots.Add({Model, Position, Alpha, -1, false});
    LayerModels.Add(Model);
}

void FSaWorldStreamer::ResolveLayerSpots()
{
    bool bAny = false;
    for (const FLayerSpot& Spot : LayerSpots)
    {
        bAny |= !Spot.bScanned;
    }
    if (!bAny)
    {
        return;
    }
    // Spots set after their placements were added; later placements match in EntityAdded.
    const auto& Entities = Core.Renderer().Entities();
    for (int32 Entity = 0; Entity < static_cast<int32>(Entities.size()); ++Entity)
    {
        if (!Entities[static_cast<std::size_t>(Entity)].removed && !LayerSpotOfEntity.Contains(Entity))
        {
            MatchLayerSpot(Entity);
        }
    }
    int32 Placed = 0;
    for (FLayerSpot& Spot : LayerSpots)
    {
        Spot.bScanned = true;
        Placed += Spot.Entity >= 0 ? 1 : 0;
    }
    UE_LOG(LogSaStreaming, Display, TEXT("Layer alpha: %d spots, %d of them placed now (the rest as their IPLs stream)."),
        LayerSpots.Num(), Placed);
}

void FSaWorldStreamer::MatchLayerSpot(int32 Entity)
{
    const sa::RenderEntity& E = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)];
    if (!LayerModels.Contains(E.model))
    {
        return;
    }
    // The tag manager's position is the IPL's, as the streamer's entity has it.
    for (int32 Index = 0; Index < LayerSpots.Num(); ++Index)
    {
        FLayerSpot& Spot = LayerSpots[Index];
        if (Spot.Entity < 0 && Spot.Model == E.model && FMath::Abs(E.position.x - Spot.Position.x) < 0.01f &&
            FMath::Abs(E.position.y - Spot.Position.y) < 0.01f && FMath::Abs(E.position.z - Spot.Position.z) < 0.01f)
        {
            Spot.Entity = Entity;
            LayerSpotOfEntity.Add(Entity, Index);
            SetEntityLayer(Entity, Spot.Alpha);
            return;
        }
    }
}

void FSaWorldStreamer::AddCreatedInstance(int32 Entity)
{
    if (Instances.Contains(Entity))
    {
        return;
    }
    const int32 Model = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)].model;
    AddInstance(Entity, Model, SetDrawn, 0.f);
    if (!Instances.Contains(Entity))
    {
        return;
    }
    if (EntityFade.Num() <= Entity)
    {
        EntityFade.SetNumZeroed(Entity + 1);
    }
    EntityFade[Entity] = 0.f;
}

bool FSaWorldStreamer::ComponentBudgetSpent() const
{
    return ComponentBudgetMs > 0.0 && FrameCreates > 0 && FrameCreateMs >= ComponentBudgetMs;
}

void FSaWorldStreamer::CreateDeferred(bool bAll)
{
    // Bug 280: at least the queue's share of this frame within ComponentDrainMs, over the budget.
    const int32 Share = ComponentDrainMs > 0.0 && !DeferredCreates.IsEmpty()
        ? FMath::CeilToInt32(DeferredCreates.Num() * FMath::Min(FApp::GetDeltaTime() * 1000.0 / ComponentDrainMs, 1.0))
        : 0;
    int32 Done = 0;
    for (; Done < DeferredCreates.Num(); ++Done)
    {
        const int32 Entity = DeferredCreates[Done];
        const int32 Model = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)].model;
        const FModelComponent* Entry = Components.Find(Model);
        const bool bNeedsComponent = !Entry || !Entry->Sets[SetDrawn].Component;
        // Bug 280: the queue is bounded; beyond ComponentQueueMax entities the budget is ignored,
        // so an entity never waits for more than about that many creations.
        const bool bOverfull = ComponentQueueMax > 0 && DeferredCreates.Num() - Done > ComponentQueueMax;
        if (!bAll && !bOverfull && Done >= Share && bNeedsComponent && ComponentBudgetSpent())
        {
            break;
        }
        OverBudgetCreates += bOverfull && Done >= Share && bNeedsComponent && ComponentBudgetSpent() ? 1 : 0;
        AddCreatedInstance(Entity);
    }
    DeferredCreates.RemoveAt(0, Done, EAllowShrinking::No);
}

void FSaWorldStreamer::RwObjectChanged(std::int32_t Entity, bool Created)
{
    CSV_SCOPED_TIMING_STAT(SaUnreal, RwObjectChanged);
    CSV_CUSTOM_STAT(SaUnreal, InstancesChanged, 1, ECsvCustomStatOp::Accumulate);
    const int32 Model = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)].model;
    if (Created)
    {
        // A model without a component yet would create one: over the frame's budget the entity
        // waits for a later frame (bugs 20, 168). Inside LoadScene everything is created at once.
        const FModelComponent* Entry = Components.Find(Model);
        const bool bNeedsComponent = Meshes.Contains(Model) && (!Entry || !Entry->Sets[SetDrawn].Component);
        if (bNeedsComponent && !bBlockingAllowed && !bInstantScene && ComponentBudgetSpent())
        {
            DeferredCreates.Add(Entity);
            ++DeferredTotal;
            DeferredPeak = FMath::Max(DeferredPeak, DeferredCreates.Num());
            return;
        }
        AddCreatedInstance(Entity);
        return;
    }
    if (DeferredCreates.Remove(Entity) > 0)
    {
        return;
    }
    FInstanceRef Instance;
    if (!Instances.RemoveAndCopyValue(Entity, Instance))
    {
        return;
    }
    // Diagnostics: an instance deleted while its bounding sphere is in the last drawn picture.
    if (bHasLastCamera)
    {
        const sa::RenderModel& RenderModel = Core.Renderer().Models()[static_cast<std::size_t>(Model)];
        const sa::Matrix& M = Core.EntityMatrix(Entity);
        const sa::Vector3& C = RenderModel.boundCentre;
        const sa::Vector3 Centre{M.position.x + M.right.x * C.x + M.forward.x * C.y + M.up.x * C.z,
            M.position.y + M.right.y * C.x + M.forward.y * C.y + M.up.y * C.z,
            M.position.z + M.right.z * C.x + M.forward.z * C.y + M.up.z * C.z};
        if (LastCamera.IsSphereVisible(Centre, RenderModel.boundRadius))
        {
            ++DeletedOnScreen;
            if (DeletedOnScreenExamples.Len() < 400)
            {
                const sa::IdeModel* Ide = Core.Model(Model);
                DeletedOnScreenExamples += FString::Printf(TEXT(" %hs"), Ide ? Ide->name.c_str() : "?");
            }
        }
    }
    RemoveInstance(Instance);
}

void FSaWorldStreamer::EntityAdded(std::int32_t Entity)
{
    Proxies.Forget(Entity);
    MatchLayerSpot(Entity);
    // CWorld::Add: a non-big building with collision joins the ped physics world; a dummy (an
    // object.dat model, CFileLoader::LoadObjectInstance) goes to the dummy lists whether or not
    // it collides, since the CObject made from it may.
    // A building without collision volumes (LoadObjectInstance cleared m_bUsesCollision) is in
    // the sector lists too; here only the ones with a COL3 shadow mesh join, which
    // CStencilShadows' sector walk finds (hubst4alpha's wires): they collide with nothing.
    const bool bDummy = Core.EntityIsDummy(Entity);
    if (!Collision || Core.Renderer().Entities()[static_cast<std::size_t>(Entity)].bigBuilding)
    {
        return;
    }
    const int32 ModelId = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)].model;
    // Bug 280: the name lookup (a UTF-8 conversion, upper-casing and a string hash per entity)
    // once per model; ColModelByName does not change after Initialise.
    int32* CachedCol = ColModelOfModel.Find(ModelId);
    if (!CachedCol)
    {
        const sa::IdeModel* Model = Core.Model(ModelId);
        const int32* Found = Model ? ColModelByName.Find(FString(UTF8_TO_TCHAR(Model->name.c_str())).ToUpper()) : nullptr;
        CachedCol = &ColModelOfModel.Add(ModelId, Found ? *Found : -1);
    }
    const int32* Col = *CachedCol >= 0 ? CachedCol : nullptr;
    if (!Col || (!bDummy && !Core.EntityUsesCollision(Entity) && ColModels[*Col].shadowTriangles.empty()))
    {
        return;
    }
    const sa::PedObjectInfo* Info = bDummy ? ObjectInfos.Find(ModelId) : nullptr;
    // CObject::Init (0x59F930): doors (special 6, 7) drop their collision spheres.
    const bool bDoor = Info && (Info->specialColResponseCase == 6 || Info->specialColResponseCase == 7);
    const int32 Key = bDoor ? -1 - *Col : *Col;
    int32* WorldModel = CollisionModelIndex.Find(Key);
    if (!WorldModel)
    {
        sa::ColModel Copy = ColModels[*Col];
        if (bDoor)
        {
            Copy.spheres.clear();
        }
        WorldModel = &CollisionModelIndex.Add(Key, Collision->AddModel(std::move(Copy)));
    }
    const sa::ColModel& C = ColModels[*Col];
    if (bDummy)
    {
        const int32 Dummy = Collision->AddDummy({*WorldModel, Core.EntityMatrix(Entity), Core.EntityUsesCollision(Entity)},
            {false, Info ? Info->cameraAvoid : std::uint8_t{}});
        DummyCollision.Add(Entity, Dummy);
        if (OnDummy)
        {
            OnDummy(Entity, Dummy, true);
        }
        return;
    }
    EntityCollision.Add(Entity, Collision->AddBuilding({*WorldModel, Core.EntityMatrix(Entity), C.hasCollisionVolumes && Core.EntityUsesCollision(Entity)}));
}

int32 FSaWorldStreamer::EntityOfCollision(int32 CollisionEntity) const
{
    for (const TPair<int32, int32>& Pair : EntityCollision)
    {
        if (Pair.Value == CollisionEntity)
        {
            return Pair.Key;
        }
    }
    for (const TPair<int32, int32>& Pair : DummyCollision)
    {
        if (Pair.Value == CollisionEntity)
        {
            return Pair.Key;
        }
    }
    return -1;
}

void FSaWorldStreamer::EntityRemoved(std::int32_t Entity)
{
    Proxies.Forget(Entity);
    int32 Spot = -1;
    if (LayerSpotOfEntity.RemoveAndCopyValue(Entity, Spot))
    {
        LayerSpots[Spot].Entity = -1;
    }
    EntityLayerAlpha.Remove(Entity);
    int32 Building = -1;
    if (Collision && EntityCollision.RemoveAndCopyValue(Entity, Building))
    {
        Collision->RemoveBuilding(Building);
    }
    int32 Dummy = -1;
    if (Collision && DummyCollision.RemoveAndCopyValue(Entity, Dummy))
    {
        if (OnDummy)
        {
            OnDummy(Entity, Dummy, false);
        }
        else
        {
            Collision->RemoveEntity(Dummy);
        }
    }
}

FTransform FSaWorldStreamer::ToUnreal(const sa::Matrix& M)
{
    return EntityTransform(M);
}

void FSaWorldStreamer::SetEntityMatrix(int32 Entity, const sa::Matrix& M)
{
    Core.SetEntityMatrix(Entity, M);
}

void FSaWorldStreamer::SetEntityVisible(int32 Entity, bool bVisible)
{
    Core.SetEntityVisible(Entity, bVisible);
}

void FSaWorldStreamer::DrawEntity(int32 Entity, const FTransform& Transform)
{
    const FInstanceRef* Instance = Instances.Find(Entity);
    FModelComponent* Entry = Instance ? Components.Find(Instance->Model) : nullptr;
    if (Entry && Entry->Sets[Instance->Set].Component)
    {
        const float Fade = EntityFade.IsValidIndex(Entity) ? EntityFade[Entity] : 0.f;
        Entry->Sets[Instance->Set].Component->UpdateInstanceTransform(Instance->Index, DrawnTransform(Transform, Fade), true, true, true);
    }
}

// --- Frame ---

void FSaWorldStreamer::LoadScene(const sa::StreamingUpdateInputs& Inputs)
{
    const double Start = FPlatformTime::Seconds();
    bBlockingAllowed = true;
    Core.LoadScene(Inputs);
    // The scene is complete when LoadScene returns: no instance waits for the component budget.
    CreateDeferred(true);
    bBlockingAllowed = false;
    if (!bSceneTrimDone && SceneTrimCountdown < 0)
    {
        SceneTrimCountdown = SceneTrimFrames;
    }
    UE_LOG(LogSaStreaming, Display, TEXT("LoadScene at %.1f,%.1f,%.1f: %d models, %d instances, %.0f ms."),
        Inputs.camera.x, Inputs.camera.y, Inputs.camera.z, Meshes.Num(), Instances.Num(),
        (FPlatformTime::Seconds() - Start) * 1000.0);
}

// Bug 280 (docs/adr/0129-trim-after-first-scene.ru.md): the engine trims memory once after each
// garbage collection's purge (IncrementalPurgeGarbage -> FMemory::Trim). The first trim of a run
// took 94-123 ms of game thread, all of it in the trim delegates (FMemory::Trim(false); measured
// with -SaConsoleAt=<s>:sa.memtrim), a 45-100 ms frame at the first collection, a minute into the
// game; every later one took 1-2.5 ms. What it frees piles up while the first scene is made (the
// trim right after the preload took 2.2 ms, the one 3 s into the game 123 ms). So it is done here
// once, SceneTrimFrames drawn frames after the first LoadScene, with the render thread flushed
// first: on the start's frames, not in play. -SaNoSceneTrim leaves it to the first collection.
void FSaWorldStreamer::TrimAfterFirstScene()
{
    if (SceneTrimCountdown < 0 || --SceneTrimCountdown > 0)
    {
        return;
    }
    SceneTrimCountdown = -1;
    bSceneTrimDone = true;
    if (SaRunParam(TEXT("SaNoSceneTrim")))
    {
        return;
    }
    const double TrimStart = FPlatformTime::Seconds();
    FlushRenderingCommands();
    const double Flushed = FPlatformTime::Seconds();
    FMemory::Trim();
    UE_LOG(LogSaStreaming, Display, TEXT("Streaming: memory trimmed after the first scene in %.1f ms (render flush %.1f ms; -SaNoSceneTrim: at the first collection)."),
        (FPlatformTime::Seconds() - Flushed) * 1000.0, (Flushed - TrimStart) * 1000.0);
}

void FSaWorldStreamer::SetInstantScene(bool bOn)
{
    if (bOn == bInstantScene)
    {
        return;
    }
    bInstantScene = bOn;
    Core.SetInstantScene(bOn);
    Proxies.SetInstant(bOn);
    UE_LOG(LogSaStreaming, Display, TEXT("Streaming: cutscene scene %s (bug 235, deviation; -SaCutsceneStreamExe keeps the executable's streaming)%s."),
        bOn ? TEXT("on: lists load what they request at once, no budgets, no time fades") : TEXT("off"),
        bOn ? TEXT("") : *FString::Printf(TEXT(", %lld list loads so far"), static_cast<long long>(Core.InstantSceneLoads())));
}

void FSaWorldStreamer::Step(const sa::StreamingUpdateInputs& Inputs)
{
    // Bug 280 (docs/notes/streaming-step-cost.ru.md): the parts of the core step go to the CSV
    // profile as StreamCore<Part> (ms, summed over the frame's steps); -SaStreamStepLog=<ms> logs
    // each step longer than that with its parts and counts.
    Core.SetProfiling(true);
    Core.Update(Inputs);
    const sa::StreamingStepProfile& Profile = Core.StepProfile();
#if CSV_PROFILER && !CSV_PROFILER_MINIMAL
    static const TArray<FName> StatNames = []
    {
        TArray<FName> Names;
        for (const char* Part : sa::StreamingStepProfile::kNames)
        {
            Names.Add(FName(*FString::Printf(TEXT("StreamCore%hs"), Part)));
        }
        return Names;
    }();
    for (int32 Part = 0; Part < sa::StreamingStepProfile::Count; ++Part)
    {
        FCsvProfiler::RecordCustomStat(StatNames[Part], CSV_CATEGORY_INDEX(SaUnreal), static_cast<float>(Profile.ms[Part]),
            ECsvCustomStatOp::Accumulate);
    }
    CSV_CUSTOM_STAT(SaUnreal, StreamCoreTotal, static_cast<float>(Profile.totalMs), ECsvCustomStatOp::Accumulate);
    CSV_CUSTOM_STAT(SaUnreal, StreamCoreScanned, static_cast<int32>(Profile.sectorEntitiesVisited), ECsvCustomStatOp::Accumulate);
    CSV_CUSTOM_STAT(SaUnreal, StreamCoreEntitiesAdded, Profile.entitiesAdded, ECsvCustomStatOp::Accumulate);
    CSV_CUSTOM_STAT(SaUnreal, StreamCoreEntitiesRemoved, Profile.entitiesRemoved, ECsvCustomStatOp::Accumulate);
#endif
    static TSaPerRunOnce<double> StepLogOnce;
    const double StepLogMs = StepLogOnce.Get([]
    {
        double Value = 0.0;
        FParse::Value(SaCommandLine(), TEXT("SaStreamStepLog="), Value);
        return Value;
    });
    if (StepLogMs > 0.0 && Profile.totalMs > StepLogMs)
    {
        FString Parts;
        for (int32 Part = 0; Part < sa::StreamingStepProfile::Count; ++Part)
        {
            if (Profile.ms[Part] >= 0.05)
            {
                Parts += FString::Printf(TEXT(" %hs %.2f"), sa::StreamingStepProfile::kNames[Part], Profile.ms[Part]);
            }
        }
        UE_LOG(LogSaStreaming, Display, TEXT("Stream step %.2f ms:%s; requests %d, next file %d/%lld, scanned %lld, converted %d, ")
            TEXT("removed %d, IPLs +%d -%d, entities +%d -%d, RW objects %d."), Profile.totalMs, *Parts, Profile.requestsBeforeLoad,
            Profile.nextFileOnCdCalls, static_cast<long long>(Profile.nextFileOnCdVisited),
            static_cast<long long>(Profile.sectorEntitiesVisited), Profile.modelsConverted, Profile.modelsRemoved, Profile.iplsLoaded,
            Profile.iplsRemoved, Profile.entitiesAdded, Profile.entitiesRemoved, Profile.rwObjectsChanged);
    }
}

int32 FSaWorldStreamer::StaleBoundsCount() const
{
    int32 Stale = 0;
    for (const auto& Pair : Components)
    for (const FInstanceSet& Set : Pair.Value.Sets)
    {
        const UInstancedStaticMeshComponent* Component = Set.Component;
        if (!Component)
        {
            continue;
        }
        if (!Component->GetStaticMesh())
        {
            continue;
        }
        // The centre of each instance's geometry (the mesh bounds' origin), not its pivot.
        const FVector Centre = Component->GetStaticMesh()->GetBounds().Origin;
        const FBox Box = Component->Bounds.GetBox().ExpandBy(1.0);
        for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
        {
            FTransform Transform;
            if (Component->GetInstanceTransform(Index, Transform, true) && !Box.IsInside(Transform.TransformPosition(Centre)))
            {
                ++Stale;
                break;
            }
        }
    }
    return Stale;
}

void FSaWorldStreamer::Draw(const sa::RendererInputs& RendererInputs)
{
    // The previous frame's view, for the pop-in count below.
    const sa::CameraFrustum PreviousCamera = LastCamera;
    const bool bHadPrevious = bHasLastCamera;
    LastCamera = RendererInputs.camera;
    bHasLastCamera = true;
    CSV_SCOPED_TIMING_STAT(SaUnreal, StreamerDraw);
    // Bug 324: draw-last alpha blends without the alpha test in an interior (ApplyInteriorBlend);
    // -SaInteriorAlphaTest keeps the test there too, as before (diagnostic).
    const bool bInterior = RendererInputs.currArea != 0 && !SaRunParam(TEXT("SaInteriorAlphaTest"));
    if (bInterior != bInteriorBlend)
    {
        bInteriorBlend = bInterior;
        int32 Swapped = 0;
        int32 Skipped = 0;
        for (TPair<int32, FModelComponent>& Entry : Components)
        {
            if (UInstancedStaticMeshComponent* Component = Entry.Value.Sets[SetDrawn].Component)
            {
                Skipped += ApplyInteriorBlend(*Component, bInterior);
                ++Swapped;
            }
        }
        UE_LOG(LogSaStreaming, Log, TEXT("Draw-last alpha: %s (area %d; CVisibilityPlugins::RenderEntity, bug 324); "
            "%d drawn components checked, %d slots kept by another system (Modern sun, layer alpha)."),
            bInterior ? TEXT("dithered coverage of the alpha in the interior") : TEXT("alpha test at 100/255 outside"),
            static_cast<int32>(RendererInputs.currArea), Swapped, Skipped);
    }
    // Instances that waited for the component budget, before this frame's fades (all of them in a
    // cutscene, bug 235).
    CreateDeferred(bInstantScene);
    CSV_CUSTOM_STAT(SaUnreal, DeferredCreates, DeferredCreates.Num(), ECsvCustomStatOp::Set);
    const double ListStart = FPlatformTime::Seconds();
    // Bug 291: entities the far proxies hold keep the draw radius the proxies gave them last frame.
    // The renderer keeps the pointer until the next list (FadingAlpha after it), hence our copy.
    const TConstArrayView<float> Reaches = Proxies.Reaches();
    ListReaches.SetNumUninitialized(Reaches.Num(), EAllowShrinking::No);
    if (Reaches.Num() > 0)
    {
        FMemory::Memcpy(ListReaches.GetData(), Reaches.GetData(), Reaches.Num() * sizeof(float));
    }
    const sa::RendererInputs* ListInputs = &RendererInputs;
    sa::RendererInputs Extended;
    if (ListReaches.Num() > 0)
    {
        Extended = RendererInputs;
        Extended.entityReach = ListReaches.GetData();
        Extended.entityReachCount = static_cast<std::size_t>(ListReaches.Num());
        ListInputs = &Extended;
    }
    const auto& Lists = Core.ConstructRenderList(*ListInputs);
    CSV_CUSTOM_STAT(SaUnreal, ConstructRenderListMs, (FPlatformTime::Seconds() - ListStart) * 1000.0, ECsvCustomStatOp::Accumulate);
    const auto& Entities = Core.Renderer().Entities();
    if (EntityFade.Num() < static_cast<int32>(Entities.size()))
    {
        EntityFade.SetNumZeroed(static_cast<int32>(Entities.size()));
    }
    TArray<float>& Fade = DrawFade;
    SA_CSV_PHASES(PhaseScope);
    SA_CSV_PHASE(PhaseScope, "StreamerListFades");
    Fade.SetNumUninitialized(static_cast<int32>(Entities.size()), EAllowShrinking::No);
    FMemory::Memzero(Fade.GetData(), Fade.Num() * sizeof(float));
    for (const auto Index : Lists.visibleEntities)
    {
        Fade[Index] = 1.f;
    }
    for (const auto Index : Lists.visibleLods)
    {
        Fade[Index] = 1.f;
    }
    Fading = 0;
    for (const auto* List : {&Lists.alphaEntities, &Lists.alphaUnderwaterEntities})
    {
        for (const auto& Entry : *List)
        {
            if (Entities[Entry.entity].distanceFade)
            {
                Fade[Entry.entity] = static_cast<float>(Core.Renderer().FadingAlpha(Entry.entity, Entry.distance)) / 255.f;
                ++Fading;
            }
            else
            {
                Fade[Entry.entity] = 1.f;
            }
        }
    }
    // Bug 188 stage B: an opaque far proxy draws in place of its cell's HD instances and their LODs.
    SA_CSV_PHASE_END(PhaseScope);
    Proxies.Draw(RendererInputs.camera.Position(), RendererInputs.farClipPlane, Entities, Fade);
    SA_CSV_PHASE(PhaseScope, "StreamerLodOverlaps");
    // ADR 0164: the measurements below that only the capture burst's log and the streaming
    // routes read (every entity's LOD overlap with its sample text, the changed fades' sample
    // text, sa::LodSwapMeter) run only when one of them asks: -SaCaptureBurst= or -SaLodSwapMeter
    // (-SaSwapLog implies it). Each was a pass over all entities or string formatting per frame.
    static TSaPerRunOnce<bool> ExamplesOnce;
    const bool bExamples = ExamplesOnce.Get([]
    {
        int32 Burst = 0;
        return FParse::Value(SaCommandLine(), TEXT("SaCaptureBurst="), Burst) && Burst > 0;
    });
    LodOverlaps = 0;
    LodOverlapSample.Reset();
    for (int32 Entity = 0; bExamples && Entity < Fade.Num(); ++Entity)
    {
        const std::int32_t Lod = Entities[Entity].lod;
        if (Fade[Entity] > 0.f && Lod >= 0 && Fade[Lod] > 0.f)
        {
            ++LodOverlaps;
            if (LodOverlapSample.Len() < 600)
            {
                const sa::IdeModel* M = Core.Model(Entities[Entity].model);
                const sa::IdeModel* L = Core.Model(Entities[Lod].model);
                LodOverlapSample += FString::Printf(TEXT(" %hs:%.2f/%hs:%.2f"), M ? M->name.c_str() : "?", Fade[Entity],
                    L ? L->name.c_str() : "?", Fade[Lod]);
            }
        }
    }
    // -SaEntityLog=<part of a model name> (diagnostic): every two seconds, the entities of the
    // matching models the renderer lists or that have an instance, with their fade, whether the
    // mesh is loaded and which instance set draws them.
    static TSaPerRunOnce<FString> EntityLogFilterOnce;
    const FString EntityLogFilter = EntityLogFilterOnce.Get([] {
        FString Value;
        FParse::Value(SaCommandLine(), TEXT("SaEntityLog="), Value);
        return Value;
    });
    static TSaPerRun<double> LastEntityLog;
    if (!EntityLogFilter.IsEmpty() && FPlatformTime::Seconds() - LastEntityLog > 2.0)
    {
        LastEntityLog = FPlatformTime::Seconds();
        for (int32 Entity = 0; Entity < Fade.Num(); ++Entity)
        {
            if (!Core.EntityAlive(Entity))
            {
                continue;
            }
            const FInstanceRef* Instance = Instances.Find(Entity);
            const sa::IdeModel* M = Core.Model(Entities[Entity].model);
            const FString Name = M ? FString(UTF8_TO_TCHAR(M->name.c_str())) : FString();
            if (!Name.Contains(EntityLogFilter))
            {
                continue;
            }
            const sa::Vector3& P = Entities[Entity].position;
            const sa::RenderModel& RM = Core.Renderer().Models()[static_cast<std::size_t>(Entities[Entity].model)];
            const sa::Vector3& C = RendererInputs.camera.Position();
            const std::array<float, 4> Added = Core.EntityAddedRect(Entity);
            UE_LOG(LogSaStreaming, Display, TEXT("Entity %d %s at %.0f %.0f %.0f (%.0f m): fade %.2f, loaded %d, rw %d, lod %d, "
                "children %d, mesh %d, instance %s; scanned %d, role %d, alpha %d, on screen %d, visible %d, big %d, "
                "added %.0f %.0f %.0f %.0f"), Entity, *Name, P.x, P.y, P.z,
                FMath::Sqrt((P.x - C.x) * (P.x - C.x) + (P.y - C.y) * (P.y - C.y) + (P.z - C.z) * (P.z - C.z)),
                Fade[Entity], RM.loaded ? 1 : 0,
                Entities[Entity].hasRwObject ? 1 : 0, Entities[Entity].lod, Entities[Entity].numLodChildren,
                Meshes.Contains(Entities[Entity].model) ? 1 : 0,
                Instance ? *FString::Printf(TEXT("set %d index %d"), Instance->Set, Instance->Index) : TEXT("none"),
                Core.EntityScanned(Entity) ? 1 : 0, Core.Renderer().EntityListRole(Entity), Core.Renderer().EntityAlpha(Entity),
                Core.Renderer().IsEntityOnScreen(Entity) ? 1 : 0, Entities[Entity].visible ? 1 : 0,
                Entities[Entity].bigBuilding ? 1 : 0, Added[0], Added[1], Added[2], Added[3]);
        }
    }
    SA_CSV_PHASE(PhaseScope, "StreamerInstances");
    Drawn = 0;
    DrawnLodCount = 0;
    ChangedFades = 0;
    ChangedFadeSample.Reset();
    // ADR 0162: under a temporal anti-aliasing a fading instance keeps its world material, whose
    // mask dithers the fade by a noise that moves with the jitter (FadesDither); without one, or
    // with -SaFadeAlpha, it moves to the blended set as the executable blends it (bug 39: a fixed
    // pattern of holes). Models whose materials cannot dither it fade blended (ModelDithersFade).
    // Decided each frame: a change of the "aa" option moves each instance at its next fade step.
    bFadeDither = FadesDither();
    const bool bDitherFade = bFadeDither;
    TArray<TPair<int32, int32>>& Moves = DrawMoves; // entity -> set
    Moves.Reset();
    // An instance the renderer left out of its lists although it was drawn before, whose bounding
    // sphere is wholly outside this frame's view, keeps its last fade: nothing of it can be seen
    // (CameraFrustum's side planes lie outside the drawn picture), and Unreal culls it itself.
    // Hiding it (a zero-scale transform) and showing it again each time the camera turned past
    // it cost an instance update on the game, render and RHI threads; with the generous draw
    // distance of bug 151 that was +1.8 ms at p95 while turning. The renderer decides its fade
    // again in the first frame it is in view. -SaHideOffScreen hides it as before (diagnostic).
    const bool bHideOffScreen = SaRunParam(TEXT("SaHideOffScreen"));
    const auto InView = [&](int32 Entity, const sa::CameraFrustum& View)
    {
        const sa::RenderModel& Model = Core.Renderer().Models()[static_cast<std::size_t>(Entities[Entity].model)];
        const sa::Matrix& M = Core.EntityMatrix(Entity);
        const sa::Vector3& C = Model.boundCentre;
        const sa::Vector3 Centre{M.position.x + M.right.x * C.x + M.forward.x * C.y + M.up.x * C.z,
            M.position.y + M.right.y * C.x + M.forward.y * C.y + M.up.y * C.z,
            M.position.z + M.right.z * C.x + M.forward.z * C.y + M.up.z * C.z};
        return Model.boundRadius <= 0.f || View.IsSphereVisible(Centre, Model.boundRadius);
    };
    const auto OffScreen = [&](int32 Entity) { return !InView(Entity, RendererInputs.camera); };
    KeptOffScreen = 0;
    // -SaHideModels=a,b (diagnostic): those models are not drawn.
    static TSaPerRunOnce<TArray<FString>> HiddenNamesOnce;
    const TArray<FString>& HiddenNames = HiddenNamesOnce.Get([]
    {
        FString Text;
        TArray<FString> Names;
        if (FParse::Value(SaCommandLine(), TEXT("SaHideModels="), Text, false))
        {
            Text.ParseIntoArray(Names, TEXT(","));
        }
        return Names;
    });
    for (const auto& [Entity, Instance] : Instances)
    {
        float Value = Fade[Entity];
        if (HiddenNames.Num() > 0)
        {
            const sa::IdeModel* Ide = Core.Model(Entities[Entity].model);
            if (Ide && HiddenNames.Contains(FString(UTF8_TO_TCHAR(Ide->name.c_str()))))
            {
                Value = 0.f;
            }
        }
        if (Value > 0.f)
        {
            ++(Entities[Entity].numLodChildren > 0 ? DrawnLodCount : Drawn);
        }
        else if (EntityFade[Entity] > 0.f && !bHideOffScreen && OffScreen(Entity))
        {
            Value = EntityFade[Entity];
            ++KeptOffScreen;
        }
        if (Value > 0.f && EntityFade[Entity] <= 0.f && bHadPrevious && Entities[Entity].numLodChildren == 0)
        {
            CountPopIn(Entity, PreviousCamera, RendererInputs.camera.Position());
        }
        if (Value > 0.f && Entities[Entity].numLodChildren > 0)
        {
            const sa::Vector3& P = Entities[Entity].position;
            const sa::Vector3& C = RendererInputs.camera.Position();
            if ((P.x - C.x) * (P.x - C.x) + (P.y - C.y) * (P.y - C.y) + (P.z - C.z) * (P.z - C.z) < 120.f * 120.f)
            {
                ++NearLodSum;
            }
        }
        if (Value != EntityFade[Entity])
        {
            ++ChangedFades;
            if (bExamples && ChangedFadeSample.Len() < 600)
            {
                const sa::IdeModel* M = Core.Model(Entities[Entity].model);
                ChangedFadeSample += FString::Printf(TEXT(" %hs%s:%.2f->%.2f"), M ? M->name.c_str() : "?",
                    Entities[Entity].numLodChildren > 0 ? TEXT("(lod)") : TEXT(""), EntityFade[Entity], Value);
            }
            // A fading entity draws alpha-blended (set 1), the rest with their own materials.
            // While the fade dithers, a model whose materials dither it keeps it drawn (ModelDithersFade).
            const int32 WantedSet = Value > 0.f && Value < 1.f && !(bDitherFade && ModelDithersFade(Instance.Model))
                ? SetFading : SetDrawn;
            if (WantedSet != Instance.Set)
            {
                Moves.Add({Entity, WantedSet});
            }
            else
            {
                FInstanceSet& Set = Components[Instance.Model].Sets[Instance.Set];
                Set.Component->SetCustomDataValue(Instance.Index, 0, Value, false);
                if ((Value > 0.f) != (EntityFade[Entity] > 0.f))
                {
                    Set.Component->UpdateInstanceTransform(Instance.Index,
                        DrawnTransform(EntityTransform(Core.EntityMatrix(Entity)), Value), true, false, true);
                }
                Set.Dirty = true;
            }
        }
        EntityFade[Entity] = Value;
    }
    for (const TPair<int32, int32>& Move : Moves)
    {
        FInstanceRef Instance;
        if (Instances.RemoveAndCopyValue(Move.Key, Instance))
        {
            RemoveInstance(Instance);
            if (FModelComponent* Entry = Components.Find(Instance.Model)) // a keyed one may be gone
            {
                Entry->Sets[Instance.Set].Dirty = true;
            }
            AddInstance(Move.Key, Instance.Model, Move.Value, EntityFade[Move.Key]);
        }
    }
    // -SaHeldLog (diagnostic, bug 351): every 5 s, the held entities (bug 291) drawn in view
    // beyond their own draw radius, with their fade, set and materials.
    // -SaDrawnLog: every drawn instance in view instead (with a narrow -SaFov=, what is there).
    const bool bDrawnLog = SaRunParam(TEXT("SaDrawnLog"));
    if ((SaRunParam(TEXT("SaHeldLog")) && ListReaches.Num() > 0) || bDrawnLog)
    {
        static double NextHeldLog = 0.0;
        const double Now = FPlatformTime::Seconds();
        if (Now >= NextHeldLog)
        {
            NextHeldLog = Now + 5.0;
            const sa::Vector3& C = RendererInputs.camera.Position();
            int32 Count = 0;
            FString Sample;
            for (const auto& [Entity, Instance] : Instances)
            {
                const bool bHeld = Entity < ListReaches.Num() && ListReaches[Entity] > 0.f;
                if ((!bHeld && !bDrawnLog) || EntityFade[Entity] <= 0.f || (!bDrawnLog && OffScreen(Entity)))
                {
                    continue;
                }
                const sa::RenderModel& M = Core.Renderer().Models()[static_cast<std::size_t>(Entities[Entity].model)];
                const sa::Vector3& P = Entities[Entity].position;
                const float Distance = FMath::Sqrt((P.x - C.x) * (P.x - C.x) + (P.y - C.y) * (P.y - C.y) + (P.z - C.z) * (P.z - C.z));
                const float Own = RendererInputs.lodDistMultiplier * M.drawDistance;
                if (!bDrawnLog && Distance <= Own)
                {
                    continue;
                }
                ++Count;
                if (Count <= 3000)
                {
                    const sa::IdeModel* Ide = Core.Model(Entities[Entity].model);
                    FString Materials;
                    if (const FModelComponent* Entry = Components.Find(Instance.Model))
                    {
                        if (const UInstancedStaticMeshComponent* Component = Entry->Sets[Instance.Set].Component)
                        {
                            for (int32 Slot = 0; Slot < Component->GetNumMaterials(); ++Slot)
                            {
                                const UMaterialInterface* Material = Component->GetMaterial(Slot);
                                const UMaterial* Base = Material ? Material->GetMaterial() : nullptr;
                                Materials += FString::Printf(TEXT("%s%s"), Slot ? TEXT(",") : TEXT(""),
                                    Base ? *Base->GetName() : TEXT("-"));
                            }
                        }
                    }
                    Sample += FString::Printf(TEXT("\n  %hs (flags 0x%x) pos %.1f,%.1f,%.1f bound %.1f,%.1f,%.1f r %.1f at %.0f m, own %.0f m, reach %.0f m, fade %.2f, set %d, alpha %d, draw-last %d, materials %s"),
                        Ide ? Ide->name.c_str() : "?", Ide ? Ide->flags : 0, P.x, P.y, P.z, M.boundCentre.x, M.boundCentre.y, M.boundCentre.z, M.boundRadius, Distance, Own, bHeld ? ListReaches[Entity] : 0.f, EntityFade[Entity],
                        Instance.Set, static_cast<int32>(Core.Renderer().EntityAlpha(Entity)), Entities[Entity].drawLast ? 1 : 0, *Materials);
                }
            }
            UE_LOG(LogSaStreaming, Display, TEXT("Held log: %d held entities in view beyond their own radius:%s"), Count, *Sample);
        }
    }
    ++PopInFrameCount;
    SA_CSV_PHASE(PhaseScope, "StreamerSwapMeter");
    const bool bSwapLog = SaRunParam(TEXT("SaSwapLog"));
    if (bSwapLog || SaRunParam(TEXT("SaLodSwapMeter")))
    {
        // LOD <-> HD swaps (sa::LodSwapMeter): only instances draw, so an entity without one is 0.
        SwapFades.SetNumUninitialized(static_cast<int32>(Entities.size()));
        FMemory::Memzero(SwapFades.GetData(), SwapFades.Num() * sizeof(float));
        for (const auto& [Entity, Instance] : Instances)
        {
            SwapFades[Entity] = EntityFade[Entity];
        }
        const UWorld* DrawWorld = World.Get();
        // Pops (entities appearing or vanishing in view without a transition) need the previous view.
        sa::LodSwapInView PopView;
        if (bHadPrevious)
        {
            PopView = [&](std::int32_t Entity, bool bPrevious)
            {
                return InView(Entity, bPrevious ? PreviousCamera : RendererInputs.camera);
            };
        }
        if (Core.listAfterLoadScene())
        {
            SwapMeter.SkipPopsOnce();
        }
        const int32 InstantSwaps = SwapMeter.Frame(Entities, SwapFades.GetData(), static_cast<std::size_t>(SwapFades.Num()),
            RendererInputs.camera.Position(), DrawWorld ? DrawWorld->GetTimeSeconds() : FPlatformTime::Seconds(), PopView);
        CSV_CUSTOM_STAT(SaUnreal, LodSwapsInstant, InstantSwaps, ECsvCustomStatOp::Set);
        // -SaSwapLog (diagnostic): each instant LOD swap and pop of the frame, with the entity's
        // fade state in the renderer.
        if (bSwapLog)
        {
            const sa::WorldRenderer& Renderer = Core.Renderer();
            const auto PrevOf = [this](int32 E) { return PreviousSwapFades.IsValidIndex(E) ? PreviousSwapFades[E] : 0.f; };
            const auto RoleOf = [this](int32 E) { return PreviousRoles.IsValidIndex(E) ? static_cast<int32>(PreviousRoles[E]) : -1; };
            for (const std::int32_t Entity : SwapMeter.LastInstant())
            {
                const sa::RenderEntity& E = Entities[static_cast<std::size_t>(Entity)];
                const sa::IdeModel* M = Core.Model(E.model);
                const sa::IdeModel* L = E.lod >= 0 ? Core.Model(Entities[static_cast<std::size_t>(E.lod)].model) : nullptr;
                const sa::Vector3& C = RendererInputs.camera.Position();
                const float Distance = FMath::Sqrt((E.position.x - C.x) * (E.position.x - C.x) +
                    (E.position.y - C.y) * (E.position.y - C.y) + (E.position.z - C.z) * (E.position.z - C.z));
                UE_LOG(LogSaStreaming, Display,
                    TEXT("Swap log: %hs %d at %.0f m: fade %.2f -> %.2f, listed %.2f, alpha %d out %d, role %d -> %d, core on screen %d, rw %d, loaded %d, instance %d, in view %d; LOD %hs fade %.2f -> %.2f listed %.2f alpha %d role %d -> %d"),
                    M ? M->name.c_str() : "?", Entity, Distance, PrevOf(Entity), SwapFades[Entity], Fade[Entity],
                    Renderer.EntityAlpha(Entity), Renderer.EntityFadingOut(Entity) ? 1 : 0, RoleOf(Entity),
                    Renderer.EntityListRole(Entity),
                    Renderer.IsEntityOnScreen(Entity) ? 1 : 0, E.hasRwObject ? 1 : 0,
                    Renderer.Models()[static_cast<std::size_t>(E.model)].loaded ? 1 : 0, Instances.Contains(Entity) ? 1 : 0,
                    InView(Entity, RendererInputs.camera) ? 1 : 0, L ? L->name.c_str() : "-",
                    E.lod >= 0 ? PrevOf(E.lod) : 0.f, E.lod >= 0 ? SwapFades[E.lod] : 0.f, E.lod >= 0 ? Fade[E.lod] : 0.f,
                    E.lod >= 0 ? Renderer.EntityAlpha(E.lod) : 0, E.lod >= 0 ? RoleOf(E.lod) : 0,
                    E.lod >= 0 ? Renderer.EntityListRole(E.lod) : 0);
            }
            PreviousSwapFades = SwapFades;
            PreviousRoles.SetNumUninitialized(SwapFades.Num());
            for (int32 Entity = 0; Entity < SwapFades.Num(); ++Entity)
            {
                PreviousRoles[Entity] = static_cast<uint8>(Renderer.EntityListRole(Entity));
            }
        }
    }
    // A component none of whose instances is drawn this frame (all with a zero scale) still cost
    // a draw call in each pass whenever its bounds met the view: its proxy submits its mesh
    // sections whatever the instances. Such a component is hidden until an instance shows again.
    // With HD models drawn to 800 m (StreamingOptions::hdMaxDistance) the preload ring keeps
    // thousands of models loaded whose instances are hidden. -SaKeepHiddenComponents draws them
    // as before (diagnostic).
    SA_CSV_PHASE_END(PhaseScope);
    CSV_CUSTOM_STAT(SaUnreal, FadeSetMoves, Moves.Num(), ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, FadesChanged, ChangedFades, ECsvCustomStatOp::Set);
    // One pass over the instance sets (ADR 0164; it was four: two over the sets, one over all
    // instances with a map lookup each, and the dirty pass):
    // - A component none of whose instances is drawn this frame (all with a zero scale) still
    //   cost a draw call in each pass whenever its bounds met the view: its proxy submits its mesh
    //   sections whatever the instances. Such a component is hidden until an instance shows again.
    //   With HD models drawn to 800 m (StreamingOptions::hdMaxDistance) the preload ring keeps
    //   thousands of models loaded whose instances are hidden. -SaKeepHiddenComponents draws them
    //   as before (diagnostic). A set's instances drawn this frame are counted from its own
    //   entity list (instance index -> entity, the same entities as Instances holds for it).
    // - A set whose instances changed sends only the changed instances' custom data to the scene
    //   (the component's instance data manager tracks them); MarkRenderStateDirty rebuilt the
    //   whole proxy and its cached draw commands, a render-thread spike when many fades changed
    //   at once (docs/notes/frame-time.ru.md). -SaFadeRenderState keeps the old way (diagnostic).
    CSV_SCOPED_TIMING_STAT(SaUnreal, FadeRenderState);
    const bool bKeepHiddenComponents = SaRunParam(TEXT("SaKeepHiddenComponents"));
    const bool bRecreate = SaRunParam(TEXT("SaFadeRenderState"));
    const double Now = FPlatformTime::Seconds();
    const float* const FadeOf = EntityFade.GetData();
    int32 ComponentToggles = 0;
    HiddenComponents = 0;
    int32 DirtyComponents = 0, DirtyInstances = 0;
    for (auto& [Model, ModelSets] : Components)
    for (FInstanceSet& Entry : ModelSets.Sets)
    {
        UInstancedStaticMeshComponent* const Component = Entry.Component;
        if (!Component)
        {
            Entry.Dirty = false;
            continue;
        }
        if (!bKeepHiddenComponents)
        {
            int32 Shown = 0;
            for (const int32 Entity : Entry.Entities)
            {
                Shown += FadeOf[Entity] > 0.f ? 1 : 0;
            }
            Entry.Shown = Shown;
            if (Shown > 0)
            {
                Entry.LastShown = Now;
            }
            // Shown at once; hidden once nothing of it was drawn for HideComponentDelay.
            const bool bShow = Shown > 0 || (HideComponentDelay > 0.0 && Entry.LastShown > 0.0 &&
                Now - Entry.LastShown < HideComponentDelay);
            if (Component->GetVisibleFlag() != bShow)
            {
                Component->SetVisibility(bShow);
                ++ComponentToggles;
            }
            HiddenComponents += bShow ? 0 : 1;
        }
        if (Entry.Dirty)
        {
            if (bRecreate)
            {
                Component->MarkRenderStateDirty();
            }
            else
            {
                Component->MarkRenderInstancesDirty();
            }
            ++DirtyComponents;
            DirtyInstances += Component->GetInstanceCount();
            Entry.Dirty = false;
        }
    }
    CSV_CUSTOM_STAT(SaUnreal, ComponentToggles, ComponentToggles, ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, HiddenComponents, HiddenComponents, ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, DirtyComponents, DirtyComponents, ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, DirtyInstances, DirtyInstances, ECsvCustomStatOp::Set);
    const bool bTrace = SaRunParam(TEXT("SaStreamTrace"));
    if (bTrace)
    {
        TraceFrame(RendererInputs, Fade);
    }
    TrimAfterFirstScene();
    // The next frame's component budget starts here: its steps' creations and its Draw's.
    FrameCreateMs = 0.0;
    FrameCreates = 0;
}

void FSaWorldStreamer::CountPopIn(int32 Entity, const sa::CameraFrustum& PreviousCamera, const sa::Vector3& Camera)
{
    const sa::RenderEntity& Render = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)];
    const sa::RenderModel& Model = Core.Renderer().Models()[static_cast<std::size_t>(Render.model)];
    const sa::Matrix& M = Core.EntityMatrix(Entity);
    const sa::Vector3& C = Model.boundCentre;
    const sa::Vector3 Centre{M.position.x + M.right.x * C.x + M.forward.x * C.y + M.up.x * C.z,
        M.position.y + M.right.y * C.x + M.forward.y * C.y + M.up.y * C.z,
        M.position.z + M.right.z * C.x + M.forward.z * C.y + M.up.z * C.z};
    if (!PreviousCamera.IsSphereVisible(Centre, Model.boundRadius))
    {
        return;
    }
    const sa::Vector3& P = Render.position;
    const float D2 = (P.x - Camera.x) * (P.x - Camera.x) + (P.y - Camera.y) * (P.y - Camera.y) + (P.z - Camera.z) * (P.z - Camera.z);
    PopIn100Count += D2 < 100.f * 100.f ? 1 : 0;
    PopIn50Count += D2 < 50.f * 50.f ? 1 : 0;
}

void FSaWorldStreamer::TraceFrame(const sa::RendererInputs& Inputs, const TArray<float>& Listed)
{
    const auto& Entities = Core.Renderer().Entities();
    const sa::Vector3& Camera = Inputs.camera.Position();
    int32 NearLods = 0;
    FString Names;
    for (const auto& [Entity, Instance] : Instances)
    {
        const sa::RenderEntity& Render = Entities[static_cast<std::size_t>(Entity)];
        if (Render.numLodChildren == 0 || Listed[Entity] <= 0.f)
        {
            continue;
        }
        const float Dx = Render.position.x - Camera.x, Dy = Render.position.y - Camera.y, Dz = Render.position.z - Camera.z;
        if (Dx * Dx + Dy * Dy + Dz * Dz < 120.f * 120.f)
        {
            ++NearLods;
            if (Names.Len() < 300)
            {
                const sa::IdeModel* M = Core.Model(Render.model);
                Names += FString::Printf(TEXT(" %hs"), M ? M->name.c_str() : "?");
            }
        }
    }
    ++TraceFrames;
    TracePeakNearLods = FMath::Max(TracePeakNearLods, NearLods);
    const double Now = FPlatformTime::Seconds();
    if (NearLods > TraceLastNearLods + 4)
    {
        UE_LOG(LogSaStreaming, Display,
            TEXT("Stream trace: near LODs %d -> %d at %.1f,%.1f,%.1f lodMult %.3f far %.0f mem %u KB reqs %d deleted %d reads %d:%s"),
            TraceLastNearLods, NearLods, Camera.x, Camera.y, Camera.z, Inputs.lodDistMultiplier, Inputs.farClipPlane,
            Core.MemoryUsed() / 1024, Core.NumModelsRequested(), TraceModelsDeleted, TraceReads, *Names);
    }
    if (Now - TraceLastLog >= 0.5)
    {
        UE_LOG(LogSaStreaming, Display,
            TEXT("Stream trace: %d frames, near LODs now %d peak %d, drawn %d, lods %d, mem %u KB, reqs %d, deleted %d, reads %d, rw %d, at %.1f,%.1f,%.1f lodMult %.3f"),
            TraceFrames, NearLods, TracePeakNearLods, Drawn, DrawnLodCount, Core.MemoryUsed() / 1024,
            Core.NumModelsRequested(), TraceModelsDeleted, TraceReads, Core.NumRwObjects(), Camera.x, Camera.y, Camera.z,
            Inputs.lodDistMultiplier);
        TraceLastLog = Now;
        TraceFrames = 0;
        TracePeakNearLods = 0;
        TraceModelsDeleted = 0;
        TraceReads = 0;
    }
    TraceLastNearLods = NearLods;
}

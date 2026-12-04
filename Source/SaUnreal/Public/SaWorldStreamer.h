#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "UObject/GCObject.h"

#include "CollisionWorld.h"
#include "LodSwapMeter.h"
#include "PedPhysics.h"
#include "SaWorldHlod.h"
#include "WorldStreaming.h"

#include <span>

class AActor;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UWorld;

// The Unreal host of sa::WorldStreaming (roadmap P7): the whole level's IDE and IPL files
// are read from the player's converted content, CStreaming decides which models and stream
// IPLs are resident, model reads are asynchronous Unreal package loads of the cooked meshes
// (Content/World/WorldRegistry.txt, tools/world_registry.py), and each model with instances
// has one instanced mesh component. Buildings with collision follow CWorld::Add/Remove in
// the collision world the ped physics uses.
class SAUNREAL_API FSaWorldStreamer final : public sa::StreamingHost, public FGCObject
{
public:
    // The loaded meshes belong to this object alone between CreateModel and DeleteModel: the
    // read's handle is released once the model is created, and a model with no instance yet has
    // no component that would hold its mesh. Without these references the garbage collector
    // freed such meshes and the next instance crashed in SetStaticMesh (docs/bugs.ru.md, 13).
    void AddReferencedObjects(FReferenceCollector& Collector) override;
    FString GetReferencerName() const override { return TEXT("FSaWorldStreamer"); }

    // Returns false (and logs) when the content or the registry is missing.
    bool Initialise(UWorld* World, const FString& ContentRoot, sa::CollisionWorld* Collision, float LodDistMultiplier);

    sa::WorldStreaming& Streaming() { return Core; }
    const sa::WorldStreaming& Streaming() const { return Core; }

    // CStreaming::Update, once per game step (CGame::Process).
    void Step(const sa::StreamingUpdateInputs& Inputs);
    // CRenderer::ConstructRenderList and the fade of every instance, once per drawn frame.
    void Draw(const sa::RendererInputs& Renderer);
    // CStreaming::LoadScene at the start position.
    void LoadScene(const sa::StreamingUpdateInputs& Inputs);

    int32 DrawnEntities() const { return Drawn; }
    int32 DrawnLods() const { return DrawnLodCount; }
    int32 FadingEntities() const { return Fading; }
    // Instances whose drawn alpha changed in the last Draw, and a few of them (diagnostics).
    int32 ChangedFadeCount() const { return ChangedFades; }
    int32 DeletedOnScreenCount() const { return DeletedOnScreen; }
    // Diagnostics: model components whose bounds do not hold every instance of theirs.
    int32 StaleBoundsCount() const;
    void ResetDeletedOnScreen() { DeletedOnScreen = 0; DeletedOnScreenExamples.Reset(); }
    const FString& DeletedOnScreenNames() const { return DeletedOnScreenExamples; }
    const FString& ChangedFadeExamples() const { return ChangedFadeSample; }
    // Entities drawn this frame together with their LOD (both with a fade above zero): the exe
    // draws such a pair only while the child fades in; coplanar faces of the two z-fight.
    int32 LodOverlapCount() const { return LodOverlaps; }
    const FString& LodOverlapExamples() const { return LodOverlapSample; }
    int32 InstanceCount() const { return Instances.Num(); }
    // The component budget (bugs 20, 168): entities waiting now, the most that waited at once, how
    // many waited in all.
    int32 DeferredCreateCount() const { return DeferredCreates.Num(); }
    int32 DeferredCreatePeak() const { return DeferredPeak; }
    int64 DeferredCreateTotal() const { return DeferredTotal; }
    int64 OverBudgetCreateTotal() const { return OverBudgetCreates; }
    double ComponentBudget() const { return ComponentBudgetMs; }
    int32 HiddenComponentCount() const { return HiddenComponents; }
    int32 ComponentCount() const;
    int32 LoadedModels() const { return Meshes.Num(); }
    // Bug 235 (a deviation, docs/notes/cutscene-scene.ru.md): while a cutscene loads or plays the
    // render lists load what they request at once (sa::WorldStreaming::SetInstantScene), reads
    // block as in LoadScene, components and far proxies are created without their per-frame
    // budgets and entities draw without their time fades: the shot is whole in its first frame.
    void SetInstantScene(bool bOn);
    bool InstantScene() const { return bInstantScene; }
    // Longest synchronous wait (ms) in SyncRead, the stall measure of LoadAllRequestedModels.
    double LongestSyncMs() const { return LongestSync; }
    // Preloading (docs/notes/frame-physics-pools.ru.md; host only, no game state changes): every
    // world mesh and far proxy with their materials and textures loads once, and the handle keeps
    // them in memory for the run. CStreaming still requests, creates and deletes models exactly
    // as before; a read of a preloaded mesh completes without disk access, so play never waits
    // for Unreal's async loading. StartPreload starts the load; IsPreloadPending tells whether it
    // runs (logging the time and memory once it is done); WaitForPreload blocks until it is done.
    void StartPreload();
    bool IsPreloadPending();
    void WaitForPreload();
    // The preload's assets loaded so far and requested (0, 0 without a preload): the loading
    // screen's progress (SaLoadingWarmup.h).
    void PreloadProgress(int32& Loaded, int32& Requested) const;
    // Bug 151 (a deviation, docs/notes/streaming.ru.md): the generous streaming is on unless
    // -SaStreamExe asked for the executable's distances, budget and request order. Its factor on
    // TheCamera.m_fLODDistMultiplier (1 with -SaStreamExe; -SaDrawBoost=<x> sets another).
    bool IsGenerous() const { return bGenerous; }
    float DrawDistanceBoost() const { return DrawBoost; }
    // Pop-in (measurement): HD instances (no LOD children) whose fade rose from 0 while their
    // bounding sphere was in the previous drawn frame's view, nearer than 50 / 100 m; the drawn
    // frames counted; LODs drawn within 120 m of the camera, summed over the frames.
    int64 PopIn50() const { return PopIn50Count; }
    int64 PopIn100() const { return PopIn100Count; }
    int64 PopInFrames() const { return PopInFrameCount; }
    int64 NearLodFrames() const { return NearLodSum; }
    // LOD <-> HD swaps between drawn frames, with and without a transition (measurement,
    // docs/plan-streaming.ru.md stage 0; sa::LodSwapMeter), over the drawn instances' fades.
    const sa::LodSwapCounts& LodSwaps() const { return SwapMeter.Counts(); }
    // Bug 188 stage B: the far proxies (docs/notes/world-hlod.ru.md).
    const FSaWorldHlod& Hlod() const { return Proxies; }

    // CFileLoader::LoadObjectInstance makes an instance of an object.dat model a CDummyObject: the
    // streamer puts it in the collision world's dummy lists (CEntity::Add) and tells the game
    // mode, whose CPopulation turns it into a CObject near the player (DummyObjects). bAdded is
    // false when CIplStore::RemoveIpl deletes it (the game mode removes it from the world).
    // Set before Initialise: the base IPLs add their instances there.
    TFunction<void(int32 Entity, int32 CollisionEntity, bool bAdded)> OnDummy;
    // The object.dat row of a model (null for a building model).
    const sa::PedObjectInfo* ObjectInfo(int32 Model) const { return ObjectInfos.Find(Model); }
    // A placed instance that moves as a CObject: its drawn matrix (and the renderer's) follows,
    // and SetEntityVisible hides one CObject::ObjectDamage smashed.
    void SetEntityMatrix(int32 Entity, const sa::Matrix& M);
    void SetEntityVisible(int32 Entity, bool bVisible);
    // CTagManager::RenderTagForPC (0x49CE40): a tag building draws its second material (the
    // Grove layer, RpGeometry materials[1]) with the material alpha (alpha * alpha) / 255 of
    // its CTagManager alpha. The placement is named by model and IPL position (the tag manager
    // reads the IPLs itself); its instance gets a component of its own whose slot 1 has that
    // alpha (bug 287). Alpha is the material alpha in 0..1.
    void SetLayerAlpha(int32 Model, const sa::Vector3& Position, float Alpha);
    // Finds the placements of the layer spots set since the last call (one pass over the entities).
    void ResolveLayerSpots();
    // Diagnostics (-SaCollisionProbeAt): the placed instance whose building or dummy is this
    // collision entity, or -1.
    int32 EntityOfCollision(int32 CollisionEntity) const;
    // The instance's Unreal transform between two steps (DrawMovingObjects).
    void DrawEntity(int32 Entity, const FTransform& Transform);
    static FTransform ToUnreal(const sa::Matrix& M);

    // --- sa::StreamingHost ---
    void StartRead(std::int32_t Channel, std::span<const std::int32_t> Models) override;
    bool IsReadDone(std::int32_t Channel) override;
    void SyncRead(std::int32_t Channel) override;
    bool CreateModel(std::int32_t Model) override;
    void DeleteModel(std::int32_t Model) override;
    void EntityAdded(std::int32_t Entity) override;
    void EntityRemoved(std::int32_t Entity) override;
    void RwObjectChanged(std::int32_t Entity, bool Created) override;

private:
    // Instance sets of a model: 0 draws the opaque and fully faded instances with the world
    // materials, 1 draws the fading ones alpha-blended (CVisibilityPlugins::RenderFadingEntities).
    enum : int32 { SetDrawn = 0, SetFading = 1, SetCount = 2 };
    struct FInstanceSet
    {
        TObjectPtr<UInstancedStaticMeshComponent> Component;
        TArray<int32> Entities; // instance index -> entity
        bool Dirty{};
        int32 Shown{}; // instances drawn this frame (fade above zero)
        double LastShown{}; // FPlatformTime::Seconds() of the last frame with an instance drawn
    };
    struct FModelComponent
    {
        FInstanceSet Sets[SetCount];
    };
    struct FInstanceRef
    {
        int32 Model{};
        int32 Set{};
        int32 Index{};
    };

    // bUnderwater: the entity is in CVisibilityPlugins' underwater list (IPL flag 0x400); its
    // component sorts before the water (kUnderwaterSortPriority).
    UInstancedStaticMeshComponent* ComponentFor(int32 Model, int32 Set, bool bUnderwater = false);
    void AddInstance(int32 Entity, int32 Model, int32 Set, float Fade);
    void RemoveInstance(const FInstanceRef& Instance);
    // RwObjectChanged's creation: the entity's instance in the drawn set, fade 0.
    void AddCreatedInstance(int32 Entity);
    // The component budget is spent for this frame (one creation always goes through).
    bool ComponentBudgetSpent() const;
    // Creates the deferred instances while the budget lasts (all of them with bAll).
    void CreateDeferred(bool bAll);
    // The alpha-blended material a fading instance draws a world material with.
    UMaterialInterface* FadeMaterial(UMaterialInterface* Source);
    // Bug 324: CVisibilityPlugins::RenderEntity (0x732B40) tests a draw-last entity's alpha
    // against 100 only while CGame::currArea is 0; in an interior the reference is 0 and the
    // pixels blend. The drawn set's M_GtaWorld_AlphaTest slots take InteriorMaterial while
    // bInterior, their own outside. Slots another system replaced (the Modern sun's lit copies, a
    // layer alpha) are left alone; returns how many were skipped so.
    int32 ApplyInteriorBlend(UInstancedStaticMeshComponent& Component, bool bInterior);
    // The source's parameters on M_GtaWorld_AlphaDither (tools/ue_world_interior_alpha.py): masked
    // with depth, the alpha dithered against the temporal noise. The source itself without it.
    UMaterialInterface* InteriorMaterial(UMaterialInterface* Source);
    // This frame's fade (ADR 0162, sa::gfx::ChooseWorldFade): dithered under a temporal
    // anti-aliasing, blended otherwise or with -SaFadeAlpha; -SaFadeDither dithers with any. Read
    // from r.AntiAliasingMethod each frame, so it follows the "aa" option live; logs each change.
    bool FadesDither();
    // The model's own materials can dither the fade: opaque, blended or additive ones, and the
    // alpha-tested ones whose clip dithers (tools/ue_world_alphatest_dither.py); an alpha-tested
    // material without it would cut the faded alpha off instead. Such a model keeps its fading
    // instances drawn while the fade dithers.
    bool ModelDithersFade(int32 Key);
    // An alpha-tested parent dithers its clip: tools/ue_world_alphatest_dither.py gave it the
    // scalar parameter SaFadeDithers = 1.
    bool BaseDithersClip(const UMaterial& Base);
    // Component keys: a model id, or LayerKey(entity) for an entity drawn with its own layer alpha.
    static int32 LayerKey(int32 Entity) { return -2 - Entity; }
    int32 KeyModel(int32 Key) const;
    int32 KeyFor(int32 Entity, int32 Model) const { return EntityLayerAlpha.Contains(Entity) ? LayerKey(Entity) : Model; }
    void ApplyLayerAlpha(UInstancedStaticMeshComponent& Component, int32 Key);
    void SetEntityLayer(int32 Entity, float Alpha); // moves its instance to or between keyed components
    void MatchLayerSpot(int32 Entity);              // a placement of a layer spot gets its alpha
    void ApplyWorldRegion(); // -SaWorldRegion=<name>: keep only that region's meshes

    sa::WorldStreaming Core;
    sa::CollisionWorld* Collision{};
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<AActor> Root;
    FStreamableManager Loader;
    TMap<int32, FSoftObjectPath> MeshPaths;            // model -> cooked mesh
    TSharedPtr<FStreamableHandle> Reads[2];
    TMap<int32, TSharedPtr<FStreamableHandle>> Pending; // model -> its channel's handle
    TMap<int32, TObjectPtr<UStaticMesh>> Meshes;       // CBaseModelInfo RW objects
    TMap<int32, FModelComponent> Components;
    TMap<int32, FInstanceRef> Instances;                // entity -> component key, set, instance index
    struct FLayerSpot
    {
        int32 Model{};
        sa::Vector3 Position{};
        float Alpha{1.f};
        int32 Entity{-1};
        bool bScanned{};
    };
    TArray<FLayerSpot> LayerSpots;                      // SetLayerAlpha's placements
    TMap<int32, int32> LayerSpotOfEntity;               // entity -> LayerSpots index
    TSet<int32> LayerModels;
    TMap<int32, float> EntityLayerAlpha;                // entity -> slot 1 alpha (own component)
    TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> FadeMaterials; // world -> blended
    TObjectPtr<UMaterialInterface> BlendedParent;      // M_GtaWorld_Alpha
    TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> InteriorMaterials; // world -> dithered
    TObjectPtr<UMaterialInterface> DitherParent;       // M_GtaWorld_AlphaDither
    bool bDitherParentTried{};
    TMap<int32, bool> DitherModels;                     // model -> ModelDithersFade's answer
    TMap<FString, bool> DitherClipBases;                // alpha-tested parent -> BaseDithersClip's answer
    bool bFadeDither{};                                 // FadesDither, once per Draw
    bool bInteriorBlend{};                              // ApplyInteriorBlend's state (currArea != 0)
    int32 LoggedFadeDither{-1};                         // the last fade FadesDither logged
    TMap<FString, int32> ColModelByName;                // upper-case model name -> collision model
    TMap<int32, int32> ColModelOfModel;                 // model -> ColModelByName's answer, -1 none (bug 280)
    TArray<sa::ColModel> ColModels;
    TMap<int32, int32> CollisionModelIndex;             // collision model -> sa::CollisionWorld model
    TMap<int32, int32> EntityCollision;                 // entity -> sa::CollisionWorld building
    TMap<int32, int32> DummyCollision;                  // entity -> sa::CollisionWorld dummy
    TMap<int32, sa::PedObjectInfo> ObjectInfos;         // model -> its data/object.dat row
    TArray<float> EntityFade;
    int32 Drawn{};
    TArray<float> DrawFade; // Draw's fade per entity, kept between frames (no allocation per frame)
    TArray<float> ListReaches; // bug 291: the far proxies' reaches the renderer reads until the next list
    TArray<TPair<int32, int32>> DrawMoves; // Draw's entity -> set moves, kept between frames
    // Bugs 20 and 168 (docs/notes/frame-hitches.ru.md; a host cost the exe does not have, so no
    // deviation of the game): new instanced components (an ISM's NewObject, materials and
    // RegisterComponent, then its render proxy) take at most -SaComponentBudgetMs= (1.0) of game
    // thread per drawn frame; an entity whose model has no component yet waits in DeferredCreates
    // for a later frame. LoadScene creates every one at once; 0 lifts the budget.
    double ComponentBudgetMs{1.0};
    // Bug 280: a component none of whose instances is drawn is hidden only after this many
    // seconds without one (-SaHideComponentDelay=, 2; 0 hides at once as before). Each
    // SetVisibility removes or adds its scene proxy and re-caches its draw commands; turning the
    // camera toggled dozens of components in one frame and back a moment later.
    double HideComponentDelay{2.0};
    // Bug 280 (docs/adr/0130-component-queue-drain.ru.md): the waiting entities are drained
    // within about -SaComponentDrainMs= (100) whatever the budget: each drawn frame creates at
    // least the queue's share of that time (queue length * frame time / drain time), so a burst
    // of hundreds (a teleport) spreads over the frames of 0.1 s instead of one frame; 0 = only the
    // budget. -SaComponentQueueMax=<n> (0 = off, the default since bug 280's benchmarks; it was
    // 256) still bounds the count: the entities beyond it are created over the budget
    // (OverBudgetCreates), all in one frame.
    double ComponentDrainMs{100.0};
    // Bug 280: the one memory trim of the first scene (TrimAfterFirstScene), this many drawn frames
    // after the first LoadScene; -1 while none is pending.
    void TrimAfterFirstScene();
    static constexpr int32 SceneTrimFrames = 30;
    int32 SceneTrimCountdown{-1};
    bool bSceneTrimDone{};
    int32 ComponentQueueMax{0};
    int64 OverBudgetCreates{};
    double FrameCreateMs{};
    int32 FrameCreates{};
    TArray<int32> DeferredCreates; // entities with an RW object and no instance yet, in the core's order
    int32 DeferredPeak{};
    int64 DeferredTotal{};
    int32 DrawnLodCount{};
    int32 Fading{};
    int32 ChangedFades{};
    sa::CameraFrustum LastCamera;
    bool bHasLastCamera{};
    bool bGenerous{};
    float DrawBoost{1.f};
    int32 HiddenComponents{}; // components with no instance drawn, hidden in the last Draw
    int64 PopIn50Count{};
    int64 PopIn100Count{};
    int64 PopInFrameCount{};
    int64 NearLodSum{};
    sa::LodSwapMeter SwapMeter;
    FSaWorldHlod Proxies;
    TArray<float> SwapFades; // entity -> the fade its instance is drawn with this frame, 0 without one
    TArray<float> PreviousSwapFades; // -SaSwapLog: SwapFades of the previous frame
    TArray<uint8> PreviousRoles;     // -SaSwapLog: WorldRenderer::EntityListRole in the previous frame
    int32 KeptOffScreen{}; // instances off screen that kept their fade in the last Draw
    int32 DeletedOnScreen{};
    FString DeletedOnScreenExamples;
    FString ChangedFadeSample;
    int32 LodOverlaps{};
    FString LodOverlapSample;
    double LongestSync{};
    TSharedPtr<FStreamableHandle> PreloadHandle;
    double PreloadStart{};
    int32 PreloadRequested{};
    uint64 PreloadMemoryBefore{};
    bool bPreloadLogged{};
    void LogPreload();
    // -SaStreamTrace (diagnostic, bugs 83 and 91): per drawn frame, the LODs drawn near the
    // camera, the models deleted and the reads, logged when the near LODs jump and twice a second.
    // Listed: the fade the renderer's lists gave each entity this frame.
    void TraceFrame(const sa::RendererInputs& Inputs, const TArray<float>& Listed);
    void CountPopIn(int32 Entity, const sa::CameraFrustum& PreviousCamera, const sa::Vector3& Camera);
    int32 TraceModelsDeleted{};
    int32 TraceReads{};
    int32 TraceLastNearLods{};
    int32 TraceFrames{};
    int32 TracePeakNearLods{};
    double TraceLastLog{};
    // CdStreamSync blocks only inside LoadScene (start, teleports); elsewhere the frame never
    // waits for a read: CStreaming's synchronous loads (EnsureIplsAreInMemory) finish later.
    bool bBlockingAllowed{};
    bool bInstantScene{};
};

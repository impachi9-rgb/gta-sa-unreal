#pragma once

#include "MapData.h"
#include "SaCoreExport.h"
#include "WorldRenderer.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

// eResourceFirstID.
constexpr std::int32_t kResourceTxd = 20000;
constexpr std::int32_t kResourceCol = 25000;
constexpr std::int32_t kResourceIpl = 25255;
constexpr std::int32_t kResourceDat = 25511;
constexpr std::int32_t kResourceLoadedListStart = 26312;
constexpr std::int32_t kResourceLoadedListEnd = 26313;
constexpr std::int32_t kResourceRequestListStart = 26314;
constexpr std::int32_t kResourceRequestListEnd = 26315;
constexpr std::int32_t kResourceTotal = 26316;
constexpr std::int32_t kMaxIplSlots = kResourceDat - kResourceIpl;

// eStreamingFlags.
constexpr std::uint8_t kStreamGameRequired = 0x2;
constexpr std::uint8_t kStreamMissionRequired = 0x4;
constexpr std::uint8_t kStreamKeepInMemory = 0x8;
constexpr std::uint8_t kStreamPriorityRequest = 0x10;
constexpr std::uint8_t kStreamLoadingScene = 0x20;
constexpr std::uint8_t kStreamDontRemoveInLoadScene = 0x3E;

// eStreamingLoadState.
enum class StreamLoadState : std::uint8_t { NotLoaded = 0, Loaded = 1, Requested = 2, Reading = 3, Finishing = 4 };

// CStreamingInfo (0x14 bytes in the exe): list links are indices into the info array.
struct StreamingInfo {
    std::int16_t next{-1};
    std::int16_t prev{-1};
    std::int16_t nextOnCd{-1};
    std::uint8_t flags{};
    std::uint32_t cdOffset{}; // sectors, see WorldStreaming::SetCdLayout
    std::uint32_t cdSize{};   // sectors of 2048 bytes
    StreamLoadState state{StreamLoadState::NotLoaded};
    bool InList() const { return next != -1; }
};

// The host side of CdStream and of the RenderWare model objects. The game thread calls
// every method; reads complete asynchronously in the host.
class StreamingHost {
public:
    virtual ~StreamingHost() = default;
    // CdStreamRead: start loading the models of a channel (models listed in channel order).
    virtual void StartRead(std::int32_t channel, std::span<const std::int32_t> models) = 0;
    // CdStreamGetStatus: true once every model of the channel's read is available.
    virtual bool IsReadDone(std::int32_t channel) = 0;
    // CdStreamSync: block until the channel's read is done.
    virtual void SyncRead(std::int32_t channel) = 0;
    // ConvertBufferToObject for a DFF: create the model's object from the data read.
    // False makes the streamer remove and request the model again, as for a failed load.
    virtual bool CreateModel(std::int32_t model) = 0;
    // CBaseModelInfo::DeleteRwObject.
    virtual void DeleteModel(std::int32_t model) = 0;
    // CWorld::Add / CWorld::Remove of an IPL entity (CIplStore::LoadIpl / RemoveIpl).
    virtual void EntityAdded(std::int32_t /*entity*/) {}
    virtual void EntityRemoved(std::int32_t /*entity*/) {}
    // CEntity::CreateRwObject / DeleteRwObject.
    virtual void RwObjectChanged(std::int32_t /*entity*/, bool /*created*/) {}
};

// What one model needs besides its IDE line: the colModel bounds and the streamed size.
struct StreamingModelData {
    Vector3 boxMin{};
    Vector3 boxMax{};
    Vector3 sphereCentre{};
    float sphereRadius{};
    bool hasCollision{};    // a colModel exists (the bound rect and big building tests need one)
    bool hasCollisionVolumes{};
    std::uint32_t sizeBytes{}; // CStreamingInfo::m_CDSize * 2048
};

// A level IPL slot (IplDef) and the parsed stream IPL it streams.
struct IplSlot {
    std::string name;      // lower case base name, e.g. "lae_stream0"
    float left{1000000.0f}, bottom{1000000.0f}, right{-1000000.0f}, top{-1000000.0f}; // CRect bb
    std::int32_t staticIdx{-1}; // the base IPL whose instances the LOD indices refer to
    bool isInterior{};
    bool loaded{};
    bool loadRequested{};
    bool disableDynamicStreaming{true};
    bool ignoreWhenDeleted{};
    bool isLarge{};
    IplFile file;
    std::vector<std::int32_t> entities; // the entities this slot added while loaded
    bool IsFlipped() const { return left > right || bottom > top; }
    bool IsPointInside(float x, float y, float tolerance) const {
        return left - tolerance <= x && right + tolerance >= x && bottom - tolerance <= y && top + tolerance >= y;
    }
};

// One entry/exit marker from an IPL enex section.
struct EntryExitDef {
    IplEntryExit data;
    std::int32_t sourceIpl{-1}; // index into the level's base IPLs
};

struct StreamingUpdateInputs {
    Vector3 camera{};
    Vector3 cameraForward{0.0f, 1.0f, 0.0f};
    float cameraHeightAboveGround{}; // camera z - TheCamera.CalculateGroundHeight(ENTITY_BB_BOTTOM)
    Vector3 player{};
    Vector3 playerVehicleSpeed{};    // m_vecMoveSpeed of the player's vehicle, zero on foot
    bool playerInVehicle{};
    std::uint8_t currArea{};         // CGame::currArea
    std::uint8_t playerArea{};       // the player ped's area code (ResolveAreaCode(-1))
    std::uint8_t clockHours{};
    float farClipPlane{800.0f};      // the RenderWare camera far plane
    float lodDistMultiplier{1.0f};   // TheCamera.m_fLODDistMultiplier
    float lowLodDistScale{1.0f};     // CRenderer::ms_lowLodDistScale
    bool renderOutsideTunnels{true}; // CRenderer::ms_bRenderOutsideTunnels
    bool paused{};
};

// Diagnostics, not in the executable (bug 280, docs/notes/streaming-step-cost.ru.md): the wall
// time of the parts of the last WorldStreaming::Update and how much work each did. Times are
// inclusive (NextFileOnCd is inside LoadRequested, the host's parts inside the core part that
// calls them). Measuring changes nothing the streaming decides.
struct StreamingStepProfile {
    enum Part : std::uint8_t {
        Requests,       // AddModelsToRequestList / AddLodsToRequestList
        PreloadCamera,  // StreamingOptions::preloadRadius around the camera
        PreloadAhead,   // ... ahead of the player's vehicle
        PreloadLods,    // StreamingOptions::lodsAllAround
        LoadRequested,  // both LoadRequestedModels
        NextFileOnCd,   // GetNextFileOnCd
        MakeSpace,      // MakeSpaceFor
        Convert,        // ConvertBufferToObject
        IplLoad,        // CIplStore::LoadIpl
        IplRemove,      // CIplStore::RemoveIpl
        LoadIpls,       // CIplStore::LoadIpls (with the IPL removals)
        EnsureIpls,     // CIplStore::EnsureIplsAreInMemory (with its blocking loads)
        Purge,          // PurgeRequestList
        HostRead,       // StreamingHost::StartRead / IsReadDone
        HostModel,      // StreamingHost::CreateModel / DeleteModel
        HostEntity,     // StreamingHost::EntityAdded / EntityRemoved (the collision world)
        HostRwObject,   // StreamingHost::RwObjectChanged
        Count
    };
    static constexpr const char* kNames[Count] = {"Requests", "PreloadCamera", "PreloadAhead", "PreloadLods",
        "LoadRequested", "NextFileOnCd", "MakeSpace", "Convert", "IplLoad", "IplRemove", "LoadIpls", "EnsureIpls",
        "Purge", "HostRead", "HostModel", "HostEntity", "HostRwObject"};
    std::array<double, Count> ms{};
    double totalMs{};
    std::int32_t requestsBeforeLoad{}; // request list length before the first LoadRequestedModels
    std::int32_t nextFileOnCdCalls{};
    std::int64_t nextFileOnCdVisited{}; // request list entries GetNextFileOnCd walked
    std::int64_t sectorEntitiesVisited{}; // entities the request and preload scans walked
    std::int32_t modelsConverted{};
    std::int32_t modelsRemoved{};
    std::int32_t iplsLoaded{};
    std::int32_t iplsRemoved{};
    std::int32_t entitiesAdded{};
    std::int32_t entitiesRemoved{};
    std::int32_t rwObjectsChanged{};
};

// CStreaming, CIplStore and the CWorld sector lists of buildings and dummies, ported from the
// gta_sa.exe 1.0 US disassembly with gta-reversed as the map. Models are DFF resources whose
// object the host creates; IPL resources are the level's stream IPLs. The entities share the
// indices of the embedded WorldRenderer.
// Deliberate differences from the executable's CStreaming (docs/notes/streaming.ru.md). Off by
// default here; the Unreal host turns nearVisibleFirst on (-SaStreamExeOrder keeps the exe's).
struct StreamingOptions {
    // The exe reads the request list in CD order (GetNextFileOnCd) and batches models that lie
    // next to each other on the disc, one channel per frame: seek time ruled. Here a read takes
    // the requests with the best rank, those the renderer wants on screen nearest first, then the
    // rest nearest first, up to batchModels per read without the buffer limit, and both channels
    // are serviced on every step.
    bool nearVisibleFirst{};
    std::int32_t batchModels{16};

    // Bug 151, "nothing appears in front of the camera" (docs/notes/streaming.ru.md). The exe
    // requests a model only when its entity is on screen inside its draw radius (ScanSectorList)
    // or within 80 m of the camera (AddModelsToRequestList), and LOD models only ahead of the
    // camera or from 50 m above the ground. With preloadRadius > 0, on every Update:
    // - every building and dummy within preloadRadius of the camera whose model would be drawn
    //   within preloadMargin metres beyond its draw radius is requested, in every direction;
    // - the same ring is requested around the point the player's vehicle reaches in
    //   prefetchSeconds (at most prefetchMaxDistance ahead);
    // - with lodsAllAround, every big building (LOD) within its draw radius plus the margin and
    //   the far plane, in every direction and at any height. The exe's AddLodsToRequestList
    //   (above 50 m) skips them: SetupBigBuilding sets m_bStreamingDontDelete, which
    //   ProcessEntitiesInSectorList passes over; only RequestBigBuildings (LoadScene) and the
    //   LOD sectors ahead of the camera (ScanBigBuildingList) request them.
    // The exe draws no HD model past about 320 m whatever the multiplier: ScanWorld visits the
    // normal sectors to 300 m and SetupEntityVisibility (0x554230) moves an entity beyond 300 m
    // with a draw radius above 300 m out by (radius - 300). hdMaxDistance below raises that.
    // These requests rank after the renderer's (nearVisibleFirst) and do not wait for
    // ms_loadingPriority to clear.
    float preloadRadius{};
    float preloadMargin{50.0f};
    float prefetchSeconds{};
    float prefetchMaxDistance{300.0f};
    // The ring ahead is at most this wide: what it adds over the ring around the camera are the
    // models with short draw radii, and the camera's ring already holds the far HD models.
    float prefetchRadius{400.0f};
    bool lodsAllAround{};
    // The second deviation of bug 151 ("distant areas detailed, not LOD"): the reach of HD models
    // (RendererInputs::hdMaxDistance) instead of the exe's 300 m, both in
    // SetupEntityVisibility and in the depth of ScanWorld's 50 m sector polygon. 0 keeps 300.
    float hdMaxDistance{};
    // docs/plan-streaming.ru.md stage 1 (RendererInputs::entityFade): each entity fades in and out
    // by itself, so LOD <-> HD swaps and entities the lists drop never cut in one frame.
    bool entityFade{};
    // Bug 293 (RendererInputs::entityFadeHoldFrames, docs/adr/0114-entity-fade-hold.ru.md): seconds
    // an entity off screen keeps its fade alpha while ScanWorld does not visit it, so a quick look
    // away and back does not fade loaded HD models in again over their LODs. 0: no hold.
    float entityFadeHoldSeconds{};
    // Stage 1 (the edge of the draw distance): metres added to the box in which a stream IPL stays
    // required (CIplStore::SetIplsRequired grows each box by 200 or 350 m, enough for the exe's
    // 300 m HD reach). With HD models drawn to hdMaxDistance the exe's box unloaded an IPL whose
    // entities were in view: they vanished in one frame and their LODs took their place. 0 keeps
    // the exe's box.
    float iplMargin{};
};

// The Unreal host's default since bug 151 (a deviation; -SaStreamExe restores the exe's
// streaming): the options, the streaming memory budget instead of CStreaming::Init2's 50 MB and
// the factor on TheCamera.m_fLODDistMultiplier (the draw distance of every model and LOD).
inline StreamingOptions GenerousStreamingOptions() {
    StreamingOptions options;
    options.nearVisibleFirst = true;
    options.preloadRadius = 400.0f;
    options.preloadMargin = 50.0f;
    options.prefetchSeconds = 4.0f;
    options.prefetchMaxDistance = 300.0f;
    options.lodsAllAround = true;
    // Bug 188: 1500 m (was 800). The reach of an HD model is still capped by its own draw radius
    // times the boost below, which is what actually moves the LOD swaps out to the fog.
    // Back to 800 until the Unreal LODs of ue_world_lods.py exist (set_lods fails on every world mesh in the commandlet).
    options.hdMaxDistance = 800.0f;
    options.entityFade = true;
    options.entityFadeHoldSeconds = 5.0f;
    // The HD reach plus 50 m beyond the exe's grown box for a large IPL (350 m).
    options.iplMargin = options.hdMaxDistance + 50.0f - 350.0f;
    // The ring reaches every HD model that can draw, with the margin to load it before it does.
    options.preloadRadius = options.hdMaxDistance + options.preloadMargin;
    return options;
}
constexpr std::uint32_t kGenerousStreamingMemory = 768u * 1024u * 1024u;
// Bug 188: 3 (was 1.5, bug 151) so that SA's hand-made LODs, which differ from their HD models,
// remain only near the fog; -SaDrawBoost=1.5 -SaHdDistance=800 give the previous default.
// 1.5 until the Unreal LODs exist; 3 needs them.
constexpr float kGenerousDrawDistanceBoost = 1.5f;

// One step of CStreaming::DeleteRwObjectsBehindCamera's walk (0x40D7C0): a new scan code, the
// sector (x, y) through DeleteRwObjectsBehindCameraInSectorList (0x409940) or, when notOnScreen,
// DeleteRwObjectsNotInFrustumInSectorList (0x4099E0), or RemoveReferencedTxds (0x40D2F0). A sector
// is given as the walk reaches it: its building and dummy lists are those of x and y limited to
// 0..119, its repeat sector is (y & 15, x & 15).
struct BehindCameraStep {
    enum Kind : std::uint8_t { NewScanCode, Sector, RemoveReferencedTxds } kind{};
    bool notOnScreen{};
    std::int32_t x{}, y{};
};
// The whole walk for a camera at `camera` looking along `forward` (only x and y are read); the
// caller stops at the first sector that frees enough memory.
SA_CORE_API std::vector<BehindCameraStep> BehindCameraWalk(const Vector3& camera, const Vector3& forward);

class SA_CORE_API WorldStreaming : private RwObjectListener {
public:
    WorldStreaming();
    void SetHost(StreamingHost* host) { host_ = host; }

    // --- Level registration (CFileLoader::LoadLevel / LoadScene, CStreaming::Init) ---
    // The IDE models of the level in registration order; time models already linked.
    void RegisterModels(const std::vector<IdeModel>& models);
    void SetModelData(std::int32_t model, const StreamingModelData& data);
    // CTxdStore slots: one per texture dictionary the IDE models name (CTxdStore::AddTxdSlot in
    // IDE order), streamed as resource kResourceTxd + slot. The size is the dictionary's own
    // streamed bytes, counted once however many models share it (CStreamingInfo::m_CDSize of
    // the TXD entry). A dictionary without a size gets one sector.
    void SetTxdSize(const std::string& txdName, std::uint32_t bytes);
    std::int32_t TxdSlot(std::int32_t model) const;   // CBaseModelInfo::m_nTxdIndex, -1 none
    std::int32_t TxdRefs(std::int32_t slot) const { return txdRefs_[static_cast<std::size_t>(slot)]; }
    // Registers an IPL slot for each stream IPL (the IMG directory order of streaming.json).
    std::int32_t AddIplSlot(const std::string& logicalPath, IplFile file);
    // CFileLoader::LoadScene for one base IPL of gta.dat: adds its instances, then
    // CIplStore::SetupRelatedIpls loads its stream IPLs once for their bounding boxes and LOD
    // child counts, LinkLods marks big buildings, and RemoveRelatedIpls unloads them again.
    void LoadSceneIpl(const std::string& logicalPath, const IplFile& file, float lodDistMultiplierAtLoad);
    // The virtual CD layout: DFF models in id order, then the IPL slots, each its size in
    // sectors. Call once after registration; CStreaming::Init's buffer size follows.
    void SetCdLayout();
    void SetMemoryAvailable(std::uint32_t bytes) { memoryAvailable_ = bytes; }
    void SetOptions(const StreamingOptions& options) { options_ = options; }
    const StreamingOptions& Options() const { return options_; }

    // --- CStreaming ---
    void RequestModel(std::int32_t model, std::uint8_t flags);
    void RemoveModel(std::int32_t model);
    void Update(const StreamingUpdateInputs& inputs);
    void LoadRequestedModels();
    void LoadAllRequestedModels(bool onlyPriorityRequests);
    void LoadScene(const StreamingUpdateInputs& inputs);
    // Not in the executable (deviation, docs/notes/cutscene-scene.ru.md, bug 235): while a
    // cutscene loads or plays, CStreaming::LoadScene at its offset is followed by every render
    // list loading what it requested at once (LoadAllRequestedModels) and being built again, and
    // every list snapping the per-entity fades (RendererInputs::snapEntityFades): the view is
    // drawn whole in its first frame instead of streaming and fading in. The exe streams and
    // fades during a cutscene as at any time; its LoadScene alone covers the place.
    void SetInstantScene(bool on) { instantScene_ = on; }
    bool instantScene() const { return instantScene_; }
    // How many LoadAllRequestedModels the instant scene ran from render lists (diagnostics).
    std::int64_t InstantSceneLoads() const { return instantSceneLoads_; }
    // Models (and txds, IPLs) that finished loading since the start (FinishLoadingModel).
    std::int64_t ModelsLoadedTotal() const { return numModelsLoaded_; }
    bool RemoveLeastUsedModel(std::uint8_t flags);
    void MakeSpaceFor(std::uint32_t bytes);
    void DeleteRwObjectsBehindCamera(std::uint32_t memoryToClean);
    bool DeleteLeastUsedEntityRwObject(bool notOnScreen, std::uint8_t flags);
    void AddModelsToRequestList(const Vector3& point, std::uint8_t flags);
    void AddLodsToRequestList(const Vector3& point, std::uint8_t flags);
    void PurgeRequestList();
    void FlushChannels();
    bool IsVeryBusy() const { return numModelsRequested_ > 5; }

    // --- CIplStore ---
    void LoadIpls(Vector3 position, bool avoidLoadInPlayerVehicleMovingDirection);
    void EnsureIplsAreInMemory(const Vector3& position);
    void SetIplsRequired(const Vector3& position, std::int32_t gameArea);
    void RemoveIpl(std::int32_t slot);
    // CIplStore::AddIplsNeededAtPosn (0x4045B0): LoadIpls also requires the IPLs there.
    void AddIplsNeededAtPosn(const Vector3& position) {
        iplsNeededPosition_ = position;
        iplsNeededAtPosn_ = true;
    }
    bool LoadIpl(std::int32_t slot);
    // CIplStore::Save / Load (0x5D5420 / 0x5D54A0), block 21 of a saved game (sa::SaveIpls,
    // sa::LoadIpls): which IPLs a script requested and keeps. Load requests or removes them.
    std::vector<std::uint8_t> SaveIplBlock() const;
    bool LoadIplBlock(std::span<const std::uint8_t> block);

    // --- Rendering (CRenderer::ConstructRenderList with its StreamMe requests) ---
    const RenderLists& ConstructRenderList(const RendererInputs& inputs);
    // The entities the last ConstructRenderList visited in the normal sectors (tests, tools).
    const std::vector<ScanEntry>& LastScanSectors() const { return scanSectors_; }
    const std::vector<ScanEntry>& LastScanBigBuildings() const { return scanBigBuildings_; }

    // Diagnostics (StreamingStepProfile): off by default; the profile of the last Update.
    void SetProfiling(bool on) { profiling_ = on; }
    const StreamingStepProfile& StepProfile() const { return profile_; }

    // --- State ---
    const StreamingInfo& Info(std::int32_t resource) const { return infos_[static_cast<std::size_t>(resource)]; }
    bool IsModelLoaded(std::int32_t model) const { return Info(model).state == StreamLoadState::Loaded; }
    std::uint32_t MemoryUsed() const { return memoryUsed_; }
    std::uint32_t MemoryAvailable() const { return memoryAvailable_; }
    std::int32_t NumModelsRequested() const { return numModelsRequested_; }
    std::int32_t NumPriorityRequests() const { return numPriorityRequests_; }
    std::int32_t NumRwObjects() const { return numRwObjects_; }
    WorldRenderer& Renderer() { return renderer_; }
    const WorldRenderer& Renderer() const { return renderer_; }
    const std::vector<IplSlot>& IplSlots() const { return ipls_; }
    const std::vector<EntryExitDef>& EntryExits() const { return entryExits_; }
    const std::vector<IplCarGenerator>& CarGenerators() const { return carGenerators_; }
    // The grge lines of the scene IPLs in CFileLoader::LoadScene's order (CGarages::AddOne).
    const std::vector<std::string>& GarageLines() const { return garageLines_; }
    bool EntityAlive(std::int32_t entity) const;
    bool EntityIsDummy(std::int32_t entity) const { return entityData_[static_cast<std::size_t>(entity)].dummy; }
    // A dummy's CObject that moved or broke: the renderer draws and culls it at this matrix (its
    // sector lists stay those of the placement), or not at all.
    void SetEntityMatrix(std::int32_t entity, const Matrix& matrix);
    void SetEntityVisible(std::int32_t entity, bool visible) { renderer_.Entity(entity).visible = visible; }
    std::int32_t EntityIpl(std::int32_t entity) const { return entityData_[static_cast<std::size_t>(entity)].ipl; }
    const Matrix& EntityMatrix(std::int32_t entity) const { return entityData_[static_cast<std::size_t>(entity)].matrix; }
    bool EntityUsesCollision(std::int32_t entity) const { return entityData_[static_cast<std::size_t>(entity)].usesCollision; }
    // Diagnostics: the last ScanWorld visited the entity (its sector lay in the scanned polygon).
    bool EntityScanned(std::int32_t entity) const { return entityData_[static_cast<std::size_t>(entity)].scanCode == scanCode_; }
    // Diagnostics: the rect CEntity::Add put the entity's sectors in.
    // left, bottom, right, top.
    std::array<float, 4> EntityAddedRect(std::int32_t entity) const;
    std::int32_t ModelRefCount(std::int32_t model) const { return refCounts_[static_cast<std::size_t>(model)]; }
    const IdeModel* Model(std::int32_t model) const;
    // CModelInfo::GetModelInfo(name, &index) (0x4C5940) over the registered models: the lowest
    // index whose CKeyGen::GetUppercaseKey matches, -1 when none does.
    std::int32_t ModelIndexByName(std::string_view name) const;
    // The rwObjectInstances list from most to least recently used (tests).
    std::vector<std::int32_t> RwObjectInstances() const;
    // Every entity in a CWorld sector list (tests): x, y in 0..119.
    std::vector<std::int32_t> SectorBuildings(std::int32_t x, std::int32_t y) const;
    // The sector's CDummyObjects, head first like SectorBuildings (x, y in 0..119).
    std::vector<std::int32_t> SectorDummies(std::int32_t x, std::int32_t y) const;
    std::vector<std::int32_t> LodList(std::int32_t x, std::int32_t y) const;
    // Model resource ids of the request list from start to end (tests).
    std::vector<std::int32_t> RequestList() const;
    std::vector<std::int32_t> LoadedList() const;

    // CEntity::CreateRwObject / DeleteRwObject for host-driven entities (tests, objects).
    void CreateRwObject(std::int32_t entity);
    void DeleteRwObject(std::int32_t entity);
    // CPopulation-style query hooks the removal rules read.
    std::int32_t contactEntity{-1}; // the player's m_pContactEntity
    bool loadingScene() const { return loadingScene_; }
    // The last render list was the first after CStreaming::LoadScene (the scene changed at once).
    bool listAfterLoadScene() const { return listAfterLoadScene_; }

    // object.dat models: their IPL instances are CDummyObjects (m_nObjectInfoIndex != -1).
    void MarkObjectModel(std::int32_t model) { objectModels_[static_cast<std::size_t>(model)] = true; }

private:
    void RwObjectCreated(std::int32_t entity) override;
    void RwObjectDeleted(std::int32_t entity) override;
    struct Rect {
        float left{1000000.0f}, bottom{1000000.0f}, right{-1000000.0f}, top{-1000000.0f};
        void Stretch(float x, float y);
    };
    struct EntityData {
        bool alive{};
        bool dummy{};
        bool streamingDontDelete{};
        bool usesCollision{true};
        std::int32_t ipl{};       // m_nIplIndex, 0 for the level's base IPLs
        std::int32_t lodIndex{-1};
        std::uint16_t scanCode{};
        Matrix matrix{};
        Rect added{};             // the rect CEntity::Add used
        std::int32_t linkPrev{-1}; // rwObjectInstances links (-1: not in the list)
        std::int32_t linkNext{-1};
        bool inLinkList{};
    };
    struct Channel {
        std::array<std::int32_t, 16> models{};
        std::array<std::uint32_t, 16> offsets{};
        enum class State { Idle, Reading, Started, Error } state{State::Idle};
        std::uint32_t position{};
        std::uint32_t sectors{};
    };

    StreamingInfo& InfoRef(std::int32_t resource) { return infos_[static_cast<std::size_t>(resource)]; }
    void AddToList(std::int32_t resource, std::int32_t after);
    void RemoveFromList(std::int32_t resource);
    bool IsDff(std::int32_t resource) const { return resource >= 0 && resource < kResourceTxd; }
    bool IsTxd(std::int32_t resource) const { return resource >= kResourceTxd && resource < kResourceCol; }
    bool IsLoadedOrBeingRead(std::int32_t resource) const {
        const auto state = Info(resource).state;
        return state == StreamLoadState::Loaded || state == StreamLoadState::Reading;
    }
    bool AreTexturesUsedByRequestedModels(std::int32_t slot) const;
    bool IsIpl(std::int32_t resource) const { return resource >= kResourceIpl && resource < kResourceDat; }
    std::int32_t GetNextFileOnCd(std::uint32_t lastPosition, bool notPriority);
    // StreamingOptions::nearVisibleFirst: the rank a request was made with (lower reads first).
    void RankRequest(std::int32_t model, float rank);
    void ScanWorld(const RendererInputs& inputs);
    // StreamingOptions::preloadRadius: the models drawn within their draw radius plus the margin
    // around a point, in every direction (a deviation, not an exe function).
    void PreloadModelsAround(const Vector3& point, float radius, float margin);
    // StreamingOptions::lodsAllAround: the big buildings drawn around the camera.
    void PreloadLodsAround(const Vector3& camera, float margin);
    void UpdateParts(const StreamingUpdateInputs& inputs);
    void RequestModelStream(std::int32_t channel);
    bool ProcessLoadingChannel(std::int32_t channel);
    bool ConvertBufferToObject(std::int32_t resource);

    std::int32_t NewEntity(const IplInstance& instance, std::int32_t ipl, bool& isDummy);
    void DestroyEntity(std::int32_t entity);
    void AddToWorld(std::int32_t entity);
    void RemoveFromWorld(std::int32_t entity);
    Rect BoundRect(std::int32_t entity) const;
    void SetupBigBuilding(std::int32_t entity);
    bool IsInCurrentArea(std::int32_t entity) const;
    bool TimeVisibleNow(std::int32_t model) const;
    std::int32_t FindLastLod(std::int32_t entity) const;
    bool EntityOnScreen(std::int32_t entity) const;
    void AdvanceScanCode();

    template <typename List>
    void ProcessEntitiesInSectorList(const List& list, float posX, float posY, float minX, float minY,
                                     float maxX, float maxY, float radius, std::uint8_t flags);
    template <typename List>
    void ProcessEntitiesInSectorList(const List& list, std::uint8_t flags);
    template <typename List>
    bool DeleteRwObjectsBehindCameraInSectorList(const List& list, std::uint32_t memoryToClean);
    template <typename List>
    bool DeleteRwObjectsNotInFrustumInSectorList(const List& list, std::uint32_t memoryToClean);
    bool DeleteBehindCameraSector(std::int32_t x, std::int32_t y, std::uint32_t memoryToClean, bool frustum);

    void LinkInsertHead(std::int32_t entity);
    void LinkRemove(std::int32_t entity);
    void LinkRender(std::int32_t entity);

    StreamingHost* host_{};
    std::vector<StreamingInfo> infos_;
    std::vector<IdeModel> ideModels_;
    std::vector<std::int32_t> ideIndex_; // model id -> index into ideModels_, -1
    std::vector<StreamingModelData> modelData_;
    std::vector<std::int32_t> refCounts_;
    std::vector<float> requestRank_;
    StreamingOptions options_{};
    std::vector<std::int32_t> modelTxd_;        // model id -> TXD slot, -1
    std::vector<std::string> txdNames_;         // TXD slot -> lower case name
    std::vector<std::uint32_t> txdSizes_;       // TXD slot -> bytes
    std::vector<std::int32_t> txdRefs_;         // CTxdStore::GetNumRefs
    std::vector<bool> objectModels_;
    std::vector<bool> ownsColModel_;   // CBaseModelInfo::bDoWeOwnTheColModel
    WorldRenderer renderer_;
    std::vector<EntityData> entityData_;
    std::vector<std::int32_t> freeEntities_;
    // CWorld::ms_aSectors buildings and dummies, CWorld::ms_aLodPtrLists. Each list is
    // stored tail first: CPtrList::AddItem inserts at the head, which is the back here.
    std::vector<std::vector<std::int32_t>> buildings_;
    std::vector<std::vector<std::int32_t>> dummies_;
    std::vector<std::vector<std::int32_t>> lods_;
    std::uint16_t scanCode_{1};
    std::int32_t linkHead_{-1};
    std::int32_t linkTail_{-1};
    std::int32_t renderLink_{-1}; // ms_renderEntityLink; -1 is the list head
    std::int32_t numRwObjects_{};
    std::vector<IplSlot> ipls_;
    std::vector<std::vector<std::int32_t>> iplEntityArrays_; // IplEntityIndexArrays
    std::vector<std::string> baseIplNames_;
    std::vector<EntryExitDef> entryExits_;
    std::vector<IplCarGenerator> carGenerators_;
    std::vector<std::string> garageLines_;
    std::array<Channel, 2> channels_{};
    std::int32_t currentChannel_{};
    std::uint32_t lastPosition_{};   // CdStreamGetLastPosn
    std::uint32_t streamingBufferSize_{};
    std::uint32_t memoryAvailable_{50u * 1024u * 1024u};
    std::uint32_t memoryUsed_{};
    std::int32_t numModelsRequested_{};
    std::int32_t numPriorityRequests_{};
    bool loadingBigModel_{};
    bool loadingAllRequested_{};
    bool loadingScene_{};
    static constexpr std::int32_t kInstantScenePasses = 3;
    bool instantScene_{};
    std::int64_t instantSceneLoads_{};
    std::int64_t numModelsLoaded_{};
    bool sceneLoaded_{}; // LoadScene ran since the last render list (RendererInputs::snapEntityFades)
    bool listAfterLoadScene_{};
    bool iplsNeededAtPosn_{};
    Vector3 iplsNeededPosition_{};
    std::uint8_t currentIplArea_{};
    StreamingUpdateInputs inputs_{};
    RendererInputs rendererInputs_{};
    bool rendererInputsSet_{};
    // CRenderer::ScanWorld's visit of the last ConstructRenderList and ms_loadingPriority.
    std::vector<ScanEntry> scanSectors_;
    std::vector<ScanEntry> scanBigBuildings_;
    bool loadingPriority_{};
    bool profiling_{};
    StreamingStepProfile profile_{};
    friend class StreamingProfileScope;
};

}

#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <cstdint>
#include <vector>

namespace sa {

// eRendererVisibility.
enum class RendererVisibility : std::int32_t { Invisible = 0, Visible = 1, Culled = 2, StreamMe = 3 };

// The CCamera values IsSphereVisible (0x420C40) reads: the inverse camera matrix, the
// RenderWare near and far planes and the four frustum normals from 0x514D60.
class SA_CORE_API CameraFrustum {
public:
    // right, forward and up are the GTA camera matrix axes (x right, y forward, z up).
    // fovDegrees is CDraw::ms_fFOV; the vertical planes use the screen height/width ratio.
    static CameraFrustum Make(const Vector3& position, const Vector3& right, const Vector3& forward,
                              const Vector3& up, float fovDegrees, std::int32_t screenWidth,
                              std::int32_t screenHeight, float nearPlane, float farPlane);
    bool IsSphereVisible(const Vector3& centre, float radius) const;
    Vector3 ToCamera(const Vector3& point) const;
    const Vector3& Position() const { return position_; }
    const Vector3& Normal(int index) const { return normals_[index]; }
    // The camera matrix axes and the RenderWare view window (tan of the half angle across,
    // times the screen height/width ratio upwards), for CRenderer::ScanWorld's polygon.
    const Vector3& Right() const { return right_; }
    const Vector3& Forward() const { return forward_; }
    const Vector3& Up() const { return up_; }
    float ViewWindowX() const { return viewWindowX_; }
    float ViewWindowY() const { return viewWindowY_; }
    float Far() const { return far_; }

private:
    Vector3 position_{};
    Vector3 inverseRight_{};
    Vector3 inverseForward_{};
    Vector3 inverseUp_{};
    Vector3 inversePosition_{};
    Vector3 normals_[4]{};
    Vector3 right_{1, 0, 0};
    Vector3 forward_{0, 1, 0};
    Vector3 up_{0, 0, 1};
    float viewWindowX_{};
    float viewWindowY_{};
    float near_{};
    float far_{};
};

// CCamera::Process (0x52C9D9): 70 / CDraw::ms_fFOV, or 1 during the cutscene case, then
// times CRenderer::ms_lodDistScale (the menu draw distance, 1.2 by default).
SA_CORE_API float LodDistanceMultiplier(float fovDegrees, float lodDistScale, bool cutsceneFixed = false);

// CRenderer::ConstructRenderList (0x555739): ms_lowLodDistScale from the camera height
// while the player is in the normal world, times the timecycle LOD distance multiplier.
SA_CORE_API float LowLodDistanceScale(bool playerInNormalWorld, float cameraZ, float timecycleLodDistMult);

class Occlusion;

// The CBaseModelInfo fields the renderer reads and writes.
struct RenderModel {
    float drawDistance{};
    float boundRadius{};         // colModel bounding sphere radius
    Vector3 boundCentre{};       // model space
    Vector3 boxMin{};            // colModel bounding box, model space (CEntity::IsEntityOccluded)
    Vector3 boxMax{};
    bool hasColModel{};          // m_pColModel is set: the bounds above are a collision model's
    bool loaded{true};           // GetRwObject: the model is streamed in
    bool timed{};                // MODEL_INFO_TIME
    std::uint8_t timeOn{};
    std::uint8_t timeOff{};
    std::int32_t otherTimeModel{-1};
    std::uint8_t alpha{255};
    bool hasBeenPreRendered{};
};

// The CEntity fields the renderer reads and writes for buildings and dummies.
struct RenderEntity {
    std::int32_t model{};
    std::int32_t lod{-1};
    Vector3 position{};
    // World-space model axes, used for the bounding sphere centre.
    Vector3 right{1, 0, 0};
    Vector3 forward{0, 1, 0};
    Vector3 up{0, 0, 1};
    std::uint8_t areaCode{};
    std::uint8_t numLodChildren{};
    std::int8_t numLodChildrenRendered{};
    bool visible{true};
    bool bigBuilding{};
    bool distanceFade{};
    bool drawLast{};
    bool displayedSuperLowLod{};
    bool underwater{};
    bool tunnel{};
    bool tunnelTransition{};
    bool dontStream{};
    bool hasRwObject{};
    bool removed{};       // the slot holds no entity (CIplStore::RemoveIpl deleted it)
};

// CEntity::CreateRwObject / DeleteRwObject as the renderer triggers them; the streamer
// keeps the model reference counts and CStreaming::ms_rwObjectInstances.
class RwObjectListener {
public:
    virtual ~RwObjectListener() = default;
    virtual void RwObjectCreated(std::int32_t entity) = 0;
    virtual void RwObjectDeleted(std::int32_t entity) = 0;
};

struct RenderListEntry {
    std::int32_t entity{};
    float distance{};
};

struct RendererInputs {
    CameraFrustum camera;
    float farClipPlane{};          // the RenderWare camera far plane
    float lodDistMultiplier{1.0f}; // TheCamera.m_fLODDistMultiplier
    float lowLodDistScale{1.0f};   // CRenderer::ms_lowLodDistScale
    // The reach of HD models (kMaxLodDistance 0x858FD8, 300 m): SetupEntityVisibility (0x554230)
    // moves an entity farther than this whose draw radius exceeds it out by (radius - reach), so no
    // HD model draws beyond it, and ScanWorld (0x554FE0) visits the 50 m sectors to this depth.
    // Not in the exe when it differs from 300 (StreamingOptions::hdMaxDistance, a deviation).
    float hdMaxDistance{300.0f};
    bool renderTunnels{};
    bool renderOutsideTunnels{true};
    std::uint8_t currArea{};
    std::uint8_t clockHours{};
    // CRenderer::ms_bInTheSky (ConstructRenderList 0x555745): the player is in a vehicle more
    // than 50 m above the ground under the camera (and 10 m above its top); ScanSectorList then
    // requests no models.
    bool inTheSky{};
    // CStreaming::ms_numPriorityRequests when the scan starts (ScanSectorList 0x5549A3).
    std::int32_t numPriorityRequests{};
    // Not in the executable (docs/notes/sim-rate.ru.md): how many frames of 30 FPS began since
    // the previous list. The exe raises a model's alpha by 16 once per drawn frame (PreRender);
    // the port draws at any frame rate and raises it once per 30 FPS frame of game time, so a
    // model fades in over 16 such frames (0.53 s) whatever the frame rate. 1 is the exe's own.
    std::int32_t alphaFrames{1};
    // Not in the executable (docs/plan-streaming.ru.md stage 1, StreamingOptions::entityFade): the
    // fade alpha belongs to the entity, not to its model (CBaseModelInfo::m_nAlpha). An entity the
    // lists did not draw starts at 0 and gains 16 per 30 FPS frame like a freshly loaded model, so
    // its LOD stays until it is opaque even when another entity of its model is drawn already; an
    // entity the lists drop while it can still be seen fades out by 16 per frame over its LOD
    // (drawn opaque at once) instead of vanishing. false keeps the executable's model alpha.
    bool entityFade{};
    // With entityFade: every entity starts opaque (the first list after CStreaming::LoadScene, whose
    // models load with alpha 255 too).
    bool snapEntityFades{};
    // With entityFade (bug 293, docs/adr/0114-entity-fade-hold.ru.md): how many 30 FPS frames an
    // entity off screen that no list scanned keeps its alpha, while its model stays loaded and its
    // RW object exists. The exe's alpha belongs to the model and only a reload sets it to 0
    // (CStreaming::ConvertBufferToObject 0x40CAFA), so a model drawn opaque before the camera
    // looked away is opaque again when it looks back. 0: such an entity starts again from 0
    // (fades in over its LOD), as before.
    std::int32_t entityFadeHoldFrames{};

    // COcclusion after its ProcessBeforeRendering for this camera (0x555859): an entity it hides
    // counts as off the screen (CEntity::IsEntityOccluded at 0x5540B8, 0x55417F, 0x5543CD) and
    // raises no loading priority (0x55498B). nullptr: nothing is occluded.
    const Occlusion* occlusion{};

    // Not in the executable (bug 291, WorldHlod::Reaches, a deviation of the far proxies): per
    // entity slot, a draw radius an entity keeps at least (capped by the far clip radius, as its
    // own); 0 or a slot past entityReachCount keeps its own. nullptr: the exe. WorldHlod gives it
    // to entities without an SA LOD, and in the LOD chain (WorldHlod::SetChain) also to those
    // with one, whose distance is then still measured from their LOD's position, as in the exe.
    const float* entityReach{};
    std::size_t entityReachCount{};
};

// One entity CRenderer::ScanWorld visits, with whether its sector's centre lies near the
// camera or ahead of it (ScanSectorList 0x554870: within 100 m or 0.36 rad of the camera heading;
// ScanBigBuildingList 0x554B60: within sqrt(80000) m or 0.7 rad).
struct ScanEntry {
    std::int32_t entity{};
    bool nearCamera{};
};

// The lists one ConstructRenderList builds.
struct RenderLists {
    std::vector<std::int32_t> visibleEntities;
    std::vector<std::int32_t> visibleLods;
    std::vector<RenderListEntry> alphaEntities;           // CVisibilityPlugins sorted list, near first
    std::vector<RenderListEntry> alphaUnderwaterEntities;
    std::vector<std::int32_t> streamRequests;
    std::vector<float> streamRequestDistances; // the requesting entity's distance, per request
};

// CRenderer's map entity visibility and LOD selection, ported from the gta_sa.exe 1.0 US
// disassembly. Only buildings and dummies with atomic models are handled.
class SA_CORE_API WorldRenderer {
public:
    std::int32_t AddModel(const RenderModel& model);
    std::int32_t AddEntity(const RenderEntity& entity);
    // Capacity only (bug 280): AddEntity then never moves the whole entity array in a step.
    void ReserveEntities(std::size_t count) {
        entities_.reserve(count);
        fades_.reserve(count);
    }
    // Puts an entity into a removed slot (the streamer reuses its entity indices).
    void ReplaceEntity(std::int32_t index, const RenderEntity& entity);
    // Marks the slot removed; the scan orders drop it before the next ConstructRenderList.
    void RemoveEntity(std::int32_t index);
    // Rebuilds the normal and big building scan orders from each entity's bigBuilding flag.
    void RebuildOrders();
    void SetRwObjectListener(RwObjectListener* listener) { listener_ = listener; }
    // CEntity::GetIsOnScreen with the camera of the last ConstructRenderList.
    bool IsEntityOnScreen(std::int32_t entity) const { return IsOnScreen(entities_[static_cast<std::size_t>(entity)]); }
    // Links each entity to its LOD (CEntity::m_pLod, AddLodChild) and applies the
    // CFileLoader::LoadScene (0x5B5262) big building rule with the camera multiplier
    // at load time. Without countLodChildren the entities already carry the child count
    // of the full map (a cropped scene holds only some children). Then, as LoadScene does at
    // 0x5B5293, a LOD with a single child takes the child's underwater flag and, when the
    // child's model has a collision model, that collision model (the bounding sphere the
    // renderer culls with). The multi-child branch (the child's draw distance set to 400 when
    // it owns its collision model, or the LOD link dropped) is not ported.
    void SetupLods(float lodDistMultiplierAtLoad, bool countLodChildren = true);

    // CRenderer::ConstructRenderList: scan, then ProcessLodRenderLists, then PreRender. This
    // form visits every entity and requests every StreamMe model (the baked levels).
    const RenderLists& ConstructRenderList(const RendererInputs& inputs);
    // The same with the entities CRenderer::ScanWorld visits, sector by sector: ScanSectorList
    // (0x554840) for the normal sectors and ScanBigBuildingList (0x554B10) for the LOD sectors,
    // each with its StreamMe request rules.
    const RenderLists& ConstructRenderList(const RendererInputs& inputs, const std::vector<ScanEntry>& sectors,
                                           const std::vector<ScanEntry>& bigBuildings);
    // CRenderer::ms_loadingPriority after the last scan: an unloaded model was due near or ahead
    // of the camera (CStreaming::Update then adds no models around the camera).
    bool LoadingPriority() const { return loadingPriority_; }

    // CVisibilityPlugins::CalculateFadingAtomicAlpha (0x732500). With RendererInputs::entityFade
    // the entity's own alpha stands for the model's, and an entity fading out keeps the distance
    // fade it was last drawn with.
    std::int32_t FadingAlpha(std::int32_t entity, float distance) const;
    // RendererInputs::entityFade: the entity's alpha after the last list, and whether it is fading
    // out (drawn although the executable would no longer draw it).
    std::uint8_t EntityAlpha(std::int32_t entity) const { return fades_[static_cast<std::size_t>(entity)].alpha; }
    bool EntityFadingOut(std::int32_t entity) const { return fades_[static_cast<std::size_t>(entity)].fadingOut; }
    // Entities the last list treated as off the screen because COcclusion hid them.
    std::int32_t OccludedCount() const { return occludedCount_; }
    // Diagnostics: 0 the last list neither drew nor kept the entity, 1 drew it, 2 kept it off
    // screen, 3 kept it otherwise (a LOD its opaque children replace).
    int EntityListRole(std::int32_t entity) const {
        const auto& state = fades_[static_cast<std::size_t>(entity)];
        return state.stamp != listStamp_ ? 0 : state.listed ? 1 : state.culled ? 2 : 3;
    }

    // CRenderer::SetupEntityVisibility (0x554230) and SetupBigBuildingVisibility (0x554650)
    // for one entity; exposed for tests.
    RendererVisibility SetupEntityVisibility(std::int32_t entity, float& outDistance);
    RendererVisibility SetupBigBuildingVisibility(std::int32_t entity, float& outDistance);

    const std::vector<RenderEntity>& Entities() const { return entities_; }
    const std::vector<RenderModel>& Models() const { return models_; }
    RenderEntity& Entity(std::int32_t index) { return entities_[static_cast<std::size_t>(index)]; }
    RenderModel& Model(std::int32_t index) { return models_[static_cast<std::size_t>(index)]; }
    const RenderLists& Lists() const { return lists_; }

private:
    RendererVisibility SetupMapEntityVisibility(std::int32_t entity, float distance, bool timeInRange);
    void AddEntityToRenderList(std::int32_t entity, float distance);
    void AddToLodRenderList(std::int32_t entity, float distance);
    void ProcessLodRenderLists();
    void PreRender();
    void BeginScan(const RendererInputs& inputs);
    void ScanSectorEntity(std::int32_t index, bool nearCamera, bool gated);
    void ScanBigBuilding(std::int32_t index, bool nearCamera, bool gated);
    bool IsOnScreen(const RenderEntity& entity) const;
    // CEntity::IsEntityOccluded (0x71FAE0) with RendererInputs::occlusion.
    bool IsOccluded(const RenderEntity& entity) const;
    bool InCurrentArea(const RenderEntity& entity) const;
    float CameraDistance(const Vector3& position) const;
    // The alpha the visibility rules read: the model's (the exe) or the entity's (entityFade).
    std::uint8_t Alpha(std::int32_t entity) const;
    // CalculateFadingAtomicAlpha's distance factor (drawRadius + 20 - distance) / fading, unclamped.
    float DistanceFade(std::int32_t entity, float distance) const;
    // RendererInputs::entityReach applied to an entity (bug 291; with an SA LOD: the LOD chain).
    float ExtendedRadius(std::int32_t entity, float drawRadius, float farClipRadius) const;
    // entityFade bookkeeping: the entity is drawn by this list, or kept (off screen, or a LOD its
    // opaque children replace) with its alpha as it is.
    void MarkListed(std::int32_t entity);
    void MarkKept(std::int32_t entity, bool culled);
    void FadeOutDropped();
    void CreateRwObject(RenderEntity& entity);
    void DeleteRwObject(RenderEntity& entity);

    std::vector<RenderModel> models_;
    std::vector<RenderEntity> entities_;
    std::vector<std::int32_t> normalOrder_;
    std::vector<std::int32_t> bigBuildingOrder_;
    std::vector<RenderListEntry> lodRenderList_;
    RenderLists lists_;
    RendererInputs inputs_;
    RwObjectListener* listener_{};
    // RendererInputs::entityFade state per entity (not in the executable).
    struct EntityFadeState {
        std::uint32_t stamp{};   // the list that last drew or kept the entity
        std::uint8_t alpha{};
        bool listed{};           // drawn (not only kept) by the list of stamp
        bool culled{};           // kept because it was off screen
        bool fadingOut{};
        float distanceFade{1.0f}; // the clamped distance factor it was last drawn with
        std::uint32_t seenTick{}; // fadeTick_ of the list that last drew or kept it
    };
    std::vector<EntityFadeState> fades_;
    std::vector<std::int32_t> fadeTracked_;  // entities drawn or kept by the previous list
    std::vector<std::int32_t> fadeCurrent_;  // the same for this list
    std::uint32_t listStamp_{};
    std::uint32_t fadeTick_{};  // 30 FPS frames counted by the lists (RendererInputs::alphaFrames)
    bool ordersDirty_{};
    bool loadingPriority_{};
    mutable std::int32_t occludedCount_{};
};

}

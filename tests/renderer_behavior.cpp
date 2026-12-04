#include "WorldRenderer.h"

#include "Occlusion.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of CRenderer,
// CVisibilityPlugins::CalculateFadingAtomicAlpha and CCamera::IsSphereVisible.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Contains(const std::vector<std::int32_t>& list, std::int32_t value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

bool ContainsEntry(const std::vector<sa::RenderListEntry>& list, std::int32_t value) {
    return std::any_of(list.begin(), list.end(), [&](const auto& entry) { return entry.entity == value; });
}

bool Drawn(const sa::RenderLists& lists, std::int32_t entity) {
    return Contains(lists.visibleEntities, entity) || Contains(lists.visibleLods, entity) ||
        ContainsEntry(lists.alphaEntities, entity) || ContainsEntry(lists.alphaUnderwaterEntities, entity);
}

// A camera on the -y side of the origin looking along +y.
sa::RendererInputs CameraAt(float y, float farClip = 800.0f) {
    sa::RendererInputs in;
    in.camera = sa::CameraFrustum::Make({0, y, 10}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 70.0f, 640, 480, 0.1f, farClip);
    in.farClipPlane = farClip;
    in.lodDistMultiplier = 1.0f;
    in.lowLodDistScale = 1.0f;
    in.clockHours = 12;
    return in;
}

void Frustum() {
    const auto camera = sa::CameraFrustum::Make({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 70.0f, 640, 480, 0.5f, 100.0f);
    Check(camera.IsSphereVisible({0, 50, 0}, 1), "a sphere ahead is visible");
    Check(!camera.IsSphereVisible({0, -5, 0}, 1), "a sphere behind is not visible");
    Check(camera.IsSphereVisible({0, -0.5f, 0}, 1.5f), "a sphere crossing the near plane is visible");
    Check(!camera.IsSphereVisible({0, 102, 0}, 1), "a sphere past the far plane is not visible");
    Check(camera.IsSphereVisible({0, 100.5f, 0}, 1), "a sphere crossing the far plane is visible");
    Check(!camera.IsSphereVisible({60, 50, 0}, 1), "a sphere far to the right is not visible");
    Check(camera.IsSphereVisible({34, 50, 0}, 1), "a sphere inside the 35 degree half angle is visible");
    Check(!camera.IsSphereVisible({0, 50, 40}, 1), "a sphere far above is not visible");
    // The vertical normals are the horizontal ones scaled by height/width, not unit length.
    Check(camera.Normal(2).y == -(0.75f * -camera.Normal(0).y), "vertical normals use the screen ratio");
}

void Multipliers() {
    Check(sa::LodDistanceMultiplier(70.0f, 1.2f) == 1.2f, "70 degree FOV at the default draw distance");
    Check(sa::LodDistanceMultiplier(35.0f, 1.0f) == 2.0f, "a narrower FOV draws further");
    Check(sa::LodDistanceMultiplier(35.0f, 1.2f, true) == 1.2f, "the cutscene case fixes the base at 1");
    Check(sa::LowLodDistanceScale(true, 50.0f, 1.0f) == 1.0f, "no low LOD scale below 80 m");
    Check(sa::LowLodDistanceScale(true, 165.0f, 1.0f) == 0.5f * (2.2f - 1.0f) + 1.0f, "half way to 250 m");
    Check(sa::LowLodDistanceScale(true, 1000.0f, 1.0f) == 2.2f, "the scale stops at 2.2");
    Check(sa::LowLodDistanceScale(false, 1000.0f, 2.0f) == 2.0f, "without the player only the timecycle applies");
    Check(sa::LowLodDistanceScale(true, 165.0f, 2.0f) == 2.0f * (0.5f * (2.2f - 1.0f) + 1.0f),
          "the timecycle multiplier scales the height scale");
}

struct Block {
    sa::WorldRenderer renderer;
    std::int32_t lod{};
    std::int32_t first{};
    std::int32_t second{};
};

// One LOD at the origin with two 100 m high-detail children next to it.
void MakeBlock(Block& block, int children) {
    sa::RenderModel detail;
    detail.drawDistance = 100.0f;
    detail.boundRadius = 5.0f;
    sa::RenderModel far;
    far.drawDistance = 1000.0f;
    far.boundRadius = 20.0f;
    const auto detailModel = block.renderer.AddModel(detail);
    const auto detailModel2 = block.renderer.AddModel(detail);
    const auto farModel = block.renderer.AddModel(far);
    sa::RenderEntity lod;
    lod.model = farModel;
    block.lod = block.renderer.AddEntity(lod);
    sa::RenderEntity child;
    child.model = detailModel;
    child.lod = block.lod;
    child.position = {-5, 0, 0};
    block.first = block.renderer.AddEntity(child);
    child.model = detailModel2;
    child.position = {5, 0, 0};
    block.second = children > 1 ? block.renderer.AddEntity(child) : -1;
    block.renderer.SetupLods(1.0f);
}

void HighDetailAndLod() {
    Block block;
    MakeBlock(block, 2);
    auto& r = block.renderer;
    Check(r.Entities()[block.lod].bigBuilding, "an entity with LOD children is a big building");
    Check(!r.Entities()[block.first].bigBuilding, "a 100 m child is not a big building");
    Check(r.Entities()[block.lod].numLodChildren == 2, "AddLodChild counts both children");

    auto lists = r.ConstructRenderList(CameraAt(-500.0f));
    Check(Drawn(lists, block.lod) && !Drawn(lists, block.first) && !Drawn(lists, block.second),
          "far away only the LOD is drawn");
    Check(Contains(lists.visibleLods, block.lod), "a drawn LOD with children goes to the LOD list");
    Check(r.Entities()[block.lod].displayedSuperLowLod, "the LOD records that it was displayed");

    lists = r.ConstructRenderList(CameraAt(-50.0f));
    Check(!Drawn(lists, block.lod), "with every child drawn the LOD is hidden");
    Check(Contains(lists.visibleEntities, block.first) && Contains(lists.visibleEntities, block.second),
          "close up both children are drawn opaque");
    // ProcessLodRenderLists drops a LOD whose children all rendered without clearing
    // m_bDisplayedSuperLowLOD; only the partly-rendered case clears it.
    Check(r.Entities()[block.lod].displayedSuperLowLod, "a fully replaced LOD keeps its displayed flag");
    Check(r.Entities()[block.lod].numLodChildrenRendered == 0, "the rendered counter is reset");

    // Distance is measured to the LOD position. 105 m is inside the 20 m fade band of a
    // 100 m model: the child fades and does not count as rendered, so the LOD stays.
    lists = r.ConstructRenderList(CameraAt(-105.0f));
    const float distance = std::sqrt(10.0f * 10.0f + 105.0f * 105.0f);
    Check(ContainsEntry(lists.alphaEntities, block.first), "a child in the fade band is in the sorted alpha list");
    Check(r.Entities()[block.first].distanceFade, "the fading child has distance fade set");
    Check(Drawn(lists, block.lod), "the LOD is drawn under fading children");
    const auto alpha = r.FadingAlpha(block.first, distance);
    Check(alpha == static_cast<std::int32_t>(255.0f * ((100.0f + 20.0f - distance) / 20.0f)),
          "fading alpha falls linearly over 20 m past the draw distance");

    lists = r.ConstructRenderList(CameraAt(-130.0f));
    Check(!Drawn(lists, block.first) && Drawn(lists, block.lod), "past the fade band only the LOD is drawn");
}

// SetupEntityVisibility (0x554230): beyond kMaxLodDistance (300 m) an HD model with a larger
// draw radius is moved out by (radius - 300), so it never draws past 300 m (the exe).
// RendererInputs::hdMaxDistance (a deviation of the Unreal host) raises that reach.
void HdReach() {
    Block block;
    MakeBlock(block, 1);
    auto& r = block.renderer;
    auto in = CameraAt(-400.0f);
    in.lodDistMultiplier = 5.0f; // the child's draw radius is 500 m
    in.alphaFrames = 16;
    auto lists = r.ConstructRenderList(in);
    Check(!Drawn(lists, block.first) && Drawn(lists, block.lod), "exe: a 500 m HD model at 400 m is not drawn, its LOD is");
    in.hdMaxDistance = 600.0f;
    for (int frame = 0; frame < 3; ++frame) lists = r.ConstructRenderList(in);
    Check(Drawn(lists, block.first) && !Drawn(lists, block.lod), "HD reach 600 m: the HD model at 400 m replaces its LOD");
    in.camera = CameraAt(-590.0f).camera;
    lists = r.ConstructRenderList(in);
    Check(!Drawn(lists, block.first) && Drawn(lists, block.lod), "HD reach 600 m: at 590 m beyond its 500 m radius only the LOD");
    in.lodDistMultiplier = 10.0f; // 1000 m
    in.camera = CameraAt(-620.0f).camera;
    lists = r.ConstructRenderList(in);
    Check(!Drawn(lists, block.first) && Drawn(lists, block.lod), "HD reach 600 m: a 1000 m model at 620 m is past the reach");
}

void SingleChild() {
    Block block;
    MakeBlock(block, 1);
    auto& r = block.renderer;
    const auto lists = r.ConstructRenderList(CameraAt(-50.0f));
    // The child is scanned first, counts itself on the LOD and is drawn directly; the
    // LOD then sees the count, resets it and asks to be streamed instead of drawing.
    Check(Contains(lists.visibleEntities, block.first), "a single child is drawn directly");
    Check(!Drawn(lists, block.lod), "a single-child LOD hides in the same frame");
    Check(Contains(lists.streamRequests, r.Entities()[block.lod].model), "the hidden LOD is a stream request");
    Check(r.Entities()[block.lod].numLodChildrenRendered == 0, "a single-child LOD resets its count");
}

// CFileLoader::LoadScene (0x5B5293): a single-child LOD culls with its child's collision model.
void LodSharesChildCollision() {
    sa::WorldRenderer r;
    sa::RenderModel lodModel;          // LOD models carry no collision of their own
    lodModel.drawDistance = 1000.0f;
    sa::RenderModel detail;
    detail.drawDistance = 100.0f;
    detail.boundRadius = 30.0f;
    detail.boundCentre = {10, 0, 5};
    detail.hasColModel = true;
    const auto lodId = r.AddModel(lodModel);
    const auto detailId = r.AddModel(detail);
    sa::RenderEntity lod;
    lod.model = lodId;
    lod.numLodChildren = 1;            // the full map's count
    const auto lodEntity = r.AddEntity(lod);
    sa::RenderEntity child;
    child.model = detailId;
    child.lod = lodEntity;
    child.underwater = true;
    r.AddEntity(child);
    r.SetupLods(1.0f, false);
    const auto& shared = r.Models()[static_cast<std::size_t>(lodId)];
    Check(shared.hasColModel && shared.boundRadius == 30.0f && shared.boundCentre.x == 10.0f && shared.boundCentre.z == 5.0f,
          "a single-child LOD takes the child's bounding sphere");
    Check(r.Entities()[lodEntity].underwater, "and its underwater flag");

    sa::WorldRenderer two;
    const auto twoLod = two.AddModel(lodModel);
    const auto twoDetail = two.AddModel(detail);
    lod.model = twoLod;
    lod.numLodChildren = 2;
    const auto twoLodEntity = two.AddEntity(lod);
    child.model = twoDetail;
    child.lod = twoLodEntity;
    two.AddEntity(child);
    two.SetupLods(1.0f, false);
    Check(!two.Models()[static_cast<std::size_t>(twoLod)].hasColModel && two.Models()[static_cast<std::size_t>(twoLod)].boundRadius == 0.0f,
          "a LOD with more children keeps its own collision");
}

void StreamedFadeIn() {
    Block block;
    MakeBlock(block, 2);
    auto& r = block.renderer;
    r.ConstructRenderList(CameraAt(-500.0f));
    // A freshly streamed model starts transparent (CStreaming sets alpha 0).
    r.Model(r.Entities()[block.first].model).alpha = 0;
    int frames = 0;
    bool lodDrawn = true;
    while (lodDrawn && frames < 40) {
        const auto lists = r.ConstructRenderList(CameraAt(-50.0f));
        lodDrawn = Drawn(lists, block.lod);
        if (lodDrawn) {
            Check(ContainsEntry(lists.alphaEntities, block.first), "a fading-in child is in the alpha list");
        }
        ++frames;
    }
    // Alpha rises by 16 per frame from 0 and snaps to 255 at 240: 16 frames, then the
    // next frame sees an opaque child.
    Check(frames == 17, "the LOD stays until the streamed child is opaque");
    Check(r.Models()[r.Entities()[block.first].model].alpha == 255, "the model alpha ends at 255");
}

void CulledChildKeepsLod() {
    Block block;
    MakeBlock(block, 2);
    auto& r = block.renderer;
    // Looking away: the children are culled and do not count, so the LOD is drawn if it is
    // on screen. Point the camera so only the LOD bounding sphere is in view.
    auto in = CameraAt(-50.0f);
    in.camera = sa::CameraFrustum::Make({24, -50, 10}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 20.0f, 640, 480, 0.1f, 800.0f);
    const auto lists = r.ConstructRenderList(in);
    Check(!Drawn(lists, block.first) && !Drawn(lists, block.second), "off-screen children are culled");
    Check(Drawn(lists, block.lod), "the LOD is drawn when no child is rendered");
}

void Rules() {
    sa::WorldRenderer r;
    sa::RenderModel tiny;
    tiny.drawDistance = 1.5f;
    sa::RenderModel tall;
    tall.drawDistance = 400.0f;
    tall.boundRadius = 10.0f;
    sa::RenderModel timed;
    timed.drawDistance = 100.0f;
    timed.boundRadius = 5.0f;
    timed.timed = true;
    timed.timeOn = 20;
    timed.timeOff = 6;
    const auto tinyModel = r.AddModel(tiny);
    const auto tallModel = r.AddModel(tall);
    const auto timedModel = r.AddModel(timed);
    sa::RenderEntity entity;
    entity.model = tinyModel;
    const auto tinyEntity = r.AddEntity(entity);
    entity.model = tallModel;
    entity.position = {0, 0, 0};
    const auto tallEntity = r.AddEntity(entity);
    entity.model = timedModel;
    const auto timedEntity = r.AddEntity(entity);
    entity.model = timedModel;
    entity.areaCode = 3;
    const auto interior = r.AddEntity(entity);
    r.SetupLods(1.0f);
    Check(!r.Entities()[tinyEntity].visible, "a draw distance below 2 hides the building");
    Check(r.Entities()[tallEntity].bigBuilding, "400 m times the load multiplier is a big building");

    auto in = CameraAt(-50.0f);
    auto lists = r.ConstructRenderList(in);
    Check(!Drawn(lists, tinyEntity), "an invisible building is not drawn");
    Check(!Drawn(lists, timedEntity), "a timed model without a partner is hidden out of its hours");
    Check(!r.Entities()[timedEntity].hasRwObject, "the timed model deletes its RW object");
    in.clockHours = 22;
    lists = r.ConstructRenderList(in);
    Check(Drawn(lists, timedEntity), "a timed model is drawn inside its hours across midnight");
    Check(!Drawn(lists, interior), "an interior entity is not drawn outside");

    // Past 300 m a model whose LOD radius is above 300 m gets the radius excess added
    // to its distance while within radius + 20 m.
    float distance = 0.0f;
    sa::WorldRenderer far;
    sa::RenderModel normal;
    normal.drawDistance = 280.0f;
    normal.boundRadius = 5.0f;
    const auto normalModel = far.AddModel(normal);
    sa::RenderEntity placed;
    placed.model = normalModel;
    placed.position = {0, 0, 10};
    const auto placedEntity = far.AddEntity(placed);
    far.SetupLods(1.0f);
    auto farIn = CameraAt(-310.0f);
    farIn.lodDistMultiplier = 1.2f;
    far.ConstructRenderList(farIn);
    far.SetupEntityVisibility(placedEntity, distance);
    Check(distance == 1.2f * 280.0f - 300.0f + 310.0f, "the 300 m distance extension");
}

}

// Bug 291 (not in the exe): RendererInputs::entityReach raises the draw radius of an entity
// without an SA LOD, capped by the far clip radius; 0 or no array keeps its own.
void EntityReach() {
    sa::WorldRenderer r;
    sa::RenderModel palm;
    palm.drawDistance = 100.0f;
    palm.boundRadius = 5.0f;
    const auto model = r.AddModel(palm);
    sa::RenderEntity e;
    e.model = model;
    const auto index = r.AddEntity(e);
    r.SetupLods(1.0f);
    std::vector<float> reach(1, 0.0f);

    auto in = CameraAt(-300.0f);
    Check(!Drawn(r.ConstructRenderList(in), index), "reach: own radius, not drawn at 300 m");
    in.entityReach = reach.data();
    in.entityReachCount = reach.size();
    Check(!Drawn(r.ConstructRenderList(in), index), "reach: 0 keeps the own radius");
    reach[0] = 400.0f;
    auto lists = r.ConstructRenderList(in);
    Check(Contains(lists.visibleEntities, index), "reach: drawn opaque at 300 m inside a 400 m reach");
    in = CameraAt(-410.0f);
    in.entityReach = reach.data();
    in.entityReachCount = reach.size();
    lists = r.ConstructRenderList(in);
    Check(ContainsEntry(lists.alphaEntities, index), "reach: fades past the reach");
    const float distance = std::sqrt(410.0f * 410.0f + 10.0f * 10.0f);
    Check(r.FadingAlpha(index, distance) == static_cast<std::int32_t>(255.0f * ((400.0f + 20.0f - distance) / 20.0f)),
          "reach: the 20 m fade of the model, past the reach");
    in = CameraAt(-300.0f, 200.0f);
    in.entityReach = reach.data();
    in.entityReachCount = reach.size();
    Check(!Drawn(r.ConstructRenderList(in), index), "reach: capped by the far clip radius");
    in = CameraAt(-300.0f, 350.0f);
    in.entityReach = reach.data();
    in.entityReachCount = reach.size();
    Check(Drawn(r.ConstructRenderList(in), index), "reach: drawn inside a 350 m far plane");
    Check(r.FadingAlpha(index, 370.0f) == static_cast<std::int32_t>(255.0f * ((355.0f + 20.0f - 370.0f) / 20.0f)),
          "reach: the radius is capped at the far clip radius (350 + 5 m)");
    in = CameraAt(-300.0f);
    in.entityReach = reach.data();
    in.entityReachCount = 0;
    Check(!Drawn(r.ConstructRenderList(in), index), "reach: a slot past the count keeps its own");
}

// The LOD chain (not in the exe, docs/notes/world-slod.ru.md): an entity with an SA LOD keeps
// the reach RendererInputs::entityReach gives it, so the HD children are drawn and the LOD is
// hidden by the exe's own rules (numLodChildrenRendered); without a reach the exe's swap stays.
void EntityReachWithLod() {
    Block block;
    MakeBlock(block, 2);
    auto& r = block.renderer;
    std::vector<float> reach(r.Entities().size(), 0.0f);
    auto in = CameraAt(-300.0f);
    auto lists = r.ConstructRenderList(in);
    Check(Drawn(lists, block.lod) && !Drawn(lists, block.first), "chain: without a reach the LOD is drawn at 300 m");
    reach[static_cast<std::size_t>(block.first)] = 400.0f;
    reach[static_cast<std::size_t>(block.second)] = 400.0f;
    in.entityReach = reach.data();
    in.entityReachCount = reach.size();
    lists = r.ConstructRenderList(in);
    Check(Contains(lists.visibleEntities, block.first) && Contains(lists.visibleEntities, block.second),
          "chain: children inside their 400 m reach are drawn opaque");
    Check(!Drawn(lists, block.lod), "chain: their LOD is hidden by the exe's rule");
    // Measured from the LOD's position (the exe's distance for a child), 410 m is in the 20 m fade.
    in = CameraAt(-410.0f);
    in.entityReach = reach.data();
    in.entityReachCount = reach.size();
    lists = r.ConstructRenderList(in);
    Check(ContainsEntry(lists.alphaEntities, block.first), "chain: a child fades past its reach");
    const float distance = std::sqrt(5.0f * 5.0f + 410.0f * 410.0f);
    Check(r.FadingAlpha(block.first, 410.0f) == static_cast<std::int32_t>(255.0f * ((400.0f + 20.0f - 410.0f) / 20.0f)),
          "chain: the fade of a child uses its reach");
    (void)distance;
}

// COcclusion (docs/notes/occlusion.ru.md): a 60 m wide, 40 m high wall 50 m ahead hides an entity
// behind it from the lists (CEntity::IsEntityOccluded makes it count as off the screen), not one
// in front of it; without RendererInputs::occlusion both are drawn.
void Occluded() {
    sa::WorldRenderer r;
    sa::RenderModel model;
    model.drawDistance = 300.0f;
    model.boundRadius = 3.0f;
    model.boxMin = {-2, -2, -2};
    model.boxMax = {2, 2, 2};
    const auto m = r.AddModel(model);
    sa::RenderEntity entity;
    entity.model = m;
    entity.position = {0, 40, 10};
    const auto behind = r.AddEntity(entity);
    entity.position = {0, -20, 10};
    const auto before = r.AddEntity(entity);
    r.SetupLods(1.0f);

    sa::Occlusion occlusion;
    occlusion.Init();
    occlusion.AddOne(0, 0, 10, 60, 2, 40, 0, 0, 0, 0, false);
    Check(occlusion.Occluders().size() == 1 && occlusion.FarAwayList() == 0, "AddOne puts the wall in the far list");
    occlusion.AddOne(0, 0, 10, 0.5f, 0.5f, 40, 0, 0, 0, 0, false);
    Check(occlusion.Occluders().size() == 1, "a box with two sides under a metre is dropped");

    auto in = CameraAt(-50.0f);
    in.occlusion = &occlusion;
    occlusion.ProcessBeforeRendering(sa::OcclusionCamera::Make({0, -50, 10}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 70.0f,
                                                               640, 480),
                                     0);
    Check(occlusion.NearbyList() == 0 && occlusion.FarAwayList() == -1, "the wall within 250 m moves to the near list");
    Check(occlusion.NumActiveOccluders() == 1, "the wall ahead becomes active");
    auto lists = r.ConstructRenderList(in);
    Check(!Drawn(lists, behind), "the entity behind the wall is hidden");
    Check(Drawn(lists, before), "the entity in front of the wall is drawn");
    Check(r.OccludedCount() >= 1, "the list counts the occluded entity");

    // An interior (currArea != 0) uses only the interior occluders: none here.
    occlusion.ProcessBeforeRendering(sa::OcclusionCamera::Make({0, -50, 10}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 70.0f,
                                                               640, 480),
                                     1);
    Check(occlusion.NumActiveOccluders() == 0, "in an interior the open-air wall is not active");

    in.occlusion = nullptr;
    lists = r.ConstructRenderList(in);
    Check(Drawn(lists, behind) && Drawn(lists, before), "without COcclusion both are drawn");

    // Looking away, the wall is behind the camera and nothing is active.
    occlusion.ProcessBeforeRendering(sa::OcclusionCamera::Make({0, -50, 10}, {-1, 0, 0}, {0, -1, 0}, {0, 0, 1}, 70.0f,
                                                               640, 480),
                                     0);
    Check(occlusion.NumActiveOccluders() == 0, "a wall behind the camera is not active");
}

int main() {
    Frustum();
    Occluded();
    Multipliers();
    HighDetailAndLod();
    SingleChild();
    HdReach();
    LodSharesChildCollision();
    StreamedFadeIn();
    CulledChildKeepsLod();
    Rules();
    EntityReach();
    EntityReachWithLod();
    if (failures) {
        std::cerr << failures << " renderer checks failed\n";
        return 1;
    }
    std::cout << "renderer behavior OK\n";
    return 0;
}

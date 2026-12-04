#include "WorldRenderer.h"

#include "Occlusion.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float kMaxFadingDistance = 20.0f;   // 0x858BA4
constexpr float kMaxLowLodDistance = 150.0f;  // 0x858A28
constexpr float kMaxLodDistance = 300.0f;     // 0x858FD8
constexpr float kMaxStreamingDistance = 50.0f; // 0x858B40
constexpr float kOneFifteenth = std::bit_cast<float>(0x3D888889u); // 0x863E0C
constexpr float kHalfDegreeToRadian = std::bit_cast<float>(0x3C0EF921u); // 0x8631D8, 3.1415/360, not pi/360
constexpr float kLowLodCameraHeight = 80.0f;  // 0x8CD808
constexpr float kLowLodTopHeight = 250.0f;    // 0x8CD80C
constexpr float kLowLodMaxScale = 2.2f;       // 0x8CD810
constexpr std::size_t kAlphaEntityCapacity = 200;
constexpr std::size_t kAlphaUnderwaterCapacity = 100;
constexpr std::int8_t kCannotRenderChildren = static_cast<std::int8_t>(0x80);
constexpr std::uint8_t kAreaEverywhere = 13;

float Min(float left, float right) { return left < right ? left : right; }

bool IsTimeInRange(std::uint8_t hours, std::uint8_t from, std::uint8_t to) {
    return from > to ? hours >= from || hours < to : hours >= from && hours < to;
}

// The operation order of the distance at 0x5545C0: (z*z + y*y) + x*x.
float Distance(const Vector3& from, const Vector3& to) {
    const float x = to.x - from.x;
    const float y = to.y - from.y;
    const float z = to.z - from.z;
    return std::sqrt(z * z + y * y + x * x);
}

void InsertSorted(std::vector<RenderListEntry>& list, std::size_t capacity, RenderListEntry entry, bool& inserted) {
    if (list.size() >= capacity) {
        inserted = false;
        return;
    }
    auto position = list.begin();
    while (position != list.end() && position->distance <= entry.distance) {
        ++position;
    }
    list.insert(position, entry);
    inserted = true;
}

}

CameraFrustum CameraFrustum::Make(const Vector3& position, const Vector3& right, const Vector3& forward,
                                  const Vector3& up, float fovDegrees, std::int32_t screenWidth,
                                  std::int32_t screenHeight, float nearPlane, float farPlane) {
    CameraFrustum frustum;
    frustum.position_ = position;
    // The inverse of an orthonormal camera matrix: transposed rotation and -R^T * position.
    frustum.inverseRight_ = {right.x, forward.x, up.x};
    frustum.inverseForward_ = {right.y, forward.y, up.y};
    frustum.inverseUp_ = {right.z, forward.z, up.z};
    frustum.inversePosition_ = {
        -(position.x * right.x + position.y * right.y + position.z * right.z),
        -(position.x * forward.x + position.y * forward.y + position.z * forward.z),
        -(position.x * up.x + position.y * up.y + position.z * up.z)};
    const float angle = fovDegrees * kHalfDegreeToRadian;
    const float c = static_cast<float>(std::cos(static_cast<double>(angle)));
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    const float ratio = static_cast<float>(screenHeight) / static_cast<float>(screenWidth);
    frustum.normals_[0] = {c, -s, 0.0f};
    frustum.normals_[1] = {-c, -s, 0.0f};
    frustum.normals_[2] = {0.0f, -(ratio * s), -(ratio * c)};
    frustum.normals_[3] = {0.0f, -(ratio * s), ratio * c};
    frustum.right_ = right;
    frustum.forward_ = forward;
    frustum.up_ = up;
    frustum.viewWindowX_ = static_cast<float>(std::tan(static_cast<double>(angle)));
    frustum.viewWindowY_ = frustum.viewWindowX_ * ratio;
    frustum.near_ = nearPlane;
    frustum.far_ = farPlane;
    return frustum;
}

Vector3 CameraFrustum::ToCamera(const Vector3& p) const {
    // RwV3dTransformPoints with the inverse matrix.
    return {p.x * inverseRight_.x + p.y * inverseForward_.x + p.z * inverseUp_.x + inversePosition_.x,
            p.x * inverseRight_.y + p.y * inverseForward_.y + p.z * inverseUp_.y + inversePosition_.y,
            p.x * inverseRight_.z + p.y * inverseForward_.z + p.z * inverseUp_.z + inversePosition_.z};
}

bool CameraFrustum::IsSphereVisible(const Vector3& centre, float radius) const {
    const Vector3 p = ToCamera(centre);
    if (p.y + radius < near_) {
        return false;
    }
    if (p.y - radius > far_) {
        return false;
    }
    if (p.x * normals_[0].x + p.y * normals_[0].y > radius) {
        return false;
    }
    if (p.x * normals_[1].x + p.y * normals_[1].y > radius) {
        return false;
    }
    if (p.z * normals_[2].z + p.y * normals_[2].y > radius) {
        return false;
    }
    return !(p.z * normals_[3].z + p.y * normals_[3].y > radius);
}

float LodDistanceMultiplier(float fovDegrees, float lodDistScale, bool cutsceneFixed) {
    const float base = cutsceneFixed ? 1.0f : 70.0f / fovDegrees;
    return lodDistScale * base;
}

float LowLodDistanceScale(bool playerInNormalWorld, float cameraZ, float timecycleLodDistMult) {
    float scale = 1.0f;
    if (playerInNormalWorld && cameraZ > kLowLodCameraHeight) {
        float t = (cameraZ - kLowLodCameraHeight) / (kLowLodTopHeight - kLowLodCameraHeight);
        if (t > 1.0f) {
            t = 1.0f;
        }
        scale = t * (kLowLodMaxScale - 1.0f) + 1.0f;
    }
    return timecycleLodDistMult * scale;
}

std::int32_t WorldRenderer::AddModel(const RenderModel& model) {
    models_.push_back(model);
    return static_cast<std::int32_t>(models_.size() - 1);
}

std::int32_t WorldRenderer::AddEntity(const RenderEntity& entity) {
    entities_.push_back(entity);
    fades_.emplace_back();
    auto& added = entities_.back();
    // CFileLoader::LoadObjectInstance (0x5381BE): draw distance below 2 hides a building.
    if (models_[static_cast<std::size_t>(added.model)].drawDistance < 2.0f) {
        added.visible = false;
    }
    ordersDirty_ = true;
    return static_cast<std::int32_t>(entities_.size() - 1);
}

void WorldRenderer::SetupLods(float lodDistMultiplierAtLoad, bool countLodChildren) {
    for (auto& entity : entities_) {
        if (countLodChildren && entity.lod >= 0) {
            entities_[static_cast<std::size_t>(entity.lod)].numLodChildren++;
        }
    }
    normalOrder_.clear();
    bigBuildingOrder_.clear();
    for (std::size_t index = 0; index < entities_.size(); ++index) {
        auto& entity = entities_[index];
        const auto& model = models_[static_cast<std::size_t>(entity.model)];
        if (entity.numLodChildren > 0 || lodDistMultiplierAtLoad * model.drawDistance > kMaxLodDistance) {
            entity.bigBuilding = true;
        }
        (entity.bigBuilding ? bigBuildingOrder_ : normalOrder_).push_back(static_cast<std::int32_t>(index));
        if (entity.lod < 0) {
            continue;
        }
        auto& lod = entities_[static_cast<std::size_t>(entity.lod)];
        if (lod.numLodChildren == 1) {
            lod.underwater = lod.underwater || entity.underwater;
            auto& lodModel = models_[static_cast<std::size_t>(lod.model)];
            if (model.hasColModel) {
                // DeleteCollisionModel, then SetColModel(child's, false): the LOD model shares it.
                lodModel.boundRadius = model.boundRadius;
                lodModel.boundCentre = model.boundCentre;
                lodModel.boxMin = model.boxMin;
                lodModel.boxMax = model.boxMax;
                lodModel.hasColModel = true;
            }
        }
    }
    ordersDirty_ = false;
}

bool WorldRenderer::InCurrentArea(const RenderEntity& entity) const {
    return entity.areaCode == inputs_.currArea || entity.areaCode == kAreaEverywhere;
}

bool WorldRenderer::IsOnScreen(const RenderEntity& entity) const {
    // CEntity::GetIsOnScreen (0x534540): the world-space bounding sphere.
    const auto& model = models_[static_cast<std::size_t>(entity.model)];
    const Vector3& c = model.boundCentre;
    const Vector3 centre{entity.right.x * c.x + entity.forward.x * c.y + entity.up.x * c.z + entity.position.x,
                         entity.right.y * c.x + entity.forward.y * c.y + entity.up.y * c.z + entity.position.y,
                         entity.right.z * c.x + entity.forward.z * c.y + entity.up.z * c.z + entity.position.z};
    return inputs_.camera.IsSphereVisible(centre, model.boundRadius);
}

bool WorldRenderer::IsOccluded(const RenderEntity& entity) const {
    if (!inputs_.occlusion) {
        return false;
    }
    const auto& model = models_[static_cast<std::size_t>(entity.model)];
    Matrix matrix;
    matrix.right = entity.right;
    matrix.forward = entity.forward;
    matrix.up = entity.up;
    matrix.position = entity.position;
    const bool occluded =
        inputs_.occlusion->IsEntityOccluded(matrix, model.boundCentre, model.boundRadius, model.boxMin, model.boxMax);
    if (occluded) {
        ++occludedCount_;
    }
    return occluded;
}

float WorldRenderer::CameraDistance(const Vector3& position) const {
    return Distance(inputs_.camera.Position(), position);
}

void WorldRenderer::CreateRwObject(RenderEntity& entity) {
    // CEntity::CreateRwObject: an invisible entity gets no instance.
    if (models_[static_cast<std::size_t>(entity.model)].loaded && entity.visible && !entity.hasRwObject) {
        entity.hasRwObject = true;
        if (listener_) {
            listener_->RwObjectCreated(static_cast<std::int32_t>(&entity - entities_.data()));
        }
    }
}

void WorldRenderer::DeleteRwObject(RenderEntity& entity) {
    if (entity.hasRwObject) {
        entity.hasRwObject = false;
        if (listener_) {
            listener_->RwObjectDeleted(static_cast<std::int32_t>(&entity - entities_.data()));
        }
    }
}

void WorldRenderer::ReplaceEntity(std::int32_t index, const RenderEntity& entity) {
    auto& slot = entities_[static_cast<std::size_t>(index)];
    slot = entity;
    fades_[static_cast<std::size_t>(index)] = {};
    if (models_[static_cast<std::size_t>(slot.model)].drawDistance < 2.0f) {
        slot.visible = false;
    }
    ordersDirty_ = true;
}

void WorldRenderer::RemoveEntity(std::int32_t index) {
    entities_[static_cast<std::size_t>(index)].removed = true;
    ordersDirty_ = true;
}

void WorldRenderer::RebuildOrders() {
    normalOrder_.clear();
    bigBuildingOrder_.clear();
    for (std::size_t index = 0; index < entities_.size(); ++index) {
        if (!entities_[index].removed) {
            (entities_[index].bigBuilding ? bigBuildingOrder_ : normalOrder_).push_back(static_cast<std::int32_t>(index));
        }
    }
    ordersDirty_ = false;
}

void WorldRenderer::AddToLodRenderList(std::int32_t entity, float distance) {
    lodRenderList_.push_back({entity, distance});
}

// 0x5534B0
void WorldRenderer::AddEntityToRenderList(std::int32_t index, float distance) {
    auto& entity = entities_[static_cast<std::size_t>(index)];
    models_[static_cast<std::size_t>(entity.model)].hasBeenPreRendered = false;
    MarkListed(index);
    auto& sorted = entity.underwater ? lists_.alphaUnderwaterEntities : lists_.alphaEntities;
    // With entityFade (a deviation) many entities fade at once; one that overflowed the
    // CVisibilityPlugins list would draw opaque, so the lists take every fading entity.
    const std::size_t capacity = inputs_.entityFade ? static_cast<std::size_t>(-1)
                                 : entity.underwater ? kAlphaUnderwaterCapacity : kAlphaEntityCapacity;
    bool inserted = false;
    if (entity.distanceFade) {
        InsertSorted(sorted, capacity, {index, distance}, inserted);
        if (inserted) {
            return;
        }
    } else if (entity.drawLast) {
        InsertSorted(sorted, capacity, {index, distance}, inserted);
        if (inserted) {
            entity.distanceFade = false;
            return;
        }
    }
    if (entity.numLodChildren > 0 && !entity.underwater) {
        lists_.visibleLods.push_back(index);
    } else {
        lists_.visibleEntities.push_back(index);
    }
}

// 0x553F60
RendererVisibility WorldRenderer::SetupMapEntityVisibility(std::int32_t index, float distance, bool timeInRange) {
    auto& entity = entities_[static_cast<std::size_t>(index)];
    auto& model = models_[static_cast<std::size_t>(entity.model)];
    RenderEntity* lod = entity.lod >= 0 ? &entities_[static_cast<std::size_t>(entity.lod)] : nullptr;
    const float farClipRadius = model.boundRadius + inputs_.farClipPlane;
    const float lodRadius = inputs_.lodDistMultiplier * model.drawDistance;
    float drawRadius = lodRadius < farClipRadius ? lodRadius : farClipRadius;
    float fading = kMaxFadingDistance;
    if (!entity.tunnelTransition) {
        if ((!inputs_.renderTunnels && entity.tunnel) || (!inputs_.renderOutsideTunnels && !entity.tunnel)) {
            return RendererVisibility::Invisible;
        }
    }
    if (!lod) {
        const float drawDistance = model.drawDistance < drawRadius ? model.drawDistance : drawRadius;
        if (drawDistance > kMaxLowLodDistance) {
            fading = drawDistance * kOneFifteenth + 10.0f;
        }
        if (entity.bigBuilding) {
            drawRadius = inputs_.lowLodDistScale * drawRadius;
        }
        drawRadius = ExtendedRadius(index, drawRadius, farClipRadius);
    } else {
        // The LOD chain (sa::WorldHlod::SetChain, not in the exe): an HD model with an SA LOD is
        // drawn until its LOD cell replaces it. Without RendererInputs::entityReach (the exe's
        // behaviour) or with a reach of 0 the radius is the exe's.
        drawRadius = ExtendedRadius(index, drawRadius, farClipRadius);
    }
    const bool inFullRange = fading + distance - kMaxFadingDistance < drawRadius;
    if (!model.loaded) {
        if (lod && lod->numLodChildren > 1 && inFullRange) {
            AddToLodRenderList(index, distance);
            return RendererVisibility::StreamMe;
        }
    } else if (inFullRange) {
        if (!entity.hasRwObject) {
            CreateRwObject(entity);
            if (!entity.hasRwObject) {
                return RendererVisibility::Invisible;
            }
        }
        if (!entity.visible) {
            return RendererVisibility::Invisible;
        }
        // 0x5540B8: an occluded entity takes the off-screen path.
        if (!IsOnScreen(entity) || IsOccluded(entity)) {
            if (!model.hasBeenPreRendered) {
                model.alpha = 255;
            }
            model.hasBeenPreRendered = false;
            MarkKept(index, true);
            return RendererVisibility::Culled;
        }
        entity.distanceFade = Alpha(index) != 255;
        if (!lod) {
            return RendererVisibility::Visible;
        }
        if (Alpha(index) == 255) {
            lod->numLodChildrenRendered++;
        }
        if (lod->numLodChildren <= 1) {
            return RendererVisibility::Visible;
        }
        AddToLodRenderList(index, distance);
        return RendererVisibility::Invisible;
    }
    if (entity.dontStream) {
        return RendererVisibility::Invisible;
    }
    if (model.loaded && distance - kMaxFadingDistance < drawRadius) {
        if (!entity.hasRwObject) {
            CreateRwObject(entity);
            if (!entity.hasRwObject) {
                return RendererVisibility::Invisible;
            }
        }
        if (!entity.visible) {
            return RendererVisibility::Invisible;
        }
        // 0x55417F
        if (!IsOnScreen(entity) || IsOccluded(entity)) {
            if (!model.hasBeenPreRendered) {
                model.alpha = 255;
            }
            model.hasBeenPreRendered = false;
            MarkKept(index, true);
            return RendererVisibility::Invisible;
        }
        entity.distanceFade = true;
        if (lod && lod->numLodChildren > 1) {
            AddToLodRenderList(index, distance);
        } else {
            AddEntityToRenderList(index, distance);
        }
        return RendererVisibility::Invisible;
    }
    if (distance - kMaxStreamingDistance >= drawRadius || !timeInRange || !entity.visible) {
        return RendererVisibility::Invisible;
    }
    if (!entity.hasRwObject) {
        CreateRwObject(entity);
    }
    return RendererVisibility::StreamMe;
}

// 0x554230, the atomic model path.
RendererVisibility WorldRenderer::SetupEntityVisibility(std::int32_t index, float& outDistance) {
    auto& entity = entities_[static_cast<std::size_t>(index)];
    auto& model = models_[static_cast<std::size_t>(entity.model)];
    bool timeInRange = true;
    if (model.timed) {
        const bool otherLoaded = model.otherTimeModel >= 0 &&
            models_[static_cast<std::size_t>(model.otherTimeModel)].loaded;
        if (IsTimeInRange(inputs_.clockHours, model.timeOn, model.timeOff)) {
            if (otherLoaded) {
                model.alpha = 255;
                // entityFade: the _nt/_dy swap stays a cut, as in the exe.
                fades_[static_cast<std::size_t>(index)].alpha = 255;
            }
        } else {
            if (model.otherTimeModel < 0 || otherLoaded) {
                DeleteRwObject(entity);
                return RendererVisibility::Invisible;
            }
            timeInRange = false;
        }
    } else if (entity.dontStream) {
        if (!entity.hasRwObject || !entity.visible) {
            return RendererVisibility::Invisible;
        }
        // 0x5543CD
        if (!IsOnScreen(entity) || IsOccluded(entity)) {
            MarkKept(index, true);
            return RendererVisibility::Culled;
        }
        // CEntity::GetWasPostponed is false for buildings and dummies.
        return RendererVisibility::Visible;
    }
    if (!InCurrentArea(entity)) {
        return RendererVisibility::Invisible;
    }
    const Vector3& position = entity.lod >= 0 ? entities_[static_cast<std::size_t>(entity.lod)].position
                                              : entity.position;
    outDistance = CameraDistance(position);
    // kMaxLodDistance, or the raised reach of a deviation (RendererInputs::hdMaxDistance).
    const float hdMaxDistance = inputs_.hdMaxDistance;
    if (outDistance > hdMaxDistance) {
        const float drawRadius = inputs_.lodDistMultiplier * model.drawDistance;
        if (hdMaxDistance < drawRadius && drawRadius + kMaxFadingDistance > outDistance) {
            outDistance = drawRadius - hdMaxDistance + outDistance;
        }
    }
    return SetupMapEntityVisibility(index, outDistance, timeInRange);
}

// 0x554650, without the vehicle model branch.
RendererVisibility WorldRenderer::SetupBigBuildingVisibility(std::int32_t index, float& outDistance) {
    auto& entity = entities_[static_cast<std::size_t>(index)];
    auto& model = models_[static_cast<std::size_t>(entity.model)];
    if (!InCurrentArea(entity)) {
        return RendererVisibility::Invisible;
    }
    bool timeInRange = true;
    if (model.timed) {
        const bool otherLoaded = model.otherTimeModel >= 0 &&
            models_[static_cast<std::size_t>(model.otherTimeModel)].loaded;
        if (IsTimeInRange(inputs_.clockHours, model.timeOn, model.timeOff)) {
            if (otherLoaded) {
                model.alpha = 255;
                // entityFade: the _nt/_dy swap stays a cut, as in the exe.
                fades_[static_cast<std::size_t>(index)].alpha = 255;
            }
        } else {
            if (model.otherTimeModel < 0 || otherLoaded) {
                DeleteRwObject(entity);
                return RendererVisibility::Invisible;
            }
            timeInRange = false;
        }
    }
    RenderEntity* lod = entity.lod >= 0 ? &entities_[static_cast<std::size_t>(entity.lod)] : nullptr;
    outDistance = CameraDistance(lod ? lod->position : entity.position);
    if (entity.numLodChildrenRendered > 0) {
        if (lod) {
            lod->numLodChildrenRendered++;
        }
        if (entity.numLodChildren <= 1) {
            entity.numLodChildrenRendered = 0;
            MarkKept(index, false); // its opaque child replaces it
        } else {
            AddToLodRenderList(index, outDistance);
        }
        if (!entity.hasRwObject) {
            CreateRwObject(entity);
        }
        return RendererVisibility::StreamMe;
    }
    const RendererVisibility visibility = SetupMapEntityVisibility(index, outDistance, timeInRange);
    if (visibility != RendererVisibility::Visible || entity.numLodChildren <= 1) {
        return visibility;
    }
    if (lod && Alpha(index) == 255) {
        lod->numLodChildrenRendered++;
    }
    AddToLodRenderList(index, outDistance);
    return RendererVisibility::Invisible;
}

// 0x553770
void WorldRenderer::ProcessLodRenderLists() {
    constexpr std::int32_t kRemoved = -1;
    for (auto& entry : lodRenderList_) {
        if (entry.entity != kRemoved && !entities_[static_cast<std::size_t>(entry.entity)].visible) {
            entities_[static_cast<std::size_t>(entry.entity)].numLodChildrenRendered = 0;
            entry.entity = kRemoved;
        }
    }
    bool changed;
    do {
        changed = false;
        for (auto& entry : lodRenderList_) {
            if (entry.entity == kRemoved) {
                continue;
            }
            auto& entity = entities_[static_cast<std::size_t>(entry.entity)];
            if (entity.numLodChildren > 0 && entity.numLodChildrenRendered == entity.numLodChildren) {
                entity.numLodChildrenRendered = 0;
                MarkKept(entry.entity, false); // its opaque children replace it
                entry.entity = kRemoved;
                changed = true;
                continue;
            }
            if (entity.lod < 0) {
                continue;
            }
            auto& lod = entities_[static_cast<std::size_t>(entity.lod)];
            if (Alpha(entry.entity) < 255 &&
                lod.numLodChildrenRendered != kCannotRenderChildren && lod.displayedSuperLowLod) {
                lod.numLodChildrenRendered = 0;
            }
            if (!entity.hasRwObject) {
                if (lod.displayedSuperLowLod) {
                    lod.numLodChildrenRendered = kCannotRenderChildren;
                }
                entry.entity = kRemoved;
                entity.numLodChildrenRendered = 0;
                lists_.streamRequests.push_back(entity.model);
                lists_.streamRequestDistances.push_back(entry.distance);
            }
        }
    } while (changed);
    for (auto& entry : lodRenderList_) {
        if (entry.entity == kRemoved) {
            continue;
        }
        auto& entity = entities_[static_cast<std::size_t>(entry.entity)];
        if (entity.numLodChildrenRendered > 0) {
            entity.displayedSuperLowLod = false;
            entity.numLodChildrenRendered = 0;
            MarkKept(entry.entity, false);
            entry.entity = kRemoved;
        }
    }
    for (auto& entry : lodRenderList_) {
        if (entry.entity == kRemoved) {
            continue;
        }
        auto& entity = entities_[static_cast<std::size_t>(entry.entity)];
        if (entity.numLodChildrenRendered == kCannotRenderChildren || entity.numLodChildrenRendered == 0) {
            entity.displayedSuperLowLod = true;
            if (Alpha(entry.entity) != 255) {
                entity.distanceFade = true;
            }
            AddEntityToRenderList(entry.entity, entry.distance);
        }
        entity.numLodChildrenRendered = 0;
    }
}

// CRenderer::PreRender (0x553910) as far as CEntity::PreRender touches the model:
// the first visible entity of a model each frame raises its alpha by 16, once per 30 FPS frame
// (RendererInputs::alphaFrames).
void WorldRenderer::PreRender() {
    const std::int32_t frames = inputs_.alphaFrames;
    const auto preRender = [this, frames](std::int32_t index) {
        auto& model = models_[static_cast<std::size_t>(entities_[static_cast<std::size_t>(index)].model)];
        if (!model.hasBeenPreRendered) {
            model.hasBeenPreRendered = true;
            for (std::int32_t frame = 0; frame < frames && model.alpha != 255; ++frame) {
                model.alpha = model.alpha >= 239 ? 255 : static_cast<std::uint8_t>(model.alpha + 16);
            }
        }
    };
    for (const auto index : lists_.visibleLods) {
        preRender(index);
    }
    for (const auto index : lists_.visibleEntities) {
        preRender(index);
    }
    for (const auto& entry : lists_.alphaEntities) {
        preRender(entry.entity);
    }
    for (const auto& entry : lists_.alphaUnderwaterEntities) {
        preRender(entry.entity);
    }
    if (!inputs_.entityFade) {
        return;
    }
    // entityFade: the same steps on each drawn entity's own alpha, down for one fading out.
    const auto preRenderEntity = [this, frames](std::int32_t index, float distanceFade) {
        auto& state = fades_[static_cast<std::size_t>(index)];
        for (std::int32_t frame = 0; frame < frames; ++frame) {
            if (state.fadingOut) {
                state.alpha = state.alpha <= 16 ? 0 : static_cast<std::uint8_t>(state.alpha - 16);
            } else if (state.alpha != 255) {
                state.alpha = state.alpha >= 239 ? 255 : static_cast<std::uint8_t>(state.alpha + 16);
            }
        }
        if (!state.fadingOut) {
            state.distanceFade = distanceFade < 0.0f ? 0.0f : distanceFade > 1.0f ? 1.0f : distanceFade;
        }
    };
    for (const auto index : lists_.visibleLods) {
        preRenderEntity(index, 1.0f);
    }
    for (const auto index : lists_.visibleEntities) {
        preRenderEntity(index, 1.0f);
    }
    for (const auto* list : {&lists_.alphaEntities, &lists_.alphaUnderwaterEntities}) {
        for (const auto& entry : *list) {
            preRenderEntity(entry.entity, entities_[static_cast<std::size_t>(entry.entity)].distanceFade
                                              ? DistanceFade(entry.entity, entry.distance) : 1.0f);
        }
    }
}

std::uint8_t WorldRenderer::Alpha(std::int32_t index) const {
    return inputs_.entityFade ? fades_[static_cast<std::size_t>(index)].alpha
                              : models_[static_cast<std::size_t>(entities_[static_cast<std::size_t>(index)].model)].alpha;
}

void WorldRenderer::MarkListed(std::int32_t index) {
    auto& state = fades_[static_cast<std::size_t>(index)];
    if (state.stamp != listStamp_) {
        state.stamp = listStamp_;
        fadeCurrent_.push_back(index);
    }
    state.listed = true;
    state.fadingOut = false;
    state.seenTick = fadeTick_;
}

void WorldRenderer::MarkKept(std::int32_t index, bool culled) {
    auto& state = fades_[static_cast<std::size_t>(index)];
    if (state.stamp == listStamp_) {
        return; // drawn or kept already by this list
    }
    state.stamp = listStamp_;
    state.listed = false;
    state.culled = culled;
    state.fadingOut = false;
    state.seenTick = fadeTick_;
    fadeCurrent_.push_back(index);
    // Off screen the entity is ready at once, as SetupMapEntityVisibility (0x553F60) sets the
    // model's alpha to 255 there, with or without a LOD: a loaded HD model that comes into view
    // replaces its LOD at once and never fades in over it again (bug 255: turning the camera back
    // to a building 50 m away showed its LOD under the half-faded HD).
    if (culled && inputs_.entityFade) {
        state.alpha = 255;
    }
}

// entityFade: an entity the previous list drew that this one dropped while it can still be seen
// keeps being drawn, its alpha falling by 16 per 30 FPS frame, over its LOD drawn opaque at once.
// An entity off screen that this list did not scan (the camera looked away) keeps its alpha for
// RendererInputs::entityFadeHoldFrames while it stays ready to draw (bug 293). Every other entity
// no list drew or kept starts again from 0.
void WorldRenderer::FadeOutDropped() {
    for (const auto index : fadeTracked_) {
        auto& state = fades_[static_cast<std::size_t>(index)];
        if (state.stamp == listStamp_) {
            continue;
        }
        auto& entity = entities_[static_cast<std::size_t>(index)];
        const auto& model = models_[static_cast<std::size_t>(entity.model)];
        const bool ready = !entity.removed && entity.visible && entity.hasRwObject && model.loaded &&
            InCurrentArea(entity) &&
            (entity.tunnelTransition ||
             ((inputs_.renderTunnels || !entity.tunnel) && (inputs_.renderOutsideTunnels || entity.tunnel)));
        // Bug 293 (RendererInputs::entityFadeHoldFrames): drawn or kept recently enough.
        const bool inHold = inputs_.entityFadeHoldFrames > 0 &&
            fadeTick_ - state.seenTick <= static_cast<std::uint32_t>(inputs_.entityFadeHoldFrames);
        // A held entity whose bounding sphere comes into view before ScanWorld reaches its sector
        // again (a big model at the edge of a turn) fades out over its LOD like a dropped one,
        // instead of starting from 0 or waiting undrawn for the scan.
        const bool canFade = inputs_.entityFade && (state.listed || inHold) && state.alpha > 0 && ready &&
            IsOnScreen(entity);
        if (!canFade) {
            // Bug 293: off screen and unscanned, still loaded with its RW object: as the exe's
            // model alpha, its alpha stays as it was for the hold time. It is tracked meanwhile, so
            // the hold ends (alpha 0) when the time runs out or the entity stops being ready.
            const bool held = inputs_.entityFade && state.alpha > 0 && inHold && ready;
            if (held) {
                state.fadingOut = false;
                state.listed = false;
                fadeCurrent_.push_back(index); // stamp stays old: not drawn or kept by this list
                continue;
            }
            state.alpha = 0;
            state.fadingOut = false;
            state.listed = false;
            continue;
        }
        const Vector3& position = entity.lod >= 0 ? entities_[static_cast<std::size_t>(entity.lod)].position
                                                  : entity.position;
        entity.distanceFade = true;
        AddEntityToRenderList(index, CameraDistance(position));
        state.fadingOut = true;
        if (entity.lod >= 0) {
            auto& lodState = fades_[static_cast<std::size_t>(entity.lod)];
            if (lodState.stamp == listStamp_ && lodState.listed) {
                lodState.alpha = 255;
                lodState.fadingOut = false;
            }
        }
    }
    if (inputs_.entityFade && inputs_.snapEntityFades) {
        // The snap in BeginScan is for what this list draws or keeps; the rest starts from 0.
        for (std::size_t index = 0; index < fades_.size(); ++index) {
            if (fades_[index].stamp != listStamp_) {
                fades_[index].alpha = 0;
            }
        }
    }
    fadeTracked_.swap(fadeCurrent_);
    fadeCurrent_.clear();
}

void WorldRenderer::BeginScan(const RendererInputs& inputs) {
    inputs_ = inputs;
    if (ordersDirty_) {
        RebuildOrders();
    }
    if (fades_.size() < entities_.size()) {
        fades_.resize(entities_.size());
    }
    ++listStamp_;
    fadeTick_ += static_cast<std::uint32_t>(inputs_.alphaFrames > 0 ? inputs_.alphaFrames : 0);
    fadeCurrent_.clear();
    if (inputs_.entityFade && inputs_.snapEntityFades) {
        for (auto& state : fades_) {
            state.alpha = 255;
            state.fadingOut = false;
        }
    }
    lists_.visibleEntities.clear();
    lists_.visibleLods.clear();
    lists_.alphaEntities.clear();
    lists_.alphaUnderwaterEntities.clear();
    lists_.streamRequests.clear();
    lists_.streamRequestDistances.clear();
    lodRenderList_.clear();
    // ScanWorld (0x555469): ms_loadingPriority starts each scan cleared.
    loadingPriority_ = false;
    occludedCount_ = 0;
}

// The switch of ScanSectorList (0x554840) for one entity. Ungated, a StreamMe model is always
// requested (the baked levels' scan of every entity).
void WorldRenderer::ScanSectorEntity(std::int32_t index, bool nearCamera, bool gated) {
    float distance = 0.0f;
    switch (SetupEntityVisibility(index, distance)) {
    case RendererVisibility::Visible:
        AddEntityToRenderList(index, distance);
        break;
    case RendererVisibility::StreamMe: {
        if (!gated) {
            lists_.streamRequests.push_back(entities_[static_cast<std::size_t>(index)].model);
            lists_.streamRequestDistances.push_back(distance);
            break;
        }
        // 0x554955: CStreaming::ms_disableStreaming is never set here; an off-screen entity or
        // a player flying high requests nothing.
        auto& entity = entities_[static_cast<std::size_t>(index)];
        if (!IsOnScreen(entity) || inputs_.inTheSky) {
            break;
        }
        // 0x554977: an unloaded model near or ahead that COcclusion does not hide (0x55498B)
        // raises ms_loadingPriority. Away from the camera a model is requested only while
        // ms_loadingPriority is clear or no priority request waits.
        if (!models_[static_cast<std::size_t>(entity.model)].loaded && !IsOccluded(entity) && nearCamera) {
            loadingPriority_ = true;
        }
        if (!nearCamera && loadingPriority_ && inputs_.numPriorityRequests > 0) {
            break;
        }
        lists_.streamRequests.push_back(entity.model);
        lists_.streamRequestDistances.push_back(distance);
        break;
    }
    default:
        break;
    }
}

// The loop body of ScanBigBuildingList (0x554B10).
void WorldRenderer::ScanBigBuilding(std::int32_t index, bool nearCamera, bool gated) {
    float distance = 0.0f;
    switch (SetupBigBuildingVisibility(index, distance)) {
    case RendererVisibility::Visible:
        AddEntityToRenderList(index, distance + 0.01f);
        break;
    case RendererVisibility::StreamMe:
        // 0x554C1C: only a LOD sector near or ahead of the camera requests its models.
        if (!gated || nearCamera) {
            lists_.streamRequests.push_back(entities_[static_cast<std::size_t>(index)].model);
            lists_.streamRequestDistances.push_back(distance);
        }
        break;
    default:
        break;
    }
}

const RenderLists& WorldRenderer::ConstructRenderList(const RendererInputs& inputs) {
    BeginScan(inputs);
    // ScanWorld visits the normal sectors (ScanSectorList) before the LOD sectors
    // (ScanBigBuildingList).
    for (const auto index : normalOrder_) {
        ScanSectorEntity(index, true, false);
    }
    for (const auto index : bigBuildingOrder_) {
        ScanBigBuilding(index, true, false);
    }
    ProcessLodRenderLists();
    FadeOutDropped();
    PreRender();
    return lists_;
}

const RenderLists& WorldRenderer::ConstructRenderList(const RendererInputs& inputs, const std::vector<ScanEntry>& sectors,
                                                      const std::vector<ScanEntry>& bigBuildings) {
    BeginScan(inputs);
    for (const auto& entry : sectors) {
        ScanSectorEntity(entry.entity, entry.nearCamera, true);
    }
    for (const auto& entry : bigBuildings) {
        ScanBigBuilding(entry.entity, entry.nearCamera, true);
    }
    ProcessLodRenderLists();
    FadeOutDropped();
    PreRender();
    return lists_;
}


// 0x732500
float WorldRenderer::DistanceFade(std::int32_t index, float distance) const {
    // The factor of FadingAlpha below, before it is capped at 1.
    const auto& entity = entities_[static_cast<std::size_t>(index)];
    const auto& model = models_[static_cast<std::size_t>(entity.model)];
    float fading = kMaxFadingDistance;
    const float farClipRadius = model.boundRadius + inputs_.farClipPlane;
    const float lodRadius = inputs_.lodDistMultiplier * model.drawDistance;
    float drawRadius = lodRadius < farClipRadius ? lodRadius : farClipRadius;
    if (entity.lod < 0) {
        const float drawDistance = Min(model.drawDistance, drawRadius);
        if (drawDistance > kMaxLowLodDistance) {
            fading = drawDistance * kOneFifteenth + 10.0f;
        }
        if (entity.bigBuilding) {
            drawRadius = drawRadius * inputs_.lowLodDistScale;
        }
        drawRadius = ExtendedRadius(index, drawRadius, farClipRadius);
    } else {
        drawRadius = ExtendedRadius(index, drawRadius, farClipRadius); // the LOD chain, as above
    }
    return (drawRadius + kMaxFadingDistance - distance) / fading;
}

float WorldRenderer::ExtendedRadius(std::int32_t index, float drawRadius, float farClipRadius) const {
    if (!inputs_.entityReach || index < 0 || static_cast<std::size_t>(index) >= inputs_.entityReachCount) {
        return drawRadius;
    }
    const float reach = inputs_.entityReach[static_cast<std::size_t>(index)];
    if (reach <= drawRadius) {
        return drawRadius;
    }
    return reach < farClipRadius ? reach : (farClipRadius > drawRadius ? farClipRadius : drawRadius);
}

std::int32_t WorldRenderer::FadingAlpha(std::int32_t index, float distance) const {
    if (inputs_.entityFade) {
        // The entity's own alpha; one fading out keeps the distance fade it was last drawn with
        // (its draw radius may have shrunk below its distance).
        const auto& state = fades_[static_cast<std::size_t>(index)];
        float fade = state.fadingOut ? state.distanceFade : DistanceFade(index, distance);
        fade = fade < 0.0f ? 0.0f : fade > 1.0f ? 1.0f : fade;
        return static_cast<std::int32_t>(static_cast<float>(state.alpha) * fade);
    }
    const auto& entity = entities_[static_cast<std::size_t>(index)];
    const auto& model = models_[static_cast<std::size_t>(entity.model)];
    float fading = kMaxFadingDistance;
    const float farClipRadius = model.boundRadius + inputs_.farClipPlane;
    const float lodRadius = inputs_.lodDistMultiplier * model.drawDistance;
    float drawRadius = lodRadius < farClipRadius ? lodRadius : farClipRadius;
    if (entity.lod < 0) {
        const float drawDistance = Min(model.drawDistance, drawRadius);
        if (drawDistance > kMaxLowLodDistance) {
            fading = drawDistance * kOneFifteenth + 10.0f;
        }
        if (entity.bigBuilding) {
            drawRadius = drawRadius * inputs_.lowLodDistScale;
        }
        drawRadius = ExtendedRadius(index, drawRadius, farClipRadius);
    } else {
        drawRadius = ExtendedRadius(index, drawRadius, farClipRadius); // the LOD chain, as above
    }
    float fade = (drawRadius + kMaxFadingDistance - distance) / fading;
    if (fade > 1.0f) {
        fade = 1.0f;
    }
    return static_cast<std::int32_t>(static_cast<std::int64_t>(static_cast<float>(model.alpha) * fade));
}

}

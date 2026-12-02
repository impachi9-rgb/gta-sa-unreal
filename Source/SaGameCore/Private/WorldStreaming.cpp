// CWorld sector lists, CFileLoader::LoadScene / LinkLods and CIplStore, ported from the
// gta_sa.exe 1.0 US disassembly (LinkLods 0x5B51E0 read directly) with gta-reversed as the map.
#include "WorldStreaming.h"
#include "WorldStreamingProfile.h"
#include "SaveSystems.h"

#include "AnimBlendHierarchy.h"

#include "Placement.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace sa {
namespace {

constexpr std::int32_t kSectors = 120;
constexpr std::int32_t kLodSectors = 30;
constexpr std::uint8_t kAreaEverywhere = 13;
constexpr std::uint32_t kGlassFlags = 0x200 | 0x400; // bIsGlassType1 | bIsGlassType2
constexpr std::uint32_t kGlassType2 = 0x400;

// CWorld::GetSectorX / GetLodSectorX: floor(x / 50 + 60), floor(x / 200 + 15).
std::int32_t SectorX(float x) { return static_cast<std::int32_t>(std::floor(x / 50.0f + 60.0f)); }
std::int32_t LodSectorX(float x) { return static_cast<std::int32_t>(std::floor(x / 200.0f + 15.0f)); }
std::int32_t Clamp(std::int32_t value, std::int32_t high) { return value < 0 ? 0 : value > high ? high : value; }

Vector3 Transform(const Matrix& m, const Vector3& v) {
    return {m.right.x * v.x + m.forward.x * v.y + m.up.x * v.z + m.position.x,
            m.right.y * v.x + m.forward.y * v.y + m.up.y * v.z + m.position.y,
            m.right.z * v.x + m.forward.z * v.y + m.up.z * v.z + m.position.z};
}

std::string Lower(std::string text) {
    for (auto& c : text) {
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    return text;
}

}

void WorldStreaming::Rect::Stretch(float x, float y) {
    // CRect::StretchToPoint (0x5327F0).
    left = std::min(left, x);
    right = std::max(right, x);
    bottom = std::min(bottom, y);
    top = std::max(top, y);
}

WorldStreaming::WorldStreaming() {
    infos_.resize(kResourceTotal);
    InfoRef(kResourceLoadedListStart).next = static_cast<std::int16_t>(kResourceLoadedListEnd);
    InfoRef(kResourceLoadedListEnd).prev = static_cast<std::int16_t>(kResourceLoadedListStart);
    InfoRef(kResourceRequestListStart).next = static_cast<std::int16_t>(kResourceRequestListEnd);
    InfoRef(kResourceRequestListEnd).prev = static_cast<std::int16_t>(kResourceRequestListStart);
    ideIndex_.assign(kResourceTxd, -1);
    modelData_.resize(kResourceTxd);
    refCounts_.assign(kResourceTxd, 0);
    requestRank_.assign(kResourceTotal, 0.0f);
    modelTxd_.assign(kResourceTxd, -1);
    objectModels_.assign(kResourceTxd, false);
    ownsColModel_.assign(kResourceTxd, false);
    buildings_.resize(kSectors * kSectors);
    dummies_.resize(kSectors * kSectors);
    lods_.resize(kLodSectors * kLodSectors);
    renderer_.SetRwObjectListener(this);
    // CIplStore::Initialise: slot 0 is "generic", never streamed.
    IplSlot generic;
    generic.name = "generic";
    ipls_.push_back(std::move(generic));
    channels_[0].models.fill(-1);
    channels_[1].models.fill(-1);
}

void WorldStreaming::RegisterModels(const std::vector<IdeModel>& models) {
    ideModels_ = models;
    std::int32_t maxId = -1;
    for (std::size_t index = 0; index < ideModels_.size(); ++index) {
        const auto id = ideModels_[index].id;
        if (id >= 0 && id < kResourceTxd) {
            ideIndex_[static_cast<std::size_t>(id)] = static_cast<std::int32_t>(index);
            maxId = std::max(maxId, id);
            // CFileLoader::LoadObject: CTxdStore::FindTxdSlot, else AddTxdSlot.
            std::string txd = ideModels_[index].txd;
            std::transform(txd.begin(), txd.end(), txd.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!txd.empty()) {
                const auto found = std::find(txdNames_.begin(), txdNames_.end(), txd);
                std::int32_t slot = static_cast<std::int32_t>(found - txdNames_.begin());
                constexpr auto kMaxTxdSlots = static_cast<std::size_t>(kResourceCol - kResourceTxd);
                if (found == txdNames_.end() && txdNames_.size() < kMaxTxdSlots) {
                    txdNames_.push_back(txd);
                    txdSizes_.push_back(0);
                    txdRefs_.push_back(0);
                } else if (found == txdNames_.end()) {
                    slot = -1;
                }
                modelTxd_[static_cast<std::size_t>(id)] = slot;
            }
        }
    }
    // Renderer model index == model id.
    for (std::int32_t id = 0; id <= maxId; ++id) {
        RenderModel model;
        model.loaded = false;
        if (const IdeModel* ide = Model(id)) {
            model.drawDistance = ide->drawDistance;
            model.timed = ide->kind == IdeKind::TimeObject;
            model.timeOn = ide->timeOn;
            model.timeOff = ide->timeOff;
            model.otherTimeModel = ide->otherTimeModel;
        }
        renderer_.AddModel(model);
    }
}

const IdeModel* WorldStreaming::Model(std::int32_t model) const {
    if (model < 0 || model >= kResourceTxd || ideIndex_[static_cast<std::size_t>(model)] < 0) {
        return nullptr;
    }
    return &ideModels_[static_cast<std::size_t>(ideIndex_[static_cast<std::size_t>(model)])];
}

std::int32_t WorldStreaming::ModelIndexByName(std::string_view name) const {
    const std::uint32_t key = UppercaseKey(name);
    std::int32_t best = -1;
    for (const IdeModel& model : ideModels_) {
        if ((best < 0 || model.id < best) && UppercaseKey(model.name) == key) {
            best = model.id;
        }
    }
    return best;
}

void WorldStreaming::SetTxdSize(const std::string& txdName, std::uint32_t bytes) {
    std::string txd = txdName;
    std::transform(txd.begin(), txd.end(), txd.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto found = std::find(txdNames_.begin(), txdNames_.end(), txd);
    if (found != txdNames_.end()) {
        txdSizes_[static_cast<std::size_t>(found - txdNames_.begin())] = bytes;
    }
}

std::int32_t WorldStreaming::TxdSlot(std::int32_t model) const {
    return model >= 0 && model < kResourceTxd ? modelTxd_[static_cast<std::size_t>(model)] : -1;
}

void WorldStreaming::SetModelData(std::int32_t model, const StreamingModelData& data) {
    modelData_[static_cast<std::size_t>(model)] = data;
    if (model < static_cast<std::int32_t>(renderer_.Models().size())) {
        auto& render = renderer_.Model(model);
        render.boundCentre = data.sphereCentre;
        render.boundRadius = data.sphereRadius;
        render.boxMin = data.boxMin;
        render.boxMax = data.boxMax;
    }
}

void WorldStreaming::SetEntityMatrix(std::int32_t entity, const Matrix& matrix) {
    entityData_[static_cast<std::size_t>(entity)].matrix = matrix;
    RenderEntity& render = renderer_.Entity(entity);
    render.position = matrix.position;
    render.right = matrix.right;
    render.forward = matrix.forward;
    render.up = matrix.up;
}

bool WorldStreaming::EntityAlive(std::int32_t entity) const {
    return entity >= 0 && entity < static_cast<std::int32_t>(entityData_.size()) &&
           entityData_[static_cast<std::size_t>(entity)].alive;
}

// CFileLoader::LoadObjectInstance (0x538090) without CWorld::Add.
std::int32_t WorldStreaming::NewEntity(const IplInstance& instance, std::int32_t ipl, bool& isDummy) {
    const IdeModel* ide = Model(instance.model);
    if (!ide) {
        return -1;
    }
    RenderEntity render;
    render.model = instance.model;
    isDummy = objectModels_[static_cast<std::size_t>(instance.model)];
    const Matrix matrix = EntityMatrixFromIpl(instance.qx, instance.qy, instance.qz, instance.qw, instance.flags,
                                              instance.position);
    render.position = matrix.position;
    render.right = matrix.right;
    render.forward = matrix.forward;
    render.up = matrix.up;
    render.areaCode = instance.AreaCode();
    render.underwater = instance.Underwater();
    render.tunnel = instance.Tunnel();
    render.tunnelTransition = instance.TunnelTransition();
    render.drawLast = (ide->flags & kIdeDrawLast) != 0; // SetModelIndexNoCreate
    if (isDummy && (ide->flags & kGlassFlags) != 0 && (ide->flags & kGlassType2) == 0) {
        render.visible = false; // CGlass::IsObjectGlass && !IsGlassType2
    }
    EntityData data;
    data.alive = true;
    data.dummy = isDummy;
    data.ipl = ipl;
    data.lodIndex = instance.lodIndex;
    data.matrix = matrix;
    const auto& col = modelData_[static_cast<std::size_t>(instance.model)];
    if (col.hasCollision) {
        if (!col.hasCollisionVolumes) {
            data.usesCollision = false;
        }
        if (col.boxMin.z + matrix.position.z < 0.0f) {
            render.underwater = true;
        }
    }
    std::int32_t index;
    if (!freeEntities_.empty()) {
        index = freeEntities_.back();
        freeEntities_.pop_back();
        renderer_.ReplaceEntity(index, render);
        entityData_[static_cast<std::size_t>(index)] = data;
    } else {
        index = renderer_.AddEntity(render);
        entityData_.push_back(data);
    }
    return index;
}

WorldStreaming::Rect WorldStreaming::BoundRect(std::int32_t entity) const {
    // CEntity::GetBoundRect (0x534120): four box corners in x/y.
    const auto& data = entityData_[static_cast<std::size_t>(entity)];
    const auto& col = modelData_[static_cast<std::size_t>(renderer_.Entities()[static_cast<std::size_t>(entity)].model)];
    Rect rect;
    Vector3 low = col.boxMin;
    Vector3 high = col.boxMax;
    Vector3 point = Transform(data.matrix, low);
    rect.Stretch(point.x, point.y);
    point = Transform(data.matrix, high);
    rect.Stretch(point.x, point.y);
    std::swap(low.x, high.x);
    point = Transform(data.matrix, low);
    rect.Stretch(point.x, point.y);
    point = Transform(data.matrix, high);
    rect.Stretch(point.x, point.y);
    return rect;
}

void WorldStreaming::AddToWorld(std::int32_t entity) {
    // CEntity::Add (0x5347D0) with the bound rect clamped to the map.
    auto& data = entityData_[static_cast<std::size_t>(entity)];
    Rect rect = BoundRect(entity);
    rect.left = rect.left < -3000.0f ? -3000.0f : rect.left;
    rect.right = rect.right >= 3000.0f ? 2999.0f : rect.right;
    rect.bottom = rect.bottom < -3000.0f ? -3000.0f : rect.bottom;
    rect.top = rect.top > 3000.0f ? 2999.0f : rect.top; // the exe tests top > 3000 (CollisionWorld)
    data.added = rect;
    const bool big = renderer_.Entities()[static_cast<std::size_t>(entity)].bigBuilding;
    if (big) {
        for (std::int32_t y = LodSectorX(rect.bottom); y <= LodSectorX(rect.top); ++y) {
            for (std::int32_t x = LodSectorX(rect.left); x <= LodSectorX(rect.right); ++x) {
                lods_[static_cast<std::size_t>(Clamp(y, kLodSectors - 1) * kLodSectors + Clamp(x, kLodSectors - 1))]
                    .push_back(entity);
            }
        }
    } else {
        auto& lists = data.dummy ? dummies_ : buildings_;
        for (std::int32_t y = SectorX(rect.bottom); y <= SectorX(rect.top); ++y) {
            for (std::int32_t x = SectorX(rect.left); x <= SectorX(rect.right); ++x) {
                lists[static_cast<std::size_t>(Clamp(y, kSectors - 1) * kSectors + Clamp(x, kSectors - 1))]
                    .push_back(entity);
            }
        }
    }
    ++profile_.entitiesAdded;
    if (host_) {
        StreamingProfileScope hostScope(*this, StreamingStepProfile::HostEntity);
        host_->EntityAdded(entity);
    }
}

void WorldStreaming::RemoveFromWorld(std::int32_t entity) {
    auto& data = entityData_[static_cast<std::size_t>(entity)];
    const Rect& rect = data.added;
    const auto erase = [entity](std::vector<std::int32_t>& list) {
        const auto found = std::find(list.begin(), list.end(), entity);
        if (found != list.end()) {
            list.erase(found);
        }
    };
    if (renderer_.Entities()[static_cast<std::size_t>(entity)].bigBuilding) {
        for (std::int32_t y = LodSectorX(rect.bottom); y <= LodSectorX(rect.top); ++y) {
            for (std::int32_t x = LodSectorX(rect.left); x <= LodSectorX(rect.right); ++x) {
                erase(lods_[static_cast<std::size_t>(Clamp(y, kLodSectors - 1) * kLodSectors + Clamp(x, kLodSectors - 1))]);
            }
        }
    } else {
        auto& lists = data.dummy ? dummies_ : buildings_;
        for (std::int32_t y = SectorX(rect.bottom); y <= SectorX(rect.top); ++y) {
            for (std::int32_t x = SectorX(rect.left); x <= SectorX(rect.right); ++x) {
                erase(lists[static_cast<std::size_t>(Clamp(y, kSectors - 1) * kSectors + Clamp(x, kSectors - 1))]);
            }
        }
    }
    ++profile_.entitiesRemoved;
    if (host_) {
        StreamingProfileScope hostScope(*this, StreamingStepProfile::HostEntity);
        host_->EntityRemoved(entity);
    }
}

void WorldStreaming::DestroyEntity(std::int32_t entity) {
    // CEntity::~CEntity (0x535E90): the LOD loses a child, the RW object goes.
    auto& render = renderer_.Entity(entity);
    if (render.lod >= 0) {
        renderer_.Entity(render.lod).numLodChildren--;
    }
    DeleteRwObject(entity);
    renderer_.RemoveEntity(entity);
    entityData_[static_cast<std::size_t>(entity)].alive = false;
    freeEntities_.push_back(entity);
}

void WorldStreaming::SetupBigBuilding(std::int32_t entity) {
    // CEntity::SetupBigBuilding (0x533150).
    auto& data = entityData_[static_cast<std::size_t>(entity)];
    data.usesCollision = false;
    data.streamingDontDelete = true;
    auto& render = renderer_.Entity(entity);
    render.bigBuilding = true;
    ownsColModel_[static_cast<std::size_t>(render.model)] = true;
}

void WorldStreaming::LoadSceneIpl(const std::string& logicalPath, const IplFile& file, float lodDistMultiplierAtLoad) {
    // CFileLoader::LoadScene: inst lines become gpLoadedBuildings (not yet added).
    std::vector<std::int32_t> loaded;
    loaded.reserve(file.instances.size());
    for (const auto& instance : file.instances) {
        bool dummy = false;
        loaded.push_back(NewEntity(instance, 0, dummy));
    }
    const auto baseIndex = static_cast<std::int32_t>(baseIplNames_.size());
    baseIplNames_.push_back(IplBaseName(logicalPath));
    for (const auto& enex : file.entryExits) {
        entryExits_.push_back({enex, baseIndex});
    }
    for (const auto& car : file.carGenerators) {
        carGenerators_.push_back(car);
    }
    garageLines_.insert(garageLines_.end(), file.garages.begin(), file.garages.end());
    std::int32_t staticIdx = -1;
    if (!loaded.empty()) {
        staticIdx = static_cast<std::int32_t>(iplEntityArrays_.size());
        iplEntityArrays_.push_back(loaded);
    }

    // LinkLods (0x5B51E0), first loop: each building's LOD from the same array.
    for (const auto entity : loaded) {
        if (entity < 0) {
            continue;
        }
        auto& render = renderer_.Entity(entity);
        const auto lodIndex = entityData_[static_cast<std::size_t>(entity)].lodIndex;
        if (lodIndex != -1 && lodIndex >= 0 && lodIndex < static_cast<std::int32_t>(loaded.size()) &&
            loaded[static_cast<std::size_t>(lodIndex)] >= 0) {
            render.lod = loaded[static_cast<std::size_t>(lodIndex)];
            renderer_.Entity(render.lod).numLodChildren++;
        } else {
            render.lod = -1;
        }
    }

    // CIplStore::SetupRelatedIpls (0x404DE0): stream IPLs named "<base>_stream..." load once.
    // LoadIplBoundingBox adds their entities and lists those with a LOD (ppCurrIplInstance).
    struct Related {
        std::int32_t model;
        std::int32_t lod;
        bool underwater;
    };
    std::vector<Related> related;
    const std::string prefix = baseIplNames_.back() + "_stream";
    const bool interior = IsIplInterior(baseIplNames_.back());
    for (std::size_t slot = 1; slot < ipls_.size(); ++slot) {
        auto& def = ipls_[slot];
        if (def.name.compare(0, prefix.size(), prefix) != 0) {
            continue;
        }
        def.staticIdx = staticIdx;
        def.isInterior = interior;
        def.disableDynamicStreaming = false;
        // CStreaming::RequestModel + LoadAllRequestedModels: CIplStore::LoadIpl with a flipped
        // bounding box runs LoadIplBoundingBox, then grows the box by 200 or 350.
        for (const auto& instance : def.file.instances) {
            const IdeModel* ide = Model(instance.model);
            if (!ide) {
                continue;
            }
            const Matrix matrix = EntityMatrixFromIpl(instance.qx, instance.qy, instance.qz, instance.qw,
                                                      instance.flags, instance.position);
            const auto& col = modelData_[static_cast<std::size_t>(instance.model)];
            bool underwater = instance.Underwater() || (col.hasCollision && col.boxMin.z + matrix.position.z < 0.0f);
            if (instance.lodIndex != -1 && staticIdx >= 0 && instance.lodIndex >= 0 &&
                instance.lodIndex < static_cast<std::int32_t>(loaded.size())) {
                const auto lod = loaded[static_cast<std::size_t>(instance.lodIndex)];
                if (lod >= 0) {
                    renderer_.Entity(lod).numLodChildren++;
                    related.push_back({instance.model, lod, underwater});
                }
            }
            if (renderer_.Model(instance.model).drawDistance > 150.0f) {
                def.isLarge = true;
            }
            if (col.hasCollision) {
                Vector3 low = col.boxMin;
                Vector3 high = col.boxMax;
                for (int corner = 0; corner < 2; ++corner) {
                    const Vector3 a = Transform(matrix, low);
                    const Vector3 b = Transform(matrix, high);
                    def.left = std::min({def.left, a.x, b.x});
                    def.right = std::max({def.right, a.x, b.x});
                    def.bottom = std::min({def.bottom, a.y, b.y});
                    def.top = std::max({def.top, a.y, b.y});
                    std::swap(low.x, high.x);
                }
            }
        }
        if (!def.IsFlipped()) {
            const float grow = def.isLarge ? 350.0f : 200.0f;
            def.left -= grow;
            def.right += grow;
            def.bottom -= grow;
            def.top += grow;
        }
    }

    // LinkLods, second loop over gpLoadedBuildings and then the related stream entities.
    const auto linkOne = [&](std::int32_t model, std::int32_t& lod, std::int32_t numLodChildren, bool underwater,
                             std::int32_t entity) {
        if (numLodChildren > 0 ||
            lodDistMultiplierAtLoad * renderer_.Model(model).drawDistance > 300.0f) {
            if (entity >= 0) {
                SetupBigBuilding(entity);
            } else {
                ownsColModel_[static_cast<std::size_t>(model)] = true;
            }
        }
        if (lod < 0) {
            return;
        }
        auto& lodEntity = renderer_.Entity(lod);
        if (lodEntity.numLodChildren == 1) {
            lodEntity.underwater |= underwater;
            // The LOD model takes the building's colModel (bounds) when they differ.
            const auto& hd = modelData_[static_cast<std::size_t>(model)];
            if (hd.hasCollision && lodEntity.model != model) {
                // SetColModel(child's, false): the bounds, not the LOD's own streamed size.
                const std::uint32_t lodSize = modelData_[static_cast<std::size_t>(lodEntity.model)].sizeBytes;
                modelData_[static_cast<std::size_t>(lodEntity.model)] = hd;
                modelData_[static_cast<std::size_t>(lodEntity.model)].sizeBytes = lodSize;
                renderer_.Model(lodEntity.model).boundCentre = hd.sphereCentre;
                renderer_.Model(lodEntity.model).boundRadius = hd.sphereRadius;
                renderer_.Model(lodEntity.model).boxMin = hd.boxMin;
                renderer_.Model(lodEntity.model).boxMax = hd.boxMax;
            }
        } else if (ownsColModel_[static_cast<std::size_t>(model)]) {
            renderer_.Model(model).drawDistance = 400.0f;
        } else {
            lodEntity.numLodChildren--;
            lod = -1;
        }
    };
    for (const auto entity : loaded) {
        if (entity < 0) {
            continue;
        }
        auto& render = renderer_.Entity(entity);
        std::int32_t lod = render.lod;
        linkOne(render.model, lod, render.numLodChildren, render.underwater, entity);
        render.lod = lod;
    }
    for (auto& entry : related) {
        linkOne(entry.model, entry.lod, 0, entry.underwater, -1);
    }
    for (const auto entity : loaded) {
        if (entity >= 0) {
            AddToWorld(entity);
        }
    }
    // CIplStore::RemoveRelatedIpls: the stream entities are deleted again, each taking its
    // LOD child back (unless LinkLods already unlinked it).
    for (const auto& entry : related) {
        if (entry.lod >= 0) {
            renderer_.Entity(entry.lod).numLodChildren--;
        }
    }
}

std::int32_t WorldStreaming::AddIplSlot(const std::string& logicalPath, IplFile file) {
    IplSlot slot;
    slot.name = IplBaseName(logicalPath);
    slot.file = std::move(file);
    ipls_.push_back(std::move(slot));
    return static_cast<std::int32_t>(ipls_.size() - 1);
}

bool WorldStreaming::IsInCurrentArea(std::int32_t entity) const {
    const auto area = renderer_.Entities()[static_cast<std::size_t>(entity)].areaCode;
    return area == inputs_.currArea || area == kAreaEverywhere;
}

bool WorldStreaming::TimeVisibleNow(std::int32_t model) const {
    const auto& render = renderer_.Models()[static_cast<std::size_t>(model)];
    if (!render.timed) {
        return true;
    }
    const auto hours = inputs_.clockHours;
    return render.timeOn > render.timeOff ? hours >= render.timeOn || hours < render.timeOff
                                          : hours >= render.timeOn && hours < render.timeOff;
}

std::int32_t WorldStreaming::FindLastLod(std::int32_t entity) const {
    while (renderer_.Entities()[static_cast<std::size_t>(entity)].lod >= 0) {
        entity = renderer_.Entities()[static_cast<std::size_t>(entity)].lod;
    }
    return entity;
}

bool WorldStreaming::EntityOnScreen(std::int32_t entity) const {
    return rendererInputsSet_ && renderer_.IsEntityOnScreen(entity);
}

void WorldStreaming::AdvanceScanCode() {
    // CWorld::AdvanceCurrentScanCode: on wrap every entity's code is cleared.
    if (++scanCode_ == 0) {
        for (auto& data : entityData_) {
            data.scanCode = 0;
        }
        scanCode_ = 1;
    }
}

std::vector<std::int32_t> WorldStreaming::SectorBuildings(std::int32_t x, std::int32_t y) const {
    const auto& list = buildings_[static_cast<std::size_t>(y * kSectors + x)];
    return {list.rbegin(), list.rend()};
}

std::vector<std::int32_t> WorldStreaming::SectorDummies(std::int32_t x, std::int32_t y) const {
    const auto& list = dummies_[static_cast<std::size_t>(y * kSectors + x)];
    return {list.rbegin(), list.rend()};
}

std::vector<std::int32_t> WorldStreaming::LodList(std::int32_t x, std::int32_t y) const {
    const auto& list = lods_[static_cast<std::size_t>(y * kLodSectors + x)];
    return {list.rbegin(), list.rend()};
}

// --- CIplStore ---

bool WorldStreaming::LoadIpl(std::int32_t slot) {
    // CIplStore::LoadIpl (0x406080) once the bounding box is known.
    StreamingProfileScope scope(*this, StreamingStepProfile::IplLoad);
    ++profile_.iplsLoaded;
    auto& def = ipls_[static_cast<std::size_t>(slot)];
    def.loaded = true;
    const std::vector<std::int32_t>* lods =
        def.staticIdx >= 0 ? &iplEntityArrays_[static_cast<std::size_t>(def.staticIdx)] : nullptr;
    def.entities.clear();
    for (const auto& instance : def.file.instances) {
        bool dummy = false;
        const auto entity = NewEntity(instance, slot, dummy);
        if (entity < 0) {
            continue;
        }
        auto& render = renderer_.Entity(entity);
        if (instance.lodIndex == -1 || !lods || instance.lodIndex < 0 ||
            instance.lodIndex >= static_cast<std::int32_t>(lods->size())) {
            render.lod = -1;
        } else {
            render.lod = (*lods)[static_cast<std::size_t>(instance.lodIndex)];
            if (render.lod >= 0) {
                renderer_.Entity(render.lod).numLodChildren++;
            }
        }
        AddToWorld(entity);
        def.entities.push_back(entity);
    }
    return true;
}

void WorldStreaming::RemoveIpl(std::int32_t slot) {
    // CIplStore::RemoveIpl (0x404B20): buildings and dummies of the slot leave the world.
    StreamingProfileScope scope(*this, StreamingStepProfile::IplRemove);
    ++profile_.iplsRemoved;
    auto& def = ipls_[static_cast<std::size_t>(slot)];
    def.loaded = false;
    for (const auto entity : def.entities) {
        if (EntityAlive(entity) && entityData_[static_cast<std::size_t>(entity)].ipl == slot) {
            RemoveFromWorld(entity);
            DestroyEntity(entity);
        }
    }
    def.entities.clear();
}

void WorldStreaming::SetIplsRequired(const Vector3& position, std::int32_t gameArea) {
    // CIplStore::SetIplsRequired (0x404700) with ResolveAreaCode; the quad tree only
    // narrows which slots the callbacks test.
    currentIplArea_ = static_cast<std::uint8_t>(gameArea < 0 ? inputs_.playerArea : gameArea);
    enum class Callback { Interior, InteriorRequired, ReducedBB } callback;
    if (currentIplArea_ != 0 && position.z >= 900.0f) {
        callback = Callback::Interior;
    } else if (currentIplArea_ == inputs_.currArea) {
        callback = Callback::InteriorRequired;
    } else {
        callback = Callback::ReducedBB;
    }
    for (std::size_t slot = 1; slot < ipls_.size(); ++slot) {
        auto& def = ipls_[slot];
        if (def.IsFlipped()) {
            continue;
        }
        switch (callback) {
        case Callback::Interior: // SetIfIplIsRequired (0x404660)
            if (def.isInterior && def.IsPointInside(position.x, position.y, -140.0f)) {
                def.loadRequested = true;
            }
            break;
        case Callback::InteriorRequired: // SetIfInteriorIplIsRequired (0x4045F0)
            if (def.isInterior) {
                if (currentIplArea_ != 0 && def.IsPointInside(position.x, position.y, -140.0f)) {
                    def.loadRequested = true;
                }
            } else if (def.IsPointInside(position.x, position.y, options_.iplMargin)) {
                // StreamingOptions::iplMargin (a deviation; 0 in the exe).
                def.loadRequested = true;
            }
            break;
        case Callback::ReducedBB: // SetIfIplIsRequiredReducedBB (0x404690)
            if (def.IsPointInside(position.x, position.y, -160.0f) &&
                ((currentIplArea_ != 0) == def.isInterior)) {
                def.loadRequested = true;
            }
            break;
        }
    }
}

void WorldStreaming::LoadIpls(Vector3 position, bool avoidLoadInPlayerVehicleMovingDirection) {
    // CIplStore::LoadIpls (0x405170). No mission entities exist yet.
    if (!avoidLoadInPlayerVehicleMovingDirection && inputs_.playerInVehicle) {
        position.x += std::min(40.0f, inputs_.playerVehicleSpeed.x * 80.0f);
        position.y += std::min(40.0f, inputs_.playerVehicleSpeed.y * 80.0f);
    }
    SetIplsRequired(position, -1);
    if (iplsNeededAtPosn_) {
        SetIplsRequired(iplsNeededPosition_, inputs_.currArea);
    }
    for (auto slot = static_cast<std::int32_t>(ipls_.size()) - 1; slot >= 1; --slot) {
        auto& def = ipls_[static_cast<std::size_t>(slot)];
        if (def.disableDynamicStreaming) {
            continue;
        }
        if (def.loadRequested) {
            if (!def.loaded) {
                RequestModel(kResourceIpl + slot, kStreamPriorityRequest | kStreamKeepInMemory);
            }
            def.loadRequested = false;
        } else if (def.loaded) {
            RemoveModel(kResourceIpl + slot);
            if (def.ignoreWhenDeleted) {
                def.disableDynamicStreaming = true;
            }
        }
    }
    if (!avoidLoadInPlayerVehicleMovingDirection) {
        iplsNeededAtPosn_ = false;
    }
}

void WorldStreaming::EnsureIplsAreInMemory(const Vector3& position) {
    // CIplStore::EnsureIplsAreInMemory (0x4053F0): a required IPL within 10/160 m of the
    // point that is still missing is loaded at once (CTimer suspended).
    if (inputs_.playerArea != inputs_.currArea) {
        return;
    }
    SetIplsRequired(position, -1);
    for (std::size_t slot = 1; slot < ipls_.size(); ++slot) {
        auto& def = ipls_[slot];
        if (def.disableDynamicStreaming || !def.loadRequested) {
            continue;
        }
        const auto resource = kResourceIpl + static_cast<std::int32_t>(slot);
        if (!def.IsPointInside(position.x, position.y, -190.0f) || IsModelLoaded(resource)) {
            continue;
        }
        RequestModel(resource, kStreamPriorityRequest | kStreamKeepInMemory);
        LoadAllRequestedModels(true);
        def.loadRequested = false;
    }
}

std::vector<std::uint8_t> WorldStreaming::SaveIplBlock() const {
    std::vector<IplSaveSlot> slots;
    for (const IplSlot& def : ipls_) {
        slots.push_back({true, def.loaded, def.disableDynamicStreaming, def.ignoreWhenDeleted});
    }
    return sa::SaveIpls(slots);
}

bool WorldStreaming::LoadIplBlock(std::span<const std::uint8_t> block) {
    std::vector<IplSaveSlot> slots;
    for (const IplSlot& def : ipls_) {
        slots.push_back({true, def.loaded, def.disableDynamicStreaming, def.ignoreWhenDeleted});
    }
    const std::vector<IplLoadAction> actions = sa::LoadIpls(block, slots);
    if (actions.empty()) {
        return false;
    }
    for (std::size_t slot = 1; slot < actions.size() && slot < ipls_.size(); ++slot) {
        const auto resource = kResourceIpl + static_cast<std::int32_t>(slot);
        if (actions[slot] == IplLoadAction::RequestAndIgnore) {
            RequestModel(resource, 8); // STREAMING_KEEP_IN_MEMORY
        } else if (actions[slot] == IplLoadAction::RemoveAndIgnore) {
            RemoveModel(resource);
        } else {
            continue;
        }
        ipls_[slot].disableDynamicStreaming = true;
        ipls_[slot].ignoreWhenDeleted = false;
    }
    return true;
}

}

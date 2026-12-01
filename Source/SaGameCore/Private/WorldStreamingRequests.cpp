// CStreaming's request, loading channel and removal rules, ported from the gta_sa.exe 1.0 US
// disassembly with gta-reversed (Streaming.cpp) as the map. The two CdStream channels read
// through the host; TXD, IFP, COL and vehicle/ped bookkeeping are not part of this world path.
#include "WorldStreaming.h"
#include "WorldStreamingProfile.h"

#include "PlayerControl.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace sa {
namespace {

constexpr std::uint32_t kSectorSize = 2048;
constexpr std::int32_t kSectors = 120;
constexpr std::int32_t kLodSectors = 30;
// StreamingOptions::nearVisibleFirst: requests nobody ranked, and the offset of the requests the
// renderer did not make for an entity on screen.
constexpr float kUnranked = 1.0e9f;
constexpr float kOffScreenRank = 1.0e5f;
constexpr std::size_t kRwObjectCapacity = 12000; // ms_rwObjectInstances.Init(12000)

std::int32_t SectorX(float x) { return static_cast<std::int32_t>(std::floor(x / 50.0f + 60.0f)); }
std::int32_t LodSectorX(float x) { return static_cast<std::int32_t>(std::floor(x / 200.0f + 15.0f)); }

float Distance(const Vector3& a, const Vector3& b) {
    const float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
    return std::sqrt(x * x + y * y + z * z);
}

}

// --- CStreamingInfo lists ---

void WorldStreaming::AddToList(std::int32_t resource, std::int32_t after) {
    // CStreamingInfo::AddToList (0x407480): insert after `after`.
    auto& info = InfoRef(resource);
    auto& previous = InfoRef(after);
    info.next = previous.next;
    info.prev = static_cast<std::int16_t>(after);
    previous.next = static_cast<std::int16_t>(resource);
    InfoRef(info.next).prev = static_cast<std::int16_t>(resource);
}

void WorldStreaming::RemoveFromList(std::int32_t resource) {
    // CStreamingInfo::RemoveFromList (0x4074E0).
    auto& info = InfoRef(resource);
    InfoRef(info.next).prev = info.prev;
    InfoRef(info.prev).next = info.next;
    info.next = -1;
    info.prev = -1;
}

std::vector<std::int32_t> WorldStreaming::RequestList() const {
    std::vector<std::int32_t> result;
    for (auto i = Info(kResourceRequestListStart).next; i != kResourceRequestListEnd; i = Info(i).next) {
        result.push_back(i);
    }
    return result;
}

std::vector<std::int32_t> WorldStreaming::LoadedList() const {
    std::vector<std::int32_t> result;
    for (auto i = Info(kResourceLoadedListStart).next; i != kResourceLoadedListEnd; i = Info(i).next) {
        result.push_back(i);
    }
    return result;
}

void WorldStreaming::SetCdLayout() {
    // The converted content has no IMG directory: each resource gets consecutive sectors, DFF
    // models in id order, then the texture dictionaries in slot order, then the stream IPLs, so
    // "next on CD" is the next resource.
    std::uint32_t offset = 0;
    std::int32_t previous = -1;
    std::uint32_t largest = 0;
    const auto place = [&](std::int32_t resource, std::uint32_t bytes) {
        auto& info = InfoRef(resource);
        info.cdOffset = offset;
        info.cdSize = std::max<std::uint32_t>(1, (bytes + kSectorSize - 1) / kSectorSize);
        offset += info.cdSize;
        largest = std::max(largest, info.cdSize);
        if (previous >= 0) {
            InfoRef(previous).nextOnCd = static_cast<std::int16_t>(resource);
        }
        previous = resource;
    };
    for (std::int32_t model = 0; model < kResourceTxd; ++model) {
        if (Model(model) && modelData_[static_cast<std::size_t>(model)].sizeBytes > 0) {
            place(model, modelData_[static_cast<std::size_t>(model)].sizeBytes);
        }
    }
    for (std::size_t slot = 0; slot < txdNames_.size(); ++slot) {
        place(kResourceTxd + static_cast<std::int32_t>(slot), txdSizes_[slot]);
    }
    for (std::size_t slot = 1; slot < ipls_.size(); ++slot) {
        // An IPL resource's size: 40 bytes per binary instance plus the header.
        place(kResourceIpl + static_cast<std::int32_t>(slot),
              static_cast<std::uint32_t>(0x4C + 40 * ipls_[slot].file.instances.size()));
    }
    // Bug 280: room for every stream IPL's entities at once, so a LoadIpl inside a step never
    // reallocates (and copies) the entity arrays; capacity only, the indices are the same.
    std::size_t streamed = 0;
    for (std::size_t slot = 1; slot < ipls_.size(); ++slot) {
        streamed += ipls_[slot].file.instances.size();
    }
    entityData_.reserve(entityData_.size() + streamed);
    renderer_.ReserveEntities(renderer_.Entities().size() + streamed);
    // CStreaming::Init: the buffer holds the largest file, rounded up to even, split in two.
    streamingBufferSize_ = largest + (largest & 1);
    streamingBufferSize_ /= 2;
}

// --- Requests ---

void WorldStreaming::RankRequest(std::int32_t model, float rank) {
    if (!options_.nearVisibleFirst || Info(model).state != StreamLoadState::Requested) {
        return;
    }
    auto& current = requestRank_[static_cast<std::size_t>(model)];
    current = std::min(current, rank);
    if (IsDff(model) && TxdSlot(model) >= 0) {
        RankRequest(kResourceTxd + TxdSlot(model), rank);
    }
}

void WorldStreaming::RequestModel(std::int32_t model, std::uint8_t flags) {
    // CStreaming::RequestModel (0x4087E0).
    auto& info = InfoRef(model);
    if (info.cdSize == 0 && info.state == StreamLoadState::NotLoaded) {
        return; // not in the directory: CStreamingInfo without a CD position never loads
    }
    if (info.state == StreamLoadState::Requested) {
        if ((flags & kStreamPriorityRequest) && !(info.flags & kStreamPriorityRequest)) {
            ++numPriorityRequests_;
            info.flags |= kStreamPriorityRequest;
        }
    } else if (info.state != StreamLoadState::NotLoaded) {
        flags &= static_cast<std::uint8_t>(~kStreamPriorityRequest);
    }
    info.flags |= flags;
    switch (info.state) {
    case StreamLoadState::Loaded:
        if (info.InList()) {
            RemoveFromList(model);
            if (!(info.flags & (kStreamGameRequired | kStreamMissionRequired))) {
                AddToList(model, kResourceLoadedListStart);
            }
        }
        break;
    case StreamLoadState::NotLoaded:
        // A DFF requests its texture dictionary with the same flags (CTxdStore parent
        // dictionaries and IFP blocks are not streamed by this world path).
        if (IsDff(model) && TxdSlot(model) >= 0) {
            RequestModel(kResourceTxd + TxdSlot(model), flags);
        }
        AddToList(model, kResourceRequestListStart);
        requestRank_[static_cast<std::size_t>(model)] = kUnranked;
        ++numModelsRequested_;
        if (flags & kStreamPriorityRequest) {
            ++numPriorityRequests_;
        }
        info.flags = flags;
        info.state = StreamLoadState::Requested;
        break;
    default:
        break;
    }
}

void WorldStreaming::RemoveModel(std::int32_t model) {
    // CStreaming::RemoveModel (0x4089A0).
    auto& info = InfoRef(model);
    if (info.state == StreamLoadState::NotLoaded) {
        return;
    }
    if (info.state == StreamLoadState::Loaded) {
        if (IsDff(model)) {
            // CBaseModelInfo::DeleteRwObject, which also removes the model's reference to its
            // texture dictionary (RemoveTexDictionaryRef).
            renderer_.Model(model).loaded = false;
            if (TxdSlot(model) >= 0) {
                --txdRefs_[static_cast<std::size_t>(TxdSlot(model))];
            }
            if (host_) {
                StreamingProfileScope hostScope(*this, StreamingStepProfile::HostModel);
                host_->DeleteModel(model);
            }
            ++profile_.modelsRemoved;
        } else if (IsIpl(model)) {
            RemoveIpl(model - kResourceIpl);
        }
        memoryUsed_ -= kSectorSize * info.cdSize;
    }
    if (info.InList()) {
        if (info.state == StreamLoadState::Requested) {
            --numModelsRequested_;
            if (info.flags & kStreamPriorityRequest) {
                info.flags &= static_cast<std::uint8_t>(~kStreamPriorityRequest);
                --numPriorityRequests_;
            }
        }
        RemoveFromList(model);
    } else if (info.state == StreamLoadState::Reading) {
        for (auto& channel : channels_) {
            std::replace(channel.models.begin(), channel.models.end(), model, -1);
        }
    }
    info.state = StreamLoadState::NotLoaded;
}

std::int32_t WorldStreaming::GetNextFileOnCd(std::uint32_t lastPosition, bool notPriority) {
    // CStreaming::GetNextFileOnCd (0x408E20): the lowest CD offset at or after the last read,
    // else the lowest overall. A DFF whose texture dictionary is neither loaded nor being read
    // requests it and is skipped.
    StreamingProfileScope scope(*this, StreamingStepProfile::NextFileOnCd);
    ++profile_.nextFileOnCdCalls;
    std::uint32_t nextOffset = UINT32_MAX, firstOffset = UINT32_MAX;
    std::int32_t next = -1, first = -1;
    for (auto i = Info(kResourceRequestListStart).next; i != kResourceRequestListEnd; i = Info(i).next) {
        ++profile_.nextFileOnCdVisited;
        const auto& info = Info(i);
        if (notPriority && numPriorityRequests_ != 0 && !(info.flags & kStreamPriorityRequest)) {
            continue;
        }
        if (IsDff(i) && TxdSlot(i) >= 0 && !IsLoadedOrBeingRead(kResourceTxd + TxdSlot(i))) {
            RequestModel(kResourceTxd + TxdSlot(i), info.flags);
            RankRequest(kResourceTxd + TxdSlot(i), requestRank_[static_cast<std::size_t>(i)]);
            continue;
        }
        if (options_.nearVisibleFirst) {
            // Deviation: the best rank, then the lowest offset.
            const float rank = requestRank_[static_cast<std::size_t>(i)];
            const float best = first == -1 ? kUnranked * 2.0f : requestRank_[static_cast<std::size_t>(first)];
            if (rank < best || (rank == best && info.cdOffset < firstOffset)) {
                firstOffset = info.cdOffset;
                first = i;
            }
            continue;
        }
        if (info.cdOffset < firstOffset) {
            firstOffset = info.cdOffset;
            first = i;
        }
        if (info.cdOffset < nextOffset && info.cdOffset >= lastPosition) {
            nextOffset = info.cdOffset;
            next = i;
        }
    }
    const std::int32_t result = next == -1 ? first : next;
    if (result != -1 || numPriorityRequests_ == 0) {
        return result;
    }
    numPriorityRequests_ = 0;
    return -1;
}

void WorldStreaming::RequestModelStream(std::int32_t index) {
    // CStreaming::RequestModelStream (0x40CBA0) for DFF and IPL resources.
    std::int32_t model = GetNextFileOnCd(lastPosition_, true);
    if (model == -1) {
        return;
    }
    auto& channel = channels_[static_cast<std::size_t>(index)];
    const auto& firstInfo = Info(model);
    const std::uint32_t position = firstInfo.cdOffset;
    std::uint32_t size = firstInfo.cdSize;
    if (size > streamingBufferSize_ && !options_.nearVisibleFirst) {
        if (index == 1 || channels_[1].state != Channel::State::Idle) {
            return;
        }
        loadingBigModel_ = true;
    }
    std::uint32_t sectors = 0;
    bool previousLargeish = false;
    std::size_t i = 0;
    const std::size_t batch = options_.nearVisibleFirst
        ? std::min(channel.models.size(), static_cast<std::size_t>(std::max(options_.batchModels, 1)))
        : channel.models.size();
    for (; i < batch; ++i) {
        if (model == -1) {
            break;
        }
        auto& info = InfoRef(model);
        if (info.state != StreamLoadState::Requested) {
            break;
        }
        if (info.cdSize) {
            size = info.cdSize;
        }
        const bool largeish = size > 200;
        if (numPriorityRequests_ && !(info.flags & kStreamPriorityRequest)) {
            break;
        }
        // A DFF is not read before its texture dictionary is loaded or being read.
        if (IsDff(model) && TxdSlot(model) >= 0 && !IsLoadedOrBeingRead(kResourceTxd + TxdSlot(model))) {
            break;
        }
        if (!IsDff(model) && previousLargeish && largeish) {
            break;
        }
        channel.offsets[i] = sectors;
        channel.models[i] = model;
        if (i > 0 && sectors + size > streamingBufferSize_ && !options_.nearVisibleFirst) {
            break;
        }
        sectors += size;
        if (!IsDff(model) && largeish) {
            previousLargeish = true;
        }
        info.state = StreamLoadState::Reading;
        RemoveFromList(model);
        --numModelsRequested_;
        if (info.flags & kStreamPriorityRequest) {
            info.flags &= static_cast<std::uint8_t>(~kStreamPriorityRequest);
            --numPriorityRequests_;
        }
        // Deviation: the next best request, wherever it lies on the disc.
        model = options_.nearVisibleFirst ? GetNextFileOnCd(0, true) : info.nextOnCd;
    }
    for (std::size_t j = i; j < channel.models.size(); ++j) {
        channel.models[j] = -1;
    }
    std::vector<std::int32_t> read;
    for (const auto entry : channel.models) {
        if (entry != -1) {
            read.push_back(entry);
        }
    }
    channel.state = Channel::State::Reading;
    channel.position = position;
    channel.sectors = sectors;
    lastPosition_ = position + sectors;
    if (host_) {
        StreamingProfileScope hostScope(*this, StreamingStepProfile::HostRead);
        host_->StartRead(index, read);
    }
}

bool WorldStreaming::ConvertBufferToObject(std::int32_t resource) {
    // CStreaming::ConvertBufferToObject (0x40C6B0) for DFF and IPL resources.
    StreamingProfileScope scope(*this, StreamingStepProfile::Convert);
    ++profile_.modelsConverted;
    auto& info = InfoRef(resource);
    if (IsDff(resource)) {
        // Without its texture dictionary the model is removed and requested again.
        const std::int32_t txd = TxdSlot(resource);
        if (txd >= 0 && Info(kResourceTxd + txd).state != StreamLoadState::Loaded) {
            const auto flags = info.flags;
            RemoveModel(resource);
            RequestModel(resource, flags);
            return false;
        }
        bool created = false;
        if (host_) {
            StreamingProfileScope hostScope(*this, StreamingStepProfile::HostModel);
            created = host_->CreateModel(resource);
        }
        if (!created) {
            const auto flags = info.flags;
            RemoveModel(resource);
            RequestModel(resource, flags);
            return false;
        }
        renderer_.Model(resource).loaded = true;
        // CAtomicModelInfo::SetAtomic: AddTexDictionaryRef.
        if (txd >= 0) {
            ++txdRefs_[static_cast<std::size_t>(txd)];
        }
        // 0x40CAFA: an atomic model starts invisible (alpha 0) unless it streams in for a
        // loaded scene or a mission (then -1 = 255).
        renderer_.Model(resource).alpha = (info.flags & (kStreamLoadingScene | kStreamMissionRequired)) ? 255 : 0;
        if (!(info.flags & (kStreamGameRequired | kStreamMissionRequired))) {
            AddToList(resource, kResourceLoadedListStart);
        }
    } else if (IsTxd(resource)) {
        // CTxdStore::LoadTxd: the textures are cooked with the meshes that use them, so the
        // dictionary only holds its memory here.
        if (!(info.flags & (kStreamGameRequired | kStreamMissionRequired))) {
            AddToList(resource, kResourceLoadedListStart);
        }
    } else if (IsIpl(resource)) {
        LoadIpl(resource - kResourceIpl);
    }
    info.state = StreamLoadState::Loaded;
    memoryUsed_ += info.cdSize * kSectorSize;
    ++numModelsLoaded_;
    return true;
}

bool WorldStreaming::ProcessLoadingChannel(std::int32_t index) {
    // CStreaming::ProcessLoadingChannel (0x40E170) without big-file halves: the host reads a
    // whole model at once.
    auto& channel = channels_[static_cast<std::size_t>(index)];
    bool done = false;
    if (host_) {
        StreamingProfileScope hostScope(*this, StreamingStepProfile::HostRead);
        done = host_->IsReadDone(index);
    }
    if (!done) {
        return false;
    }
    channel.state = Channel::State::Idle;
    for (auto& model : channel.models) {
        if (model == -1) {
            continue;
        }
        // The slot is cleared after the conversion, as in the exe: while MakeSpaceFor runs, the
        // model in it still keeps its texture dictionary (AreTexturesUsedByRequestedModels).
        const auto resource = model;
        if (!IsIpl(resource)) {
            MakeSpaceFor(Info(resource).cdSize * kSectorSize);
        }
        ConvertBufferToObject(resource);
        model = -1;
    }
    if (loadingBigModel_) {
        loadingBigModel_ = false;
        channels_[1].models.fill(-1);
    }
    return true;
}

void WorldStreaming::LoadRequestedModels() {
    // CStreaming::LoadRequestedModels (0x40E3A0).
    if (loadingBigModel_) {
        currentChannel_ = 0;
    }
    auto& channel = channels_[static_cast<std::size_t>(currentChannel_)];
    if (channel.state != Channel::State::Idle) {
        ProcessLoadingChannel(currentChannel_);
    }
    if (!loadingBigModel_) {
        const auto other = 1 - currentChannel_;
        if (channels_[static_cast<std::size_t>(other)].state == Channel::State::Idle) {
            RequestModelStream(other);
        }
        if (channel.state == Channel::State::Idle && !loadingBigModel_) {
            RequestModelStream(currentChannel_);
        }
    }
    if (channel.state != Channel::State::Started) {
        currentChannel_ = 1 - currentChannel_;
    }
}

void WorldStreaming::FlushChannels() {
    // CStreaming::FlushChannels (0x40E460).
    for (std::int32_t index = 0; index < 2; ++index) {
        auto& channel = channels_[static_cast<std::size_t>(index)];
        if (channel.state == Channel::State::Started || channel.state == Channel::State::Reading) {
            if (host_) {
                host_->SyncRead(index);
            }
            ProcessLoadingChannel(index);
        }
    }
}

void WorldStreaming::LoadAllRequestedModels(bool onlyPriorityRequests) {
    // CStreaming::LoadAllRequestedModels (0x40EA10).
    if (loadingAllRequested_) {
        return;
    }
    loadingAllRequested_ = true;
    FlushChannels();
    std::int32_t remaining = std::max(10, 2 * numModelsRequested_);
    std::int32_t index = 0;
    while (true) {
        const bool empty = Info(kResourceRequestListStart).next == kResourceRequestListEnd;
        if ((empty && channels_[0].state == Channel::State::Idle && channels_[1].state == Channel::State::Idle) ||
            remaining <= 0) {
            break;
        }
        if (loadingBigModel_) {
            index = 0;
        }
        auto& channel = channels_[static_cast<std::size_t>(index)];
        if (channel.state != Channel::State::Idle) {
            if (host_) {
                host_->SyncRead(index);
            }
        }
        if (channel.state == Channel::State::Reading) {
            ProcessLoadingChannel(index);
        }
        if (onlyPriorityRequests && numPriorityRequests_ == 0) {
            break;
        }
        if (!loadingBigModel_) {
            const auto other = 1 - index;
            if (channels_[static_cast<std::size_t>(other)].state == Channel::State::Idle) {
                RequestModelStream(other);
            }
            if (channel.state == Channel::State::Idle && !loadingBigModel_) {
                RequestModelStream(index);
            }
        }
        if (channels_[0].state == Channel::State::Idle && channels_[1].state == Channel::State::Idle) {
            break;
        }
        index = 1 - index;
        --remaining;
    }
    FlushChannels();
    loadingAllRequested_ = false;
}

void WorldStreaming::PurgeRequestList() {
    // CStreaming::PurgeRequestList (0x40C1E0).
    auto i = Info(kResourceRequestListEnd).prev;
    while (i != kResourceRequestListStart) {
        const auto previous = Info(i).prev;
        const auto flags = Info(i).flags;
        if (!(flags & (kStreamGameRequired | kStreamMissionRequired | kStreamKeepInMemory)) &&
            !(flags & kStreamPriorityRequest)) {
            RemoveModel(i);
        }
        i = previous;
    }
}

// --- Entities and the RW object list ---

void WorldStreaming::LinkInsertHead(std::int32_t entity) {
    auto& data = entityData_[static_cast<std::size_t>(entity)];
    data.linkPrev = -1;
    data.linkNext = linkHead_;
    if (linkHead_ >= 0) {
        entityData_[static_cast<std::size_t>(linkHead_)].linkPrev = entity;
    } else {
        linkTail_ = entity;
    }
    linkHead_ = entity;
    data.inLinkList = true;
}

void WorldStreaming::LinkRemove(std::int32_t entity) {
    auto& data = entityData_[static_cast<std::size_t>(entity)];
    if (!data.inLinkList) {
        return;
    }
    if (renderLink_ == entity) {
        renderLink_ = data.linkPrev; // CStreaming::RemoveEntity moves ms_renderEntityLink back
    }
    if (data.linkPrev >= 0) {
        entityData_[static_cast<std::size_t>(data.linkPrev)].linkNext = data.linkNext;
    } else {
        linkHead_ = data.linkNext;
    }
    if (data.linkNext >= 0) {
        entityData_[static_cast<std::size_t>(data.linkNext)].linkPrev = data.linkPrev;
    } else {
        linkTail_ = data.linkPrev;
    }
    data.linkPrev = data.linkNext = -1;
    data.inLinkList = false;
}

void WorldStreaming::LinkRender(std::int32_t entity) {
    // CStreaming::RenderEntity (0x4096D0): the link moves to just after the last rendered one.
    auto& data = entityData_[static_cast<std::size_t>(entity)];
    if (!data.inLinkList || entity == renderLink_) {
        return;
    }
    LinkRemove(entity);
    if (renderLink_ < 0) {
        LinkInsertHead(entity);
    } else {
        auto& after = entityData_[static_cast<std::size_t>(renderLink_)];
        data.linkPrev = renderLink_;
        data.linkNext = after.linkNext;
        if (after.linkNext >= 0) {
            entityData_[static_cast<std::size_t>(after.linkNext)].linkPrev = entity;
        } else {
            linkTail_ = entity;
        }
        after.linkNext = entity;
        data.inLinkList = true;
    }
    renderLink_ = entity;
}

std::vector<std::int32_t> WorldStreaming::RwObjectInstances() const {
    std::vector<std::int32_t> result;
    for (auto i = linkHead_; i >= 0; i = entityData_[static_cast<std::size_t>(i)].linkNext) {
        result.push_back(i);
    }
    return result;
}

void WorldStreaming::RwObjectCreated(std::int32_t entity) {
    // CEntity::CreateRwObject: AddRef and CStreaming::AddEntity (0x409650).
    ++refCounts_[static_cast<std::size_t>(renderer_.Entities()[static_cast<std::size_t>(entity)].model)];
    ++numRwObjects_;
    if (static_cast<std::size_t>(numRwObjects_) > kRwObjectCapacity) {
        // The list is full: delete the least recently used instance that may go.
        for (auto i = linkTail_; i >= 0; i = entityData_[static_cast<std::size_t>(i)].linkPrev) {
            if (!entityData_[static_cast<std::size_t>(i)].streamingDontDelete) {
                DeleteRwObject(i);
                break;
            }
        }
    }
    LinkInsertHead(entity);
    ++profile_.rwObjectsChanged;
    if (host_) {
        StreamingProfileScope hostScope(*this, StreamingStepProfile::HostRwObject);
        host_->RwObjectChanged(entity, true);
    }
}

void WorldStreaming::RwObjectDeleted(std::int32_t entity) {
    // CEntity::DeleteRwObject: RemoveRef and CStreaming::RemoveEntity.
    --refCounts_[static_cast<std::size_t>(renderer_.Entities()[static_cast<std::size_t>(entity)].model)];
    --numRwObjects_;
    LinkRemove(entity);
    ++profile_.rwObjectsChanged;
    if (host_) {
        StreamingProfileScope hostScope(*this, StreamingStepProfile::HostRwObject);
        host_->RwObjectChanged(entity, false);
    }
}

void WorldStreaming::CreateRwObject(std::int32_t entity) {
    auto& render = renderer_.Entity(entity);
    if (!render.hasRwObject && render.visible && renderer_.Models()[static_cast<std::size_t>(render.model)].loaded) {
        render.hasRwObject = true;
        RwObjectCreated(entity);
    }
}

void WorldStreaming::DeleteRwObject(std::int32_t entity) {
    auto& render = renderer_.Entity(entity);
    if (render.hasRwObject) {
        render.hasRwObject = false;
        RwObjectDeleted(entity);
    }
}

// --- Sector scans ---

template <typename List>
void WorldStreaming::ProcessEntitiesInSectorList(const List& list, float posX, float posY, float minX, float minY,
                                                 float maxX, float maxY, float radius, std::uint8_t flags) {
    // 0x40C270, the list walked from its head (the back of the vector).
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const auto entity = *it;
        auto& data = entityData_[static_cast<std::size_t>(entity)];
        ++profile_.sectorEntitiesVisited;
        if (data.scanCode == scanCode_) {
            continue;
        }
        data.scanCode = scanCode_;
        const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
        if (IsModelLoaded(render.model) || data.streamingDontDelete || !IsInCurrentArea(entity) ||
            render.dontStream || !render.visible || !TimeVisibleNow(render.model)) {
            continue;
        }
        const auto& p = render.position;
        if (p.x < minX || p.x > maxX || p.y < minY || p.y > maxY) {
            continue;
        }
        const float drawRadius = inputs_.lodDistMultiplier * renderer_.Models()[static_cast<std::size_t>(render.model)].drawDistance;
        const float r = std::min(drawRadius, radius);
        const float dx = p.x - posX, dy = p.y - posY;
        if (dx * dx + dy * dy > r * r) {
            continue;
        }
        RequestModel(render.model, flags);
        RankRequest(render.model, kOffScreenRank + std::sqrt(dx * dx + dy * dy));
    }
}

template <typename List>
void WorldStreaming::ProcessEntitiesInSectorList(const List& list, std::uint8_t flags) {
    // 0x40C450.
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const auto entity = *it;
        auto& data = entityData_[static_cast<std::size_t>(entity)];
        ++profile_.sectorEntitiesVisited;
        if (data.scanCode == scanCode_) {
            continue;
        }
        data.scanCode = scanCode_;
        const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
        if (IsModelLoaded(render.model) || data.streamingDontDelete || !IsInCurrentArea(entity) ||
            render.dontStream || !render.visible || !TimeVisibleNow(render.model)) {
            continue;
        }
        RequestModel(render.model, flags);
        RankRequest(render.model, kOffScreenRank + Distance(inputs_.camera, render.position));
    }
}

void WorldStreaming::AddModelsToRequestList(const Vector3& point, std::uint8_t flags) {
    // CStreaming::AddModelsToRequestList (0x40D3F0).
    const float radius = inputs_.currArea == 0 ? 80.0f : 40.0f;
    const float minX = point.x - radius, minY = point.y - radius;
    const float maxX = point.x + radius, maxY = point.y + radius;
    const auto noCheck = static_cast<std::int32_t>(radius / 50.0f);
    const std::int32_t inner = (noCheck - 1) * (noCheck - 1);
    const std::int32_t outer = (noCheck + 2) * (noCheck + 2);
    const std::int32_t pointX = SectorX(point.x), pointY = SectorX(point.y);
    const std::int32_t startX = std::max(SectorX(minX), 0), startY = std::max(SectorX(minY), 0);
    const std::int32_t endX = std::min(SectorX(maxX), kSectors - 1), endY = std::min(SectorX(maxY), kSectors - 1);
    AdvanceScanCode();
    for (std::int32_t y = startY; y <= endY; ++y) {
        for (std::int32_t x = startX; x <= endX; ++x) {
            const std::int32_t dx = x - pointX, dy = y - pointY;
            const std::int32_t distance = dx * dx + dy * dy;
            const auto& buildings = buildings_[static_cast<std::size_t>(y * kSectors + x)];
            const auto& dummies = dummies_[static_cast<std::size_t>(y * kSectors + x)];
            if (distance <= inner) {
                ProcessEntitiesInSectorList(buildings, flags);
                ProcessEntitiesInSectorList(dummies, flags);
            } else if (distance <= outer) {
                ProcessEntitiesInSectorList(buildings, point.x, point.y, minX, minY, maxX, maxY, radius, flags);
                ProcessEntitiesInSectorList(dummies, point.x, point.y, minX, minY, maxX, maxY, radius, flags);
            }
        }
    }
}

void WorldStreaming::PreloadModelsAround(const Vector3& point, float radius, float margin) {
    // Not in the exe (StreamingOptions::preloadRadius): like AddModelsToRequestList, but every
    // sector of the square is checked against the draw radius plus the margin, the distance
    // taken from the LOD's position as CRenderer::SetupEntityVisibility does.
    const std::int32_t startX = std::max(SectorX(point.x - radius), 0), startY = std::max(SectorX(point.y - radius), 0);
    const std::int32_t endX = std::min(SectorX(point.x + radius), kSectors - 1);
    const std::int32_t endY = std::min(SectorX(point.y + radius), kSectors - 1);
    AdvanceScanCode();
    for (std::int32_t y = startY; y <= endY; ++y) {
        for (std::int32_t x = startX; x <= endX; ++x) {
            for (const auto* list : {&buildings_[static_cast<std::size_t>(y * kSectors + x)],
                                     &dummies_[static_cast<std::size_t>(y * kSectors + x)]}) {
                for (auto it = list->rbegin(); it != list->rend(); ++it) {
                    const auto entity = *it;
                    auto& data = entityData_[static_cast<std::size_t>(entity)];
                    ++profile_.sectorEntitiesVisited;
                    if (data.scanCode == scanCode_) {
                        continue;
                    }
                    data.scanCode = scanCode_;
                    const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
                    if (IsModelLoaded(render.model) || data.streamingDontDelete || !IsInCurrentArea(entity) ||
                        render.dontStream || !render.visible || !TimeVisibleNow(render.model)) {
                        continue;
                    }
                    const Vector3& p =
                        render.lod >= 0 ? renderer_.Entities()[static_cast<std::size_t>(render.lod)].position : render.position;
                    const float dx = p.x - point.x, dy = p.y - point.y;
                    const float drawRadius =
                        inputs_.lodDistMultiplier * renderer_.Models()[static_cast<std::size_t>(render.model)].drawDistance;
                    const float r = std::min(drawRadius + margin, radius);
                    if (dx * dx + dy * dy > r * r) {
                        continue;
                    }
                    RequestModel(render.model, 0);
                    RankRequest(render.model, kOffScreenRank + Distance(inputs_.camera, render.position));
                }
            }
        }
    }
}

void WorldStreaming::PreloadLodsAround(const Vector3& camera, float margin) {
    // Not in the exe (StreamingOptions::lodsAllAround): the LOD sectors within the far plane,
    // each big building whose draw radius (x ms_lowLodDistScale, as SetupMapEntityVisibility)
    // plus the margin reaches the camera.
    const float far = inputs_.farClipPlane;
    const std::int32_t startX = std::max(LodSectorX(camera.x - far), 0), startY = std::max(LodSectorX(camera.y - far), 0);
    const std::int32_t endX = std::min(LodSectorX(camera.x + far), kLodSectors - 1);
    const std::int32_t endY = std::min(LodSectorX(camera.y + far), kLodSectors - 1);
    AdvanceScanCode();
    for (std::int32_t y = startY; y <= endY; ++y) {
        for (std::int32_t x = startX; x <= endX; ++x) {
            const auto& list = lods_[static_cast<std::size_t>(y * kLodSectors + x)];
            for (auto it = list.rbegin(); it != list.rend(); ++it) {
                const auto entity = *it;
                auto& data = entityData_[static_cast<std::size_t>(entity)];
                ++profile_.sectorEntitiesVisited;
                if (data.scanCode == scanCode_) {
                    continue;
                }
                data.scanCode = scanCode_;
                const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
                if (IsModelLoaded(render.model) || !IsInCurrentArea(entity) || render.dontStream || !render.visible ||
                    !TimeVisibleNow(render.model)) {
                    continue;
                }
                const auto& model = renderer_.Models()[static_cast<std::size_t>(render.model)];
                float drawRadius = std::min(inputs_.lodDistMultiplier * model.drawDistance, model.boundRadius + far);
                if (render.lod < 0 && render.bigBuilding) {
                    drawRadius *= inputs_.lowLodDistScale;
                }
                const Vector3& p =
                    render.lod >= 0 ? renderer_.Entities()[static_cast<std::size_t>(render.lod)].position : render.position;
                const float distance = Distance(camera, p);
                if (distance > drawRadius + margin) {
                    continue;
                }
                RequestModel(render.model, 0);
                RankRequest(render.model, kOffScreenRank + distance);
            }
        }
    }
}

void WorldStreaming::AddLodsToRequestList(const Vector3& point, std::uint8_t flags) {
    // CStreaming::AddLodsToRequestList (0x40C520).
    const float far = inputs_.farClipPlane;
    const float minX = point.x - far, maxX = point.x + far;
    const float minY = point.y - far, maxY = point.y + far;
    const std::int32_t startX = std::max(LodSectorX(minX), 0), startY = std::max(LodSectorX(minY), 0);
    const std::int32_t endX = std::min(LodSectorX(maxX), kLodSectors - 1);
    const std::int32_t endY = std::min(LodSectorX(maxY), kLodSectors - 1);
    AdvanceScanCode();
    for (std::int32_t y = startY; y <= endY; ++y) {
        for (std::int32_t x = startX; x <= endX; ++x) {
            ProcessEntitiesInSectorList(lods_[static_cast<std::size_t>(y * kLodSectors + x)], point.x, point.y, minX,
                                        minY, maxX, maxY, far, flags);
        }
    }
}

// --- Removal ---

bool WorldStreaming::DeleteLeastUsedEntityRwObject(bool notOnScreen, std::uint8_t flags) {
    // CStreaming::DeleteLeastUsedEntityRwObject (0x409760), from the list tail.
    for (auto entity = linkTail_; entity >= 0;) {
        const auto previous = entityData_[static_cast<std::size_t>(entity)].linkPrev;
        const auto& data = entityData_[static_cast<std::size_t>(entity)];
        const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
        if (!data.streamingDontDelete) {
            const auto& model = renderer_.Models()[static_cast<std::size_t>(render.model)];
            float drawRadius = inputs_.lodDistMultiplier * model.drawDistance;
            if (render.bigBuilding) {
                drawRadius *= inputs_.lowLodDistScale;
            }
            const Vector3& position =
                render.lod >= 0 ? renderer_.Entities()[static_cast<std::size_t>(render.lod)].position : render.position;
            const float distance = Distance(inputs_.camera, position);
            if (loadingScene_ || (notOnScreen && !EntityOnScreen(FindLastLod(entity))) || !IsInCurrentArea(entity) ||
                drawRadius + 50.0f < distance || model.boundRadius + inputs_.farClipPlane < distance) {
                const auto& info = Info(render.model);
                if (info.InList() && !(info.flags & flags) && contactEntity != entity) {
                    const auto modelId = render.model;
                    DeleteRwObject(entity);
                    if (refCounts_[static_cast<std::size_t>(modelId)] == 0) {
                        RemoveModel(modelId);
                        return true;
                    }
                }
            }
        }
        entity = previous;
    }
    return false;
}

bool WorldStreaming::AreTexturesUsedByRequestedModels(std::int32_t slot) const {
    // CStreaming::AreTexturesUsedByRequestedModels (0x409A90): a DFF of this dictionary on the
    // request list or in a channel being read.
    for (auto i = Info(kResourceRequestListStart).next; i != kResourceRequestListEnd; i = Info(i).next) {
        if (IsDff(i) && TxdSlot(i) == slot) {
            return true;
        }
    }
    for (const auto& channel : channels_) {
        for (const auto model : channel.models) {
            if (model != -1 && IsDff(model) && TxdSlot(model) == slot) {
                return true;
            }
        }
    }
    return false;
}

bool WorldStreaming::RemoveLeastUsedModel(std::uint8_t flags) {
    // CStreaming::RemoveLeastUsedModel (0x40CFD0). Peds and vehicles are not streamed by this
    // world path, so their branches never remove anything.
    for (auto i = Info(kResourceLoadedListEnd).prev; i != kResourceLoadedListStart; i = Info(i).prev) {
        if (Info(i).flags & flags) {
            continue;
        }
        if (IsDff(i) && refCounts_[static_cast<std::size_t>(i)] == 0) {
            RemoveModel(i);
            return true;
        }
        if (IsTxd(i) && txdRefs_[static_cast<std::size_t>(i - kResourceTxd)] == 0 &&
            !AreTexturesUsedByRequestedModels(i - kResourceTxd)) {
            RemoveModel(i);
            return true;
        }
    }
    if (!loadingScene_ && DeleteLeastUsedEntityRwObject(false, flags)) {
        return true;
    }
    return DeleteLeastUsedEntityRwObject(true, flags);
}

void WorldStreaming::MakeSpaceFor(std::uint32_t bytes) {
    // CStreaming::MakeSpaceFor (0x40E120).
    StreamingProfileScope scope(*this, StreamingStepProfile::MakeSpace);
    while (memoryUsed_ >= memoryAvailable_ - bytes) {
        if (!RemoveLeastUsedModel(kStreamLoadingScene)) {
            DeleteRwObjectsBehindCamera(memoryAvailable_ - bytes);
            return;
        }
    }
}

template <typename List>
bool WorldStreaming::DeleteRwObjectsBehindCameraInSectorList(const List& list, std::uint32_t memoryToClean) {
    // 0x409940.
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const auto entity = *it;
        auto& data = entityData_[static_cast<std::size_t>(entity)];
        if (data.scanCode == scanCode_) {
            continue;
        }
        data.scanCode = scanCode_;
        const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
        if (!data.streamingDontDelete && render.hasRwObject && Info(render.model).InList() && contactEntity != entity) {
            const auto model = render.model;
            DeleteRwObject(entity);
            if (refCounts_[static_cast<std::size_t>(model)] == 0) {
                RemoveModel(model);
                if (memoryUsed_ < memoryToClean) {
                    return true;
                }
            }
        }
    }
    return false;
}

template <typename List>
bool WorldStreaming::DeleteRwObjectsNotInFrustumInSectorList(const List& list, std::uint32_t memoryToClean) {
    // 0x4099E0: invisible or off-screen entities.
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const auto entity = *it;
        auto& data = entityData_[static_cast<std::size_t>(entity)];
        if (data.scanCode == scanCode_) {
            continue;
        }
        data.scanCode = scanCode_;
        const auto& render = renderer_.Entities()[static_cast<std::size_t>(entity)];
        if (!data.streamingDontDelete && render.hasRwObject && (!render.visible || !EntityOnScreen(entity)) &&
            Info(render.model).InList()) {
            const auto model = render.model;
            DeleteRwObject(entity);
            if (refCounts_[static_cast<std::size_t>(model)] == 0) {
                RemoveModel(model);
                if (memoryUsed_ < memoryToClean) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool WorldStreaming::DeleteBehindCameraSector(std::int32_t x, std::int32_t y, std::uint32_t memoryToClean, bool frustum) {
    const auto& buildings = buildings_[static_cast<std::size_t>(y * kSectors + x)];
    const auto& dummies = dummies_[static_cast<std::size_t>(y * kSectors + x)];
    if (frustum) {
        return DeleteRwObjectsNotInFrustumInSectorList(buildings, memoryToClean) ||
               DeleteRwObjectsNotInFrustumInSectorList(dummies, memoryToClean);
    }
    return DeleteRwObjectsBehindCameraInSectorList(buildings, memoryToClean) ||
           DeleteRwObjectsBehindCameraInSectorList(dummies, memoryToClean);
}

std::vector<BehindCameraStep> BehindCameraWalk(const Vector3& camera, const Vector3& forward) {
    // 0x40D7C0. The camera's sector is floor(x * 0.02 + 60) (FMUL 0x858B38, FADD 0x858B34, both
    // rounded to float at PC=24, then floor and _ftol), not the x / 50 of the other queries.
    const auto sectorOf = [](float v) {
        const float scaled = v * 0.02f + 60.0f;
        return static_cast<std::int32_t>(std::floor(static_cast<double>(scaled)));
    };
    const auto low = [](std::int32_t v) { return v < 1 ? 0 : v; };         // (v < 1) - 1 & v
    const auto high = [](std::int32_t v) { return v > 0x76 ? 0x77 : v; };  // at most 119
    const std::int32_t cx = sectorOf(camera.x), cy = sectorOf(camera.y);
    // The walk runs along the axis the camera looks along more: y unless |y| < |x| (FCOMPP, TEST
    // AH,5, JP at 0x40D873, so a NaN walks along y).
    const bool alongY = !(std::fabs(forward.y) < std::fabs(forward.x));
    const std::int32_t along = alongY ? cy : cx, across = alongY ? cx : cy;
    const float facing = alongY ? forward.y : forward.x;
    const std::int32_t acrossFirst = low(across - 10), acrossLast = high(across + 10);

    std::vector<BehindCameraStep> steps;
    const auto visitRow = [&](std::int32_t row, bool notOnScreen) {
        for (std::int32_t column = acrossFirst; column <= acrossLast; ++column) {
            BehindCameraStep sector{BehindCameraStep::Sector, notOnScreen};
            sector.x = alongY ? column : row;
            sector.y = alongY ? row : column;
            steps.push_back(sector);
        }
    };
    const auto pass = [&](std::int32_t from, std::int32_t to, std::int32_t step, bool notOnScreen) {
        if ((step > 0 && from > to) || (step < 0 && from < to)) {
            // Deviation: with the camera more than about nine sectors off the grid along the walk
            // the executable runs this loop through all 2^32 rows, each clamped to 0..119 for the
            // sector lists. In one pass the scan code lets a list be looked at only once, so the
            // rows are walked once each in the order the executable first reaches them; the
            // repeat sectors it indexes by the unclamped row are not held here.
            std::vector<bool> seen(kSectors, false);
            const auto once = [&](std::int32_t row) {
                const std::int32_t clamped = std::clamp(row, 0, kSectors - 1);
                if (!seen[static_cast<std::size_t>(clamped)]) {
                    seen[static_cast<std::size_t>(clamped)] = true;
                    visitRow(clamped, notOnScreen);
                }
            };
            if (step > 0) {
                for (std::int32_t row = std::min(from, kSectors - 1); row < kSectors; ++row) {
                    once(row);
                }
                for (std::int32_t row = 0; row < to; ++row) {
                    once(row);
                }
                once(0);
            } else {
                for (std::int32_t row = std::max(from, 0); row >= 0; --row) {
                    once(row);
                }
                for (std::int32_t row = kSectors - 1; row > to; --row) {
                    once(row);
                }
                once(kSectors - 1);
            }
            return;
        }
        for (std::int32_t row = from; row != to; row += step) {
            visitRow(row, notOnScreen);
        }
    };
    const BehindCameraStep newScan{BehindCameraStep::NewScanCode};

    // Behind the camera: rows 10 to 3 back, the far ones first. "Facing backwards" is
    // TEST AH,0x41 / JNZ after comparing with 0 (0x40DD01), true for a NaN as well.
    const bool backwards = !(facing > 0.0f);
    std::int32_t from, to, step;
    if (backwards) {
        to = high(along + 2);
        from = high(along + 10);
        step = -1;
    } else {
        step = 1;
        from = low(along - 10);
        to = low(along - 2);
    }
    steps.push_back(newScan);
    pass(from, to, step, false);

    // From the front: the same depth on the other side, off-screen entities, then everything.
    std::int32_t back;
    if (backwards) {
        back = high(along + 2);
        step = -1;
        from = low(along - 10);
    } else {
        back = low(along - 2);
        from = high(along + 10);
        step = 1;
    }
    steps.push_back(newScan);
    pass(from, back, -step, true);
    if (alongY) {
        // Only this branch frees the referenced TXDs, and its last pass keeps the scan code, so
        // the entities the off-screen pass already looked at are skipped.
        steps.push_back({BehindCameraStep::RemoveReferencedTxds});
    } else {
        steps.push_back(newScan);
    }
    pass(from, back, -step, false);
    return steps;
}

void WorldStreaming::DeleteRwObjectsBehindCamera(std::uint32_t memoryToClean) {
    // CStreaming::DeleteRwObjectsBehindCamera (0x40D7C0), run when the memory in use reaches
    // memoryToClean. The repeat sectors (objects) are not held here and RemoveReferencedTxds has
    // no TXDs to free; the sector lists are those of the coordinates limited to the grid.
    if (memoryUsed_ < memoryToClean) {
        return;
    }
    const auto clampSector = [](std::int32_t v) { return std::clamp(v, 0, kSectors - 1); };
    for (const BehindCameraStep& step : BehindCameraWalk(inputs_.camera, inputs_.cameraForward)) {
        if (step.kind == BehindCameraStep::NewScanCode) {
            AdvanceScanCode();
        } else if (step.kind == BehindCameraStep::Sector &&
                   DeleteBehindCameraSector(clampSector(step.x), clampSector(step.y), memoryToClean, step.notOnScreen)) {
            return;
        }
    }
    // 0x40DFxx: then the least used models until enough is free.
    while (memoryUsed_ >= memoryToClean) {
        if (!RemoveLeastUsedModel(0)) {
            break;
        }
    }
}

// --- Frame ---

void WorldStreaming::Update(const StreamingUpdateInputs& inputs) {
    // CStreaming::Update (0x40E670) for the world: buildings and dummies around the camera
    // (LODs from 50 m above ground), loading, then the collision-free IPL streaming.
    inputs_ = inputs;
    profile_ = {};
    const auto updateStart = profiling_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    UpdateParts(inputs);
    if (profiling_) {
        profile_.totalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - updateStart).count();
    }
}

void WorldStreaming::UpdateParts(const StreamingUpdateInputs& inputs) {
    if (inputs.paused) {
        return;
    }
    // 0x40E6C9: not while the last render scan found an unloaded model near or ahead of the
    // camera (CRenderer::ms_loadingPriority); those requests have the reads to themselves.
    if (!loadingPriority_) {
        StreamingProfileScope scope(*this, StreamingStepProfile::Requests);
        if (inputs.cameraHeightAboveGround >= 50.0f) {
            if (inputs.currArea == 0) {
                AddLodsToRequestList(inputs.camera, 0);
            }
        } else if (inputs.renderOutsideTunnels) {
            AddModelsToRequestList(inputs.camera, 0);
        }
    }
    if (options_.preloadRadius > 0.0f) {
        // Deviation (StreamingOptions::preloadRadius, bug 151): the ring around the camera, the
        // ring ahead of the player's vehicle and the LODs all around.
        {
            StreamingProfileScope scope(*this, StreamingStepProfile::PreloadCamera);
            PreloadModelsAround(inputs.camera, options_.preloadRadius, options_.preloadMargin);
        }
        if (options_.prefetchSeconds > 0.0f && inputs.playerInVehicle) {
            StreamingProfileScope scope(*this, StreamingStepProfile::PreloadAhead);
            // m_vecMoveSpeed is in metres per 1/50 s.
            const Vector3& v = inputs.playerVehicleSpeed;
            const float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) * 50.0f;
            const float ahead = std::min(speed * options_.prefetchSeconds, options_.prefetchMaxDistance);
            const float radius = std::min(options_.preloadRadius, options_.prefetchRadius);
            if (ahead > 0.25f * radius) {
                const float scale = ahead / (speed / 50.0f);
                PreloadModelsAround({inputs.player.x + v.x * scale, inputs.player.y + v.y * scale, inputs.player.z + v.z * scale},
                                    radius, options_.preloadMargin);
            }
        }
        if (options_.lodsAllAround && inputs.currArea == 0) {
            StreamingProfileScope scope(*this, StreamingStepProfile::PreloadLods);
            PreloadLodsAround(inputs.camera, options_.preloadMargin);
        }
    }
    if (profiling_) {
        for (auto i = Info(kResourceRequestListStart).next; i != kResourceRequestListEnd; i = Info(i).next) {
            ++profile_.requestsBeforeLoad;
        }
    }
    {
        StreamingProfileScope scope(*this, StreamingStepProfile::LoadRequested);
        LoadRequestedModels();
        if (options_.nearVisibleFirst) {
            // Deviation: the other channel too, every step.
            LoadRequestedModels();
        }
    }
    {
        StreamingProfileScope scope(*this, StreamingStepProfile::LoadIpls);
        LoadIpls(inputs.player, false);
    }
    {
        StreamingProfileScope scope(*this, StreamingStepProfile::EnsureIpls);
        EnsureIplsAreInMemory(inputs.player);
    }
    StreamingProfileScope scope(*this, StreamingStepProfile::Purge);
    PurgeRequestList();
}

void WorldStreaming::LoadScene(const StreamingUpdateInputs& inputs) {
    // CStreaming::LoadScene (0x40ED80) for the world.
    inputs_ = inputs;
    loadingScene_ = true;
    loadingPriority_ = false; // 0x40EC4F
    for (auto i = Info(kResourceRequestListEnd).prev; i != kResourceRequestListStart;) {
        const auto previous = Info(i).prev;
        if (!(Info(i).flags & kStreamDontRemoveInLoadScene)) {
            RemoveModel(i);
        }
        i = previous;
    }
    // DeleteAllRwObjects.
    for (std::size_t entity = 0; entity < entityData_.size(); ++entity) {
        if (entityData_[entity].alive && !entityData_[entity].streamingDontDelete) {
            DeleteRwObject(static_cast<std::int32_t>(entity));
        }
    }
    // RequestBigBuildings: CRenderer::ShouldModelBeStreamed (distance < draw distance x
    // LOD multiplier, capped by the far plane).
    for (std::size_t entity = entityData_.size(); entity-- > 0;) {
        const auto& render = renderer_.Entities()[entity];
        if (!entityData_[entity].alive || !render.bigBuilding) {
            continue;
        }
        const Vector3& position = render.lod >= 0 ? renderer_.Entities()[static_cast<std::size_t>(render.lod)].position
                                                  : render.position;
        const float distance = Distance(inputs.camera, position);
        const float drawRadius = std::min(inputs.lodDistMultiplier *
                                              renderer_.Models()[static_cast<std::size_t>(render.model)].drawDistance,
                                          inputs.farClipPlane);
        if (distance < drawRadius) {
            RequestModel(render.model, 0);
        }
    }
    LoadIpls(inputs.camera, true);
    LoadAllRequestedModels(false);
    AddModelsToRequestList(inputs.camera, kStreamLoadingScene);
    LoadAllRequestedModels(false);
    if (options_.preloadRadius > 0.0f) {
        // Deviation (StreamingOptions::preloadRadius, bug 151): the whole ring and the LODs
        // around the camera load with the scene, behind the loading screen.
        PreloadModelsAround(inputs.camera, options_.preloadRadius, options_.preloadMargin);
        if (options_.lodsAllAround && inputs.currArea == 0) {
            PreloadLodsAround(inputs.camera, options_.preloadMargin);
        }
        LoadAllRequestedModels(false);
    }
    // InstanceLoadedModels: 80 m (40 m inside) of sectors.
    const float radius = inputs.currArea == 0 ? 80.0f : 40.0f;
    const std::int32_t startX = std::max(SectorX(inputs.camera.x - radius), 0);
    const std::int32_t startY = std::max(SectorX(inputs.camera.y - radius), 0);
    const std::int32_t endX = std::min(SectorX(inputs.camera.x + radius), kSectors - 1);
    const std::int32_t endY = std::min(SectorX(inputs.camera.y + radius), kSectors - 1);
    for (std::int32_t y = startY; y <= endY; ++y) {
        for (std::int32_t x = startX; x <= endX; ++x) {
            for (const auto* list : {&buildings_[static_cast<std::size_t>(y * kSectors + x)],
                                     &dummies_[static_cast<std::size_t>(y * kSectors + x)]}) {
                for (auto it = list->rbegin(); it != list->rend(); ++it) {
                    if (IsInCurrentArea(*it)) {
                        CreateRwObject(*it);
                    }
                }
            }
        }
    }
    for (auto& info : infos_) {
        info.flags &= static_cast<std::uint8_t>(~kStreamLoadingScene);
    }
    loadingScene_ = false;
    sceneLoaded_ = true;
}

namespace {

// The sector cells a convex polygon (sector coordinates) covers, row by row from the lowest,
// each row from the left: the cells CWorldScan::ScanWorld (0x72CAE0) hands its callback. The
// exe walks the polygon's edges with rounding of its own; here a cell is visited when its square
// meets the polygon (docs/notes/streaming.ru.md, deviations).
template <typename Visit>
void ScanPolygon(std::vector<std::pair<float, float>> points, std::int32_t cells, Visit&& visit) {
    // 0x72CB90: the exe first wraps the points in their convex hull (gift wrapping by angle);
    // the corners of the view window alone do not join the camera to every side.
    std::sort(points.begin(), points.end());
    points.erase(std::unique(points.begin(), points.end()), points.end());
    if (points.size() >= 3) {
        const auto cross = [](const std::pair<float, float>& o, const std::pair<float, float>& a,
                              const std::pair<float, float>& b) {
            return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
        };
        std::vector<std::pair<float, float>> hull(points.size() * 2);
        std::size_t k = 0;
        for (std::size_t i = 0; i < points.size(); ++i) {
            while (k >= 2 && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.0f) --k;
            hull[k++] = points[i];
        }
        for (std::size_t i = points.size() - 1, t = k + 1; i-- > 0;) {
            while (k >= t && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.0f) --k;
            hull[k++] = points[i];
        }
        hull.resize(k - 1);
        points = std::move(hull);
    }
    float minY = points[0].second, maxY = points[0].second;
    for (const auto& p : points) {
        minY = std::min(minY, p.second);
        maxY = std::max(maxY, p.second);
    }
    const std::int32_t rowFrom = std::max(static_cast<std::int32_t>(std::floor(minY)), 0);
    const std::int32_t rowTo = std::min(static_cast<std::int32_t>(std::floor(maxY)), cells - 1);
    for (std::int32_t row = rowFrom; row <= rowTo; ++row) {
        const float y0 = static_cast<float>(row), y1 = static_cast<float>(row + 1);
        float left = 1e30f, right = -1e30f;
        const auto take = [&](float x) {
            left = std::min(left, x);
            right = std::max(right, x);
        };
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& a = points[i];
            const auto& b = points[(i + 1) % points.size()];
            if (a.second >= y0 && a.second <= y1) {
                take(a.first);
            }
            for (const float y : {y0, y1}) {
                if ((a.second - y) * (b.second - y) < 0.0f) {
                    take(a.first + (b.first - a.first) * (y - a.second) / (b.second - a.second));
                }
            }
        }
        if (left > right) {
            continue;
        }
        const std::int32_t from = std::max(static_cast<std::int32_t>(std::floor(left)), 0);
        const std::int32_t to = std::min(static_cast<std::int32_t>(std::floor(right)), cells - 1);
        for (std::int32_t column = from; column <= to; ++column) {
            visit(column, row);
        }
    }
}

// ScanSectorList (0x554870) and ScanBigBuildingList (0x554B60): the sector centre within the
// radius or ahead of the camera heading CRenderer::ConstructRenderList stored.
bool SectorNearCamera(std::int32_t x, std::int32_t y, std::int32_t middle, float size, float radiusSquared,
                      float maxAngle, const Vector3& camera, float heading) {
    const double dx = static_cast<double>(x - middle) * size + size * 0.5 - camera.x;
    const double dy = static_cast<double>(y - middle) * size + size * 0.5 - camera.y;
    if (dx * dx + dy * dy < radiusSquared) {
        return true;
    }
    const float angle = LimitRadianAngle(static_cast<float>(std::atan2(-dx, dy) - heading));
    return std::fabs(angle) < maxAngle;
}

}

std::array<float, 4> WorldStreaming::EntityAddedRect(std::int32_t entity) const {
    const Rect& r = entityData_[static_cast<std::size_t>(entity)].added;
    return {r.left, r.bottom, r.right, r.top};
}

void WorldStreaming::ScanWorld(const RendererInputs& inputs) {
    // CRenderer::ScanWorld (0x554FE0): the polygon of the camera and the corners of the view
    // window at 300 m (kMaxLodDistance; RendererInputs::hdMaxDistance) over the 50 m sectors, then the camera and the corners at
    // the far plane over the 200 m LOD sectors. One scan code covers both.
    const auto& camera = inputs.camera;
    const Vector3& position = camera.Position();
    const Vector3& f = camera.Forward();
    const Vector3& r = camera.Right();
    const Vector3& u = camera.Up();
    // ConstructRenderList (0x555839): ms_fCameraHeading from the camera matrix's forward axis.
    const float heading = static_cast<float>(std::atan2(-static_cast<double>(f.x), static_cast<double>(f.y)));
    const auto polygon = [&](float depth, float cellSize, float middle) {
        std::vector<std::pair<float, float>> points;
        points.reserve(5);
        const auto add = [&](float x, float y) { points.emplace_back(x / cellSize + middle, y / cellSize + middle); };
        add(position.x, position.y);
        const float wx = depth * camera.ViewWindowX(), wy = depth * camera.ViewWindowY();
        for (const auto& [sx, sy] : {std::pair{-1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}}) {
            add(position.x + f.x * depth + r.x * sx * wx + u.x * sy * wy,
                position.y + f.y * depth + r.y * sx * wx + u.y * sy * wy);
        }
        return points;
    };
    AdvanceScanCode();
    scanSectors_.clear();
    scanBigBuildings_.clear();
    ScanPolygon(polygon(inputs.hdMaxDistance, 50.0f, 60.0f), kSectors, [&](std::int32_t x, std::int32_t y) {
        const bool nearCamera = SectorNearCamera(x, y, 60, 50.0f, 10000.0f, 0.36f, position, heading);
        for (const auto* list : {&buildings_[static_cast<std::size_t>(y * kSectors + x)],
                                 &dummies_[static_cast<std::size_t>(y * kSectors + x)]}) {
            for (auto it = list->rbegin(); it != list->rend(); ++it) {
                auto& data = entityData_[static_cast<std::size_t>(*it)];
                if (data.scanCode != scanCode_) {
                    data.scanCode = scanCode_;
                    scanSectors_.push_back({*it, nearCamera});
                }
            }
        }
    });
    ScanPolygon(polygon(camera.Far(), 200.0f, 15.0f), kLodSectors, [&](std::int32_t x, std::int32_t y) {
        const bool nearCamera = SectorNearCamera(x, y, 15, 200.0f, 80000.0f, 0.7f, position, heading);
        const auto& list = lods_[static_cast<std::size_t>(y * kLodSectors + x)];
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            auto& data = entityData_[static_cast<std::size_t>(*it)];
            if (data.scanCode != scanCode_) {
                data.scanCode = scanCode_;
                scanBigBuildings_.push_back({*it, nearCamera});
            }
        }
    });
}

const RenderLists& WorldStreaming::ConstructRenderList(const RendererInputs& inputs) {
    rendererInputs_ = inputs;
    rendererInputsSet_ = true;
    RendererInputs scan = inputs;
    scan.numPriorityRequests = numPriorityRequests_;
    if (options_.hdMaxDistance > 0.0f) {
        // Deviation (StreamingOptions::hdMaxDistance): HD models reach farther than 300 m.
        scan.hdMaxDistance = options_.hdMaxDistance;
    }
    // Deviation (StreamingOptions::entityFade): fades per entity; the scene LoadScene just loaded
    // starts opaque, as its models do.
    scan.entityFade = options_.entityFade;
    // Deviation (StreamingOptions::entityFadeHoldSeconds, bug 293): in 30 FPS frames.
    scan.entityFadeHoldFrames = options_.entityFadeHoldSeconds > 0.0f
        ? static_cast<std::int32_t>(options_.entityFadeHoldSeconds * 30.0f + 0.5f) : 0;
    // Deviation (SetInstantScene, bug 235): during a cutscene every list starts opaque.
    scan.snapEntityFades = sceneLoaded_ || instantScene_;
    listAfterLoadScene_ = sceneLoaded_;
    sceneLoaded_ = false;
    const RenderLists* lists = nullptr;
    // Deviation (SetInstantScene, bug 235): what the list requested loads at once
    // (LoadAllRequestedModels) and the list is built again with it, so the view is complete in
    // the frame it is first drawn. Each pass can only add the HD children of LODs it loaded.
    for (std::int32_t pass = 0; pass < (instantScene_ ? kInstantScenePasses : 1); ++pass) {
        ScanWorld(scan);
        lists = &renderer_.ConstructRenderList(scan, scanSectors_, scanBigBuildings_);
        loadingPriority_ = renderer_.LoadingPriority();
        // ScanSectorList / ScanBigBuildingList: a StreamMe entity requests its model.
        for (std::size_t i = 0; i < lists->streamRequests.size(); ++i) {
            RequestModel(lists->streamRequests[i], 0);
            // The renderer requests only what is on screen (ScanSectorList) or ahead (the LOD sectors).
            RankRequest(lists->streamRequests[i], lists->streamRequestDistances[i]);
        }
        if (!instantScene_ || lists->streamRequests.empty()) {
            break;
        }
        const std::int64_t loadedBefore = numModelsLoaded_;
        LoadAllRequestedModels(false);
        ++instantSceneLoads_;
        if (numModelsLoaded_ == loadedBefore) {
            break; // nothing new (out of memory, or a model without data): this list stands
        }
    }
    // CStreaming::StartRenderEntities, then RenderEntity for each drawn entity in draw order.
    renderLink_ = -1;
    for (const auto entity : lists->visibleLods) {
        LinkRender(entity);
    }
    for (const auto entity : lists->visibleEntities) {
        LinkRender(entity);
    }
    for (const auto* alpha : {&lists->alphaEntities, &lists->alphaUnderwaterEntities}) {
        for (const auto& entry : *alpha) {
            LinkRender(entry.entity);
        }
    }
    return *lists;
}

}

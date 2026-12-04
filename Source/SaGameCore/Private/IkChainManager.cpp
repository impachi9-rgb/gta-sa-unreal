// Adapted from gtasa-pc-matching, src/Game/Ragdoll/IKChain.cpp (GPL-3.0).
// Exact revisions, the existing consumer and oracle limits: docs/notes/ik_chain_manager.ru.md.
#include "IkChainManager.h"
#include "PedPhysicsInternal.h"
#include <cassert>

namespace sa {
// 0x6180A0 -> CList_c::AddItem (0x4A8DF0): ascending insertion, descending take order.
bool InitializeIkChainManager(IkChainManagerState& state) {
    for (std::int32_t chain = 0; chain < IkChainManagerCapacity; ++chain) {
        const auto previousHead = state.free.first;
        state.links[chain] = {-1, previousHead};
        if (previousHead != -1) state.links[previousHead].previous = chain;
        else state.free.last = chain;
        state.free.first = chain;
        ++state.free.count;
    }
    return true;
}

// 0x6180D0 inlines IKChain_c::Exit: return each bone, release the array, then
// clear its pointer. CList_c::RemoveAll (0x4A8EB0) clears only the two headers.
void ExitIkChainManager(IkChainManagerState& state, BoneNodeManager& bones, const IkChainArrayRelease& release) {
    for (auto chain = state.active.first; chain != -1; chain = state.links[chain].next) {
        auto& entry = state.payload[chain];
        assert(entry.nodeCount <= 0 || (entry.nodes && entry.nodes->size() >= static_cast<std::size_t>(entry.nodeCount)));
        for (std::int32_t bone = 0; bone < entry.nodeCount; ++bone) {
            ReturnBoneNode(bones, (*entry.nodes)[static_cast<std::size_t>(bone)]);
        }
        release(chain, entry.arrayResource);
        entry.nodes.reset();
        entry.arrayResource = 0;
    }
    state.active = {};
    state.free = {};
}

// 0x618140: Exit before repopulating all 32 free entries; no element constructors.
void ResetIkChainManager(IkChainManagerState& state, BoneNodeManager& bones, const IkChainArrayRelease& release) {
    ExitIkChainManager(state, bones, release);
    InitializeIkChainManager(state);
}

namespace {
// List_c::AddItem (0x4A8DF0): to the head.
void AddItem(IkChainManagerState& state, IkChainList& list, std::int32_t item) {
    const auto head = list.first;
    list.first = item;
    state.links[item] = {-1, head};
    if (head != -1) state.links[head].previous = item;
    else list.last = item;
    ++list.count;
}
// List_c::RemoveItem (0x4A8E30): the item's own links are left as they were.
void RemoveItem(IkChainManagerState& state, IkChainList& list, std::int32_t item) {
    const auto next = state.links[item].next;
    const auto previous = state.links[item].previous;
    if (next != -1) state.links[next].previous = previous;
    else list.last = previous;
    if (previous != -1) state.links[previous].next = next;
    else list.first = next;
    --list.count;
}
} // namespace

// 0x618750: m_ikChainPool.RemoveHead (List_c::RemoveHead 0x4A8E70); the taken item's links stay.
std::optional<std::int32_t> TakeIkChain(IkChainManagerState& state) {
    const auto head = state.free.first;
    if (head == -1) return std::nullopt;
    if (head == state.free.last) {
        state.free.first = state.free.last = -1;
    } else {
        state.free.first = state.links[head].next;
        if (state.free.first != -1) state.links[state.free.first].previous = -1;
    }
    --state.free.count;
    return head;
}

// 0x618750 after a successful IKChain_c::Init: m_ikChainList.AddItem.
void ActivateIkChain(IkChainManagerState& state, std::int32_t chain) {
    AddItem(state, state.active, chain);
}

// 0x618750 after a refused IKChain_c::Init: m_ikChainPool.AddItem.
void ReturnIkChainToPool(IkChainManagerState& state, std::int32_t chain) {
    AddItem(state, state.free, chain);
}

// 0x618170: IKChain_c::Exit (0x617870: the nodes back, the array freed and nulled), then
// m_ikChainList.RemoveItem and m_ikChainPool.AddItem.
void RemoveIkChain(IkChainManagerState& state, BoneNodeManager& bones, std::int32_t chain, const IkChainArrayRelease& release) {
    auto& entry = state.payload[chain];
    for (std::int32_t bone = 0; bone < entry.nodeCount; ++bone) {
        ReturnBoneNode(bones, (*entry.nodes)[static_cast<std::size_t>(bone)]);
    }
    release(chain, entry.arrayResource);
    entry.nodes.reset();
    entry.arrayResource = 0;
    RemoveItem(state, state.active, chain);
    AddItem(state, state.free, chain);
}

std::int32_t CountActiveIkChains(const IkChainManagerState& state) {
    return state.active.count;
}

// 0x618800. MagnitudeSqr (0x406DA0) and range*range stay on the x87 stack:
// round every operation to PC=24 while retaining its wider exponent range.
bool CanAcceptIk(const IkAcceptanceInputs& in, float range) {
    if (!in.hasRwMatrix || !in.alive || !in.onScreen) return false;
    if (in.cameraMode == 7 || !(range < 999.0f)) return true;
    const float dx = in.pedPosition.x - in.cameraPosition.x;
    const float dy = in.pedPosition.y - in.cameraPosition.y;
    const float dz = in.pedPosition.z - in.cameraPosition.z;
    using pedphys::Round24;
    const double xx = Round24(static_cast<double>(dx) * dx);
    const double yy = Round24(static_cast<double>(dy) * dy);
    const double zz = Round24(static_cast<double>(dz) * dz);
    const double distanceSquared = Round24(Round24(xx + yy) + zz);
    const double rangeSquared = Round24(static_cast<double>(range) * range);
    return !(distanceSquared > rangeSquared);
}

// 0x618210: both a missing secondary IK manager and an empty LOOK_AT slot give +0.
Vector3 GetIkLookAtOffset(const IkLookAtTask* task) {
    return task ? task->GetLookAtOffset() : Vector3{};
}
} // namespace sa

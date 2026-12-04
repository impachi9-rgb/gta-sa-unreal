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

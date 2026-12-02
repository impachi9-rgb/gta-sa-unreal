#include "BoneNodeManager.h"
#include <cassert>

namespace sa {
// BoneNodeManager_c::Constructor, 0x617330. Element ctor: 0x616B30;
// its base link ctor 0x4A8DB0 clears both links before the next element.
void ConstructBoneNodeManager(BoneNodeManager& state, const BoneNodeLifecycle& lifecycle) {
    for (std::int32_t node = 0; node < BoneNodeManagerCapacity; ++node) {
        lifecycle.construct(node);
        state.links[node] = {};
    }
    state.first = state.last = -1;
    state.available = 0;
}

// BoneNodeManager_c::Destructor, 0x617390. The list destructor 0x4A8DE0
// is empty; element destructor 0x616B80 runs in reverse order, without Reset.
void DestroyBoneNodeManager(BoneNodeManager& state, const BoneNodeLifecycle& lifecycle) {
    (void)state;
    for (auto node = BoneNodeManagerCapacity; node > 0; --node) lifecycle.destroy(node - 1);
}

// BoneNodeManager_c::ReturnBoneNode, 0x617470 -> 0x4A8DF0 (prepend).
void ReturnBoneNode(BoneNodeManager& state, std::int32_t node) {
    assert(node >= 0 && node < BoneNodeManagerCapacity);
    const auto oldFirst = state.first;
    state.first = node;
    state.links[node].previous = -1;
    state.links[node].next = oldFirst;
    if (oldFirst != -1) state.links[oldFirst].previous = node;
    else state.last = node;
    ++state.available;
}

// BoneNodeManager_c::Init, 0x6173F0: ascending insertions, descending take order.
bool InitializeBoneNodeManager(BoneNodeManager& state) {
    for (std::int32_t node = 0; node < BoneNodeManagerCapacity; ++node) ReturnBoneNode(state, node);
    return true;
}

// BoneNodeManager_c::Exit, 0x617420 -> 0x4A8EB0: clear the header only.
void ExitBoneNodeManager(BoneNodeManager& state) {
    state.first = state.last = -1;
    state.available = 0;
}

// BoneNodeManager_c::Reset, 0x617430: no element constructors/destructors.
void ResetBoneNodeManager(BoneNodeManager& state) {
    ExitBoneNodeManager(state);
    InitializeBoneNodeManager(state);
}

// BoneNodeManager_c::GetBoneNode, 0x617460 -> 0x4A8E70. Popped links stay intact.
std::optional<std::int32_t> TakeBoneNode(BoneNodeManager& state) {
    const auto node = state.first;
    if (node == -1) return std::nullopt;
    if (node == state.last) state.first = state.last = -1;
    else {
        state.first = state.links[node].next;
        if (state.first != -1) state.links[state.first].previous = -1;
    }
    --state.available;
    return node;
}

// BoneNodeManager_c::GetNumBoneNodesLeft, 0x617480 -> 0x4A8EC0.
std::int32_t CountAvailableBoneNodes(const BoneNodeManager& state) { return state.available; }
}

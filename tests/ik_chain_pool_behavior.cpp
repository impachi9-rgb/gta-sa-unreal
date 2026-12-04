// IKChainManager_c::AddIKChain (0x618750) and RemoveIKChain (0x618170) list moves as the host's
// look-at chains use them: expectations read from gtasa-pc-matching src/Game/Ragdoll/IKChain.cpp
// and src/Game/Effects/fxList.cpp (List_c::AddItem 0x4A8DF0, RemoveItem 0x4A8E30, RemoveHead
// 0x4A8E70), the same list code Init/Exit run under tests/ik_chain_manager_comparison.cpp.
#include "IkChainManager.h"

#include <iostream>
#include <vector>

namespace {
int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool ListsConsistent(const sa::IkChainManagerState& state, const sa::IkChainList& list) {
    std::int32_t count = 0, previous = -1;
    for (auto item = list.first; item != -1; item = state.links[item].next) {
        if (state.links[item].previous != previous || ++count > sa::IkChainManagerCapacity) return false;
        previous = item;
    }
    return previous == list.last && count == list.count;
}

sa::BoneNodeLifecycle NoPayload() {
    return {[](std::int32_t) {}, [](std::int32_t) {}};
}
} // namespace

int main() {
    sa::BoneNodeManager bones;
    sa::ConstructBoneNodeManager(bones, NoPayload());
    sa::InitializeBoneNodeManager(bones);
    sa::IkChainManagerState state;
    sa::InitializeIkChainManager(state);

    // Init added 0..31 to the head: the pool gives 31 first, then 30.
    const auto first = sa::TakeIkChain(state);
    Check(first && *first == 31, "the first chain is the pool's head, 31");
    Check(state.free.count == 31 && ListsConsistent(state, state.free), "the pool keeps 31 consistent entries");

    // A refused Init puts the chain back at the head: it is taken again next.
    sa::ReturnIkChainToPool(state, *first);
    Check(state.free.first == 31 && state.free.count == 32, "a refused chain is back at the pool's head");
    Check(sa::TakeIkChain(state) == 31, "the refused chain is taken again");

    // Two chains with nodes: the active list holds the newest first.
    std::vector<std::int32_t> taken;
    for (int i = 0; i < 3; ++i) taken.push_back(*sa::TakeBoneNode(bones));
    state.payload[31].nodeCount = 2;
    state.payload[31].nodes = std::vector<std::int32_t>{taken[0], taken[1]};
    sa::ActivateIkChain(state, 31);
    const auto second = sa::TakeIkChain(state);
    Check(second == 30, "the second chain is 30");
    state.payload[30].nodeCount = 1;
    state.payload[30].nodes = std::vector<std::int32_t>{taken[2]};
    sa::ActivateIkChain(state, 30);
    Check(state.active.first == 30 && state.active.last == 31 && sa::CountActiveIkChains(state) == 2,
        "the active list is 30, 31");
    Check(ListsConsistent(state, state.active) && ListsConsistent(state, state.free), "both lists consistent");
    Check(sa::CountAvailableBoneNodes(bones) == sa::BoneNodeManagerCapacity - 3, "three nodes borrowed");

    // RemoveIKChain of the older chain (the active list's tail): its nodes back, the release seen
    // before the payload is cleared, then the pool's head.
    std::vector<std::int32_t> released;
    sa::RemoveIkChain(state, bones, 31, [&](std::int32_t chain, std::uint32_t) {
        released.push_back(chain);
        Check(state.payload[chain].nodes.has_value(), "the release sees the payload before it is cleared");
    });
    Check(released == std::vector<std::int32_t>{31}, "the array of chain 31 is released once");
    Check(!state.payload[31].nodes && state.payload[31].nodeCount == 2, "Exit nulls the array, keeps the count");
    Check(state.active.first == 30 && state.active.last == 30 && state.active.count == 1, "only 30 is active");
    Check(state.free.first == 31 && state.free.count == 31, "31 is back at the pool's head");
    Check(ListsConsistent(state, state.active) && ListsConsistent(state, state.free), "lists consistent after removal");
    Check(sa::CountAvailableBoneNodes(bones) == sa::BoneNodeManagerCapacity - 1, "two nodes returned");

    // Removing the only active chain empties both headers of the active list.
    sa::RemoveIkChain(state, bones, 30, [](std::int32_t, std::uint32_t) {});
    Check(state.active.first == -1 && state.active.last == -1 && state.active.count == 0, "the active list is empty");
    Check(sa::CountAvailableBoneNodes(bones) == sa::BoneNodeManagerCapacity, "every node returned");

    // 32 chains, then the pool is empty: AddIKChain returns NULL.
    for (int i = 0; i < sa::IkChainManagerCapacity; ++i) {
        const auto chain = sa::TakeIkChain(state);
        Check(chain.has_value(), "the pool gives 32 chains");
        if (chain) {
            state.payload[*chain].nodeCount = 0;
            sa::ActivateIkChain(state, *chain);
        }
    }
    Check(!sa::TakeIkChain(state), "the 33rd chain is refused");
    Check(state.free.first == -1 && state.free.last == -1 && state.free.count == 0, "the pool's headers are empty");

    // Exit (CGame::Shutdown) releases every active chain in list order, newest first.
    released.clear();
    sa::ExitIkChainManager(state, bones, [&](std::int32_t chain, std::uint32_t) { released.push_back(chain); });
    Check(released.size() == 32 && released.front() == 0 && released.back() == 30, "Exit walks the active list from its head (the last activated, 0)");

    sa::ExitBoneNodeManager(bones);
    sa::DestroyBoneNodeManager(bones, NoPayload());
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ik_chain_pool_behavior: ok\n";
    return 0;
}

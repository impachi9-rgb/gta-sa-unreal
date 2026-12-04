#pragma once

#include "BoneNodeManager.h"
#include "IkLookAt.h"
#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace sa {
inline constexpr std::int32_t IkChainManagerCapacity = 32;
struct IkChainList {
    std::int32_t first{-1}, last{-1}, count{};
};
struct IkChainPoolPayload {
    std::int32_t nodeCount{}; // Exit leaves this value intact after releasing the array
    std::optional<std::vector<std::int32_t>> nodes;
    std::uint32_t arrayResource{}; // opaque host allocation, 0 is null
};
struct IkChainManagerState {
    std::array<BoneNodePoolLinks, IkChainManagerCapacity> links;
    std::array<IkChainPoolPayload, IkChainManagerCapacity> payload;
    IkChainList active, free;
    IkChainManagerState() = default;
    IkChainManagerState(const IkChainManagerState&) = delete;
    IkChainManagerState& operator=(const IkChainManagerState&) = delete;
    IkChainManagerState(IkChainManagerState&&) = delete;
    IkChainManagerState& operator=(IkChainManagerState&&) = delete;
};
// Valid disjoint intrusive lists. Init requires empty headers; active entries own
// nodeCount borrowed BoneNodeManager indices in nodes. The release callback observes
// the deallocation request before the payload is cleared, also for a null resource.
// It must not throw or mutate either manager, its live links or payloads.
using IkChainArrayRelease = std::function<void(std::int32_t chain, std::uint32_t resource)>;
SA_CORE_API bool InitializeIkChainManager(IkChainManagerState&); // 0x6180A0
SA_CORE_API void ExitIkChainManager(IkChainManagerState&, BoneNodeManager&, const IkChainArrayRelease&); // 0x6180D0
SA_CORE_API void ResetIkChainManager(IkChainManagerState&, BoneNodeManager&, const IkChainArrayRelease&); // 0x618140

// IKChainManager_c::AddIKChain (0x618750) and RemoveIKChain (0x618170) around IKChain_c::Init and
// Exit, which the caller runs: the pool's head is taken (List_c::RemoveHead 0x4A8E70); a chain
// whose Init succeeded goes to the head of the active list, a refused one back to the head of the
// pool (List_c::AddItem 0x4A8DF0). Removal hands the entry's borrowed nodes back as Exit does,
// unlinks it from the active list (List_c::RemoveItem 0x4A8E30) and puts it at the pool's head.
// The chain index must belong to the list it is moved from.
SA_CORE_API std::optional<std::int32_t> TakeIkChain(IkChainManagerState&);
SA_CORE_API void ActivateIkChain(IkChainManagerState&, std::int32_t chain);
SA_CORE_API void ReturnIkChainToPool(IkChainManagerState&, std::int32_t chain);
SA_CORE_API void RemoveIkChain(IkChainManagerState&, BoneNodeManager&, std::int32_t chain, const IkChainArrayRelease&);
SA_CORE_API std::int32_t CountActiveIkChains(const IkChainManagerState&);

// The ped's render object/matrix, alive and visibility queries are resolved by the
// caller. Positions are CPlaceable::GetPosition, from a matrix or placement.
struct IkAcceptanceInputs {
    bool hasRwMatrix{}, alive{}, onScreen{};
    std::int16_t cameraMode{};
    Vector3 pedPosition, cameraPosition;
};
SA_CORE_API bool CanAcceptIk(const IkAcceptanceInputs&, float range); // 0x618800
SA_CORE_API Vector3 GetIkLookAtOffset(const IkLookAtTask* task); // 0x618210: null if either task slot is empty
} // namespace sa

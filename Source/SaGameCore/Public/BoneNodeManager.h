#pragma once

#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {

inline constexpr std::int32_t BoneNodeManagerCapacity = 128;
struct BoneNodePoolLinks {
    std::int32_t previous{-1}, next{-1};
};
struct BoneNodeManager {
    std::array<BoneNodePoolLinks, BoneNodeManagerCapacity> links;
    std::int32_t first{-1}, last{-1}, available{};
};
// Host payload lifetime is separate from the manager's portable links. These
// callbacks observe entry to each element's constructor/destructor; they must
// not throw or mutate the manager. Indices identify the embedded host elements.
struct BoneNodeLifecycle {
    std::function<void(std::int32_t)> construct;
    std::function<void(std::int32_t)> destroy;
};
SA_CORE_API void ConstructBoneNodeManager(BoneNodeManager&, const BoneNodeLifecycle&);
SA_CORE_API void DestroyBoneNodeManager(BoneNodeManager&, const BoneNodeLifecycle&);
// Init requires an empty free list (freshly constructed or after Exit). Reset
// invalidates outstanding borrows. Return requires an in-range borrowed node;
// callers must not return the same node twice or mix different managers.
SA_CORE_API bool InitializeBoneNodeManager(BoneNodeManager&);
SA_CORE_API void ExitBoneNodeManager(BoneNodeManager&);
SA_CORE_API void ResetBoneNodeManager(BoneNodeManager&);
SA_CORE_API std::optional<std::int32_t> TakeBoneNode(BoneNodeManager&);
SA_CORE_API void ReturnBoneNode(BoneNodeManager&, std::int32_t node);
SA_CORE_API std::int32_t CountAvailableBoneNodes(const BoneNodeManager&);

}

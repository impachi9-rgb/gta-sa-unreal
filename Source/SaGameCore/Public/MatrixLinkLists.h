#pragma once

#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

namespace sa {

// Handles 0..5 are the head/tail pairs of used1, used2 and free.
// Elements use handles 6 + their index in the host-owned storage.
struct MatrixListLinks {
    std::int32_t previous{-1}, next{-1};
};
struct MatrixListStorage {
    std::optional<std::uint32_t> resource;
    std::span<MatrixListLinks> elements;
};
struct MatrixLinkLists {
    std::array<MatrixListLinks, 6> sentinels;
    MatrixListStorage storage;
};
struct MatrixListServices {
    std::function<MatrixListStorage(std::int32_t)> allocate;
    std::function<void(std::int32_t)> construct;
    std::function<void(std::int32_t)> destroy;
    std::function<void(std::uint32_t)> release;
};
// Valid linked neighbours, a distinct insertion target, and an element detached by the caller.
// Removed node links are retained, as in CMatrixLink.
SA_CORE_API void InsertMatrixLink(MatrixLinkLists&, std::int32_t after, std::int32_t element); // 0x54E8F0
SA_CORE_API void RemoveMatrixLink(MatrixLinkLists&, std::int32_t element); // 0x54E910

// Initialize fresh or shut-down state, with 0..INT32_MAX-6 elements. Positive
// capacities require a resource and sufficient storage. Services do not throw
// or mutate links; the host retains the storage until ShutdownMatrixLists.
SA_CORE_API void InitializeMatrixLists(MatrixLinkLists&, std::int32_t capacity, const MatrixListServices&);
SA_CORE_API void ShutdownMatrixLists(MatrixLinkLists&, const MatrixListServices&);
// list is 0 (used1), 1 (used2), or 2 (free). Only initialized, live lists may
// be traversed. Move accepts a linked element, including one in the destination.
SA_CORE_API std::int32_t CountMatrixList(const MatrixLinkLists&, std::int32_t list);
SA_CORE_API std::optional<std::int32_t> AddMatrixToList1(MatrixLinkLists&);
SA_CORE_API std::optional<std::int32_t> AddMatrixToList2(MatrixLinkLists&);
SA_CORE_API void MoveMatrixToList1(MatrixLinkLists&, std::int32_t element);
SA_CORE_API void MoveMatrixToList2(MatrixLinkLists&, std::int32_t element);
SA_CORE_API void MoveMatrixToFreeList(MatrixLinkLists&, std::int32_t element);

}

#pragma once

#include "PoolSlots.h"
#include <functional>

namespace sa {

struct PoolFlagStorage {
    std::optional<std::uint32_t> handle;
    std::span<std::uint8_t> entries;
};
struct IplPoolState {
    std::optional<std::uint32_t> objectStorage;
    PoolFlagStorage flags;
    std::int32_t capacity{}, cursor{};
    bool ownsStorage{};
};
struct IplPoolAllocationServices {
    // Allocate host-native records by count, without importing the x86 stride.
    std::function<std::optional<std::uint32_t>(std::int32_t)> allocateObjects;
    std::function<PoolFlagStorage(std::int32_t)> allocateFlags;
};

// Requires nonnegative capacity and a flag allocation containing at least that
// many entries. Zero-capacity allocations may return null resource handles.
SA_CORE_API void InitializeIplPool(IplPoolState& state, std::int32_t capacity,
    const IplPoolAllocationServices& services);
// These original lookups do not validate bounds: callers supply valid indices.
SA_CORE_API std::optional<std::int32_t> GetOccupiedPoolSlot(
    std::span<const std::uint8_t> flags, std::int32_t index);
// The signed reference's high 24 bits must resolve to an in-range index.
// Equality includes all eight flag bits, even when the slot is marked free.
SA_CORE_API std::optional<std::int32_t> ResolvePedPoolReference(
    std::span<const std::uint8_t> flags, std::uint32_t reference);

} // namespace sa

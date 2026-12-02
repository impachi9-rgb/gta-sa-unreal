#include "TypedPools.h"
#include <algorithm>
#include <bit>
#include <cassert>

namespace sa {

// CIplDefPool::Constructor, 0x405900 -> 0x1561B20.
void InitializeIplPool(IplPoolState& state, std::int32_t capacity,
    const IplPoolAllocationServices& services) {
    assert(capacity >= 0);
    state.objectStorage = services.allocateObjects(capacity);
    auto storage = services.allocateFlags(capacity);
    assert(storage.entries.size() >= static_cast<std::size_t>(capacity));
    state.flags.handle = storage.handle;
    state.ownsStorage = true;
    state.capacity = capacity;
    state.cursor = -1;
    state.flags.entries = storage.entries.first(static_cast<std::size_t>(capacity));
    std::fill(state.flags.entries.begin(), state.flags.entries.end(), std::uint8_t{0x80});
}

// CObjectPool::GetAt, 0x404870 -> 0x156DE60: occupancy alone, not generation.
std::optional<std::int32_t> GetOccupiedPoolSlot(std::span<const std::uint8_t> flags, std::int32_t index) {
    assert(index >= 0 && static_cast<std::size_t>(index) < flags.size());
    return (flags[static_cast<std::size_t>(index)] & 0x80) ? std::nullopt
                                                        : std::optional<std::int32_t>(index);
}

// CPedPool::GetAtRef, 0x404910: full-byte equality, no separate free-bit gate.
std::optional<std::int32_t> ResolvePedPoolReference(std::span<const std::uint8_t> flags,
    std::uint32_t reference) {
    const auto index = std::bit_cast<std::int32_t>(reference) >> 8;
    assert(index >= 0 && static_cast<std::size_t>(index) < flags.size());
    return flags[static_cast<std::size_t>(index)] == static_cast<std::uint8_t>(reference)
        ? std::optional<std::int32_t>(index) : std::nullopt;
}

} // namespace sa

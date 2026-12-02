#include "PoolSlots.h"

#include <cassert>
#include <limits>

namespace sa {

std::optional<std::int32_t> AllocatePoolSlot(std::span<std::uint8_t> slots, std::int32_t& cursor) {
    // 0x5522E0 double-link nodes, 0x552240 single-link nodes, 0x69D8E0 task allocators,
    // 0x61A500 tasks, 0x6E2A50 vehicles. Their slot selection and flag updates agree.
    assert(!slots.empty() && slots.size() <= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()));
    assert(cursor >= -1 && cursor < static_cast<std::int32_t>(slots.size()));
    const auto capacity = static_cast<std::int32_t>(slots.size());
    bool wrapped = false;
    for (;;) {
        ++cursor;
        if (cursor == capacity) {
            cursor = 0;
            if (wrapped) return std::nullopt;
            wrapped = true;
        }
        auto& flags = slots[static_cast<std::size_t>(cursor)];
        if (flags & 0x80) {
            flags = static_cast<std::uint8_t>(((flags & 0x7F) + 1) & 0x7F);
            return cursor;
        }
    }
}

}

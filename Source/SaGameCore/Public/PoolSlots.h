#pragma once

#include "SaCoreExport.h"
#include <cstdint>
#include <optional>
#include <span>

namespace sa {

// Bit 7 means free, bits 0..6 hold the generation. The cursor is -1 or a valid index.
// Storage must contain 1..INT32_MAX entries. Allocation updates it in place.
SA_CORE_API std::optional<std::int32_t> AllocatePoolSlot(
    std::span<std::uint8_t> slots, std::int32_t& cursor);

}

#include "TagManager.h"

#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

// Adapted after reading gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Control/tag.cpp. Overload addresses and integer widths confirmed in the EXE.
namespace sa {
// 0x49CC60 (body 0x156E900): descriptors only; do not clear the list or atomic user values.
void TagManager::ShutdownForRestart() {
    for (auto& tag : tags) { tag.alpha = 0; }
    numTagged = 0;
}

// 0x49CCB0: backward search preserves the last duplicate entity match.
std::int32_t TagManager::FindTagDesc(std::int32_t hostId) const {
    for (std::size_t i = tags.size(); i-- > 0;) {
        if (tags[i].hostId == hostId) { return static_cast<std::int32_t>(i); }
    }
    return -1;
}

// 0x49CCE0. This is the runtime model's flag encoding, not the IDE flag kIdeIsTag.
bool TagManager::IsTagModel(std::int32_t rwType, std::uint16_t flags, bool disabled) {
    return rwType == 1 && (flags & 0x7800u) == 0x3000u && !disabled;
}

// 0x49CD30 -> 0x732380: replace the complete 16-bit user value with the byte alpha.
void TagManager::SetAlpha(TagAtomicState& atomic, std::uint8_t alpha) { atomic.userValue = alpha; }

// 0x49CD40 -> 0x7323A0: the public alpha is the low byte, even for signed user values.
std::uint8_t TagManager::GetAlpha(const TagAtomicState& atomic) {
    return static_cast<std::uint8_t>(atomic.userValue);
}

// 0x49CF90: a present atomic takes precedence over the descriptor alpha.
std::uint8_t TagManager::GetAlpha(std::int32_t hostId, const TagAtomicState* atomic) const {
    if (atomic) { return GetAlpha(*atomic); }
    // The EXE dereferences a missing descriptor; unsupported host IDs fail explicitly here.
    return tags.at(static_cast<std::size_t>(FindTagDesc(hostId))).alpha;
}

// 0x49CDA0: unsigned-counter FILD correction, PC=24 division/multiply, _ftol's low dword.
std::int32_t TagManager::GetPercentageTagged() const {
    const auto round = pedphys::Round24;
    double tagged = static_cast<double>(numTagged);
    if (numTagged < 0) { tagged = round(tagged + 4294967296.0); }
    const double ratio = round(tagged / static_cast<double>(tags.size()));
    const double percent = round(ratio * 100.0);
    // FISTP qword integer-indefinite has a zero low dword. Valid tag counts are 0..150.
    if (!std::isfinite(percent)) { return 0; }
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(percent)));
}

// 0x49CE10 (body 0x156F270): material 1, preserve other geometry bits, then alpha zero.
void TagManager::SetupAtomic(TagAtomicState& atomic, std::uint32_t tagPipelineId) {
    atomic.materialPipelineIds[1] = tagPipelineId;
    atomic.geometryFlags |= 0x40u;
    SetAlpha(atomic, 0);
}

// 0x49CEA0: return the host-maintained position by reference, not a temporary.
const Vector3& TagManager::GetTagPos(std::size_t index, const TagPositionQuery& position) const {
    return position(tags.at(index).hostId);
}
} // namespace sa

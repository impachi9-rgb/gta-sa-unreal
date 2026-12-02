#include "FurnitureSubgroups.h"
#include "CarEnvMap.h"

namespace sa {
namespace {
std::uint8_t Dimension(float value) {
    const std::int32_t whole = CarEnvMapFtol(value);
    const float remainder = value - static_cast<float>(whole);
    std::uint8_t result = static_cast<std::uint8_t>(whole);
    if (!(remainder < 0.02f)) result = static_cast<std::uint8_t>(result + 1);
    return result;
}

std::optional<std::uint16_t> Choose(const FurniturePoolState& pool,
    const FurnitureSubgroupState& subgroup, std::uint8_t level,
    const std::function<std::uint32_t()>& random) {
    std::int32_t count = 0;
    for (auto handle : subgroup.furniture) {
        const auto& item = pool.records[handle];
        if (level >= item.minimumLevel && level <= item.maximumLevel) ++count;
    }
    // rand's low word, not a modulo. Even an empty list consumes a sample.
    const float fraction = static_cast<float>(random() & 0xFFFFu) * (1.0f / 32768.0f);
    const std::int32_t chosen = static_cast<std::int32_t>(fraction * static_cast<float>(count));
    std::int32_t index = 0;
    for (auto handle : subgroup.furniture) {
        const auto& item = pool.records[handle];
        if (level >= item.minimumLevel && level <= item.maximumLevel) {
            if (index == chosen) return handle;
            ++index;
        }
    }
    return std::nullopt;
}
}

// FurnitureSubGroup_c::AddFurniture, 0x5C00C0. CLinkList::AddItem,
// 0x4A8DF0, inserts at the head; bounds come from the host's model information.
bool AddSubgroupFurniture(FurniturePoolState& pool, FurnitureSubgroupState& subgroup,
    std::uint16_t model, std::int16_t id, std::uint8_t minimumLevel, std::uint8_t maximumLevel,
    std::uint8_t flags, const FurnitureBounds& bounds) {
    if (pool.used >= 256) return false;
    const std::uint16_t handle = pool.used++;
    auto& item = pool.records[handle];
    item.model = model;
    item.id = id;
    const bool useExtent = subgroup.attributes[2] != 0;
    const float width = useExtent ? bounds.maximumX - bounds.minimumX : bounds.maximumX + 0.5f;
    const float depth = useExtent ? bounds.maximumY - bounds.minimumY : bounds.maximumY + 0.5f;
    item.width = Dimension(width);
    item.depth = Dimension(depth);
    item.minimumLevel = minimumLevel;
    item.maximumLevel = maximumLevel;
    item.attributes = subgroup.attributes;
    item.flags = flags;
    subgroup.furniture.insert(subgroup.furniture.begin(), handle);
    return true;
}

// FurnitureSubGroup_c::GetFurniture, 0x590EE0. Only nonnegative IDs
// use lookup; every negative ID takes the filtered random branch.
std::optional<std::uint16_t> GetSubgroupFurniture(const FurniturePoolState& pool,
    const FurnitureSubgroupState& subgroup, std::int16_t id, std::uint8_t level,
    const std::function<std::uint32_t()>& random) {
    if (id >= 0) {
        for (auto handle : subgroup.furniture)
            if (pool.records[handle].id == id) return handle;
        return std::nullopt;
    }
    return Choose(pool, subgroup, level, random);
}

// FurnitureSubGroup_c::GetRandomId, 0x590FD0. The unsigned byte level
// can never equal the sign-extended -1 tested by the original instructions.
std::int32_t GetRandomSubgroupFurnitureId(const FurniturePoolState& pool,
    const FurnitureSubgroupState& subgroup, std::uint8_t level,
    const std::function<std::uint32_t()>& random) {
    const auto handle = Choose(pool, subgroup, level, random);
    return handle ? pool.records[*handle].id : -1;
}

} // namespace sa

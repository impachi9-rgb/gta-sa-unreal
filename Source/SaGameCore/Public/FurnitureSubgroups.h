#pragma once

#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace sa {

struct FurnitureRecord {
    std::uint16_t model{};
    std::int16_t id{};
    std::uint8_t width{}, depth{}, minimumLevel{}, maximumLevel{};
    std::array<std::uint8_t, 3> attributes{};
    std::uint8_t flags{};
};

struct FurniturePoolState {
    std::array<FurnitureRecord, 256> records{};
    std::uint16_t used{};
};

struct FurnitureSubgroupState {
    std::array<std::uint8_t, 3> attributes{};
    // Explicit pool indices, newest first. The host resolves these to its objects.
    std::vector<std::uint16_t> furniture;
};

struct FurnitureBounds {
    float minimumX{}, minimumY{}, maximumX{}, maximumY{};
};

SA_CORE_API bool AddSubgroupFurniture(FurniturePoolState& pool, FurnitureSubgroupState& subgroup,
    std::uint16_t model, std::int16_t id, std::uint8_t minimumLevel, std::uint8_t maximumLevel,
    std::uint8_t flags, const FurnitureBounds& bounds);
SA_CORE_API std::optional<std::uint16_t> GetSubgroupFurniture(const FurniturePoolState& pool,
    const FurnitureSubgroupState& subgroup, std::int16_t id, std::uint8_t level,
    const std::function<std::uint32_t()>& random);
SA_CORE_API std::int32_t GetRandomSubgroupFurnitureId(const FurniturePoolState& pool,
    const FurnitureSubgroupState& subgroup, std::uint8_t level,
    const std::function<std::uint32_t()>& random);

} // namespace sa

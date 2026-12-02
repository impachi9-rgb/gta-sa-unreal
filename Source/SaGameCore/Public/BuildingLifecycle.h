#pragma once
#include "SaCoreExport.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

namespace sa {
struct BuildingState {
    bool hasRenderObject{};
    std::uint32_t flags{};
    std::uint16_t modelIndex{};
};
enum class BuildingRenderStep { EntityPreRender, UpdateRwFrame, UpdateRpHAnim };
SA_CORE_API void PreRenderBuilding(const BuildingState& state,
    const std::function<void(BuildingRenderStep)>& render);
SA_CORE_API void ProcessBuildingControl(BuildingState& state);
SA_CORE_API void ProcessBuildingCollision(BuildingState& state);
SA_CORE_API void ReplaceBuildingModel(BuildingState& state, std::int32_t model,
    const std::function<void()>& deleteRenderObject,
    const std::function<std::uint16_t(std::int32_t)>& referenceCount,
    const std::function<void(std::int32_t)>& removeModel);
SA_CORE_API bool IsBuildingSlotValid(std::optional<std::int32_t> slot,
    std::span<const std::uint8_t> flags);
}

#include "BuildingLifecycle.h"
#include <bit>
namespace sa {
void PreRenderBuilding(const BuildingState& state,
    const std::function<void(BuildingRenderStep)>& render) { // 0x403F00
    if (state.hasRenderObject) {
        render(BuildingRenderStep::EntityPreRender);
        render(BuildingRenderStep::UpdateRwFrame);
        render(BuildingRenderStep::UpdateRpHAnim);
    }
}
void ProcessBuildingControl(BuildingState&) { // 0x537A30
}
void ProcessBuildingCollision(BuildingState& state) { // 0x537A40
    state.flags |= 0x20;
}
void ReplaceBuildingModel(BuildingState& state, std::int32_t model,
    const std::function<void()>& deleteRenderObject,
    const std::function<std::uint16_t(std::int32_t)>& referenceCount,
    const std::function<void(std::int32_t)>& removeModel) { // 0x403EC0
    deleteRenderObject();
    const std::int32_t previous = std::bit_cast<std::int16_t>(state.modelIndex);
    if (referenceCount(previous) == 0) removeModel(previous);
    state.modelIndex = static_cast<std::uint16_t>(model);
}
bool IsBuildingSlotValid(std::optional<std::int32_t> slot,
    std::span<const std::uint8_t> flags) { // 0x4040E0, host resolves a pointer to a slot index.
    return slot && *slot >= 0 && static_cast<std::size_t>(*slot) < flags.size() &&
           (flags[static_cast<std::size_t>(*slot)] & 0x80) == 0;
}
}

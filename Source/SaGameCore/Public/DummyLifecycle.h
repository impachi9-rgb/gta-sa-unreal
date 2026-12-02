#pragma once

#include "SaCoreExport.h"
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {

struct DummyEntityState {
    std::uint32_t flags{};
    std::uint8_t typeStatus{};
    std::int16_t model{};
    bool hasMatrix{};
    std::optional<std::uint32_t> renderObject;
    std::uint8_t ipl{}, area{};
    std::optional<std::uint32_t> referenceChain;
};
struct DummyLifecycleServices {
    std::function<void(DummyEntityState&)> initializeEntity;
    std::function<void(DummyEntityState&, std::int32_t)> setModel;
    std::function<void(DummyEntityState&, std::optional<std::uint32_t>, bool)> attachRender;
    std::function<void(DummyEntityState&)> detachRender;
    std::function<void(DummyEntityState&, std::uint32_t)> copyMatrix;
    std::function<void(DummyEntityState&, std::uint32_t)> copySimpleTransform;
    std::function<void(std::uint8_t, DummyEntityState&)> registerIpl;
    std::function<bool(std::uint8_t)> iplCopiesFlags;
};

SA_CORE_API void InitializeDummy(DummyEntityState& dummy, const DummyLifecycleServices& services);
SA_CORE_API bool IsDummySlotValid(std::optional<std::int32_t> resolvedSlot, std::int32_t poolSize);
SA_CORE_API void InitializeDummyObject(DummyEntityState& dummy, const DummyLifecycleServices& services);
SA_CORE_API void CreateDummyFromObject(DummyEntityState& dummy, DummyEntityState& object,
    const DummyLifecycleServices& services);
SA_CORE_API void UpdateDummyFromObject(DummyEntityState& dummy, DummyEntityState& object,
    const DummyLifecycleServices& services);

} // namespace sa

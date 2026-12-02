#pragma once

#include "ColModel.h"
#include "SaCoreExport.h"
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {

struct WaitPedOutCarTask {
    std::optional<std::uint32_t> parentTask;
    std::optional<std::uint32_t> targetPed;
    std::uint8_t needsSetup{};
    Vector3 direction{};
};
struct WaitPedOutCarActor {
    std::uint32_t handle{};
    float aimingRotation{};
};
struct WaitPedOutCarStandstill {
    std::int32_t duration{};
    std::uint8_t flagA{}, flagB{};
    float blendDelta{8.0f};
};
struct WaitPedOutCarServices {
    // The host tracks references to stable task states; it may clear targetPed
    // when an entity disappears. No original entity pointers are stored in core.
    std::function<void(WaitPedOutCarTask&)> registerReference;
    std::function<void(WaitPedOutCarTask&)> unregisterReference;
    std::function<void(WaitPedOutCarActor&, const WaitPedOutCarStandstill&)> standstill;
    std::function<std::uint32_t(std::uint32_t)> pedFlags;
    // Returns a stable, host-owned task state, or nullptr on allocation failure.
    std::function<WaitPedOutCarTask*()> allocateTask;
};

SA_CORE_API void InitializeWaitPedOutCar(WaitPedOutCarTask& task,
    std::optional<std::uint32_t> target, const Vector3& direction, const WaitPedOutCarServices& services);
SA_CORE_API std::int32_t WaitPedOutCarTaskType();
SA_CORE_API bool MakeWaitPedOutCarAbortable();
SA_CORE_API void DestroyWaitPedOutCar(WaitPedOutCarTask& task, const WaitPedOutCarServices& services);
SA_CORE_API bool ProcessWaitPedOutCar(WaitPedOutCarTask& task, WaitPedOutCarActor& actor,
    const WaitPedOutCarServices& services);
SA_CORE_API WaitPedOutCarTask* CloneWaitPedOutCar(const WaitPedOutCarTask& source,
    const WaitPedOutCarServices& services);

} // namespace sa

#pragma once
#include "SaCoreExport.h"
#include <array>
#include <cstdint>
#include <functional>

namespace sa {
struct GroupTaskPair {
    std::uint32_t ped{}, task{};
    std::int32_t slot{-1};
    std::array<std::uint32_t, 2> context{};
};
using GroupTaskPairs = std::array<GroupTaskPair, 8>;
struct GroupTaskState {
    std::uint32_t group{}, currentEvent{}, defaultAllocator{}, responseAllocator{};
    GroupTaskPairs main{}, secondary{}, script{}, defaults{};
};
// All callbacks are required, synchronous and nonthrowing. Clone/type/destruction callbacks
// must not mutate state; allocator callbacks may populate the cleared task tables via host context.
// Task types are stable. Clone returns a distinct owned task (or null on allocation failure).
// Destroy releases the given live handle once. State owns task/event/response-allocator handles;
// defaultAllocator is borrowed. Callers supply consistent live event, group and ped resources.
struct GroupTaskServices {
    std::function<std::int32_t(std::uint32_t)> taskType;
    std::function<std::uint32_t(std::uint32_t)> cloneTask;
    std::function<void(std::uint32_t)> destroyTask, destroyEvent, destroyAllocator;
    std::function<void(std::uint32_t allocator, std::uint32_t group, std::uint32_t ped)> allocateDefault;
    std::function<std::uint32_t(std::uint32_t event, std::uint32_t group)> computeResponse;
};
struct IgnorePlayerGroupInputs {
    bool everybodyBackOff{};
    std::uint32_t player{}, leader{};
    std::int32_t eventType{};
    std::uint32_t source{};
    std::uint8_t sourceTypeStatus{};
    bool sourceHasGroup{};
    std::uint32_t sourceGroupLeader{};
};
SA_CORE_API void SetGroupScriptTask(GroupTaskState&, std::uint32_t ped, std::uint32_t task, const GroupTaskServices&); // 0x5F8560
SA_CORE_API std::uint32_t GetGroupMainTask(const GroupTaskState&, std::uint32_t ped); // 0x5F85A0
SA_CORE_API std::uint32_t GetGroupSecondaryTask(const GroupTaskState&, std::uint32_t ped); // 0x5F8620
SA_CORE_API std::int32_t GetGroupSecondarySlot(const GroupTaskState&, std::uint32_t ped); // 0x5F8650
SA_CORE_API std::uint32_t GetGroupScriptTask(const GroupTaskState&, std::uint32_t ped); // 0x5F8690
SA_CORE_API std::uint32_t GetGroupDefaultTask(const GroupTaskState&, std::uint32_t ped); // 0x5F86C0
SA_CORE_API bool ReportGroupFinishedTask(GroupTaskState&, std::uint32_t ped, std::uint32_t task, const GroupTaskServices&); // 0x5F86F0
SA_CORE_API void ReportGroupNonScriptTasksFinished(GroupTaskState&, const GroupTaskServices&); // 0x5F8780
SA_CORE_API void ProcessGroupIgnorePlayer(GroupTaskState&, const IgnorePlayerGroupInputs&, const GroupTaskServices&); // 0x5F87A0
SA_CORE_API void ComputeGroupDefaultTasks(GroupTaskState&, std::uint32_t ped, const GroupTaskServices&); // 0x5F88D0
SA_CORE_API void SetGroupDefaultAllocator(GroupTaskState&, std::uint32_t allocator, const GroupTaskServices&); // 0x5FB280
// type is 0..5; the host resolves the six borrowed static allocator instances in original order.
SA_CORE_API void SetGroupDefaultAllocatorType(GroupTaskState&, std::uint32_t type,
    const std::array<std::uint32_t, 6>& allocators, const GroupTaskServices&); // 0x5FBB70
SA_CORE_API std::uint32_t ComputeGroupEventResponseTasks(GroupTaskState&, const GroupTaskServices&); // 0x5FC440
} // namespace sa

#pragma once

#include "SaCoreExport.h"
#include <cstdint>
#include <functional>

namespace sa {
// Keep this object at a stable address while its ped reference is registered.
struct GroupTaskMembership {
    std::uint32_t parent{}, child{};
    std::int32_t group{};
    std::uint8_t leader{};
    std::uint32_t ped{}, mainTask{};
    std::int32_t mainType{200};
    std::uint32_t secondaryTask{};
    std::int32_t secondarySlot{-1};
};
struct GroupTaskMembershipServices {
    std::function<GroupTaskMembership*()> allocateMembership;
    std::function<void(std::uint32_t&)> registerPed;
    std::function<void(std::uint32_t)> destroyTask;
    std::function<bool(std::uint32_t)> isTaskPointer;
    std::function<std::int32_t(std::uint32_t)> taskType;
    std::function<std::uint32_t(std::uint32_t)> cloneTask;
    std::function<bool(std::uint32_t, std::uint32_t, std::int32_t, std::uint32_t)> abortTask;
    std::function<void(std::int32_t, std::uint32_t, std::uint32_t)> reportFinished;
    std::function<std::uint32_t(std::int32_t, std::uint32_t)> groupMain;
    std::function<std::uint32_t(std::int32_t, std::uint32_t)> groupSecondary;
    std::function<std::int32_t(std::int32_t, std::uint32_t)> groupSecondarySlot;
    // The executable passes -1 through to its unchecked lookup (the last primary-task slot).
    // Providers must handle that value explicitly, without native out-of-bounds indexing.
    std::function<std::uint32_t(std::uint32_t, std::int32_t)> performedSecondary;
    std::function<void(std::uint32_t, std::uint32_t, std::int32_t)> setSecondary;
};
SA_CORE_API void InitializeGroupTaskMembership(GroupTaskMembership&, std::int32_t group, std::uint8_t leader);
SA_CORE_API void DestroyGroupTaskMembership(GroupTaskMembership&, const GroupTaskMembershipServices&);
SA_CORE_API GroupTaskMembership* CloneGroupTaskMembership(const GroupTaskMembership&, const GroupTaskMembershipServices&);
SA_CORE_API std::int32_t GroupTaskMembershipType();
SA_CORE_API bool AbortGroupTaskMembership(GroupTaskMembership&, std::uint32_t ped,
    std::int32_t priority, std::uint32_t event, const GroupTaskMembershipServices&);
SA_CORE_API std::uint32_t NextGroupTaskMembership(GroupTaskMembership&, std::uint32_t ped, const GroupTaskMembershipServices&);
SA_CORE_API std::uint32_t FirstGroupTaskMembership(GroupTaskMembership&, std::uint32_t ped, const GroupTaskMembershipServices&);
SA_CORE_API std::uint32_t MonitorGroupMainTask(GroupTaskMembership&, std::uint32_t ped, const GroupTaskMembershipServices&);
SA_CORE_API void MonitorGroupSecondaryTask(GroupTaskMembership&, std::uint32_t ped, const GroupTaskMembershipServices&);
SA_CORE_API std::uint32_t ControlGroupTaskMembership(GroupTaskMembership&, std::uint32_t ped, const GroupTaskMembershipServices&);
}

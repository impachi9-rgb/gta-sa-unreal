// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Task/TaskBasic.cpp/.h. Also consulted gta-reversed,
// 7beed6d04dc4a113dcce06e096c1d432882896de, TaskComplexBeInGroup.cpp/.h.
#include "GroupTaskMembership.h"

namespace sa {
void InitializeGroupTaskMembership(GroupTaskMembership& task, std::int32_t group,
    std::uint8_t leader) { // 0x632E50
    task = {};
    task.group = group;
    task.leader = leader;
}
void DestroyGroupTaskMembership(GroupTaskMembership& task,
    const GroupTaskMembershipServices& services) { // 0x632EA0
    // The original does not clean up the registered ped reference in its derived destructor.
    if (task.child != 0) services.destroyTask(task.child);
    task.child = 0;
}
GroupTaskMembership* CloneGroupTaskMembership(const GroupTaskMembership& task,
    const GroupTaskMembershipServices& services) { // 0x636BE0
    auto* clone = services.allocateMembership();
    if (clone) InitializeGroupTaskMembership(*clone, task.group, task.leader);
    return clone;
}
std::int32_t GroupTaskMembershipType() { return 243; } // 0x632E90
bool AbortGroupTaskMembership(GroupTaskMembership& task, std::uint32_t ped,
    std::int32_t priority, std::uint32_t event, const GroupTaskMembershipServices& services) { // 0x632EB0
    if (priority == 2) {
        if (task.mainTask != 0) {
            if (services.isTaskPointer(task.mainTask)) services.reportFinished(task.group, ped, task.mainTask);
            task.mainTask = 0; // Also clear an invalid/non-pool task pointer, as in the executable.
        }
        if (task.secondaryTask != 0) {
            if (services.isTaskPointer(task.secondaryTask)) services.reportFinished(task.group, ped, task.secondaryTask);
            task.secondaryTask = 0;
        }
    }
    return services.abortTask(task.child, ped, priority, event);
}
std::uint32_t NextGroupTaskMembership(GroupTaskMembership& task, std::uint32_t ped,
    const GroupTaskMembershipServices& services) { // 0x632F40
    services.reportFinished(task.group, ped, task.child);
    const auto main = services.groupMain(task.group, ped);
    if (main != 0) {
        task.mainTask = main;
        task.mainType = services.taskType(main);
        return services.cloneTask(main);
    }
    task.mainTask = 0;
    task.mainType = 200;
    return 0;
}
std::uint32_t FirstGroupTaskMembership(GroupTaskMembership& task, std::uint32_t ped,
    const GroupTaskMembershipServices& services) { // 0x632FB0
    task.ped = ped;
    services.registerPed(task.ped);
    const auto main = services.groupMain(task.group, ped);
    if (main != 0) {
        task.mainTask = main;
        task.mainType = services.taskType(main);
        return services.cloneTask(main);
    }
    task.mainTask = 0;
    task.mainType = 200;
    return 0;
}
std::uint32_t MonitorGroupMainTask(GroupTaskMembership& task, std::uint32_t ped,
    const GroupTaskMembershipServices& services) { // 0x633010
    const auto current = task.child;
    const auto main = services.groupMain(task.group, ped);
    if (main == 0) {
        if (services.abortTask(task.child, ped, 1, 0)) {
            task.mainTask = 0;
            task.mainType = 200;
            return 0;
        }
    } else if (main != task.mainTask || services.taskType(main) != task.mainType) {
        if (services.abortTask(task.child, ped, 1, 0)) {
            task.mainTask = main;
            task.mainType = services.taskType(main);
            return services.cloneTask(main);
        }
    }
    return current;
}
void MonitorGroupSecondaryTask(GroupTaskMembership& task, std::uint32_t ped,
    const GroupTaskMembershipServices& services) { // 0x6330B0
    const auto secondary = services.groupSecondary(task.group, ped);
    const auto slot = services.groupSecondarySlot(task.group, ped);
    const auto performed = services.performedSecondary(ped, slot);
    if (task.secondaryTask != 0 && task.secondaryTask == secondary && performed == 0) {
        services.reportFinished(task.group, ped, task.secondaryTask);
        task.secondaryTask = 0;
        task.secondarySlot = -1;
    } else if (secondary != task.secondaryTask) {
        if (services.performedSecondary(ped, task.secondarySlot) != 0) {
            const auto old = services.performedSecondary(ped, task.secondarySlot);
            services.abortTask(old, ped, 0, 0); // Ignore the old slot's leisure result.
        }
        if (performed == 0 || services.abortTask(performed, ped, 1, 0)) {
            task.secondaryTask = secondary;
            task.secondarySlot = slot;
            if (secondary != 0) services.setSecondary(ped, services.cloneTask(secondary), slot);
        }
    }
}
std::uint32_t ControlGroupTaskMembership(GroupTaskMembership& task, std::uint32_t ped,
    const GroupTaskMembershipServices& services) { // 0x638AA0
    MonitorGroupSecondaryTask(task, ped, services);
    return MonitorGroupMainTask(task, ped, services);
}
}

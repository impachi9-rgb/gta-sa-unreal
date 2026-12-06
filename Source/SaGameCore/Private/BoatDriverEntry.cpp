// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Task/TaskCar.cpp/.h. Also consulted gta-reversed, 7beed6d04dc4a113dcce06e096c1d432882896de,
// source/game_sa/Tasks/TaskTypes/TaskComplexEnterBoatAsDriver.cpp/.h.
#include "BoatDriverEntry.h"

namespace sa {
void InitializeBoatDriverEntry(BoatDriverEntry& task, std::uint32_t vehicle,
    const BoatDriverEntryServices& services) { // 0x63B5E0
    task = {};
    task.vehicle = vehicle;
    if (task.vehicle != 0) services.registerVehicle(task.vehicle);
}
std::int32_t BoatDriverEntryType() { return 715; } // 0x63B640
void DestroyBoatDriverEntry(BoatDriverEntry& task, const BoatDriverEntryServices& services) { // 0x63B650
    if (task.vehicle != 0) services.cleanUpVehicle(task.vehicle);
    if (task.subTask != 0) services.destroySubTask(task.subTask);
    task.subTask = 0;
}
std::uint32_t ControlBoatDriverEntry(const BoatDriverEntry& task) { return task.subTask; } // 0x63B6B0
std::uint32_t CreateBoatDriverEntryChild(const BoatDriverEntry& task, std::int32_t type,
    const BoatDriverEntryServices& services) { // 0x63B6C0
    switch (type) {
    case boat_entry_task::SetDriver:
    case boat_entry_task::ApproachWheel:
    case boat_entry_task::GetOnSeat:
        return services.createChild(type, task.vehicle);
    default:
        return 0;
    }
}
BoatDriverEntry* CloneBoatDriverEntry(const BoatDriverEntry& task, const BoatDriverEntryServices& services) { // 0x63D920
    auto* clone = services.allocateTask();
    if (clone != nullptr) InitializeBoatDriverEntry(*clone, task.vehicle, services);
    return clone;
}
std::uint32_t NextBoatDriverEntry(const BoatDriverEntry& task, std::int32_t subTaskType,
    std::uint8_t achievedWheel, const BoatDriverEntryServices& services) { // 0x640E60
    switch (subTaskType) {
    case boat_entry_task::ApproachWheel:
        return CreateBoatDriverEntryChild(task, achievedWheel != 0 ? boat_entry_task::GetOnSeat : boat_entry_task::Finished, services);
    case boat_entry_task::GetOnSeat:
        return CreateBoatDriverEntryChild(task, boat_entry_task::SetDriver, services);
    default:
        return 0;
    }
}
std::uint32_t FirstBoatDriverEntry(const BoatDriverEntry& task, std::uint32_t contactEntity,
    std::uint32_t standingOnEntity, const BoatDriverEntryServices& services) { // 0x640ED0
    // Null contact and null target compare equal in the EXE too; there is no nonnull guard.
    return CreateBoatDriverEntryChild(task, contactEntity == task.vehicle || standingOnEntity == task.vehicle
        ? boat_entry_task::ApproachWheel : boat_entry_task::Finished, services);
}
} // namespace sa

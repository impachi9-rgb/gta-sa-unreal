// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Task/TaskCar.cpp/.h. Also consulted gta-reversed, 7beed6d04dc4a113dcce06e096c1d432882896de,
// source/game_sa/Tasks/TaskTypes/TaskComplexEnterCarAsPassengerTimed.cpp/.h.
#include "TimedPassengerEntry.h"
#include "PedReactions.h"
#include <cassert>

namespace sa {
namespace {
void PauseTimer(TimedPassengerEntry& task, std::uint32_t now) {
    if (!task.timer.started) return;
    task.timerStopped = true;
    task.timer.interval -= now - task.timer.start;
}
}
void InitializeTimedPassengerEntry(TimedPassengerEntry& task, std::uint32_t vehicle, std::int32_t door,
    std::int32_t timeMs, std::uint8_t carryOn, const TimedPassengerEntryServices& services) { // 0x63B030
    task = {};
    task.vehicle = vehicle;
    task.targetDoor = door;
    task.timeMs = timeMs;
    task.carryOn = carryOn;
    if (task.vehicle != 0) services.registerVehicle(task.vehicle);
}
std::int32_t TimedPassengerEntryType() { return 712; } // 0x63B0B0
void DestroyTimedPassengerEntry(TimedPassengerEntry& task, const TimedPassengerEntryServices& services) { // 0x63B0C0
    if (task.vehicle != 0) services.cleanUpVehicle(task.vehicle);
    if (task.subTask != 0) services.destroySubTask(task.subTask);
    task.subTask = 0;
}
std::uint8_t AbortTimedPassengerEntry(TimedPassengerEntry& task, std::uint32_t ped, std::int32_t priority,
    std::uint32_t event, std::int32_t eventType, std::uint32_t now, const TimedPassengerEntryServices& services) { // 0x63B120
    const auto result = services.abortSubTask(task.subTask, ped, priority, event);
    if (result != 0 && (priority == 1 || priority == 2) && (event == 0 || !IsTemporaryPedEvent(eventType)))
        PauseTimer(task, now);
    return result;
}
std::uint32_t NextTimedPassengerEntry() { return 0; } // 0x63B190
std::uint32_t ControlTimedPassengerEntry(TimedPassengerEntry& task, std::uint32_t ped, bool pedInVehicle,
    const CarDoorVehicle& vehicle, std::uint8_t numPassengers, std::uint32_t now,
    const TimedPassengerEntryServices& services) { // 0x63B1A0
    if (task.vehicle == 0) return 0;
    if (task.timer.started) {
        if (task.timerStopped) {
            task.timer.start = now;
            task.timerStopped = false;
        }
        if (task.timer.IsOutOfTime(now) && services.abortSubTask(task.subTask, ped, 1, 0) != 0 && !pedInVehicle) {
            bool free = task.targetDoor == 0 && numPassengers < vehicle.passengerSeats;
            if (!free) {
                const auto index = ComputePassengerIndexFromCarDoor(vehicle, task.targetDoor);
                // The EXE's index -1 reads the driver immediately preceding the passenger array.
                free = index == -1 ? !vehicle.driver.present : !vehicle.passengers[static_cast<std::size_t>(index)].present;
            }
            if (free) return services.createWarp(task.vehicle, task.targetDoor);
        }
    }
    return task.subTask;
}
void StopTimedPassengerEntryTimer(TimedPassengerEntry& task, std::int32_t eventType, std::uint32_t now) { // 0x63B2E0
    if (!IsTemporaryPedEvent(eventType)) PauseTimer(task, now);
}
TimedPassengerEntry* CloneTimedPassengerEntry(const TimedPassengerEntry& task, const TimedPassengerEntryServices& services) { // 0x63D7E0
    auto* clone = services.allocateTask();
    assert(clone != nullptr);
    InitializeTimedPassengerEntry(*clone, task.vehicle, task.targetDoor, task.timeMs, task.carryOn, services);
    clone->moveState = task.moveState;
    return clone;
}
std::uint32_t FirstTimedPassengerEntry(TimedPassengerEntry& task, std::uint32_t now,
    const TimedPassengerEntryServices& services) { // 0x640660
    if (task.vehicle == 0) return 0;
    if (task.timeMs >= 0) task.timer.Start(now, static_cast<std::uint32_t>(task.timeMs));
    return services.createEnter(task.vehicle, task.targetDoor, task.carryOn, task.moveState);
}
} // namespace sa

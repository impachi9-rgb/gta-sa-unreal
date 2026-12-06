#pragma once
#include "CarJack.h"
#include "PedAvoidOtherPed.h"
#include <cstdint>
#include <functional>

namespace sa {
// The vehicle field stays at a stable address until DestroyTimedPassengerEntry cleans its
// reference. Do not copy/move a live registered state. The scheduler owns subtask replacement.
struct TimedPassengerEntry {
    std::uint32_t parent{}, subTask{}, vehicle{};
    std::int32_t timeMs{}, targetDoor{}, moveState{6};
    std::uint8_t carryOn{};
    TaskTimer timer;
    bool timerStopped{};
};
struct TimedPassengerEntryServices {
    // Synchronous and nonthrowing. Reference owner may later clear the live vehicle slot.
    std::function<void(std::uint32_t&)> registerVehicle, cleanUpVehicle;
    std::function<void(std::uint32_t)> destroySubTask;
    // Raw low-byte result, as returned by the original virtual method.
    std::function<std::uint8_t(std::uint32_t task, std::uint32_t ped, std::int32_t priority, std::uint32_t event)> abortSubTask;
    // Allocations must succeed, as the original dereferences these results without a null check.
    std::function<TimedPassengerEntry*()> allocateTask;
    std::function<std::uint32_t(std::uint32_t vehicle, std::int32_t door, std::uint8_t carryOn, std::int32_t move)> createEnter;
    std::function<std::uint32_t(std::uint32_t vehicle, std::int32_t door)> createWarp; // warping flag set, utility=null
};
// Initialize fresh storage only. Destroy releases the reference before the inherited subtask.
SA_CORE_API void InitializeTimedPassengerEntry(TimedPassengerEntry&, std::uint32_t vehicle, std::int32_t door,
    std::int32_t timeMs, std::uint8_t carryOn, const TimedPassengerEntryServices&); // 0x63B030
SA_CORE_API std::int32_t TimedPassengerEntryType(); // 0x63B0B0
SA_CORE_API void DestroyTimedPassengerEntry(TimedPassengerEntry&, const TimedPassengerEntryServices&); // 0x63B0C0
SA_CORE_API std::uint8_t AbortTimedPassengerEntry(TimedPassengerEntry&, std::uint32_t ped, std::int32_t priority,
    std::uint32_t event, std::int32_t eventType, std::uint32_t now, const TimedPassengerEntryServices&); // 0x63B120
SA_CORE_API std::uint32_t NextTimedPassengerEntry(); // 0x63B190
SA_CORE_API std::uint32_t ControlTimedPassengerEntry(TimedPassengerEntry&, std::uint32_t ped, bool pedInVehicle,
    const CarDoorVehicle&, std::uint8_t numPassengers, std::uint32_t now, const TimedPassengerEntryServices&); // 0x63B1A0
SA_CORE_API void StopTimedPassengerEntryTimer(TimedPassengerEntry&, std::int32_t eventType, std::uint32_t now); // 0x63B2E0
SA_CORE_API TimedPassengerEntry* CloneTimedPassengerEntry(const TimedPassengerEntry&, const TimedPassengerEntryServices&); // 0x63D7E0
SA_CORE_API std::uint32_t FirstTimedPassengerEntry(TimedPassengerEntry&, std::uint32_t now, const TimedPassengerEntryServices&); // 0x640660
} // namespace sa

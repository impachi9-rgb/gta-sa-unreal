#pragma once
#include "SaCoreExport.h"
#include <cstdint>
#include <functional>

namespace sa {
namespace boat_entry_task {
inline constexpr std::int32_t SetDriver = 812;
inline constexpr std::int32_t ApproachWheel = 830;
inline constexpr std::int32_t GetOnSeat = 831;
inline constexpr std::int32_t Finished = 1302;
}
// Initialize fresh storage. Keep the vehicle slot stable until Destroy; do not copy/move a
// registered state. The scheduler owns subtask assignment and replacement.
struct BoatDriverEntry {
    std::uint32_t parent{}, subTask{}, vehicle{};
};
// Synchronous, nonthrowing callbacks. Allocation may fail and return null/zero. Reference owner
// may clear the vehicle slot between calls; destruction/allocation must not mutate other state.
struct BoatDriverEntryServices {
    std::function<void(std::uint32_t&)> registerVehicle, cleanUpVehicle;
    std::function<void(std::uint32_t)> destroySubTask;
    std::function<BoatDriverEntry*()> allocateTask;
    // Construct the requested child with the given vehicle; SetDriver uses a null lineup utility.
    std::function<std::uint32_t(std::int32_t type, std::uint32_t vehicle)> createChild;
};
SA_CORE_API void InitializeBoatDriverEntry(BoatDriverEntry&, std::uint32_t vehicle, const BoatDriverEntryServices&); // 0x63B5E0
SA_CORE_API std::int32_t BoatDriverEntryType(); // 0x63B640
SA_CORE_API void DestroyBoatDriverEntry(BoatDriverEntry&, const BoatDriverEntryServices&); // 0x63B650
SA_CORE_API std::uint32_t ControlBoatDriverEntry(const BoatDriverEntry&); // 0x63B6B0
SA_CORE_API std::uint32_t CreateBoatDriverEntryChild(const BoatDriverEntry&, std::int32_t type, const BoatDriverEntryServices&); // 0x63B6C0
SA_CORE_API BoatDriverEntry* CloneBoatDriverEntry(const BoatDriverEntry&, const BoatDriverEntryServices&); // 0x63D920
// subTaskType and achievedWheel are a consistent read of the live subtask. The achieved byte
// is read only for ApproachWheel; any nonzero value advances to GetOnSeat.
SA_CORE_API std::uint32_t NextBoatDriverEntry(const BoatDriverEntry&, std::int32_t subTaskType,
    std::uint8_t achievedWheel, const BoatDriverEntryServices&); // 0x640E60
SA_CORE_API std::uint32_t FirstBoatDriverEntry(const BoatDriverEntry&, std::uint32_t contactEntity,
    std::uint32_t standingOnEntity, const BoatDriverEntryServices&); // 0x640ED0
} // namespace sa

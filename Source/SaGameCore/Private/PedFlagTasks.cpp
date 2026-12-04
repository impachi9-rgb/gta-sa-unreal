#include "PedFlagTasks.h"
#include <new>

namespace sa {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Task/TaskAttack.h/.cpp and TaskBasic.h/.cpp (GPL-3.0).
IgnoreWeaponRangeTask::IgnoreWeaponRangeTask(std::uint8_t value):value_(value) {} // 0x474620 -> 0x156F2E0
IgnoreWeaponRangeTask::~IgnoreWeaponRangeTask() {} // 0x4748F0
std::unique_ptr<IgnoreWeaponRangeTask> IgnoreWeaponRangeTask::Clone(const Allocator& allocate) const { // 0x474640
    if (allocate) { return allocate(value_); }
    return std::unique_ptr<IgnoreWeaponRangeTask>(new (std::nothrow) IgnoreWeaponRangeTask(value_));
}
std::int32_t IgnoreWeaponRangeTask::GetTaskType() const { return 1033; } // 0x4746A0
bool IgnoreWeaponRangeTask::MakeAbortable(std::int32_t) const { return false; } // 0x4746B0
bool IgnoreWeaponRangeTask::ProcessPed(PedFlagState& ped) const { // 0x622B50
    ped.weaponFlags=(ped.weaponFlags&~0x200u)|((static_cast<std::uint32_t>(value_)&1u)<<9);
    return true;
}
KindaStayInSamePlaceTask::KindaStayInSamePlaceTask(std::uint8_t value):value_(value) {} // 0x62F610
KindaStayInSamePlaceTask::~KindaStayInSamePlaceTask() {} // 0x62F650
std::unique_ptr<KindaStayInSamePlaceTask> KindaStayInSamePlaceTask::Clone(const Allocator& allocate) const { // 0x635C30
    if (allocate) { return allocate(value_); }
    return std::unique_ptr<KindaStayInSamePlaceTask>(new (std::nothrow) KindaStayInSamePlaceTask(value_));
}
std::int32_t KindaStayInSamePlaceTask::GetTaskType() const { return 276; } // 0x62F630
bool KindaStayInSamePlaceTask::MakeAbortable(std::int32_t) const { return true; } // 0x62F640
bool KindaStayInSamePlaceTask::ProcessPed(PedFlagState& ped) const { // 0x62F660
    ped.behaviorFlags=(ped.behaviorFlags&~0x400000u)|((static_cast<std::uint32_t>(value_)&1u)<<22);
    return true;
}
}

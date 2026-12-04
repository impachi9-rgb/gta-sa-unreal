// Adapted from Almamu/gtasa-pc-matching, src/Game/Task/TaskAllocator/taskallocator.cpp/.h
// (GPL-3.0). Revisions and host delegation: docs/notes/task_allocator_basics.ru.md.
#include "TaskAllocatorBasics.h"
namespace sa {
void AbortTaskAllocator() {}
std::uint32_t ProcessBaseTaskAllocator() { return 0; }
bool IsTaskAllocatorFinished(const std::array<std::uint32_t, 8>& tasks) {
    for (const auto task : tasks) if (task != 0) return false;
    return true;
}
std::int32_t AttackAllocatorType() { return 1; }
KillOnFootAllocator::KillOnFootAllocator(std::uint32_t target, std::int32_t group, PlayerAttackReferences& references)
    : target_(target), group_(group), references_(references) {
    if (target_) references_.Register(target_);
}
KillOnFootAllocator::~KillOnFootAllocator() {
    if (target_) references_.CleanUp(target_);
}
std::int32_t KillOnFootAllocator::GetType() const { return 4; }
void AllocateAttackTasks(TaskTimer& timer, std::uint32_t now, std::uint32_t target, std::int32_t group,
    PlayerAttackReferences& references, const std::function<void(const KillOnFootAllocator&)>& allocate) {
    timer.Start(now, 3000);
    KillOnFootAllocator temporary(target, group, references);
    allocate(temporary);
}
}

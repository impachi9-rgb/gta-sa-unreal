#pragma once
#include "PlayerCommandAttack.h"
#include <array>
#include <functional>
namespace sa {
SA_CORE_API void AbortTaskAllocator(); // 0x5F68E0: no-op
SA_CORE_API std::uint32_t ProcessBaseTaskAllocator(); // 0x69BB50: null allocator
SA_CORE_API bool IsTaskAllocatorFinished(const std::array<std::uint32_t, 8>& tasks); // 0x69C3C0
SA_CORE_API std::int32_t AttackAllocatorType(); // 0x69C2C0
class SA_CORE_API KillOnFootAllocator {
public:
    KillOnFootAllocator(std::uint32_t target, std::int32_t group, PlayerAttackReferences&); // 0x69BB80
    ~KillOnFootAllocator(); // 0x69BBF0
    KillOnFootAllocator(const KillOnFootAllocator&) = delete;
    KillOnFootAllocator& operator=(const KillOnFootAllocator&) = delete;
    KillOnFootAllocator(KillOnFootAllocator&&) = delete;
    KillOnFootAllocator& operator=(KillOnFootAllocator&&) = delete;
    std::int32_t GetType() const; // 0x69BBE0
    std::uint32_t target() const { return target_; }
    std::int32_t group() const { return group_; }
private:
    std::uint32_t target_{};
    std::int32_t group_{};
    PlayerAttackReferences& references_;
};
// Existing host implements KillOnFoot::AllocateTasks. It is invoked synchronously while the
// temporary allocator's reference is registered; it must not retain that allocator or throw.
SA_CORE_API void AllocateAttackTasks(TaskTimer& timer, std::uint32_t now, std::uint32_t target,
    std::int32_t group, PlayerAttackReferences& references,
    const std::function<void(const KillOnFootAllocator&)>& allocate); // 0x69C3F0
}

#pragma once
#include "PedAvoidOtherPed.h"
#include "SaCoreExport.h"

namespace sa {
class SA_CORE_API PlayerAttackReferences {
public:
    virtual ~PlayerAttackReferences() = default;
    // The reference owner may clear the registered field when its entity disappears.
    // Calls do not throw, move this object or change unrelated allocator state.
    virtual void Register(std::uint32_t& field) = 0;
    virtual void CleanUp(std::uint32_t& field) = 0;
};
// Services and referenced entities outlive registration; this allocator keeps stable field addresses.
class SA_CORE_API PlayerCommandAttackAllocator {
public:
    PlayerCommandAttackAllocator(std::uint32_t target, std::int32_t groupId, std::int32_t pedType,
        std::uint32_t player, PlayerAttackReferences& references); // 0x69C480
    ~PlayerCommandAttackAllocator(); // inherited CTaskAllocatorAttack cleanup, 0x69C2D0
    PlayerCommandAttackAllocator(const PlayerCommandAttackAllocator&) = delete;
    PlayerCommandAttackAllocator& operator=(const PlayerCommandAttackAllocator&) = delete;
    PlayerCommandAttackAllocator(PlayerCommandAttackAllocator&&) = delete;
    PlayerCommandAttackAllocator& operator=(PlayerCommandAttackAllocator&&) = delete;
    std::int32_t GetType() const; // 0x69C4C0
    const std::uint32_t& target() const { return target_; }
    const std::uint32_t& originator() const { return originator_; }
    std::int32_t groupId() const { return groupId_; }
    std::int32_t pedType() const { return pedType_; }
    const TaskTimer& timer() const { return timer_; }
    bool timerStopped() const { return timerStopped_; }
private:
    std::uint32_t target_{};
    std::int32_t groupId_{};
    std::uint32_t originator_{};
    TaskTimer timer_;
    bool timerStopped_{};
    std::int32_t pedType_{};
    PlayerAttackReferences& references_;
};
}

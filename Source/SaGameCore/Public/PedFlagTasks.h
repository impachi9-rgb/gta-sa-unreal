#pragma once
#include "SaCoreExport.h"
#include <cstdint>
#include <functional>
#include <memory>

namespace sa {
struct PedFlagState {
    std::uint32_t behaviorFlags{}, weaponFlags{};
};
// Store the original byte; the native one-bit assignments consume only bit 0.
class SA_CORE_API IgnoreWeaponRangeTask {
public:
    explicit IgnoreWeaponRangeTask(std::uint8_t value); // 0x474620
    ~IgnoreWeaponRangeTask(); // 0x4748F0
    using Allocator=std::function<std::unique_ptr<IgnoreWeaponRangeTask>(std::uint8_t)>;
    std::unique_ptr<IgnoreWeaponRangeTask> Clone(const Allocator& allocate={}) const; // 0x474640
    std::int32_t GetTaskType() const; // 0x4746A0
    bool MakeAbortable(std::int32_t priority) const; // 0x4746B0
    bool ProcessPed(PedFlagState& ped) const; // 0x622B50
    std::uint8_t value() const { return value_; }
private:
    std::uint8_t value_{};
};
class SA_CORE_API KindaStayInSamePlaceTask {
public:
    explicit KindaStayInSamePlaceTask(std::uint8_t value); // 0x62F610
    ~KindaStayInSamePlaceTask(); // 0x62F650
    using Allocator=std::function<std::unique_ptr<KindaStayInSamePlaceTask>(std::uint8_t)>;
    std::unique_ptr<KindaStayInSamePlaceTask> Clone(const Allocator& allocate={}) const; // 0x635C30
    std::int32_t GetTaskType() const; // 0x62F630
    bool MakeAbortable(std::int32_t priority) const; // 0x62F640
    bool ProcessPed(PedFlagState& ped) const; // 0x62F660
    std::uint8_t value() const { return value_; }
private:
    std::uint8_t value_{};
};
}

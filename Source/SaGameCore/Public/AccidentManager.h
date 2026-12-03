#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>

namespace sa {
struct Accident {
    std::int32_t injuredPed{-1};
    bool beingDealtWith{};
    bool healed{};
};

// Required, read-only host views of valid ped handles; no missing-service fallback.
struct AccidentPedQueries {
    std::function<bool(std::int32_t)> inWater;
    std::function<bool(std::int32_t)> headRemoved;
    std::function<Vector3(std::int32_t)> position;
};

struct SA_CORE_API AccidentManager {
    static constexpr std::int32_t kCapacity = 16;
    std::array<Accident, kCapacity> accidents{};

    // 0x56CE80. Register after assigning the ped and clearing both treatment flags.
    void ReportAccident(std::int32_t ped, std::uint8_t createdBy, bool allowMedicsToRevive,
                        const std::function<void(std::int32_t slot, std::int32_t ped)>& registerReference);
    std::int32_t GetNumberOfFreeAccidents(const AccidentPedQueries& peds) const; // 0x56CEE0
    // Return a slot, -1 if none. The excluded slot is compared by identity, not by ped.
    std::int32_t GetNearestFreeAccidentExceptThisOne(const Vector3& position, std::int32_t excluded,
                                                    bool mustHaveHead, const AccidentPedQueries& peds) const; // 0x56CF90
    std::int32_t GetNearestFreeAccident(const Vector3& position, bool mustHaveHead,
                                       const AccidentPedQueries& peds) const; // 0x56D050
};

// 0x56CF20 GetInstance, with caller-owned context instead of a process-global singleton.
// allocate returns a live writable manager or nullptr; ownership stays with the host.
// On success the new table is initialized; cache hits preserve it. Failure can be retried.
SA_CORE_API AccidentManager* GetAccidentManager(AccidentManager*& current,
                                                const std::function<AccidentManager*()>& allocate);
} // namespace sa

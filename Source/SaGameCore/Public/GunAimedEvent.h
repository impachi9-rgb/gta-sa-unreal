#pragma once
#include "SaCoreExport.h"
#include <cstdint>
#include <functional>
#include <memory>

namespace sa {
// Opaque host entity handle, zero is null. References are registered by their stable address.
class SA_CORE_API GunAimedAtReferences {
public:
    virtual ~GunAimedAtReferences() = default;
    virtual void Register(std::uint32_t& entity) = 0;
    virtual void CleanUp(std::uint32_t& entity) = 0;
};
struct GunAimedAtResponse {
    std::int32_t timeActive{};
    std::uint8_t valid{};
    std::uint8_t witnessedFirstHand{1};
    std::int16_t taskId{200};
    std::int16_t facialTaskId{-1};
};
// CEventGunAimedAt lifetime and queries, not a replacement for the existing event dispatcher.
// The registry outlives events, clears registered handles on deletion, and never throws.
// A clone has a fresh editable response and independently registered source reference.
class SA_CORE_API GunAimedAtEvent {
public:
    GunAimedAtEvent(GunAimedAtReferences&, std::uint32_t source); // 0x4B0700
    ~GunAimedAtEvent(); // 0x4B07B0
    GunAimedAtEvent(const GunAimedAtEvent&) = delete;
    GunAimedAtEvent& operator=(const GunAimedAtEvent&) = delete;
    GunAimedAtEvent(GunAimedAtEvent&&) = delete;
    GunAimedAtEvent& operator=(GunAimedAtEvent&&) = delete;
    std::int32_t GetEventType() const; // 0x4B0770
    std::int32_t GetLifeTime() const; // 0x4B0780
    std::uint32_t GetSourceEntity() const; // 0x4B0790
    // The host resolves the current source's ped type, as CPed::IsPlayer does.
    bool IsCriminalEvent(std::int32_t sourcePedType) const; // 0x4B09C0
    // The original queries PoliceDontCareAboutCrimesAgainstPedType and discards the result;
    // it does not register a crime or modify wanted state.
    void ReportCriminalEvent(std::int32_t sourcePedType, std::int32_t victimPedType) const; // 0x4B09E0
    using CloneAllocator = std::function<std::unique_ptr<GunAimedAtEvent>(GunAimedAtReferences&, std::uint32_t)>;
    // A custom nonthrowing allocator returns a fresh event or null without mutating the source.
    std::unique_ptr<GunAimedAtEvent> CloneEditable(const CloneAllocator& allocate = {}) const; // 0x4B7630
    GunAimedAtResponse& response() { return response_; }
    const GunAimedAtResponse& response() const { return response_; }
private:
    GunAimedAtReferences& references_;
    GunAimedAtResponse response_;
    std::uint32_t source_{};
};
}

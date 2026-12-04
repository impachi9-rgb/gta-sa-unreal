#pragma once

#include "PedReactions.h"
#include <optional>

namespace sa {

// The same value-owned summary PedIntelligence already keeps for its event history.
enum class PedHistoryKind : std::uint8_t { InAir, Damage, InWater, Reaction };
struct PedHistoryEvent {
    PedHistoryKind kind{PedHistoryKind::InAir};
    std::int32_t type{}, priority{};
    PedThreat source;
    bool sourceIsPlayer{};
    std::int32_t weapon{-1};
};
struct PedEventHistory {
    std::optional<PedHistoryEvent> temporary, nonTemporary, stored;
};

SA_CORE_API bool IsRespondingToEvent(const PedEventHistory&, std::int32_t type);
SA_CORE_API void ClearTemporaryEvent(PedEventHistory&);
SA_CORE_API void ClearNonTemporaryEvent(PedEventHistory&);
SA_CORE_API void ClearCurrentEvents(PedEventHistory&);
SA_CORE_API const PedHistoryEvent* CurrentEvent(const PedEventHistory&);
SA_CORE_API std::int32_t CurrentEventPriority(const PedEventHistory&);

struct PedBasicEvent {
    std::int32_t timeActive{};
    bool valid{};
};
struct HealthReallyLowEvent {
    PedBasicEvent base;
    bool witnessedFirstHand{true};
    std::int16_t task{200}, facialTask{-1};
};
struct HitByWaterCannonEvent {
    PedBasicEvent base;
    Vector3 position{}, velocity{};
};
SA_CORE_API PedBasicEvent MakeInAirEvent();
SA_CORE_API HitByWaterCannonEvent MakeHitByWaterCannonEvent(const Vector3& position, const Vector3& velocity);
SA_CORE_API bool HitByWaterCannonAffectsPed(bool alive, std::optional<std::int32_t> activeTask);
SA_CORE_API bool HealthReallyLowAffectsPed(bool alive);
SA_CORE_API std::int32_t HealthReallyLowEventType();
SA_CORE_API std::int32_t HealthReallyLowEventPriority();
SA_CORE_API std::int32_t HealthReallyLowEventLifeTime();
// Native event-pool allocation failure is explicit; success constructs a fresh editable
// response, without copying time/valid/response fields from the source.
SA_CORE_API std::optional<HealthReallyLowEvent> CloneHealthReallyLowEvent(const HealthReallyLowEvent& source,
                                                                      bool allocationSucceeded);

}

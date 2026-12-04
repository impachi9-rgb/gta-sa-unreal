// Adapted from Almamu/gtasa-pc-matching b9840f3f9d4783aeb12f178732f70dabe4159495,
// src/Game/EventHandler/EventHandler.cpp and src/Game/Event/Events.{cpp,h} (GPL-3.0).
// Also consulted gta-reversed 7beed6d04dc4a113dcce06e096c1d432882896de,
// source/game_sa/Events/{EventHandlerHistory,EventHealthReallyLow,EventHitByWaterCannon}.cpp.
#include "PedEventHistory.h"
#include "PedJump.h"

namespace sa {

// CEventHandlerHistory::IsRespondingToEvent, 0x4B8B90: temporary events never count.
bool IsRespondingToEvent(const PedEventHistory& history, std::int32_t type) {
    if (type == -1) return history.nonTemporary || history.stored;
    bool responding = false;
    if (history.nonTemporary && history.nonTemporary->type == type) responding = true;
    if (history.stored && history.stored->type == type) responding = true;
    return responding;
}
// CEventHandlerHistory::ClearTempEvent, 0x4B8C40.
void ClearTemporaryEvent(PedEventHistory& history) { history.temporary.reset(); }
// CEventHandlerHistory::ClearNonTempEvent, 0x4B8C60.
void ClearNonTemporaryEvent(PedEventHistory& history) { history.nonTemporary.reset(); }
// CEventHandlerHistory::ClearAllEvents, 0x4BC550: stored event deliberately survives.
void ClearCurrentEvents(PedEventHistory& history) {
    ClearTemporaryEvent(history);
    ClearNonTemporaryEvent(history);
}
// CEventHandlerHistory::GetCurrentEvent, 0x4B8CA0.
const PedHistoryEvent* CurrentEvent(const PedEventHistory& history) {
    return history.temporary ? &*history.temporary : history.nonTemporary ? &*history.nonTemporary : nullptr;
}
// CEventHandlerHistory::GetCurrentEventPriority, 0x4B8C80.
std::int32_t CurrentEventPriority(const PedEventHistory& history) {
    const auto* current = CurrentEvent(history);
    return current ? current->priority : -1;
}
// CEventInAir::Constructor, 0x4B0CB0: CEvent's timer and persistent/valid flag only.
PedBasicEvent MakeInAirEvent() { return {}; }
// CEventHitByWaterCannon::Constructor, 0x4B1290: vector copies preserve their bits.
HitByWaterCannonEvent MakeHitByWaterCannonEvent(const Vector3& position, const Vector3& velocity) {
    return {{}, position, velocity};
}
// CEventHitByWaterCannon::AffectsPed, 0x4B1330. IsAlive/GetActiveTask are explicit inputs.
bool HitByWaterCannonAffectsPed(bool alive, std::optional<std::int32_t> activeTask) {
    return alive && (!activeTask || *activeTask != task_type::FallAndGetUp);
}
// CEventHealthReallyLow::AffectsPed, 0x4B0E80.
bool HealthReallyLowAffectsPed(bool alive) { return alive; }
// CEventHealthReallyLow::GetEventType, 0x5FF530.
std::int32_t HealthReallyLowEventType() { return 52; }
// CEventHealthReallyLow::GetEventPriority, 0x5FF8E0.
std::int32_t HealthReallyLowEventPriority() { return 69; }
// CEventHealthReallyLow::GetLifeTime, 0x5FF540.
std::int32_t HealthReallyLowEventLifeTime() { return 0; }
// CEventHealthReallyLow::CloneEditable, 0x5FF550; base constructor 0x4AC450.
std::optional<HealthReallyLowEvent> CloneHealthReallyLowEvent(const HealthReallyLowEvent&, bool allocationSucceeded) {
    if (!allocationSucceeded) return std::nullopt;
    return HealthReallyLowEvent{};
}

}

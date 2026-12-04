// Value ownership and the existing PedIntelligence public query, without private-state hooks.
#include "PedFall.h"
#include <cassert>

int main() {
    sa::PedIntelligence intelligence;
    assert(intelligence.CurrentEventType() == -1);
    assert(!intelligence.IsRespondingToEvent(-1));
    sa::PedEventHistory history;
    sa::PedHistoryEvent event;
    event.kind = sa::PedHistoryKind::Damage;
    event.type = 9;
    event.priority = 65;
    event.source = {sa::PedThreat::Kind::Ped, 73};
    event.sourceIsPlayer = true;
    event.weapon = 22;
    history.nonTemporary = event;
    history.stored = event;
    history.temporary = sa::PedHistoryEvent{};
    assert(sa::CurrentEvent(history) == &*history.temporary);
    assert(sa::IsRespondingToEvent(history, 9));
    sa::ClearCurrentEvents(history);
    assert(!history.temporary && !history.nonTemporary && history.stored);
    assert(history.stored->kind == event.kind && history.stored->source == event.source);
    assert(history.stored->sourceIsPlayer && history.stored->weapon == 22);
    assert(sa::IsRespondingToEvent(history, -1) && sa::IsRespondingToEvent(history, 9));
    assert(sa::CurrentEventPriority(history) == -1);
    return 0;
}

#pragma once

#include "PedCombatInternal.h"

namespace sa::jumptask {

// Original entity model IDs, not CollisionWorld's collision-model indices.
struct EscalatorContact {
    bool present{};
    std::int16_t model{};
    std::uint16_t stepModel{}, stepModel8{};
    float speedX{}, speedY{};
};

// Explicit-input state adapter; no escalator event/scheduler binding is introduced.
// Composition reuses the already ported standstill without a second task hierarchy.
struct OnEscalator {
    OnEscalator();
    std::unique_ptr<OnEscalator> Clone() const;
    std::int32_t Type() const;
    bool ProcessPed(Context& context, const EscalatorContact& contact);
    StandStill standStill;
};

}

// The ped cheats, transcribed from gta_sa.exe 1.0 US (docs/notes/cheats.ru.md).
#include "PedCheats.h"

#include "PedCombat.h"
#include "PedDecision.h"
#include "Weather.h"

namespace sa {

void SetAsAcquaintance(PedAcquaintances& a, AcquaintanceKind kind, std::uint32_t mask) { // 0x608DA0
    const auto id = static_cast<std::size_t>(kind);
    if ((a.masks[id] & mask) != 0) {
        return;
    }
    a.masks[id] |= mask;
    for (std::size_t i = 0; i < a.masks.size(); ++i) {
        if (i != id && (a.masks[i] & mask) != 0) {
            a.masks[i] &= ~mask;
        }
    }
}

bool AddCheatHateEvent(PedIntelligence& intelligence, PedJumpContext& context, PedThreat acquaintance) {
    // CEventAcquaintancePed::Constructor (0x4AF820) with the hate vtable (0x858E68), m_TaskId
    // (+0xE) set to 1000 before CEventGroup::Add (0x439D2A, 0x439C1D, 0x5E85D2, 0x612C3A).
    PedReactionEvent event;
    event.type = ped_event::AcquaintancePedHate;
    event.source = acquaintance;
    event.taskId = ped_task::KillPedOnFoot;
    return intelligence.AddReactionEvent(context, event);
}

bool CheatPedAttacksPlayer(PedIntelligence& intelligence, PedJumpContext& context, PedThreat player) {
    SetAsAcquaintance(intelligence.reaction.acquaintances, AcquaintanceKind::Hate, PedTypes::GetPedFlag(0));
    return AddCheatHateEvent(intelligence, context, player);
}

void MayhemPedTypes(PedTypes& types) {
    for (unsigned type = 4; type <= 22; ++type) {
        types.SetPedTypeAsAcquaintance(AcquaintanceKind::Hate, type, 0xFFFFFu);
    }
}

bool CheatPedMayhem(PedIntelligence& intelligence, PedJumpContext& context, PedThreat closest) {
    for (std::int32_t type = 4; type <= 22; ++type) {
        SetAsAcquaintance(intelligence.reaction.acquaintances, AcquaintanceKind::Hate, PedTypes::GetPedFlag(type));
    }
    return closest && AddCheatHateEvent(intelligence, context, closest);
}

std::int32_t CheatCivilianWeapon(std::int32_t pedType, bool everyoneArmed, bool mayhem, CrtRandom& random) {
    if ((pedType != 4 && pedType != 5) || (!everyoneArmed && !mayhem)) {
        return 0;
    }
    static constexpr std::int32_t kWeapons[5] = {22, 5, 25, 31, 35}; // 0x6127A0 switch
    return kWeapons[random.Next() % 5];
}

}

#pragma once

#include "PedFall.h"
#include "PedReactions.h"
#include "PedStats.h"
#include "SaCoreExport.h"

#include <cstdint>

// What the ped cheats of gta_sa.exe 1.0 US do to one ped (docs/notes/cheats.ru.md, rows 14..16):
// CCheat::MayhemCheat (0x439B20), EverybodyAttacksPlayerCheat (0x439C70), their branches in the
// CPed constructor (0x5E857C) and in CPopulation::AddPed (0x612716). The host walks its peds the
// way the exe walks the ped pool and hands each one here.
namespace sa {

// CAcquaintance::SetAsAcquaintance (0x608DA0): when none of the mask's bits is set for `kind`,
// they are set and cleared from the four other kinds.
SA_CORE_API void SetAsAcquaintance(PedAcquaintances& acquaintances, AcquaintanceKind kind, std::uint32_t mask);

// The CEventAcquaintancePedHate(acquaintance) with m_TaskId 1000 (CTaskComplexKillPedOnFoot)
// every ped cheat adds to a ped's event group (CEventGroup::Add, the decision maker is not
// asked for the task). False when the event did not join the group.
SA_CORE_API bool AddCheatHateEvent(PedIntelligence& intelligence, PedJumpContext& context, PedThreat acquaintance);

// EverybodyAttacksPlayerCheat for one ped that is not a player (0x439CE7..0x439D4F), and the
// CPed constructor's branch while the cheat is on (0x5E8588, a ped of type other than 0 and 1):
// the ped hates PED_TYPE_PLAYER1 and gets the hate event against the player's ped.
SA_CORE_API bool CheatPedAttacksPlayer(PedIntelligence& intelligence, PedJumpContext& context, PedThreat player);

// MayhemCheat's ped types (0x439B53): types 4..22 hate the mask 0xFFFFF (CPedType::
// SetPedTypeAsAcquaintance, which does nothing to a type already hating one of its bits).
SA_CORE_API void MayhemPedTypes(PedTypes& types);
// MayhemCheat for one ped that is not a player (0x439BC4..0x439C4A): the ped hates types 4..22,
// then gets the hate event against its scanner's closest ped in range (CPedScanner::
// GetClosestPedInRange 0x5FFF20) when there is one. Returns whether an event joined.
SA_CORE_API bool CheatPedMayhem(PedIntelligence& intelligence, PedJumpContext& context, PedThreat closest);

// CPopulation::AddPed (0x612716) for a civilian (ped type 4 or 5) while EveryoneArmed (0x969140)
// or Mayhem (0x96913E) is on: rand() % 5 picks 22, 5, 25, 31 or 35, which the exe gives with
// GiveDelayedWeapon(weapon, 25001) and makes current. 0 when neither flag is on or the type is
// not a civilian (no rand() is taken).
SA_CORE_API std::int32_t CheatCivilianWeapon(std::int32_t pedType, bool everyoneArmed, bool mayhem, CrtRandom& random);

}

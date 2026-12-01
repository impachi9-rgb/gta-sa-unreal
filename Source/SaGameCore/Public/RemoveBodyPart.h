#pragma once

// The body part a fatal hit takes off (bug 132): CEventDamage::ProcessDamage (0x4B3A20) with
// ComputeBodyPartToRemove (0x4ADC10) and CPed::RemoveBodyPart (0x5F0140), and what
// CPed::PreRenderAfterTest (0x5E65A0) does with it: the head's bones drawn at zero scale and the
// blood that spurts from the neck until the ped is dead. gta_sa.exe 1.0 US is the reference;
// gta-reversed only names things (docs/notes/headshot.ru.md).

#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

namespace sa {

namespace ped_node {
constexpr std::int32_t Head = 2; // PED_NODE_HEAD
}

namespace PedFlag {
constexpr std::uint32_t kRemoveHead = 0x8000; // [0] bit 15: m_nPedFlags, set by RemoveBodyPart
}

// CEventDamage::ComputeBodyPartToRemove (0x4ADC10): the ped node (ePedNode) a hit with
// m_damageResponse.m_bForceDeath (+0x41) takes off, 0 for none. Unarmed, melee and weapons 0..15
// and 46: the head. Grenade, rocket, heat-seeker and explosion (16, 35, 36, 51): one of the nodes
// 3, 8, 2, 4, 7 picked by CGeneral::GetRandomNumberInRange(0, 5) (0x407180, one rand()). Desert
// Eagle, shotguns, AK-47, M4, rifles and minigun (24..27, 30, 31, 33, 34, 38): the node of the hit
// piece (5 -> 3, 6 -> 4, 7 -> 7, 8 -> 8, 9 -> 2), none for the torso. Other weapons: none.
SA_CORE_API std::int32_t ComputeBodyPartToRemove(std::int32_t weapon, std::int32_t piece, bool forceDeath,
                                                 const std::function<std::int32_t()>& rand);

// CEventDamage::ProcessDamage (0x4B3A20), which CEventHandler::ComputeDamageResponse (0x4C025B)
// calls for a living ped whose damage event joined the event group, and CPed::RemoveBodyPart
// (0x5F0140): when a node is to be removed, the ped's bone of that node has a frame
// (boneHasFrame; the exe prints "Trying to remove ped component" otherwise) and
// CLocalisation::ShootLimbs (0x56D280, true in the US build), bRemoveHead (m_nPedFlags bit 15)
// is set and m_nBodypartToRemove (+0x754) takes the node. Returns the node RemoveBodyPart got, 0
// when ComputeBodyPartToRemove chose none.
SA_CORE_API std::int32_t ProcessDamageBodyPart(PedPhysicsState& ped, std::int32_t weapon, std::int32_t piece,
                                               bool forceDeath, bool shootLimbs, bool boneHasFrame,
                                               const std::function<std::int32_t()>& rand);

// CPed::PreRenderAfterTest (0x5E6D5F): bRemoveHead with m_nBodypartToRemove == PED_NODE_HEAD.
// The hierarchy matrices of the bones 5 (head), 8, 6 and 7 are then scaled by zero
// (RwMatrixScale, rwCOMBINEPRECONCAT): the head and what hangs on those bones vanish.
SA_CORE_API bool HeadRemoved(const PedPhysicsState& ped);
constexpr std::int32_t kRemovedHeadBones[] = {5, 8, 6, 7};

// CPed::PreRenderAfterTest (0x5E6F68): a headless ped that is not PEDSTATE_DEAD (0x37) and not
// bIsDyingStuck bleeds in the frames whose CTimer::m_FrameCounter & 7 is above 3:
// Fx_c::AddBlood at the head bone's position, along 0.6 * the ped's up axis, 16 particles,
// the ped's contact surface brightness.
SA_CORE_API bool HeadBleeds(const PedPhysicsState& ped, bool dyingStuck, std::uint32_t frameCounter);
constexpr float kHeadBloodSpeed = 0.6f; // 0x3F19999A
constexpr std::int32_t kHeadBloodCount = 16;

// Bug 177: the executable keeps one CPed while it sits in a car, is pulled out or gets out, and
// dies, so bRemoveHead (m_nPedFlags bit 15) and m_nBodypartToRemove (+0x754) stay on it: only
// CPed::CPed and RemoveBodyPart write them (the writers gta-reversed's map names; the leaving and
// death tasks are not among them). The host replaces a ped that leaves a car with a new one;
// this hands the old ped's removed body part to the new one.
SA_CORE_API void KeepRemovedBodyPart(const PedPhysicsState& from, PedPhysicsState& to);

} // namespace sa

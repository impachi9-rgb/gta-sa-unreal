#pragma once

#include "SaCoreExport.h"

#include <cstdint>

// The player's motion group as gta_sa.exe 1.0 US picks it every CPlayerPed::ProcessControl
// (0x60EA90, right after ProcessWeaponSwitch): CPlayerPed::ProcessAnimGroups (0x6098F0) and
// CPlayerPed::ReApplyMoveAnims (0x609650). The weapon in the hand chooses the walk, run, sprint,
// idle and walk-start clips (rocket launcher, bat, chainsaw, two-handed guns); the aim, fire and
// reload clips come from CWeaponInfo::m_eAnimGroup in CTaskSimpleUseGun. docs/notes/weapon-anims.ru.md.
namespace sa {

class AnimManager;
class AnimBlendClump;

namespace player_anim_group {
// eAnimGroup values ProcessAnimGroups writes; the fat and muscular variants follow each one
// (+1, +2) as CClothes::GetDefaultPlayerMotionGroup does for player / fat / muscular.
inline constexpr std::int32_t Player = 0x36, Rocket = 0x39, TwoArmed = 0x3C, BaseballBat = 0x3F,
                              Chainsaw = 0x42, Sneak = 0x45, JetPack = 0x46;
} // namespace player_anim_group

// What ProcessAnimGroups reads besides the ped's current m_nAnimGroup.
struct PlayerAnimGroupInputs {
    float fpsMoveHeading{};               // CPlayerPedData::m_fFPSMoveHeading (+0x50)
    bool using3rdPersonMouseCam{};        // CCam::Using3rdPersonMouseCam of the active camera
    bool canStrafeOrMouseControl{};       // CPed::CanStrafeOrMouseControl (0x5DF090)
    // CWeaponModelInfo::m_weaponInfo (+0x24) of m_pWeaponObject's model; 0 without a weapon
    // object or when its model is not a weapon model (the exe starts from 0).
    std::int32_t weaponObjectType{};
    bool jetPack{};                       // CPedIntelligence::GetTaskJetPack() != nullptr
    bool wearingBalaclava{};              // CPedClothesDesc::GetIsWearingBalaclava
    std::int32_t pedType{};               // CPed::m_nPedType (+0x598); 1 is PED_TYPE_PLAYER2
    std::int32_t modelAnimType{player_anim_group::Player}; // CPedModelInfo::m_nAnimType of the ped's model
    std::int32_t defaultPlayerMotionGroup{player_anim_group::Player}; // CClothes::GetDefaultPlayerMotionGroup
};

// The m_nAnimGroup ProcessAnimGroups leaves (its first half; the melee anim block references
// of the second half are not ported, see the note). The caller runs ReApplyMoveAnims when the
// result differs from current, as the exe does.
SA_CORE_API std::int32_t ProcessPlayerAnimGroup(std::int32_t current, const PlayerAnimGroupInputs& in);

// CPlayerPed::ReApplyMoveAnims (0x609650): every move clip (walk, run, sprint, idle,
// walk start) the clump plays whose hierarchy is not the one of group is replaced by the
// group's, with the old clip's blend amount and delta; the old one fades out (-1000) and is
// removed. Returns how many were replaced. A group without one of those clips is skipped for
// that clip (the exe would read through a null association); *missing counts them.
SA_CORE_API int ReApplyMoveAnims(const AnimManager& anims, AnimBlendClump& clump, std::int32_t group,
                                 int* missing = nullptr);

} // namespace sa

#pragma once

#include "AnimManager.h"
#include "PlayerControl.h"

#include <list>

namespace sa {

// sa::PlayerMoveAnims over a ped's AnimBlendClump and the AnimManager: what
// CPlayerPed::SetRealMoveAnim reaches through RpAnimBlendClumpGetAssociation and CAnimManager.
//
// PlayerControl reads and writes AnimAssociationState, a copy of six AnimBlendAssociation fields
// plus the hierarchy's total time. The adapter keeps one view per association, at a stable
// address, and synchronises explicitly: the constructor fills the views, every call first
// writes the views back to the associations, runs the original operation on the clump and then
// refreshes all views (an operation such as BlendAnimation changes other associations), and
// Commit (also run by the destructor) writes them back at the end. Create the adapter after the
// clump's Update and before PlayerControl::ProcessFrame, and let it end before the next Update:
//
//     {
//         sa::AnimManagerMoveAnims anims(manager, clump, player, stats.headingChangeRate);
//         player.ProcessFrame(pad, inputs, anims);
//     } // views written back
//
// The delete callback SetRestoreHeadingRateOnDelete installs holds the PlayerControl, which
// must outlive the clump's associations; it runs in AnimBlendClump::Update when BLEND_AUTO_REMOVE
// removes the association, as UpdateBlend does in the exe.
class SA_CORE_API AnimManagerMoveAnims final : public PlayerMoveAnims {
public:
    AnimManagerMoveAnims(const AnimManager& manager, AnimBlendClump& clump, PlayerControl& player,
        float statsHeadingChangeRate);
    // A ped that is not the player (a bike's driver of CVehicle::ProcessDrivingAnims): no
    // CPlayerPed to restore the heading rate of; SetRestoreHeadingRateOnDelete does nothing.
    AnimManagerMoveAnims(const AnimManager& manager, AnimBlendClump& clump);
    ~AnimManagerMoveAnims() override;
    AnimManagerMoveAnims(const AnimManagerMoveAnims&) = delete;
    AnimManagerMoveAnims& operator=(const AnimManagerMoveAnims&) = delete;

    // Writes the views back to their associations.
    void Commit();
    // The association a view belongs to, nullptr for a pointer that is not a live view.
    AnimBlendAssociation* AssociationOf(const AnimAssociationState& view);

    AnimAssociationState* GetAssociation(std::int32_t animId) override;
    AnimAssociationState* AddAnimation(std::int32_t group, std::int32_t animId) override;
    AnimAssociationState* BlendAnimation(std::int32_t group, std::int32_t animId, float delta) override;
    void SetCurrentTime(AnimAssociationState& association, float time) override;
    void SetRestoreHeadingRateOnDelete(AnimAssociationState& association) override;
    void DeleteAssociation(AnimAssociationState& association) override;

private:
    struct View {
        AnimAssociationState state;
        AnimBlendAssociation* association;
    };

    void Refresh();
    AnimAssociationState* ViewOf(AnimBlendAssociation* association);

    const AnimManager& manager_;
    AnimBlendClump& clump_;
    PlayerControl* player_;
    float statsHeadingChangeRate_;
    std::list<View> views_;
};

}

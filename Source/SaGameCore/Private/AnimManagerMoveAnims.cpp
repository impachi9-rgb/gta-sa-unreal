#include "AnimManagerMoveAnims.h"

namespace sa {
namespace {

void Store(const AnimAssociationState& view, AnimBlendAssociation& association) {
    association.blendAmount = view.blendAmount;
    association.blendDelta = view.blendDelta;
    association.currentTime = view.currentTime;
    association.speed = view.speed;
    association.timeStep = view.timeStep;
    association.flags = view.flags;
}

void Load(const AnimBlendAssociation& association, AnimAssociationState& view) {
    view.blendAmount = association.blendAmount;
    view.blendDelta = association.blendDelta;
    view.currentTime = association.currentTime;
    view.speed = association.speed;
    view.timeStep = association.timeStep;
    view.flags = association.flags;
    view.totalTime = association.hierarchy->totalTime;
}

}

AnimManagerMoveAnims::AnimManagerMoveAnims(const AnimManager& manager, AnimBlendClump& clump, PlayerControl& player,
    float statsHeadingChangeRate)
    : manager_(manager), clump_(clump), player_(&player), statsHeadingChangeRate_(statsHeadingChangeRate) {
    Refresh();
}

AnimManagerMoveAnims::AnimManagerMoveAnims(const AnimManager& manager, AnimBlendClump& clump)
    : manager_(manager), clump_(clump), player_(nullptr), statsHeadingChangeRate_(0.0f) {
    Refresh();
}

AnimManagerMoveAnims::~AnimManagerMoveAnims() {
    Commit();
}

void AnimManagerMoveAnims::Commit() {
    for (View& view : views_) {
        Store(view.state, *view.association);
    }
}

void AnimManagerMoveAnims::Refresh() {
    // Associations are removed only through DeleteAssociation while the adapter lives, so the
    // views of the others keep their addresses; new associations get new views.
    for (AnimBlendAssociation& association : clump_.associations) {
        AnimAssociationState* view = ViewOf(&association);
        if (!view) {
            views_.push_back(View{{}, &association});
            view = &views_.back().state;
        }
        Load(association, *view);
    }
}

AnimAssociationState* AnimManagerMoveAnims::ViewOf(AnimBlendAssociation* association) {
    if (!association) {
        return nullptr;
    }
    for (View& view : views_) {
        if (view.association == association) {
            return &view.state;
        }
    }
    return nullptr;
}

AnimBlendAssociation* AnimManagerMoveAnims::AssociationOf(const AnimAssociationState& state) {
    for (View& view : views_) {
        if (&view.state == &state) {
            return view.association;
        }
    }
    return nullptr;
}

AnimAssociationState* AnimManagerMoveAnims::GetAssociation(std::int32_t animId) {
    return ViewOf(RpAnimBlendClumpGetAssociation(clump_, animId));
}

AnimAssociationState* AnimManagerMoveAnims::AddAnimation(std::int32_t group, std::int32_t animId) {
    Commit();
    AnimBlendAssociation* association = manager_.AddAnimation(clump_, group, animId);
    Refresh();
    return ViewOf(association);
}

AnimAssociationState* AnimManagerMoveAnims::BlendAnimation(std::int32_t group, std::int32_t animId, float delta) {
    Commit();
    AnimBlendAssociation* association = manager_.BlendAnimation(clump_, group, animId, delta);
    Refresh();
    return ViewOf(association);
}

void AnimManagerMoveAnims::SetCurrentTime(AnimAssociationState& state, float time) {
    if (AnimBlendAssociation* association = AssociationOf(state)) {
        Commit();
        association->SetCurrentTime(time);
        Refresh();
    }
}

void AnimManagerMoveAnims::SetRestoreHeadingRateOnDelete(AnimAssociationState& state) {
    AnimBlendAssociation* association = player_ ? AssociationOf(state) : nullptr;
    if (association) {
        // SetDeleteCallback(CPed::RestoreHeadingRateCB, ped) (0x4CEBC0): the callback (0x5DFD70)
        // copies the ped's stat heading change rate back.
        PlayerControl* player = player_;
        const float rate = statsHeadingChangeRate_;
        association->SetDeleteCallback([player, rate](AnimBlendAssociation&) { player->RestoreHeadingRate(rate); });
    }
}

void AnimManagerMoveAnims::DeleteAssociation(AnimAssociationState& state) {
    for (auto it = views_.begin(); it != views_.end(); ++it) {
        if (&it->state == &state) {
            Commit();
            DeleteAnimAssociation(clump_, *it->association);
            views_.erase(it);
            Refresh();
            return;
        }
    }
}

}

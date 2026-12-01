#include "PlayerAnimGroups.h"

#include "AnimBlendClump.h"
#include "AnimBlendHierarchy.h"
#include "AnimManager.h"

namespace sa {

namespace {
// 0x86D1D4 / 0x86D1D0: -50 and 50 degrees in radians.
constexpr float kStrafeHeadingMin = -0.8726646304130554f;
constexpr float kStrafeHeadingMax = 0.8726646304130554f;
} // namespace

// CPlayerPed::ProcessAnimGroups (0x6098F0), up to the ReApplyMoveAnims call at 0x609A54.
std::int32_t ProcessPlayerAnimGroup(std::int32_t current, const PlayerAnimGroupInputs& in) {
    using namespace player_anim_group;
    std::int32_t base = current; // edi
    // 0x6098FB: fcomp with the heading on the left, so NaN takes the second path as well.
    const bool headingInside = in.fpsMoveHeading > kStrafeHeadingMin && in.fpsMoveHeading < kStrafeHeadingMax;
    if (!headingInside && in.using3rdPersonMouseCam && in.canStrafeOrMouseControl) {
        // 0x609A1A: the group is kept, offset again by the default motion group. A fat or
        // muscular default moves a non-player group up on every call (the exe does this).
        if (base != Player) {
            return base + in.defaultPlayerMotionGroup - Player;
        }
    } else {
        // 0x60994D: edi = the weapon object's weapon type, or 0.
        const std::int32_t type = in.weaponObjectType;
        if (type == 0x23 || type == 0x24) {
            return Rocket + in.defaultPlayerMotionGroup - Player; // 0x609A13
        }
        if (in.jetPack) {
            return JetPack; // 0x609998
        }
        if (type == 5 || type == 6 || type == 7) {
            return BaseballBat + in.defaultPlayerMotionGroup - Player; // 0x609A0C
        }
        if (type == 9 || type == 0x25 || type == 0x26) {
            return Chainsaw + in.defaultPlayerMotionGroup - Player; // 0x609A05
        }
        if (type == 0x1F || type == 0x1E || type == 0x1B || type == 0x19 || type == 0x22 || type == 0x21) {
            return TwoArmed + in.defaultPlayerMotionGroup - Player; // 0x6099FE
        }
        if (in.wearingBalaclava) {
            return Sneak; // 0x6099F0
        }
        base = Player; // 0x6099F7
    }
    // 0x609A1F: the second player keeps its model's motion group.
    if (in.pedType == 1 && in.modelAnimType != Player) {
        return in.modelAnimType;
    }
    return base + in.defaultPlayerMotionGroup - Player; // 0x609A3B
}

// CPlayerPed::ReApplyMoveAnims (0x609650).
int ReApplyMoveAnims(const AnimManager& anims, AnimBlendClump& clump, std::int32_t group, int* missing) {
    static constexpr std::int32_t kMoveAnims[] = {0, 1, 2, 3, 5}; // walk, run, sprint, idle, walk start
    int replaced = 0;
    for (const std::int32_t id : kMoveAnims) {
        AnimBlendAssociation* old = RpAnimBlendClumpGetAssociation(clump, id);
        if (!old) {
            continue;
        }
        const AnimStaticAssociation* wanted = anims.GetAnimAssociation(group, id);
        if (!wanted || !wanted->hierarchy || !old->hierarchy) {
            if (missing) {
                ++*missing;
            }
            continue;
        }
        // 0x6096B1: CAnimBlendHierarchy::m_hashKey of both clips.
        if (UppercaseKey(old->hierarchy->name) == UppercaseKey(wanted->hierarchy->name)) {
            continue;
        }
        const float blendDelta = old->blendDelta;
        const float blendAmount = old->blendAmount;
        AnimBlendAssociation* added = anims.AddAnimation(clump, group, id);
        if (added) {
            added->blendDelta = blendDelta;
            added->blendAmount = blendAmount;
        }
        old->flags |= kAnimBlendAutoRemove;
        old->blendDelta = -1000.0f;
        ++replaced;
    }
    return replaced;
}

} // namespace sa

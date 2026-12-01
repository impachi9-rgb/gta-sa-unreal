// The CAnimManager operations that put a group's clip on a clump, from gta_sa.exe 1.0 US:
// CAnimBlendAssocGroup::CopyAnimation (0x4CE130) with CAnimBlendAssociation's copy constructor
// (0x4CF080, 0x4CEEC0), AddAnimation (0x4D3AA0), AddAnimationAndSync (0x4D3B30), BlendAnimation
// (0x4D4610) and RpAnimBlendClumpGetAssociation (0x4D68B0); and the world shift of
// CPed::CalculateNewVelocity (0x5E4C50). Float operations follow the x87 code at 24-bit precision.
#include "AnimManager.h"

#include <cmath>

namespace sa {
namespace {

std::vector<int> FrameBoneIds(const AnimBlendClump& clump) {
    std::vector<int> ids;
    for (const AnimBlendFrame& frame : clump.frames) {
        ids.push_back(frame.boneId);
    }
    return ids;
}

const AnimBlendAssociation* FirstSynchronised(const AnimBlendClump& clump) {
    for (const AnimBlendAssociation& association : clump.associations) {
        if (association.HasFlag(kAnimSynchronised)) {
            return &association;
        }
    }
    return nullptr;
}

// x87 "fcomp; test ah, 0x41": C0 or C3 is set for less, equal and unordered operands.
bool NotGreaterThanZero(float value) {
    return !(value > 0.0f);
}

}

AnimBlendAssociation* AnimManager::CreateAnimAssociation(AnimBlendClump& clump, std::int32_t groupId,
    std::int32_t animId) const {
    const AnimStaticAssociation* source = GetAnimAssociation(groupId, animId);
    if (!source || !source->hierarchy) {
        return nullptr;
    }
    // CAnimManager::UncompressAnimation: the port's hierarchies are uncompressed already.
    // The copy constructor: blend 1, delta 0, time 0, speed 1, step 0, no callback; hierarchy,
    // flags, ids and the static node bindings copied; then AddAnimBlockRef and
    // ANIMATION_REFERENCE_BLOCK. The port binds the nodes to this clump's frames.
    const std::vector<int> ids = FrameBoneIds(clump);
    AnimBlendAssociation& association = clump.associations.emplace_front(ids, *source->hierarchy);
    association.flags = static_cast<std::uint16_t>(source->flags | kAnimBlockReferenced);
    association.animId = source->animId;
    association.groupId = source->groupId;
    return &association;
}

AnimBlendAssociation* AnimManager::AddAnimation(AnimBlendClump& clump, std::int32_t groupId,
    std::int32_t animId) const {
    const AnimStaticAssociation* source = GetAnimAssociation(groupId, animId);
    // The first synchronised association already on the clump (0x4D3AD6), found before the
    // new one is linked.
    const AnimBlendAssociation* syncWith =
        source && (source->flags & kAnimSynchronised) ? FirstSynchronised(clump) : nullptr;
    AnimBlendAssociation* association = CreateAnimAssociation(clump, groupId, animId);
    if (!association) {
        return nullptr;
    }
    if (syncWith) {
        association->SyncAnimation(*syncWith);
        association->flags = static_cast<std::uint16_t>(association->flags | kAnimPlaying);
    } else {
        association->Start(0.0f);
    }
    return association;
}

AnimBlendAssociation* AnimManager::AddAnimationAndSync(AnimBlendClump& clump, const AnimBlendAssociation* syncWith,
    std::int32_t groupId, std::int32_t animId) const {
    AnimBlendAssociation* association = CreateAnimAssociation(clump, groupId, animId);
    if (!association) {
        return nullptr;
    }
    if (association->HasFlag(kAnimSynchronised) && syncWith) {
        association->SyncAnimation(*syncWith);
        association->flags = static_cast<std::uint16_t>(association->flags | kAnimPlaying);
    } else {
        association->Start(0.0f);
    }
    return association;
}

AnimBlendAssociation* AnimManager::BlendAnimation(AnimBlendClump& clump, std::int32_t groupId, std::int32_t animId,
    float blendDelta) const {
    const AnimStaticAssociation* source = GetAnimAssociation(groupId, animId);
    if (!source) {
        return nullptr;
    }
    const bool moving = (source->flags & kAnimSynchronised) != 0;
    const bool partial = (source->flags & kAnimPartial) != 0;
    const bool facial = (source->flags & kAnimFacial) != 0;
    AnimBlendAssociation* running = nullptr;
    const AnimBlendAssociation* movingAnim = nullptr;
    bool fadeOthers = false;
    for (AnimBlendAssociation& a : clump.associations) {
        if (moving && a.HasFlag(kAnimSynchronised)) { // 0x4D46A0: the last one in the list
            movingAnim = &a;
        }
        if (a.animId == animId && a.groupId == groupId) {
            running = &a;
            continue;
        }
        if (a.HasFlag(kAnimPartial) != partial || a.HasFlag(kAnimFacial) != facial) {
            continue;
        }
        if (NotGreaterThanZero(a.blendAmount)) {
            a.blendDelta = -1.0f;
        } else {
            const float delta = -(blendDelta * a.blendAmount);
            // 0x4D470A: "fcom; test ah, 5; jnp" takes the store only for delta < m_BlendDelta;
            // gta-reversed writes <=.
            if (delta < a.blendDelta || !partial) {
                a.blendDelta = -0.05f < delta ? -0.05f : delta; // min(-0.05, delta), NaN kept
            }
        }
        a.flags = static_cast<std::uint16_t>(a.flags | kAnimBlendAutoRemove);
        fadeOthers = true;
    }
    if (running) {
        running->blendDelta = (1.0f - running->blendAmount) * blendDelta;
        if (running->currentTime == running->hierarchy->totalTime) { // 0x4D47C8: finished
            running->Start(0.0f);
        }
        return running;
    }
    AnimBlendAssociation* association = AddAnimationAndSync(clump, movingAnim, groupId, animId);
    if (!association) {
        return nullptr;
    }
    if (fadeOthers || partial) {
        association->blendAmount = 0.0f;
        association->blendDelta = blendDelta;
    } else {
        association->blendAmount = 1.0f;
    }
    return association;
}

AnimBlendAssociation* AnimManager::BlendAnimation(AnimBlendClump& clump, const AnimBlendHierarchy& hierarchy,
    std::uint16_t flags, float blendDelta) const {
    // 0x4D4410: the clip by its hierarchy (CTaskSimpleRunNamedAnim and the script's named
    // animations). The others of the same partial kind fade out; the facial flag is not looked at.
    const bool partial = (flags & kAnimPartial) != 0;
    AnimBlendAssociation* running = nullptr;
    bool fadeOthers = false;
    for (AnimBlendAssociation& a : clump.associations) {
        if (a.hierarchy && a.hierarchy == &hierarchy) { // 0x4D446A: the last one in the list wins
            running = &a;
            continue;
        }
        if (a.HasFlag(kAnimPartial) != partial) {
            continue;
        }
        if (NotGreaterThanZero(a.blendAmount)) {
            a.blendDelta = -1.0f;
        } else {
            const float delta = -(a.blendAmount * blendDelta);
            // 0x4D44A8..0x4D44C5: stored when faster than the current fade, for a full clip, or
            // for a partial clip of the same streamed block (block 0, "ped", excepted).
            const bool sameBlock = a.hierarchy && a.hierarchy->animBlockId == hierarchy.animBlockId &&
                a.hierarchy->animBlockId != 0;
            if (delta < a.blendDelta || !partial || sameBlock) {
                a.blendDelta = -0.05f < delta ? -0.05f : delta; // min(-0.05, delta), NaN kept
            }
        }
        a.flags = static_cast<std::uint16_t>(a.flags | kAnimBlendAutoRemove);
        fadeOthers = true;
    }
    if (running) {
        running->blendDelta = (1.0f - running->blendAmount) * blendDelta;
        if (running->currentTime == running->hierarchy->totalTime) {
            running->Start(0.0f);
        }
        return running;
    }
    // new CAnimBlendAssociation(clump, hierarchy) (0x4CEFC0), m_nFlags = flags,
    // ReferenceAnimBlock (0x4CEA50: kAnimBlockReferenced), first in the list, Start(0).
    AnimBlendAssociation& association = clump.AddAssociation(hierarchy, 0, 0.0f, 1.0f);
    association.flags = static_cast<std::uint16_t>(flags | kAnimBlockReferenced);
    association.Start(0.0f);
    if (fadeOthers || partial) {
        association.blendAmount = 0.0f;
        association.blendDelta = blendDelta;
    } else {
        association.blendAmount = 1.0f;
    }
    return &association;
}

AnimBlendAssociation* RpAnimBlendClumpGetAssociation(AnimBlendClump& clump, std::int32_t animId) {
    for (AnimBlendAssociation& association : clump.associations) {
        if (association.animId == animId) {
            return &association;
        }
    }
    return nullptr;
}

void DeleteAnimAssociation(AnimBlendClump& clump, AnimBlendAssociation& association) {
    clump.RemoveAssociation(association);
}

PedAnimShift PedAnimShiftToWorld(float localX, float localY, const Vector3& right, const Vector3& forward,
    const Vector3& groundNormal) {
    // 0x5E4F40: the ground normal against the matrix's forward (up) and right rows.
    const float forwardDot = groundNormal.z * forward.z + groundNormal.y * forward.y + groundNormal.x * forward.x;
    const float rightDot = groundNormal.z * right.z + groundNormal.y * right.y + groundNormal.x * right.x;
    // 0x5E51A5: the cosines, sqrt(max(0, 1 - dot^2)); a NaN is kept.
    float forwardSquare = 1.0f - forwardDot * forwardDot;
    if (0.0f > forwardSquare) {
        forwardSquare = 0.0f;
    }
    float rightSquare = 1.0f - rightDot * rightDot;
    if (0.0f > rightSquare) {
        rightSquare = 0.0f;
    }
    const float forwardCos = std::sqrt(forwardSquare);
    PedAnimShift shift;
    const float alongForward = forwardCos * localY;
    shift.x = alongForward * forward.x + shift.x; // added to the zeroed m_vecAnimMovingShift
    shift.y = alongForward * forward.y + shift.y;
    const float alongRight = std::sqrt(rightSquare) * localX;
    shift.x = alongRight * right.x + shift.x;
    shift.y = alongRight * right.y + shift.y;
    return shift;
}

}

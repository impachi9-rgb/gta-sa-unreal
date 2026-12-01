#include "ScriptNamedAnim.h"

#include <bit>

#include "AnimBlendHierarchy.h"

namespace sa {

// 0x1569513..0x1569570: EDI starts at 0x10; looped (0x12) when ScriptParams[1] (loop) is set, or
// when ScriptParams[5] (time) > 0 and ScriptParams[4] (lockFinal) is 0; ScriptParams[2] -> 0x40,
// ScriptParams[3] -> 0x80, no lockFinal -> 0x8, command 0x0A1A -> 0x400.
std::uint16_t PlayAnimScriptFlags(const ScriptAnimParams& params) {
    std::uint16_t flags = kAnimPartial;
    if (params.loop || (params.time > 0 && !params.lockFinal)) {
        flags = kAnimPartial | kAnimLooped;
    }
    if (params.lockX) {
        flags |= kAnimExtractVelocity;
    }
    if (params.lockY) {
        flags |= kAnimExtractXVelocity;
    }
    if (!params.lockFinal) {
        flags |= kAnimFinishAutoRemove;
    }
    if (params.command == 0x0A1A) {
        flags |= kAnimDontAddToPartialBlend;
    }
    return flags;
}

std::uint16_t SlideToCoordAnimFlags(const ScriptAnimParams& params) {
    std::uint16_t flags = kAnimPartial;
    if (params.loop || params.time > 0) {
        flags = kAnimPartial | kAnimLooped;
    }
    if (params.lockX) {
        flags |= 0x40;
    }
    if (params.lockY) {
        flags |= 0x80;
    }
    if (!params.lockFinal) {
        flags |= kAnimFinishAutoRemove;
    }
    return flags;
}

float SlideToCoordSpeed(float speed) {
    // FCOMP 0 / TEST AH,5 / JP: kept unless it compares below 0 (or unordered).
    return speed < 0.0f ? std::bit_cast<float>(0x3DCCCCCDu) : speed;
}

std::uint16_t PickUpEntityAnimFlags(std::int32_t time) {
    return static_cast<std::uint16_t>((time != 0 ? 0x10 : 0x18) | 0x414);
}

// 0x1569485 sets BL (interruptable) to 1; only the 0x0812 case clears it (0x15694CC).
bool PlayAnimScriptInterruptable(std::int32_t command) {
    return command != 0x0812;
}

// 0x4D6870: the list from the newest association, the hierarchy's key against the name's.
const AnimBlendAssociation* FindAssociationByName(const AnimBlendClump& clump, std::string_view name) {
    const std::uint32_t key = UppercaseKey(name);
    for (const AnimBlendAssociation& association : clump.associations) {
        if (association.hierarchy && UppercaseKey(association.hierarchy->name) == key) {
            return &association;
        }
    }
    return nullptr;
}

AnimBlendAssociation* FindAssociationByName(AnimBlendClump& clump, std::string_view name) {
    return const_cast<AnimBlendAssociation*>(FindAssociationByName(static_cast<const AnimBlendClump&>(clump), name));
}

float AnimProgress(const AnimBlendAssociation& association) {
    return association.hierarchy ? association.currentTime / association.hierarchy->totalTime : 0.0f;
}

// 0x61A790 with priority 2: delta -1000 (0x61A7AA), the clip's flags |= 4 (BLEND_AUTO_REMOVE);
// a partial clip gets m_fBlendDelta = -1000 (0x61A84B), a full one is left to
// CAnimManager::BlendAnimation(clump, motion group, 3, 1000) (0x61A83E).
bool AbortNamedAnimImmediately(AnimBlendAssociation& association) {
    association.flags |= kAnimBlendAutoRemove;
    if (!association.HasFlag(kAnimPartial)) {
        return false;
    }
    association.blendDelta = -1000.0f;
    return true;
}

}

namespace sa {

// 0x61A6F0: flags |= 4; when !(task flags & 4) and blend > 0 (DAT_00858b50 is 0.0) and
// delta >= 0, delta = -4.
void ReleaseNamedAnim(AnimBlendAssociation& association, bool holdLastFrame) {
    association.flags |= kAnimBlendAutoRemove;
    if (!holdLastFrame && association.blendAmount > 0.0f && association.blendDelta >= 0.0f) {
        association.blendDelta = -4.0f;
    }
}

}

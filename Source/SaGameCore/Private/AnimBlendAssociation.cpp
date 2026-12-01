// CAnimBlendAssociation from gta_sa.exe 1.0 US (float arithmetic as the x87 unit rounds it
// at 24-bit precision).
#include "AnimBlendClump.h"

#include <cmath>

namespace sa {
namespace {

// "fcomp; test ah, 1": x87 C0 is set for less and for unordered operands.
bool LessOrUnordered(float a, float b) {
    return a < b || std::isnan(a) || std::isnan(b);
}

}

AnimBlendAssociation::AnimBlendAssociation(std::span<const int> frameBoneIds, const AnimBlendHierarchy& source)
    : hierarchy(&source) {
    // CAnimBlendAssociation::Init (0x4CED50): one node per frame; each sequence with keys
    // binds a frame, a later sequence of the same frame replacing an earlier one.
    nodes.resize(frameBoneIds.size());
    for (AnimBlendNode& node : nodes) {
        node.association = this;
    }
    for (const AnimBlendSequence& sequence : source.sequences) {
        // RpAnimBlendClumpFindBone (0x4D6400) or, without a bone tag, ...FindFrameFromHashKey
        // (0x4D6370) through the frames' bone names; both keep the last matching frame.
        std::size_t found = nodes.size();
        for (std::size_t i = 0; i < frameBoneIds.size(); ++i) {
            if (sequence.boneId != -1) {
                if (frameBoneIds[i] == sequence.boneId) {
                    found = i;
                }
            } else if (const char* name = BoneTagName(frameBoneIds[i]); name && UppercaseKey(name) == sequence.nameKey) {
                found = i;
            }
        }
        if (found < nodes.size() && !sequence.frames.empty()) {
            nodes[found].sequence = &sequence;
        }
    }
}

AnimBlendAssociation::AnimBlendAssociation(std::span<const std::uint32_t> frameNameKeys,
    const AnimBlendHierarchy& source, NotSkinned)
    : hierarchy(&source) {
    nodes.resize(frameNameKeys.size());
    for (AnimBlendNode& node : nodes) {
        node.association = this;
    }
    for (const AnimBlendSequence& sequence : source.sequences) {
        if (sequence.frames.empty() || sequence.boneId != -1) {
            continue;
        }
        // RpAnimBlendClumpFindFrameFromHashKey (0x4D6370), the non-skinned walk (0x4D6340): the
        // last frame whose node name has the key.
        std::size_t found = nodes.size();
        for (std::size_t i = 0; i < frameNameKeys.size(); ++i) {
            if (frameNameKeys[i] == sequence.nameKey) {
                found = i;
            }
        }
        if (found < nodes.size()) {
            nodes[found].sequence = &sequence;
        }
    }
}

float AnimBlendAssociation::BlendAmount(float weight) const {
    return HasFlag(kAnimPartial) ? blendAmount : blendAmount * weight;
}

void AnimBlendAssociation::Start(float time) {
    flags = static_cast<std::uint16_t>(flags | kAnimPlaying);
    SetCurrentTime(time);
}

void AnimBlendAssociation::SetCurrentTime(float time) {
    currentTime = time;
    if (!LessOrUnordered(currentTime, hierarchy->totalTime)) {
        if (HasFlag(kAnimLooped)) {
            do {
                currentTime = currentTime - hierarchy->totalTime;
            } while (hierarchy->totalTime <= currentTime);
        } else {
            currentTime = hierarchy->totalTime;
        }
    }
    // CAnimManager::UncompressAnimation: the hierarchy is already uncompressed. A hierarchy
    // kept compressed (cutscenes) would set up its nodes with SetupKeyFrameCompressed.
    for (AnimBlendNode& node : nodes) {
        if (node.sequence) {
            node.FindKeyFrame(currentTime);
        }
    }
}

// 0x4CEBA0: both arguments are copied into +0x18 and +0x1C as they are.
void AnimBlendAssociation::SetBlend(float amount, float delta) {
    blendAmount = amount;
    blendDelta = delta;
}

// 0x4CEB80: FLD amount, FSUB [+0x18], FMUL delta, FSTP [+0x1C].
void AnimBlendAssociation::SetBlendTo(float amount, float delta) {
    const float toGo = amount - blendAmount;
    blendDelta = toGo * delta;
}

void AnimBlendAssociation::SyncAnimation(const AnimBlendAssociation& with) {
    SetCurrentTime(with.currentTime / with.hierarchy->totalTime * hierarchy->totalTime);
}

void AnimBlendAssociation::SetFinishCallback(std::function<void(AnimBlendAssociation&)> function) {
    callbackType = AnimCallbackType::Finish;
    callback = std::move(function);
}

void AnimBlendAssociation::SetDeleteCallback(std::function<void(AnimBlendAssociation&)> function) {
    callbackType = AnimCallbackType::Delete;
    callback = std::move(function);
}

bool AnimBlendAssociation::UpdateBlend(float step) {
    blendAmount = step * blendDelta + blendAmount;
    if (blendAmount <= 0.0f && blendDelta < 0.0f) {
        blendAmount = 0.0f;
        blendDelta = 0.0f;
        if (HasFlag(kAnimBlendAutoRemove)) {
            if (callbackType == AnimCallbackType::Delete || callbackType == AnimCallbackType::Finish) {
                if (callback) {
                    callback(*this);
                }
                callback = nullptr; // the default callback (0x4D1390) does nothing
            }
            return false;
        }
    }
    if (blendAmount > 1.0f) {
        blendAmount = 1.0f;
        if (blendDelta > 0.0f) {
            blendDelta = 0.0f;
        }
    }
    return true;
}

void AnimBlendAssociation::UpdateTime() {
    if (!HasFlag(kAnimPlaying)) {
        return;
    }
    if (!LessOrUnordered(currentTime, hierarchy->totalTime)) {
        flags = static_cast<std::uint16_t>(flags & ~kAnimPlaying);
        return;
    }
    currentTime = timeStep + currentTime;
    if (LessOrUnordered(currentTime, hierarchy->totalTime)) {
        return;
    }
    if (HasFlag(kAnimLooped)) {
        currentTime = currentTime - hierarchy->totalTime;
        return;
    }
    currentTime = hierarchy->totalTime;
    if (HasFlag(kAnimFinishAutoRemove)) {
        flags = static_cast<std::uint16_t>(flags | kAnimBlendAutoRemove);
        blendDelta = -4.0f;
    }
    if (callbackType == AnimCallbackType::Finish) {
        callbackType = AnimCallbackType::None;
        if (callback) {
            callback(*this);
        }
        callbackType = AnimCallbackType::Finish; // SetFinishCallback(default)
        callback = nullptr;
    }
}

}

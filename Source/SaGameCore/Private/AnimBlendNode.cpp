// CAnimBlendNode and the quaternion helpers it calls, from gta_sa.exe 1.0 US. The game runs
// them on the x87 unit with 24-bit precision, so every add, multiply, divide and square root
// rounds to float as here. acos (CRT 0x822380, which keeps that precision for its
// (1 + x)(1 - x) and square root and returns fpatan unrounded) and FSIN are modelled in
// double.
#include "AnimBlendClump.h"

#include <cmath>

namespace sa {
namespace {

constexpr float kHalfPi = 1.57079637f; // 0x858FE4
constexpr float kPi = 3.14159274f;     // 0x858CB8

const AnimKeyFrame& Key(const AnimBlendSequence& sequence, int index) {
    return sequence.frames[static_cast<std::size_t>(index)];
}

}

void CalcTheta(float cosine, float& theta, float& invSinTheta) {
    if (cosine > 1.0f) {
        cosine = 1.0f;
    }
    double angle;
    if (std::isnan(cosine) || cosine < -1.0f) {
        angle = std::nan("");
    } else if (cosine == -1.0f) {
        angle = 3.14159265358979323846;
    } else if (cosine == 1.0f) {
        angle = 0.0;
    } else {
        const float sum = 1.0f + cosine;
        const float difference = 1.0f - cosine;
        const float root = std::sqrt(sum * difference);
        angle = std::atan2(static_cast<double>(root), static_cast<double>(cosine));
    }
    theta = static_cast<float>(angle);
    invSinTheta = angle == 0.0 ? 0.0f : static_cast<float>(1.0 / std::sin(angle));
}

Quaternion SlerpKeys(const Quaternion& from, const Quaternion& to, float theta, float invSinTheta, float t) {
    if (theta == 0.0f) {
        return from;
    }
    float wa, wb;
    if (theta > kHalfPi) {
        const float opposite = kPi - theta;
        wa = static_cast<float>(std::sin(static_cast<double>((1.0f - t) * opposite)) * invSinTheta);
        wb = -static_cast<float>(std::sin(static_cast<double>(opposite * t)) * invSinTheta);
    } else {
        wa = static_cast<float>(std::sin(static_cast<double>((1.0f - t) * theta)) * invSinTheta);
        wb = static_cast<float>(std::sin(static_cast<double>(theta * t)) * invSinTheta);
    }
    return {from.x * wa + to.x * wb, from.y * wa + to.y * wb, from.z * wa + to.z * wb, from.w * wa + to.w * wb};
}

void NormaliseQuaternion(Quaternion& q) {
    const float lengthSquared = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (lengthSquared == 0.0f) {
        q.w = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(lengthSquared);
    q = {inverse * q.x, inverse * q.y, inverse * q.z, inverse * q.w};
}

void AnimBlendNode::CalcDeltas() {
    if (!sequence->hasRotation) {
        return;
    }
    const Quaternion& a = Key(*sequence, current).rotation;
    const Quaternion& b = Key(*sequence, previous).rotation;
    CalcTheta(a.w * b.w + a.z * b.z + a.y * b.y + a.x * b.x, theta, invSinTheta);
}

bool AnimBlendNode::FindKeyFrame(float time) {
    const int count = static_cast<int>(sequence->frames.size());
    if (count < 1) {
        return false;
    }
    current = 0;
    previous = 0;
    if (count == 1) {
        remainingTime = 0.0f;
        CalcDeltas();
        return true;
    }
    current = 1;
    for (;;) {
        if (!(time > Key(*sequence, current).deltaTime)) {
            break;
        }
        time = time - Key(*sequence, current).deltaTime;
        if (current + 1 >= count) {
            if (!association->HasFlag(kAnimLooped)) {
                CalcDeltas();
                remainingTime = 0.0f;
                return false;
            }
            current = 0;
        }
        previous = current;
        current = static_cast<std::int16_t>(current + 1);
    }
    remainingTime = Key(*sequence, current).deltaTime - time;
    CalcDeltas();
    return true;
}

bool AnimBlendNode::NextKeyFrame() {
    const int count = static_cast<int>(sequence->frames.size());
    if (count <= 1) {
        return false;
    }
    bool looped = false;
    previous = current;
    while (remainingTime <= 0.0f) {
        current = static_cast<std::int16_t>(current + 1);
        if (current >= count) {
            if (!association->HasFlag(kAnimLooped)) {
                current = static_cast<std::int16_t>(current - 1);
                remainingTime = 0.0f;
                return false; // the angle of the last pair stays
            }
            current = 0;
            looped = true;
        }
        remainingTime = Key(*sequence, current).deltaTime + remainingTime;
    }
    previous = static_cast<std::int16_t>(current - 1);
    if (previous < 0) {
        previous = static_cast<std::int16_t>(previous + count);
    }
    CalcDeltas();
    return looped;
}

bool AnimBlendNode::Update(Vector3& translation, Quaternion& rotation, float weight) {
    bool looped = false;
    translation = {};
    rotation = {0, 0, 0, 0};
    if (association->HasFlag(kAnimPlaying)) {
        remainingTime = remainingTime - association->timeStep;
        if (remainingTime <= 0.0f) {
            looped = NextKeyFrame();
        }
    }
    const float blend = association->BlendAmount(weight);
    if (!(blend > 0.0f)) {
        return looped;
    }
    const AnimKeyFrame& a = Key(*sequence, current);
    const AnimKeyFrame& b = Key(*sequence, previous);
    const float t = a.deltaTime == 0.0f ? 0.0f : (a.deltaTime - remainingTime) / a.deltaTime;
    if (sequence->hasTranslation) {
        translation = {((a.translation.x - b.translation.x) * t + b.translation.x) * blend,
            ((a.translation.y - b.translation.y) * t + b.translation.y) * blend,
            ((a.translation.z - b.translation.z) * t + b.translation.z) * blend};
    }
    if (sequence->hasRotation) {
        const Quaternion q = SlerpKeys(b.rotation, a.rotation, theta, invSinTheta, t);
        rotation = {q.x * blend, q.y * blend, q.z * blend, q.w * blend};
    }
    return looped;
}

void AnimBlendNode::GetCurrentTranslation(Vector3& translation, float weight) const {
    translation = {};
    const float blend = association->BlendAmount(weight);
    if (!(blend > 0.0f)) {
        return;
    }
    const AnimKeyFrame& a = Key(*sequence, current);
    const AnimKeyFrame& b = Key(*sequence, previous);
    const float t = a.deltaTime == 0.0f ? 0.0f : (a.deltaTime - remainingTime) / a.deltaTime;
    if (sequence->hasTranslation) {
        translation = {((a.translation.x - b.translation.x) * t + b.translation.x) * blend,
            ((a.translation.y - b.translation.y) * t + b.translation.y) * blend,
            ((a.translation.z - b.translation.z) * t + b.translation.z) * blend};
    }
}

void AnimBlendNode::GetEndTranslation(Vector3& translation, float weight) const {
    translation = {};
    const float blend = association->BlendAmount(weight);
    if (!(blend > 0.0f)) {
        return;
    }
    const AnimKeyFrame& last = sequence->frames.back();
    if (sequence->hasTranslation) {
        translation = {blend * last.translation.x, blend * last.translation.y, blend * last.translation.z};
    }
}

}

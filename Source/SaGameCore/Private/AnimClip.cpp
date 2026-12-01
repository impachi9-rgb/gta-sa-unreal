#include "AnimClip.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

// The key pair around time and the blend between them.
bool Locate(const std::vector<float>& times, float time, std::size_t& index, float& blend) {
    if (times.empty()) {
        return false;
    }
    if (time <= times.front()) {
        index = 0;
        blend = 0.0f;
        return true;
    }
    if (time >= times.back()) {
        index = times.size() - 1;
        blend = 0.0f;
        return true;
    }
    const auto next = std::upper_bound(times.begin(), times.end(), time);
    index = static_cast<std::size_t>(next - times.begin()) - 1;
    const float span = times[index + 1] - times[index];
    blend = span > 0.0f ? (time - times[index]) / span : 0.0f;
    return true;
}

}

Quaternion Slerp(const Quaternion& a, const Quaternion& b, float t) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    Quaternion end = b;
    if (dot < 0.0f) {
        dot = -dot;
        end = {-b.x, -b.y, -b.z, -b.w};
    }
    float wa, wb;
    if (dot > 0.9995f) {
        wa = 1.0f - t;
        wb = t;
    } else {
        const float theta = std::acos(dot);
        const float sine = std::sin(theta);
        wa = std::sin((1.0f - t) * theta) / sine;
        wb = std::sin(t * theta) / sine;
    }
    Quaternion r{wa * a.x + wb * end.x, wa * a.y + wb * end.y, wa * a.z + wb * end.z, wa * a.w + wb * end.w};
    const float length = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    if (length > 0.0f) {
        r = {r.x / length, r.y / length, r.z / length, r.w / length};
    }
    return r;
}

bool SampleRotation(const AnimTrack& track, float time, Quaternion& out) {
    std::size_t index;
    float blend;
    if (!Locate(track.rotationTimes, time, index, blend)) {
        return false;
    }
    out = blend > 0.0f ? Slerp(track.rotations[index], track.rotations[index + 1], blend) : track.rotations[index];
    return true;
}

bool SampleTranslation(const AnimTrack& track, float time, Vector3& out) {
    std::size_t index;
    float blend;
    if (!Locate(track.translationTimes, time, index, blend)) {
        return false;
    }
    const Vector3& a = track.translations[index];
    if (blend <= 0.0f) {
        out = a;
        return true;
    }
    const Vector3& b = track.translations[index + 1];
    out = {a.x + (b.x - a.x) * blend, a.y + (b.y - a.y) * blend, a.z + (b.z - a.z) * blend};
    return true;
}

Vector3 GltfToGta(const Vector3& v) {
    return {v.x, -v.z, v.y};
}

Vector3 GtaToGltf(const Vector3& v) {
    return {v.x, v.z, -v.y};
}

Quaternion GltfToGta(const Quaternion& q) {
    return {q.x, -q.z, q.y, q.w};
}

Quaternion GtaToGltf(const Quaternion& q) {
    return {q.x, q.z, -q.y, q.w};
}

}

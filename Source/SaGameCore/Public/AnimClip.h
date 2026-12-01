#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <cstddef>
#include <string>
#include <vector>

namespace sa {

struct Quaternion {
    float x{}, y{}, z{}, w{1};
};

// A key the glTF data cannot hold, from a sampler's extras.gtasa (format 12.3).
struct AnimStoredTime {
    std::size_t index{};
    float seconds{};
};
struct AnimStoredRotation {
    std::size_t index{};
    Quaternion value; // glTF axes
};
struct AnimStoredTranslation {
    std::size_t index{};
    Vector3 value; // glTF axes
};

// Keyframes of one bone as the glb stores them: glTF axes, times counted from the
// channel's first key. The remaining fields carry what the resource loader needs to
// rebuild the game's keys (format 12.2-12.4): the samplers' extras.gtasa start,
// storedTimes and storedValues, STEP interpolation and the node's rest rotation.
struct AnimTrack {
    std::string bone;
    int boneId{-1}; // extras.gtasa.boneId of the target node; -1 binds by name
    std::vector<float> rotationTimes;
    std::vector<Quaternion> rotations;
    std::vector<float> translationTimes;
    std::vector<Vector3> translations;

    float rotationStart{}, translationStart{};
    std::vector<AnimStoredTime> rotationStoredTimes, translationStoredTimes;
    std::vector<AnimStoredRotation> rotationStoredValues;
    std::vector<AnimStoredTranslation> translationStoredValues;
    bool rotationStep{}, translationStep{};
    // The target node's rest rotation (glTF axes), used by a track without rotation keys.
    Quaternion restRotation;
};

struct AnimClip {
    std::string name;
    float duration{};
    std::vector<AnimTrack> tracks;
    bool compressed{true}; // the animation's extras.gtasa.compressed (format 12.4)
};

// Spherical interpolation along the shorter arc.
SA_CORE_API Quaternion Slerp(const Quaternion& a, const Quaternion& b, float t);

// The rotation and translation of a track at time (clamped to the keys). Returns false
// when the track has no keys of that kind. This previews the glb data; the game's own
// playback is AnimBlendClump (AnimBlendClump.h).
SA_CORE_API bool SampleRotation(const AnimTrack& track, float time, Quaternion& out);
SA_CORE_API bool SampleTranslation(const AnimTrack& track, float time, Vector3& out);

// GTA (x, y, z) = glTF (x, -z, y), for vectors and for the vector part of rotations.
SA_CORE_API Vector3 GltfToGta(const Vector3& v);
SA_CORE_API Vector3 GtaToGltf(const Vector3& v);
SA_CORE_API Quaternion GltfToGta(const Quaternion& q);
SA_CORE_API Quaternion GtaToGltf(const Quaternion& q);

}

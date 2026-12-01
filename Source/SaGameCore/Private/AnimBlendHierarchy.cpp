// Key rebuilding follows the Resource System loader (sa-resource-system src/anim/
// library.cpp, channel_keys.cpp, key_rules.cpp, anp3_writer.cpp); uncompression follows
// gta_sa.exe 1.0 US (addresses in AnimBlendHierarchy.h).
#include "AnimBlendHierarchy.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace sa {
namespace {

constexpr float kRotationScale = 4096.0f;
constexpr float kTimeScale = 60.0f;
constexpr float kTranslationScale = 1024.0f;
// The constants CAnimBlendSequence::Uncompress multiplies by (0x858BFC, 0x859044, 0x85C6D4).
constexpr float kRotationStep = 0.000244140625f;
const float kTimeStep = std::bit_cast<float>(0x3C888889u);
constexpr float kTranslationStep = 0.0009765625f;

// One glb channel with its stored times and values (channel_keys.h, ChannelKeys).
struct Channel {
    std::size_t components{};
    bool step{};
    std::vector<float> times;
    std::vector<float> values;
    std::vector<float> storedTimes;
    std::vector<unsigned char> hasStored;
    std::vector<float> stored;
};

bool Increasing(const std::vector<float>& times) {
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (!std::isfinite(times[i]) || (i > 0 && times[i] <= times[i - 1])) {
            return false;
        }
    }
    return true;
}

template <typename Stored> bool StoredIndicesValid(const std::vector<Stored>& list, std::size_t count) {
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].index >= count || (i > 0 && list[i].index <= list[i - 1].index)) {
            return false;
        }
    }
    return true;
}

bool ReadRotations(const AnimTrack& track, Channel& out) {
    out.components = 4;
    out.step = track.rotationStep;
    out.times = track.rotationTimes;
    const std::size_t count = out.times.size();
    if (track.rotations.size() != count || !Increasing(out.times) ||
        !StoredIndicesValid(track.rotationStoredTimes, count) || !StoredIndicesValid(track.rotationStoredValues, count)) {
        return false;
    }
    for (const Quaternion& q : track.rotations) {
        out.values.insert(out.values.end(), {q.x, q.y, q.z, q.w});
    }
    out.storedTimes.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        out.storedTimes[i] = out.times[i] + track.rotationStart;
    }
    for (const AnimStoredTime& stored : track.rotationStoredTimes) {
        out.storedTimes[stored.index] = stored.seconds;
    }
    out.hasStored.assign(count, 0);
    out.stored.assign(count * 4, 0.0f);
    for (const AnimStoredRotation& stored : track.rotationStoredValues) {
        out.hasStored[stored.index] = 1;
        float* value = out.stored.data() + stored.index * 4;
        value[0] = stored.value.x;
        value[1] = stored.value.y;
        value[2] = stored.value.z;
        value[3] = stored.value.w;
    }
    return true;
}

bool ReadTranslations(const AnimTrack& track, Channel& out) {
    out.components = 3;
    out.step = track.translationStep;
    out.times = track.translationTimes;
    const std::size_t count = out.times.size();
    if (track.translations.size() != count || !Increasing(out.times) ||
        !StoredIndicesValid(track.translationStoredTimes, count) ||
        !StoredIndicesValid(track.translationStoredValues, count)) {
        return false;
    }
    for (const Vector3& v : track.translations) {
        out.values.insert(out.values.end(), {v.x, v.y, v.z});
    }
    out.storedTimes.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        out.storedTimes[i] = out.times[i] + track.translationStart;
    }
    for (const AnimStoredTime& stored : track.translationStoredTimes) {
        out.storedTimes[stored.index] = stored.seconds;
    }
    out.hasStored.assign(count, 0);
    out.stored.assign(count * 3, 0.0f);
    for (const AnimStoredTranslation& stored : track.translationStoredValues) {
        out.hasStored[stored.index] = 1;
        float* value = out.stored.data() + stored.index * 3;
        value[0] = stored.value.x;
        value[1] = stored.value.y;
        value[2] = stored.value.z;
    }
    return true;
}

std::size_t Locate(const Channel& keys, float time, float& blend, bool& exact) {
    const auto upper = std::upper_bound(keys.times.begin(), keys.times.end(), time);
    exact = false;
    blend = 0.0f;
    if (upper == keys.times.begin()) {
        exact = true;
        return 0;
    }
    const std::size_t k = static_cast<std::size_t>(upper - keys.times.begin()) - 1;
    if (keys.times[k] == time || k + 1 == keys.times.size() || keys.step) {
        exact = true;
        return k;
    }
    blend = (time - keys.times[k]) / (keys.times[k + 1] - keys.times[k]);
    return k;
}

void SampleLoaderRotation(const Channel& keys, float time, float* out) {
    float blend = 0.0f;
    bool exact = false;
    const std::size_t k = Locate(keys, time, blend, exact);
    const float* a = keys.values.data() + k * 4;
    if (exact) {
        std::copy_n(a, 4, out);
        return;
    }
    const float* b = a + 4;
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const float sign = dot < 0.0f ? -1.0f : 1.0f;
    dot = std::min(std::fabs(dot), 1.0f);
    float wa = 1.0f - blend;
    float wb = blend;
    if (dot < 0.9995f) {
        const float angle = std::acos(dot);
        const float sine = std::sin(angle);
        wa = std::sin((1.0f - blend) * angle) / sine;
        wb = std::sin(blend * angle) / sine;
    }
    for (int i = 0; i < 4; ++i) {
        out[i] = wa * a[i] + wb * sign * b[i];
    }
    const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    if (length > 0.0f) {
        for (int i = 0; i < 4; ++i) {
            out[i] /= length;
        }
    }
}

void SampleLoaderVector(const Channel& keys, float time, float* out) {
    float blend = 0.0f;
    bool exact = false;
    const std::size_t k = Locate(keys, time, blend, exact);
    const float* a = keys.values.data() + k * 3;
    for (int i = 0; i < 3; ++i) {
        out[i] = exact ? a[i] : a[i] + (a[i + 3] - a[i]) * blend;
    }
}

int KeyAt(const Channel& keys, float time) {
    const auto found = std::lower_bound(keys.times.begin(), keys.times.end(), time);
    return found != keys.times.end() && *found == time ? static_cast<int>(found - keys.times.begin()) : -1;
}

void FromGltfAxes(const float* gltf, std::size_t components, float* gta) {
    const float y = gltf[1];
    gta[0] = gltf[0];
    gta[1] = -gltf[2];
    gta[2] = y;
    if (components == 4) {
        gta[3] = gltf[3];
    }
}

bool FitsCompressed(const AnimPackageSequence& sequence) {
    std::int16_t steps = 0;
    for (const AnimPackageKey& key : sequence.keys) {
        if (!CompressedSteps(key.time, kTimeScale, steps)) {
            return false;
        }
        for (int i = 0; sequence.translation && i < 3; ++i) {
            if (!CompressedSteps(key.translation[i], kTranslationScale, steps)) {
                return false;
            }
        }
        for (float value : key.rotation) {
            if (!CompressedSteps(value, kRotationScale, steps)) {
                return false;
            }
        }
    }
    return true;
}

}

std::uint32_t UppercaseKey(std::string_view name) {
    std::uint32_t key = 0xFFFFFFFFu;
    for (const char c : name) {
        const unsigned char upper = c >= 'a' && c <= 'z' ? static_cast<unsigned char>(c - 'a' + 'A')
                                                         : static_cast<unsigned char>(c);
        std::uint32_t entry = (key ^ upper) & 0xFFu;
        for (int bit = 0; bit < 8; ++bit) {
            entry = entry & 1u ? 0xEDB88320u ^ (entry >> 1) : entry >> 1;
        }
        key = (key >> 8) ^ entry;
    }
    return key;
}

std::string BindingName(std::string_view name) {
    std::string text(name);
    const std::size_t dot = text.find_last_of('.');
    if (dot != std::string::npos && dot + 4 == text.size() &&
        std::all_of(text.begin() + static_cast<std::ptrdiff_t>(dot) + 1, text.end(),
            [](char c) { return c >= '0' && c <= '9'; })) {
        text.resize(dot);
    }
    return text;
}

bool CompressedSteps(float value, float scale, std::int16_t& out) {
    const float scaled = value * scale;
    if (!(scaled > -32768.5f && scaled < 32767.5f)) {
        return false;
    }
    std::int32_t steps = static_cast<std::int32_t>(scaled);
    const float fraction = scaled - static_cast<float>(steps);
    if (fraction >= 0.5f) {
        ++steps;
    } else if (fraction <= -0.5f) {
        --steps;
    }
    out = static_cast<std::int16_t>(steps);
    return true;
}

bool BuildPackageSequence(const AnimTrack& track, AnimPackageSequence& out, std::string* error) {
    out = {};
    out.name = BindingName(track.bone);
    out.boneId = track.boneId;
    if (out.name.size() > 23) {
        if (error) {
            *error = "node name " + out.name + " is longer than 23 characters";
        }
        return false;
    }
    Channel rotation, translation;
    const bool hasRotation = !track.rotationTimes.empty();
    const bool hasTranslation = !track.translationTimes.empty();
    if ((hasRotation && !ReadRotations(track, rotation)) || (hasTranslation && !ReadTranslations(track, translation)) ||
        (!hasRotation && !hasTranslation)) {
        if (error) {
            *error = track.bone + ": keys or stored keys are malformed";
        }
        return false;
    }
    std::vector<float> times = hasRotation ? rotation.times : std::vector<float>();
    if (hasTranslation && translation.times != times) {
        times.insert(times.end(), translation.times.begin(), translation.times.end());
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end()), times.end());
    }
    if (times.size() > 65535) {
        if (error) {
            *error = track.bone + ": more than 65535 keys";
        }
        return false;
    }
    const float rest[4] = {track.restRotation.x, track.restRotation.y, track.restRotation.z, track.restRotation.w};
    out.translation = hasTranslation;
    out.keys.resize(times.size());
    for (std::size_t i = 0; i < times.size(); ++i) {
        AnimPackageKey& key = out.keys[i];
        const float time = times[i];
        const int r = hasRotation ? KeyAt(rotation, time) : -1;
        const int t = hasTranslation ? KeyAt(translation, time) : -1;
        const std::size_t ri = static_cast<std::size_t>(r);
        const std::size_t ti = static_cast<std::size_t>(t);
        key.time = r >= 0 ? rotation.storedTimes[ri] : translation.storedTimes[ti];
        if (r >= 0 && rotation.hasStored[ri]) {
            FromGltfAxes(rotation.stored.data() + ri * 4, 4, key.rotation);
        } else {
            float value[4] = {rest[0], rest[1], rest[2], rest[3]};
            if (hasRotation) {
                SampleLoaderRotation(rotation, time, value);
            }
            FromGltfAxes(value, 4, key.rotation);
            if (i > 0) {
                const float* p = out.keys[i - 1].rotation;
                const float* q = key.rotation;
                if (p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3] < 0.0f) {
                    for (float& component : key.rotation) {
                        component = -component;
                    }
                }
            }
        }
        if (!hasTranslation) {
            continue;
        }
        float value[3] = {};
        if (t >= 0 && translation.hasStored[ti]) {
            std::copy_n(translation.stored.data() + ti * 3, 3, value);
        } else {
            SampleLoaderVector(translation, time, value);
        }
        FromGltfAxes(value, 3, key.translation);
    }
    return true;
}

AnimBlendSequence UncompressSequence(const std::string& name, int boneId, bool translation,
    const std::vector<AnimCompressedKey>& keys) {
    AnimBlendSequence sequence;
    sequence.name = name;
    sequence.nameKey = UppercaseKey(name);
    sequence.boneId = boneId;
    sequence.hasTranslation = translation;
    sequence.frames.resize(keys.size());
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const AnimCompressedKey& in = keys[i];
        AnimKeyFrame& out = sequence.frames[i];
        out.rotation = {static_cast<float>(in.rotation[0]) * kRotationStep, static_cast<float>(in.rotation[1]) * kRotationStep,
            static_cast<float>(in.rotation[2]) * kRotationStep, static_cast<float>(in.rotation[3]) * kRotationStep};
        out.deltaTime = static_cast<float>(in.time) * kTimeStep;
        if (translation) {
            out.translation = {static_cast<float>(in.translation[0]) * kTranslationStep,
                static_cast<float>(in.translation[1]) * kTranslationStep,
                static_cast<float>(in.translation[2]) * kTranslationStep};
        }
    }
    return sequence;
}

void RemoveQuaternionFlips(AnimBlendSequence& sequence) {
    if (sequence.frames.size() < 2) {
        return;
    }
    Quaternion last = sequence.frames[0].rotation;
    for (std::size_t i = 1; i < sequence.frames.size(); ++i) {
        Quaternion& f = sequence.frames[i].rotation;
        const float dot = last.w * f.w + last.z * f.z + last.y * f.y + last.x * f.x;
        if (dot < 0.0f) {
            f = {-f.x, -f.y, -f.z, -f.w};
        }
        last = f;
    }
}

void CalcTotalTime(AnimBlendHierarchy& hierarchy) {
    hierarchy.totalTime = 0.0f;
    for (AnimBlendSequence& sequence : hierarchy.sequences) {
        auto& frames = sequence.frames;
        if (frames.empty()) {
            continue; // the game reads the key before the array here; converted clips have none
        }
        if (frames.back().deltaTime > hierarchy.totalTime) {
            hierarchy.totalTime = frames.back().deltaTime;
        }
        for (std::size_t j = frames.size() - 1; j >= 1; --j) {
            frames[j].deltaTime = frames[j].deltaTime - frames[j - 1].deltaTime;
        }
    }
}

bool BuildAnimBlendHierarchy(const AnimClip& clip, AnimBlendHierarchy& out, std::string* error) {
    out = {};
    out.name = clip.name;
    std::vector<AnimPackageSequence> package(clip.tracks.size());
    for (std::size_t i = 0; i < clip.tracks.size(); ++i) {
        if (!BuildPackageSequence(clip.tracks[i], package[i], error)) {
            if (error) {
                *error = clip.name + ": " + *error;
            }
            return false;
        }
    }
    out.loadedCompressed = clip.compressed && std::all_of(package.begin(), package.end(), FitsCompressed);
    for (const AnimPackageSequence& sequence : package) {
        if (out.loadedCompressed) {
            std::vector<AnimCompressedKey> keys(sequence.keys.size());
            for (std::size_t k = 0; k < keys.size(); ++k) {
                const AnimPackageKey& key = sequence.keys[k];
                for (int c = 0; c < 4; ++c) {
                    CompressedSteps(key.rotation[c], kRotationScale, keys[k].rotation[c]);
                }
                CompressedSteps(key.time, kTimeScale, keys[k].time);
                for (int c = 0; sequence.translation && c < 3; ++c) {
                    CompressedSteps(key.translation[c], kTranslationScale, keys[k].translation[c]);
                }
            }
            out.sequences.push_back(UncompressSequence(sequence.name, sequence.boneId, sequence.translation, keys));
        } else {
            AnimBlendSequence floats;
            floats.name = sequence.name;
            floats.nameKey = UppercaseKey(sequence.name);
            floats.boneId = sequence.boneId;
            floats.hasTranslation = sequence.translation;
            for (const AnimPackageKey& key : sequence.keys) {
                AnimKeyFrame frame;
                frame.rotation = {key.rotation[0], key.rotation[1], key.rotation[2], key.rotation[3]};
                frame.deltaTime = key.time;
                if (sequence.translation) {
                    frame.translation = {key.translation[0], key.translation[1], key.translation[2]};
                }
                floats.frames.push_back(frame);
            }
            out.sequences.push_back(std::move(floats));
        }
    }
    for (AnimBlendSequence& sequence : out.sequences) {
        RemoveQuaternionFlips(sequence);
    }
    CalcTotalTime(out);
    return true;
}

}

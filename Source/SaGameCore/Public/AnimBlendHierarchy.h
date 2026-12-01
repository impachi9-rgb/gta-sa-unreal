#pragma once

#include "AnimClip.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

// One uncompressed key of CAnimBlendSequence (KeyFrameTrans, 0x20 bytes), in GTA axes.
// deltaTime is the time since the previous key; the first key keeps its own time in the
// clip (CAnimBlendHierarchy::CalcTotalTime, 0x4CF2F0).
struct AnimKeyFrame {
    Quaternion rotation;
    float deltaTime{};
    Vector3 translation;
};

// CAnimBlendSequence (0xC bytes): the keys of one bone.
struct AnimBlendSequence {
    std::string name;
    std::uint32_t nameKey{}; // CKeyGen::GetUppercaseKey of the name
    int boneId{-1};          // bone tag; -1 binds by name
    bool hasRotation{true};
    bool hasTranslation{};
    std::vector<AnimKeyFrame> frames;
};

// CAnimBlendHierarchy (0x18 bytes): a clip as the game plays it.
struct AnimBlendHierarchy {
    std::string name;
    std::vector<AnimBlendSequence> sequences;
    float totalTime{};
    bool loadedCompressed{}; // the ANP3 package held 16-bit keys (format 12.4)
    std::int32_t animBlockId{}; // m_nAnimBlockId (+0xC): the index of the block that holds it
};

// One key of the ANP3 package the resource loader hands the game (GTA axes, absolute time).
struct AnimPackageKey {
    float rotation[4]{};
    float time{};
    float translation[3]{};
};
struct AnimPackageSequence {
    std::string name;
    int boneId{-1};
    bool translation{};
    std::vector<AnimPackageKey> keys;
};

// CKeyGen::GetUppercaseKey (0x53CF30): CRC-32 of the upper-cased name, without final xor.
SA_CORE_API std::uint32_t UppercaseKey(std::string_view name);
// The loader's binding name: Blender's ".001" suffix removed (library.cpp, BindingName).
SA_CORE_API std::string BindingName(std::string_view name);

// The resource loader's sequence of an AnimClip track (sa-resource-system src/anim/
// library.cpp, ReadSequence): merged key times, stored times and values, rotations in GTA
// axes put in the hemisphere of the key before.
SA_CORE_API bool BuildPackageSequence(const AnimTrack& track, AnimPackageSequence& out, std::string* error = nullptr);

// The 16-bit steps nearest to value * scale, halves away from zero (anp3_writer.cpp).
SA_CORE_API bool CompressedSteps(float value, float scale, std::int16_t& out);

// The hierarchy the game builds from a clip: the loader's ANP3 package (16-bit keys unless
// the clip asks for floats or does not fit), then on first use CAnimBlendHierarchy::
// Uncompress (0x4CF5F0: CAnimBlendSequence::Uncompress 0x4D0D40, RemoveQuaternionFlips
// 0x4D1190, CalcTotalTime 0x4CF2F0). A float package runs RemoveQuaternionFlips and
// CalcTotalTime at load instead (CAnimManager::LoadAnimFile, ANP3 branch).
SA_CORE_API bool BuildAnimBlendHierarchy(const AnimClip& clip, AnimBlendHierarchy& out, std::string* error = nullptr);

// The same from 16-bit ANP3 keys: rot[4] / 4096, time / 60, trans[3] / 1024 per key.
struct AnimCompressedKey {
    std::int16_t rotation[4]{};
    std::int16_t time{};
    std::int16_t translation[3]{};
};
SA_CORE_API AnimBlendSequence UncompressSequence(const std::string& name, int boneId, bool translation,
    const std::vector<AnimCompressedKey>& keys);
// CAnimBlendSequence::RemoveQuaternionFlips (0x4D1190).
SA_CORE_API void RemoveQuaternionFlips(AnimBlendSequence& sequence);
// CAnimBlendHierarchy::CalcTotalTime (0x4CF2F0): absolute times to deltas, total time.
SA_CORE_API void CalcTotalTime(AnimBlendHierarchy& hierarchy);

}

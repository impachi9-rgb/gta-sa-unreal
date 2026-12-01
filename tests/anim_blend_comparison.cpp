// Compares the AnimBlend port with gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_anim_oracle.py): rebuilt hierarchies, RwMatrixInvert, bone positions, bone
// names and frame-by-frame clump updates on clips from the player's ped.glb.
#include "AnimBlendClump.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Stats {
    long checks{}, failures{}, rotationInexact{};
    double rotationMaxError{};
};

float F(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::uint32_t B(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

std::string Unhex(const std::string& hex) {
    if (hex == "-") {
        return {};
    }
    std::string out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}

void Fail(Stats& stats, const std::string& what) {
    if (stats.failures < 40) {
        std::cerr << "MISMATCH: " << what << '\n';
    }
    ++stats.failures;
}

void Exact(Stats& stats, float got, const std::string& expected, const std::string& what) {
    ++stats.checks;
    if (B(got) != B(F(expected))) {
        char text[160];
        std::snprintf(text, sizeof text, "%s: %.9g (%08x) vs exe %.9g (%s)", what.c_str(), got, B(got), F(expected),
            expected.c_str());
        Fail(stats, text);
    }
}

// Rotation components go through acos and FSIN. The port models them in double, as the
// emulator evaluates them; the fixture requires the same bits and reports the largest error.
void Rotation(Stats& stats, float got, const std::string& expected, const std::string& what) {
    ++stats.checks;
    const float want = F(expected);
    if (B(got) == B(want)) {
        return;
    }
    ++stats.rotationInexact;
    const double error = std::fabs(static_cast<double>(got) - want);
    stats.rotationMaxError = std::max(stats.rotationMaxError, error);
    Fail(stats, what + ": rotation off by " + std::to_string(error));
}

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string word; in >> word;) {
        out.push_back(word);
    }
    return out;
}

}

int RunAnimBlendComparison(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "cannot read " << path << '\n';
        return 1;
    }
    Stats stats;
    std::vector<sa::AnimClip> clips;
    std::vector<std::unique_ptr<sa::AnimBlendHierarchy>> hierarchies;
    std::vector<sa::AnimSkinBone> bones;
    std::vector<sa::Vector3> exePositions;
    std::unique_ptr<sa::AnimBlendClump> clump;
    std::vector<sa::AnimBlendAssociation*> ordinals;
    std::string scenario;
    long steps = 0, scenarios = 0;
    std::size_t sequenceIndex = 0, keyIndex = 0;
    sa::AnimBlendHierarchy* expectedFor = nullptr;
    std::vector<sa::AnimBlendAssociation*> listed;
    for (std::string line; std::getline(in, line);) {
        const auto w = Split(line);
        if (w.empty()) {
            continue;
        }
        const std::string& tag = w[0];
        if (tag == "bone") {
            float m[16];
            for (int i = 0; i < 16; ++i) {
                m[i] = F(w[4 + i]);
            }
            sa::AnimSkinBone bone;
            bone.boneId = std::stoi(w[1]);
            bone.parent = std::stoi(w[2]);
            bone.inverseBind = sa::RwMatrixFromGltf(m, static_cast<std::uint32_t>(std::stoul(w[3])));
            bones.push_back(bone);
        } else if (tag == "bonepos") {
            exePositions.push_back({F(w[2]), F(w[3]), F(w[4])});
        } else if (tag == "bonename") {
            const char* name = sa::BoneTagName(std::stoi(w[1]));
            ++stats.checks;
            if (std::string(name ? name : "") != Unhex(w[2])) {
                Fail(stats, "bone name of " + w[1]);
            }
        } else if (tag == "inv") {
            sa::AnimRwMatrix m;
            float v[12];
            for (int i = 0; i < 12; ++i) {
                v[i] = F(w[2 + i]);
            }
            m.right = {v[0], v[1], v[2]};
            m.up = {v[3], v[4], v[5]};
            m.at = {v[6], v[7], v[8]};
            m.pos = {v[9], v[10], v[11]};
            m.flags = static_cast<std::uint32_t>(std::stoul(w[1]));
            const sa::AnimRwMatrix r = sa::RwMatrixInvert(m);
            const float got[12] = {r.right.x, r.right.y, r.right.z, r.up.x, r.up.y, r.up.z, r.at.x, r.at.y, r.at.z,
                r.pos.x, r.pos.y, r.pos.z};
            ++stats.checks;
            if (r.flags != std::stoul(w[14])) {
                Fail(stats, "RwMatrixInvert flags");
            }
            for (int i = 0; i < 12; ++i) {
                Exact(stats, got[i], w[15 + i], "RwMatrixInvert element " + std::to_string(i));
            }
        } else if (tag == "clip") {
            sa::AnimClip clip;
            clip.name = w[2];
            clip.compressed = w[3] == "1";
            clips.push_back(clip);
        } else if (tag == "track") {
            sa::AnimTrack track;
            track.boneId = std::stoi(w[1]);
            track.bone = Unhex(w[2]);
            track.restRotation = {F(w[3]), F(w[4]), F(w[5]), F(w[6])};
            track.rotationStart = F(w[7]);
            track.translationStart = F(w[8]);
            track.rotationStep = w[9] == "1";
            track.translationStep = w[10] == "1";
            clips.back().tracks.push_back(track);
        } else if (tag == "rk") {
            clips.back().tracks.back().rotationTimes.push_back(F(w[1]));
            clips.back().tracks.back().rotations.push_back({F(w[2]), F(w[3]), F(w[4]), F(w[5])});
        } else if (tag == "tk") {
            clips.back().tracks.back().translationTimes.push_back(F(w[1]));
            clips.back().tracks.back().translations.push_back({F(w[2]), F(w[3]), F(w[4])});
        } else if (tag == "rst") {
            clips.back().tracks.back().rotationStoredTimes.push_back({std::stoul(w[1]), F(w[2])});
        } else if (tag == "tst") {
            clips.back().tracks.back().translationStoredTimes.push_back({std::stoul(w[1]), F(w[2])});
        } else if (tag == "rsv") {
            clips.back().tracks.back().rotationStoredValues.push_back({std::stoul(w[1]), {F(w[2]), F(w[3]), F(w[4]), F(w[5])}});
        } else if (tag == "tsv") {
            clips.back().tracks.back().translationStoredValues.push_back({std::stoul(w[1]), {F(w[2]), F(w[3]), F(w[4])}});
        } else if (tag == "hier") {
            auto hierarchy = std::make_unique<sa::AnimBlendHierarchy>();
            std::string error;
            if (!sa::BuildAnimBlendHierarchy(clips[std::stoul(w[1])], *hierarchy, &error)) {
                Fail(stats, "build " + clips[std::stoul(w[1])].name + ": " + error);
                return 1;
            }
            Exact(stats, hierarchy->totalTime, w[2], hierarchy->name + " total time");
            ++stats.checks;
            if (hierarchy->sequences.size() != std::stoul(w[3])) {
                Fail(stats, hierarchy->name + " sequence count");
                return 1;
            }
            expectedFor = hierarchy.get();
            hierarchies.push_back(std::move(hierarchy));
            sequenceIndex = static_cast<std::size_t>(-1);
        } else if (tag == "seq") {
            ++sequenceIndex;
            keyIndex = 0;
            const sa::AnimBlendSequence& s = expectedFor->sequences[sequenceIndex];
            ++stats.checks;
            if (static_cast<std::int16_t>(s.boneId) != static_cast<std::int16_t>(std::stoi(w[1])) &&
                s.boneId != -1) {
                Fail(stats, expectedFor->name + " sequence bone");
            }
            if (s.hasTranslation != (w[2] == "1") || s.frames.size() != std::stoul(w[3])) {
                Fail(stats, expectedFor->name + " sequence shape");
                return 1;
            }
        } else if (tag == "key") {
            const sa::AnimBlendSequence& s = expectedFor->sequences[sequenceIndex];
            const sa::AnimKeyFrame& k = s.frames[keyIndex];
            const std::string what = expectedFor->name + " seq " + std::to_string(sequenceIndex) + " key " +
                std::to_string(keyIndex);
            const float got[8] = {k.rotation.x, k.rotation.y, k.rotation.z, k.rotation.w, k.deltaTime, k.translation.x,
                k.translation.y, k.translation.z};
            for (std::size_t i = 1; i < w.size(); ++i) {
                Exact(stats, got[i - 1], w[i], what);
            }
            ++keyIndex;
        } else if (tag == "scenario") {
            scenario = w[1];
            ++scenarios;
            if (scenarios == 1) {
                const std::vector<sa::Vector3> positions = sa::SkinBonePositions(bones);
                for (std::size_t i = 0; i < positions.size(); ++i) {
                    ++stats.checks;
                    if (B(positions[i].x) != B(exePositions[i].x) || B(positions[i].y) != B(exePositions[i].y) ||
                        B(positions[i].z) != B(exePositions[i].z)) {
                        Fail(stats, "bone position " + std::to_string(i));
                    }
                }
            }
            clump = std::make_unique<sa::AnimBlendClump>();
            std::vector<sa::AnimBlendFrame> frames(bones.size());
            for (std::size_t i = 0; i < bones.size(); ++i) {
                frames[i].boneId = bones[i].boneId;
                frames[i].bonePosition = exePositions[i];
            }
            clump->InitFrames(std::move(frames));
            clump->extractMovement = w[2] == "1";
            clump->frames[0].flags = static_cast<std::uint8_t>(std::stoul(w[3]));
            for (std::size_t i = 5; i < w.size(); ++i) {
                const auto colon = w[i].find(':');
                clump->frames[std::stoul(w[i].substr(0, colon))].flags =
                    static_cast<std::uint8_t>(std::stoul(w[i].substr(colon + 1)));
            }
            ordinals.clear();
        } else if (tag == "add") {
            sa::AnimBlendAssociation& a = clump->AddAssociation(*hierarchies[std::stoul(w[1])],
                static_cast<std::uint16_t>(std::stoul(w[2])), F(w[3]), F(w[4]));
            a.blendDelta = F(w[5]);
            a.speed = F(w[6]);
            ordinals.push_back(&a);
        } else if (tag == "step") {
            clump->Update(F(w[1]), w[2] == "1");
            ++steps;
            listed.clear();
            for (sa::AnimBlendAssociation& a : clump->associations) {
                listed.push_back(&a);
            }
            keyIndex = 0;
        } else if (tag == "frame") {
            const std::size_t i = std::stoul(w[1]);
            const sa::AnimBlendFrame& f = clump->frames[i];
            const std::string what = scenario + " step " + std::to_string(steps) + " frame " + w[1];
            Rotation(stats, f.rotation.x, w[2], what + " q.x");
            Rotation(stats, f.rotation.y, w[3], what + " q.y");
            Rotation(stats, f.rotation.z, w[4], what + " q.z");
            Rotation(stats, f.rotation.w, w[5], what + " q.w");
            Exact(stats, f.translation.x, w[6], what + " t.x");
            Exact(stats, f.translation.y, w[7], what + " t.y");
            Exact(stats, f.translation.z, w[8], what + " t.z");
        } else if (tag == "move") {
            const std::string what = scenario + " step " + std::to_string(steps) + " movement";
            if (clump->extractMovement) {
                Exact(stats, clump->movement.x, w[1], what + " x");
                Exact(stats, clump->movement.y, w[2], what + " y");
                Exact(stats, clump->movement.z, w[3], what + " z");
            }
        } else if (tag == "rootflags") {
            ++stats.checks;
            if (clump->frames[0].flags != std::stoul(w[1])) {
                Fail(stats, scenario + " root flags");
            }
        } else if (tag == "assoc") {
            const std::string what = scenario + " step " + std::to_string(steps) + " association " + w[1];
            ++stats.checks;
            if (keyIndex >= listed.size() || listed[keyIndex] != ordinals[std::stoul(w[1])]) {
                Fail(stats, what + " is not at the exe's place in the list");
                ++keyIndex;
                continue;
            }
            const sa::AnimBlendAssociation& a = *listed[keyIndex++];
            Exact(stats, a.currentTime, w[2], what + " time");
            Exact(stats, a.blendAmount, w[3], what + " blend");
            Exact(stats, a.blendDelta, w[4], what + " delta");
            ++stats.checks;
            if (a.flags != std::stoul(w[5])) {
                Fail(stats, what + " flags");
            }
            Exact(stats, a.timeStep, w[6], what + " time step");
        } else if (tag == "end") {
            ++stats.checks;
            if (keyIndex != listed.size()) {
                Fail(stats, scenario + " step " + std::to_string(steps) + ": association count");
            }
        }
    }
    std::cout << "anim blend comparison: " << scenarios << " scenarios, " << steps << " updates, " << stats.checks
              << " checks, " << stats.failures << " mismatches; rotation components not bit-exact: "
              << stats.rotationInexact << " (max error " << stats.rotationMaxError << ")\n";
    return stats.failures == 0 && steps > 0 ? 0 : 1;
}

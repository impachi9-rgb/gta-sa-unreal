// Compares the AnimManager port with gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_anim_manager_oracle.py): definitions read from the player's animgrp.dat and the
// stock table, the groups CreateAnimAssocGroups builds, scenarios of AddAnimation /
// BlendAnimation (by group and by hierarchy) / RpAnimBlendClumpGetAssociation / delete / UpdateAnimations on real ped clips,
// and the world shift of CPed::CalculateNewVelocity.
#include "AnimManager.h"

#include <bit>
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
    long checks{}, failures{};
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

void Check(Stats& stats, bool condition, const std::string& what) {
    ++stats.checks;
    if (!condition) {
        Fail(stats, what);
    }
}

void Exact(Stats& stats, float got, const std::string& expected, const std::string& what) {
    ++stats.checks;
    if (B(got) != B(F(expected))) {
        char text[200];
        std::snprintf(text, sizeof text, "%s: %.9g (%08x) vs exe %.9g (%s)", what.c_str(), got, B(got), F(expected),
            expected.c_str());
        Fail(stats, text);
    }
}

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string word; in >> word;) {
        out.push_back(word);
    }
    return out;
}

struct BlockData {
    std::string name;
    std::vector<sa::AnimBlendHierarchy> animations;
};

// The clip data lines of tools/prepare_anim_oracle.py (emit_clip).
bool ReadClipLine(const std::string& tag, const std::vector<std::string>& w, std::vector<sa::AnimClip>& clips) {
    if (tag == "clip") {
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
    } else {
        return false;
    }
    return true;
}

class Comparison {
public:
    int Run(std::istream& in);

private:
    void Finalise();
    void Group(const std::vector<std::string>& w);
    void Operation(const std::vector<std::string>& w);
    void Shift(const std::vector<std::string>& w);
    sa::AnimBlendAssociation* At(std::size_t position);

    Stats stats_;
    sa::AnimManager manager_;
    std::vector<BlockData> blocks_;
    std::vector<sa::AnimClip> clips_;
    std::vector<sa::AnimSkinBone> bones_;
    std::vector<sa::Vector3> positions_;
    bool finalised_{};
    std::int32_t groupIndex_{-1};
    std::unique_ptr<sa::AnimBlendClump> clump_;
    std::map<const sa::AnimBlendAssociation*, int> ordinals_;
    sa::AnimBlendAssociation* returned_{};
    std::size_t listedIndex_{};
    int nextOrdinal_{};
    std::string where_;
    long operations_{}, shifts_{};
};

void Comparison::Finalise() {
    if (finalised_) {
        return;
    }
    finalised_ = true;
    for (BlockData& block : blocks_) {
        Check(stats_, manager_.LoadAnimBlock(block.name, std::move(block.animations)) >= 0, "load block " + block.name);
    }
    std::vector<std::string> problems;
    manager_.CreateAnimAssocGroups(&problems);
    for (const std::string& problem : problems) {
        Fail(stats_, "CreateAnimAssocGroups: " + problem);
    }
}

void Comparison::Group(const std::vector<std::string>& w) {
    const std::string& tag = w[0];
    if (tag == "def") {
        Finalise();
        const std::size_t i = std::stoul(w[1]);
        const auto& definitions = manager_.Definitions();
        Check(stats_, i < definitions.size(), "definition " + w[1] + " exists");
        if (i >= definitions.size()) {
            return;
        }
        const sa::AnimAssocDefinition& d = definitions[i];
        Check(stats_, d.groupName == w[2] && d.blockName == w[3] && d.modelIndex == std::stoi(w[4]),
            "definition " + w[1] + " names");
        Check(stats_, d.animNames.size() == std::stoul(w[5]), "definition " + w[1] + " count");
        for (std::size_t k = 0; k < d.animNames.size() && 6 + k < w.size(); ++k) {
            Check(stats_, d.animNames[k] == (w[6 + k] == "-" ? std::string() : w[6 + k]),
                "definition " + w[1] + " name " + std::to_string(k));
        }
    } else if (tag == "group") {
        groupIndex_ = std::stoi(w[1]);
        const sa::AnimAssocGroup& g = manager_.Group(groupIndex_);
        int blockIndex = -1;
        for (std::size_t b = 0; b < manager_.Blocks().size(); ++b) {
            if (&manager_.Blocks()[b] == g.block) {
                blockIndex = static_cast<int>(b);
            }
        }
        Check(stats_, g.created == (w[2] == "1"), "group " + w[1] + " created");
        Check(stats_, blockIndex == std::stoi(w[3]), "group " + w[1] + " block");
        Check(stats_, g.associations.size() == std::stoul(w[4]), "group " + w[1] + " count");
        if (g.created) {
            Check(stats_, g.idOffset == std::stoi(w[5]) && g.groupId == std::stoi(w[6]), "group " + w[1] + " ids");
        }
    } else if (tag == "sa") {
        const sa::AnimAssocGroup& g = manager_.Group(groupIndex_);
        const std::size_t k = std::stoul(w[1]);
        if (k >= g.associations.size()) {
            Fail(stats_, "group " + std::to_string(groupIndex_) + " association " + w[1]);
            return;
        }
        const sa::AnimStaticAssociation& a = g.associations[k];
        const int clip = a.hierarchy ? static_cast<int>(a.hierarchy - g.block->animations.data()) : -1;
        const std::string what = "group " + std::to_string(groupIndex_) + " association " + w[1];
        Check(stats_, a.animId == std::stoi(w[2]) && a.groupId == std::stoi(w[3]), what + " ids");
        Check(stats_, a.flags == std::stoul(w[4]), what + " flags");
        Check(stats_, clip == std::stoi(w[5]), what + " clip");
    }
}

sa::AnimBlendAssociation* Comparison::At(std::size_t position) {
    auto it = clump_->associations.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(position));
    return &*it;
}

void Comparison::Operation(const std::vector<std::string>& w) {
    ++operations_;
    where_ = "op " + std::to_string(operations_) + " (" + w[1] + ")";
    returned_ = nullptr;
    const std::string& op = w[1];
    if (op == "blend") {
        returned_ = manager_.BlendAnimation(*clump_, std::stoi(w[2]), std::stoi(w[3]), F(w[4]));
    } else if (op == "named") {
        const sa::AnimBlendHierarchy& h = manager_.Blocks()[std::stoul(w[2])].animations[std::stoul(w[3])];
        returned_ = manager_.BlendAnimation(*clump_, h, static_cast<std::uint16_t>(std::stoul(w[4])), F(w[5]));
    } else if (op == "add") {
        returned_ = manager_.AddAnimation(*clump_, std::stoi(w[2]), std::stoi(w[3]));
    } else if (op == "get") {
        returned_ = sa::RpAnimBlendClumpGetAssociation(*clump_, std::stoi(w[2]));
    } else if (op == "delete") {
        sa::DeleteAnimAssociation(*clump_, *At(std::stoul(w[2])));
    } else if (op == "set") {
        sa::AnimBlendAssociation& a = *At(std::stoul(w[2]));
        const std::string& field = w[3];
        if (field == "blend") {
            a.blendAmount = F(w[4]);
        } else if (field == "delta") {
            a.blendDelta = F(w[4]);
        } else if (field == "speed") {
            a.speed = F(w[4]);
        } else if (field == "finish") {
            a.currentTime = a.hierarchy->totalTime;
        } else if (field == "past") {
            a.currentTime = a.hierarchy->totalTime + F(w[4]);
        } else {
            a.flags = static_cast<std::uint16_t>(a.flags ^ (field == "playing" ? sa::kAnimPlaying : sa::kAnimBlendAutoRemove));
        }
    } else if (op == "step") {
        clump_->Update(F(w[2]), w[3] == "1");
    }
    // Ordinals follow the oracle: forget removed associations, number new ones in list order.
    for (auto it = ordinals_.begin(); it != ordinals_.end();) {
        bool live = false;
        for (const sa::AnimBlendAssociation& a : clump_->associations) {
            live = live || &a == it->first;
        }
        it = live ? std::next(it) : ordinals_.erase(it);
    }
    for (const sa::AnimBlendAssociation& a : clump_->associations) {
        if (!ordinals_.contains(&a)) {
            ordinals_[&a] = nextOrdinal_++;
        }
    }
    listedIndex_ = 0;
}

void Comparison::Shift(const std::vector<std::string>& w) {
    ++shifts_;
    const sa::Vector3 right{F(w[3]), F(w[4]), F(w[5])};
    const sa::Vector3 forward{F(w[6]), F(w[7]), F(w[8])};
    const sa::Vector3 normal{F(w[9]), F(w[10]), F(w[11])};
    const sa::PedAnimShift shift = sa::PedAnimShiftToWorld(F(w[1]), F(w[2]), right, forward, normal);
    Exact(stats_, shift.x, w[12], "shift " + std::to_string(shifts_) + " x");
    Exact(stats_, shift.y, w[13], "shift " + std::to_string(shifts_) + " y");
}

int Comparison::Run(std::istream& in) {
    long scenarios = 0;
    for (std::string line; std::getline(in, line);) {
        const auto w = Split(line);
        if (w.empty()) {
            continue;
        }
        const std::string& tag = w[0];
        if (tag == "animgrp") {
            std::string error;
            Check(stats_, manager_.ReadAnimAssociationDefinitions(Unhex(w[1]), &error), "animgrp.dat: " + error);
        } else if (tag == "bone") {
            sa::AnimSkinBone bone;
            bone.boneId = std::stoi(w[1]);
            bone.parent = std::stoi(w[2]);
            bones_.push_back(bone);
        } else if (tag == "bonepos") {
            positions_.push_back({F(w[2]), F(w[3]), F(w[4])});
        } else if (tag == "block") {
            BlockData block;
            block.name = w[2];
            block.animations.resize(std::stoul(w[3]));
            for (std::size_t k = 0; k < block.animations.size(); ++k) {
                block.animations[k].name = w[4 + k];
            }
            blocks_.push_back(std::move(block));
        } else if (ReadClipLine(tag, w, clips_)) {
        } else if (tag == "real") {
            sa::AnimBlendHierarchy& h = blocks_[std::stoul(w[1])].animations[std::stoul(w[2])];
            std::string error;
            Check(stats_, sa::BuildAnimBlendHierarchy(clips_.back(), h, &error), "build " + clips_.back().name + error);
        } else if (tag == "total") {
            Exact(stats_, blocks_[std::stoul(w[1])].animations[std::stoul(w[2])].totalTime, w[3], "total time");
        } else if (tag == "def" || tag == "group" || tag == "sa") {
            Group(w);
        } else if (tag == "scenario") {
            ++scenarios;
            clump_ = std::make_unique<sa::AnimBlendClump>();
            std::vector<sa::AnimBlendFrame> frames(bones_.size());
            for (std::size_t i = 0; i < bones_.size(); ++i) {
                frames[i].boneId = bones_[i].boneId;
                frames[i].bonePosition = positions_[i];
            }
            clump_->InitFrames(std::move(frames));
            ordinals_.clear();
            nextOrdinal_ = 0;
        } else if (tag == "op") {
            Operation(w);
        } else if (tag == "ret") {
            const int got = returned_ && ordinals_.contains(returned_) ? ordinals_[returned_] : -1;
            Check(stats_, got == std::stoi(w[1]), where_ + " returned association");
        } else if (tag == "assoc") {
            if (listedIndex_ >= clump_->associations.size()) {
                Fail(stats_, where_ + ": the exe lists more associations");
                continue;
            }
            const sa::AnimBlendAssociation& a = *At(listedIndex_++);
            const std::string what = where_ + " association " + w[1];
            Check(stats_, ordinals_[&a] == std::stoi(w[1]), what + " order");
            Check(stats_, a.animId == std::stoi(w[2]) && a.groupId == std::stoi(w[3]), what + " ids");
            Check(stats_, a.flags == std::stoul(w[4]), what + " flags " + std::to_string(a.flags) + " vs " + w[4]);
            Exact(stats_, a.blendAmount, w[5], what + " blend");
            Exact(stats_, a.blendDelta, w[6], what + " delta");
            Exact(stats_, a.currentTime, w[7], what + " time");
            Exact(stats_, a.speed, w[8], what + " speed");
            Exact(stats_, a.timeStep, w[9], what + " step");
        } else if (tag == "frame") {
            const sa::AnimBlendFrame& f = clump_->frames[std::stoul(w[1])];
            const std::string what = where_ + " frame " + w[1];
            Exact(stats_, f.rotation.x, w[2], what + " q.x");
            Exact(stats_, f.rotation.y, w[3], what + " q.y");
            Exact(stats_, f.rotation.z, w[4], what + " q.z");
            Exact(stats_, f.rotation.w, w[5], what + " q.w");
            Exact(stats_, f.translation.x, w[6], what + " t.x");
            Exact(stats_, f.translation.y, w[7], what + " t.y");
            Exact(stats_, f.translation.z, w[8], what + " t.z");
        } else if (tag == "move") {
            Exact(stats_, clump_->movement.x, w[1], where_ + " movement x");
            Exact(stats_, clump_->movement.y, w[2], where_ + " movement y");
            Exact(stats_, clump_->movement.z, w[3], where_ + " movement z");
        } else if (tag == "end") {
            Check(stats_, listedIndex_ == clump_->associations.size(), where_ + ": association count");
        } else if (tag == "shift") {
            Shift(w);
        }
    }
    std::cout << "anim manager: " << manager_.Definitions().size() << " definitions, " << scenarios << " scenarios, "
              << operations_ << " operations, " << shifts_ << " shifts, " << stats_.checks << " checks, "
              << stats_.failures << " mismatches\n";
    return stats_.failures == 0 && stats_.checks > 0 ? 0 : 1;
}

}

int RunAnimManagerComparison(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "cannot read " << path << '\n';
        return 1;
    }
    auto comparison = std::make_unique<Comparison>();
    return comparison->Run(in);
}

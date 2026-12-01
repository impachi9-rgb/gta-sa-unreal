// Compares the jump port with gta_sa.exe 1.0 US run in Unicorn (tools/prepare_ped_jump_oracle.py):
// CStats::GetFatAndMuscleModifier(STAT_MOD_2) on stat pairs, then scenes of frames in the
// order of CWorld::Process (animations, CPed::ProcessControl with the task manager running
// CTaskComplexJump, collision and shift passes). After every frame the ped's physics state,
// rotations, IK slope flag and animation shift, the task tree and the clump's associations
// (with their callbacks) must match bit for bit.
#include "PedJump.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

std::string Dword(std::uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", value);
    return text;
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

std::vector<std::string> Split(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> out;
    for (std::string word; in >> word;) {
        out.push_back(word);
    }
    return out;
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The state line of tools/prepare_ped_physics_oracle.py (PedOracle.state).
std::string Serialise(const sa::PedPhysicsState& p) {
    std::ostringstream out;
    const auto& m = p.matrix;
    const float floats[] = {m.position.x, m.position.y, m.position.z, m.right.x, m.right.y, m.right.z,
                            m.forward.x, m.forward.y, m.forward.z, m.up.x, m.up.y, m.up.z,
                            p.moveSpeed.x, p.moveSpeed.y, p.moveSpeed.z, p.turnSpeed.x, p.turnSpeed.y, p.turnSpeed.z,
                            p.frictionMoveSpeed.x, p.frictionMoveSpeed.y, p.frictionMoveSpeed.z,
                            p.frictionTurnSpeed.x, p.frictionTurnSpeed.y, p.frictionTurnSpeed.z, p.elasticity};
    for (const float f : floats) {
        out << Hex(f) << ' ';
    }
    out << Dword(p.entityFlags) << ' ' << Dword(p.physicalFlags);
    for (const auto f : p.pedFlags) {
        out << ' ' << Dword(f);
    }
    for (const float f : {p.animMovingShiftX, p.animMovingShiftY, p.groundNormal.x, p.groundNormal.y,
                          p.groundNormal.z, p.ceilingZ}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << int{p.contactSurface} << ' ' << p.contactEntity << ' ' << p.lastCollisionTime << ' '
        << int{p.numEntitiesCollided};
    for (const auto e : p.collidedEntities) {
        out << ' ' << e;
    }
    out << ' ' << Hex(p.damageIntensity) << ' ' << p.damageEntity << ' ' << p.pieceType;
    for (const float f : {p.lastCollisionImpactVelocity.x, p.lastCollisionImpactVelocity.y,
                          p.lastCollisionImpactVelocity.z, p.lastCollisionPosn.x, p.lastCollisionPosn.y,
                          p.lastCollisionPosn.z, p.movingSpeed}) {
        out << ' ' << Hex(f);
    }
    return out.str();
}

void Parse(std::istringstream& in, sa::PedPhysicsState& p) {
    const auto f = [&] { std::string t; in >> t; return F(t); };
    const auto u = [&] { std::string t; in >> t; return static_cast<std::uint32_t>(std::stoul(t, nullptr, 16)); };
    const auto v = [&] { const float x = f(), y = f(), z = f(); return sa::Vector3{x, y, z}; };
    p.matrix.position = v();
    p.matrix.right = v();
    p.matrix.forward = v();
    p.matrix.up = v();
    p.moveSpeed = v();
    p.turnSpeed = v();
    p.frictionMoveSpeed = v();
    p.frictionTurnSpeed = v();
    p.elasticity = f();
    p.entityFlags = u();
    p.physicalFlags = u();
    for (auto& flags : p.pedFlags) {
        flags = u();
    }
    p.animMovingShiftX = f();
    p.animMovingShiftY = f();
    p.groundNormal = v();
    p.ceilingZ = f();
    int surface = 0, collided = 0;
    in >> surface >> p.contactEntity >> p.lastCollisionTime >> collided;
    p.contactSurface = static_cast<std::uint8_t>(surface);
    p.numEntitiesCollided = static_cast<std::uint8_t>(collided);
    for (auto& e : p.collidedEntities) {
        in >> e;
    }
    p.damageIntensity = f();
    in >> p.damageEntity >> p.pieceType;
    p.lastCollisionImpactVelocity = v();
    p.lastCollisionPosn = v();
    p.movingSpeed = f();
}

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

const char* CallbackName(const sa::AnimBlendAssociation& a) {
    switch (sa::IdentifyJumpCallback(a)) {
    case sa::JumpCallback::None: return "none";
    case sa::JumpCallback::JumpFinish: return "jump";
    case sa::JumpCallback::InAirDelete: return "inair";
    case sa::JumpCallback::LandFinish: return "land";
    case sa::JumpCallback::HitHeadFinish: return "hithead";
    default: return "other";
    }
}

class Comparison {
public:
    explicit Comparison(std::filesystem::path content) : content_(std::move(content)) {}
    int Run(std::istream& in);

private:
    struct Scene {
        std::unique_ptr<sa::CollisionWorld> world;
        std::unique_ptr<sa::PedPhysicsWorld> physics;
        sa::PedPhysicsState ped;
        sa::PlayerPedState player;
        sa::PadInput pad;
        sa::AnimBlendClump clump;
        std::unique_ptr<sa::PedJumpContext> context;
        std::int32_t forceClimb{};
        bool failed{}, started{};
        int number{}, frame{};
        std::string kind;
        std::optional<sa::PedJumpTask> task; // last: destroyed before the clump it points into
    };

    void Fail(const std::string& what);
    void Finalise();
    void StartScene(const std::vector<std::string>& w);
    void Frame(float timeStep, std::uint32_t timeMs);
    std::string PedLine() const;
    std::string TaskLine() const;
    std::string AssocLine(std::size_t index) const;
    int Ordinal(const sa::AnimBlendAssociation* a) const;
    sa::AnimBlendAssociation* At(std::size_t position);
    void Expect(const std::string& got, const std::string& expected, const char* what);

    std::filesystem::path content_;
    sa::SurfaceInfos surfaces_;
    sa::AnimManager manager_;
    std::vector<std::pair<std::string, std::vector<sa::AnimBlendHierarchy>>> blocks_;
    std::vector<sa::AnimClip> clips_;
    std::vector<int> boneIds_;
    std::vector<sa::Vector3> positions_;
    std::map<std::string, std::vector<sa::ColFileEntry>> files_;
    std::optional<sa::ColModel> pending_;
    bool finalised_{};
    std::unique_ptr<Scene> scene_ = std::make_unique<Scene>();
    std::size_t listed_{};
    long checks_{}, failures_{}, frames_{}, scenes_{}, failedScenes_{}, modifiers_{}, falls_{};
    std::map<std::int32_t, long> leaves_;
};

void Comparison::Fail(const std::string& what) {
    ++failures_;
    if (!scene_->failed) {
        scene_->failed = true;
        ++failedScenes_;
    }
    if (failures_ <= 12) {
        std::cerr << "MISMATCH scene " << scene_->number << " (" << scene_->kind << ") frame " << scene_->frame << ": "
                  << what << '\n';
    }
}

void Comparison::Expect(const std::string& got, const std::string& expected, const char* what) {
    ++checks_;
    if (got == expected) {
        return;
    }
    std::istringstream a(got), b(expected);
    std::string ta, tb;
    int field = 0;
    while (a >> ta && b >> tb && ta == tb) {
        ++field;
    }
    Fail(std::string(what) + " field " + std::to_string(field) + ": port " + ta + " exe " + tb +
         (std::getenv("SA_PED_JUMP_VERBOSE") ? "\n  port " + got + "\n  exe  " + expected : std::string()));
}

void Comparison::Finalise() {
    if (finalised_) {
        return;
    }
    finalised_ = true;
    for (auto& [name, animations] : blocks_) {
        if (manager_.LoadAnimBlock(name, std::move(animations)) < 0) {
            Fail("load block " + name);
        }
    }
    std::vector<std::string> problems;
    manager_.CreateAnimAssocGroups(&problems);
    for (const std::string& problem : problems) {
        Fail("CreateAnimAssocGroups: " + problem);
    }
}

void Comparison::StartScene(const std::vector<std::string>& w) {
    scene_->number = std::stoi(w[1]);
    scene_->kind = w[2];
    const int pedType = std::stoi(w[3]);
    scene_->ped.pedType = pedType;
    scene_->ped.status = pedType == 0 || pedType == 1 ? 0 : 4;
    scene_->ped.moveState = std::stoi(w[4]);
    scene_->ped.currentRotation = F(w[5]);
    scene_->player.moveBlendRatio = F(w[6]);
    scene_->player.headingChangeRate = 0.0f;
    scene_->pad.newState.leftStickX = static_cast<std::int16_t>(std::stoi(w[7]));
    scene_->pad.newState.leftStickY = static_cast<std::int16_t>(std::stoi(w[8]));
    scene_->pad.newState.buttonCross = static_cast<std::int16_t>(std::stoi(w[9]));
    scene_->pad.oldState = scene_->pad.newState;
    const float modifier = sa::JumpStatModifier(F(w[10]), F(w[11]));
    Expect(Hex(modifier), w[12], "stat modifier");
    sa::PedJumpInputs in;
    in.hasPlayerData = pedType == 0 || pedType == 1;
    in.statModifier = modifier;
    in.megaJumpCheat = w[13] == "1";
    in.inPlayersGroup = w[14] == "1";
    in.climb.currArea = 1; // the oracle's TestForClimb finds no ledge: as indoors, where it is not called
    scene_->forceClimb = std::stoi(w[15]);
    std::vector<sa::AnimBlendFrame> frames(boneIds_.size());
    for (std::size_t i = 0; i < boneIds_.size(); ++i) {
        frames[i].boneId = boneIds_[i];
        frames[i].bonePosition = positions_[i];
    }
    scene_->clump.InitFrames(std::move(frames));
    const sa::PadInput* pad = in.hasPlayerData ? &scene_->pad : nullptr;
    scene_->context.reset(new sa::PedJumpContext{scene_->ped, scene_->player, pad, scene_->clump, manager_,
                                                *scene_->physics, in});
    ++scenes_;
}

int Comparison::Ordinal(const sa::AnimBlendAssociation* a) const {
    if (!a) {
        return -1;
    }
    int index = 0;
    for (const auto& association : scene_->clump.associations) {
        if (&association == a) {
            return index;
        }
        ++index;
    }
    return -2;
}

sa::AnimBlendAssociation* Comparison::At(std::size_t position) {
    auto it = scene_->clump.associations.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(position));
    return &*it;
}

std::string Comparison::PedLine() const {
    const auto& c = *scene_->context;
    return "ped " + Serialise(scene_->ped) + " | " + Hex(scene_->ped.currentRotation) + ' ' +
           Hex(scene_->player.aimingRotation) + ' ' + (c.slopePitch ? '1' : '0') + ' ' + Hex(scene_->clump.movement.x) +
           ' ' + Hex(scene_->clump.movement.y);
}

std::string Comparison::TaskLine() const {
    if (!scene_->task) {
        return "task none";
    }
    const sa::PedJumpTaskState s = scene_->task->State();
    std::ostringstream out;
    out << "task " << s.subTask << ' ' << s.leaf << ' ' << s.forceClimb << ' ' << int{s.usePlayerLaunchForce} << " | "
        << int{s.jumpFinished} << ' ' << int{s.jumpBlocked} << ' ' << int{s.climbJump} << ' ' << int{s.launchAnimStarted}
        << ' ' << int{s.canClimb} << ' ' << int{s.highJump} << ' ' << Ordinal(s.jumpAnim) << " | "
        << int{s.hitHeadFinished} << ' ' << Ordinal(s.hitHeadAnim) << " | " << int{s.usingJumpGlide} << ' '
        << int{s.usingFallGlide} << ' ' << int{s.invalidClimb} << " | " << int{s.inAirFlags} << ' '
        << Ordinal(s.inAirAnim) << ' ' << Hex(s.minZSpeed) << ' ' << s.processCounter << ' ' << s.timerStart << ' '
        << s.timerInterval << ' ' << int{s.timerStarted} << ' ' << int{s.timerStopped} << " | " << s.landAnimId << ' '
        << int{s.landFinished} << ' ' << int{s.landNoAnimation} << ' ' << int{s.landPedNotUpdated} << ' '
        << Ordinal(s.landAnim);
    return out.str();
}

std::string Comparison::AssocLine(std::size_t index) const {
    auto it = scene_->clump.associations.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(index));
    const sa::AnimBlendAssociation& a = *it;
    std::ostringstream out;
    out << "assoc " << index << ' ' << a.animId << ' ' << a.groupId << ' ' << a.flags << ' ' << Hex(a.blendAmount) << ' '
        << Hex(a.blendDelta) << ' ' << Hex(a.currentTime) << ' ' << Hex(a.speed) << ' ' << Hex(a.timeStep) << ' '
        << static_cast<int>(a.callbackType) << ' ' << CallbackName(a);
    return out.str();
}

void Comparison::Frame(float timeStep, std::uint32_t timeMs) {
    Scene& s = *scene_;
    sa::PedJumpContext& c = *s.context;
    c.in.timeStep = timeStep;
    c.in.timeInMilliseconds = timeMs;
    // CEntity::UpdateAnim, then CPed::ProcessControl with the tasks at CPedIntelligence::Process.
    s.clump.Update(timeStep * 0.02f, true);
    sa::PedPhysicsFrameInput input;
    input.timeStep = timeStep;
    input.timeInMilliseconds = timeMs;
    s.physics->ProcessFrame(s.ped, input, [&](sa::PedPhysicsState& ped, sa::PedPhysicsFrameInput& frame) {
        if (s.task && s.task->Process(c) == sa::PedJumpStatus::Finished) {
            s.task.reset();
        }
        const sa::PedAnimShift shift = sa::PedAnimShiftToWorld(s.clump.movement.x, s.clump.movement.y,
            ped.matrix.right, ped.matrix.forward, ped.groundNormal);
        frame.rootShiftX = shift.x;
        frame.rootShiftY = shift.y;
    });
    ++s.frame;
    ++frames_;
}

int Comparison::Run(std::istream& in) {
    std::string error;
    if (!surfaces_.LoadAdhesiveLimits(Read(content_ / "data" / "surface.dat"), &error) ||
        !surfaces_.LoadSurfaceInfos(Read(content_ / "data" / "surfinfo.dat"), &error)) {
        std::cerr << "surfaces: " << error << '\n';
        return 1;
    }
    const bool trace = std::getenv("SA_PED_JUMP_TRACE") != nullptr;
    long lineNumber = 0;
    for (std::string line; std::getline(in, line);) {
        ++lineNumber;
        const auto w = Split(line);
        if (w.empty()) {
            continue;
        }
        const std::string& tag = w[0];
        if (trace) {
            std::cerr << lineNumber << ' ' << tag << std::endl;
        }
        if (tag == "animgrp") {
            if (!manager_.ReadAnimAssociationDefinitions(Unhex(w[1]), &error)) {
                Fail("animgrp.dat: " + error);
            }
        } else if (tag == "bone") {
            boneIds_.push_back(std::stoi(w[1]));
        } else if (tag == "bonepos") {
            positions_.push_back({F(w[2]), F(w[3]), F(w[4])});
        } else if (tag == "block") {
            std::vector<sa::AnimBlendHierarchy> animations(std::stoul(w[3]));
            for (std::size_t k = 0; k < animations.size(); ++k) {
                animations[k].name = w[4 + k];
            }
            blocks_.emplace_back(w[2], std::move(animations));
        } else if (ReadClipLine(tag, w, clips_)) {
        } else if (tag == "real") {
            sa::AnimBlendHierarchy& h = blocks_[std::stoul(w[1])].second[std::stoul(w[2])];
            if (!sa::BuildAnimBlendHierarchy(clips_.back(), h, &error)) {
                Fail("build " + clips_.back().name + ": " + error);
            }
        } else if (tag == "total") {
            ++checks_;
            if (Hex(blocks_[std::stoul(w[1])].second[std::stoul(w[2])].totalTime) != w[3]) {
                Fail("total time");
            }
        } else if (tag == "modifier") {
            ++modifiers_;
            Expect(Hex(sa::JumpStatModifier(F(w[1]), F(w[2]))), w[3], "JumpStatModifier");
        } else if (tag == "world") {
            // A new scene: its buildings follow, then the scene line.
            Finalise();
            scene_ = std::make_unique<Scene>();
            scene_->world = std::make_unique<sa::CollisionWorld>();
            scene_->physics = std::make_unique<sa::PedPhysicsWorld>(*scene_->world, surfaces_);
        } else if (tag == "scene") {
            StartScene(w);
        } else if (tag == "synth") {
            sa::ColModel m;
            std::size_t i = 1;
            const auto f = [&] { return F(w[i++]); };
            const auto n = [&] { return std::stoi(w[i++]); };
            m.boxMin = {f(), f(), f()};
            m.boxMax = {f(), f(), f()};
            m.sphereCentre = {f(), f(), f()};
            m.sphereRadius = f();
            for (int b = n(); b > 0; --b) {
                sa::ColBox box;
                box.min = {f(), f(), f()};
                box.max = {f(), f(), f()};
                box.surface.material = static_cast<std::uint8_t>(n());
                box.surface.flag = static_cast<std::uint8_t>(n());
                box.surface.brightness = static_cast<std::uint8_t>(n());
                box.surface.light = static_cast<std::uint8_t>(n());
                m.boxes.push_back(box);
            }
            for (int v = n(); v > 0; --v) {
                sa::ColVertex vertex;
                vertex.x = static_cast<std::int16_t>(n());
                vertex.y = static_cast<std::int16_t>(n());
                vertex.z = static_cast<std::int16_t>(n());
                m.vertices.push_back(vertex);
            }
            for (int t = n(); t > 0; --t) {
                sa::ColTriangle tri;
                tri.a = static_cast<std::uint16_t>(n());
                tri.b = static_cast<std::uint16_t>(n());
                tri.c = static_cast<std::uint16_t>(n());
                tri.material = static_cast<std::uint8_t>(n());
                tri.light = static_cast<std::uint8_t>(n());
                m.triangles.push_back(tri);
            }
            pending_ = std::move(m);
        } else if (tag == "place" || tag == "building") {
            std::size_t i = tag == "place" ? 1 : 3;
            const auto v = [&] { const float x = F(w[i]), y = F(w[i + 1]), z = F(w[i + 2]); i += 3; return sa::Vector3{x, y, z}; };
            sa::Matrix matrix;
            matrix.right = v();
            matrix.forward = v();
            matrix.up = v();
            matrix.position = v();
            sa::ColModel model;
            if (tag == "place") {
                model = std::move(*pending_);
                pending_.reset();
            } else {
                auto& entries = files_[w[1]];
                if (entries.empty()) {
                    const std::string bytes = Read(content_ / "collision" / w[1]);
                    if (!sa::LoadCollisionFile(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), entries, &error)) {
                        std::cerr << w[1] << ": " << error << '\n';
                        return 1;
                    }
                }
                bool found = false;
                for (const auto& entry : entries) {
                    if (entry.name == w[2]) {
                        model = entry.model;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    std::cerr << "missing model " << w[1] << ' ' << w[2] << '\n';
                    return 1;
                }
            }
            scene_->world->AddBuilding({scene_->world->AddModel(std::move(model)), matrix, true});
        } else if (tag == "ped") {
            if (!scene_->started) {
                // The ped as the scene starts.
                scene_->started = true;
                std::istringstream fields(line.substr(4, line.find('|') - 4));
                Parse(fields, scene_->ped);
                const auto tail = Split(line.substr(line.find('|') + 1));
                scene_->ped.currentRotation = F(tail[0]);
                scene_->player.aimingRotation = F(tail[1]);
            } else if (!scene_->failed) {
                Expect(PedLine(), line, "ped");
            }
        } else if (tag == "anim") {
            if (w[1] == "add") {
                manager_.AddAnimation(scene_->clump, std::stoi(w[2]), std::stoi(w[3]));
            } else if (w[1] == "blend") {
                manager_.BlendAnimation(scene_->clump, std::stoi(w[2]), std::stoi(w[3]), F(w[4]));
            } else if (w[3] == "blend") {
                At(std::stoul(w[2]))->blendAmount = F(w[4]);
            } else {
                At(std::stoul(w[2]))->currentTime = F(w[4]);
            }
            listed_ = 0;
        } else if (tag == "jump") {
            scene_->task.emplace(*scene_->context, scene_->forceClimb);
        } else if (tag == "step") {
            if (!scene_->failed) {
                Frame(F(w[1]), static_cast<std::uint32_t>(std::stoul(w[2])));
            }
            listed_ = 0;
        } else if (tag == "task") {
            if (!scene_->failed) {
                Expect(TaskLine(), line, "task");
                if (scene_->task) {
                    ++leaves_[scene_->task->State().leaf];
                }
            }
        } else if (tag == "assoc") {
            if (scene_->failed) {
                continue;
            }
            if (listed_ >= scene_->clump.associations.size()) {
                Fail("the exe lists more associations: " + line);
                continue;
            }
            Expect(AssocLine(listed_++), line, "association");
        } else if (tag == "end") {
            if (!scene_->failed && listed_ != scene_->clump.associations.size()) {
                Fail("association count " + std::to_string(scene_->clump.associations.size()) + " vs exe " +
                     std::to_string(listed_));
            }
        } else if (tag == "fall") {
            ++falls_;
            ++checks_;
            if (!scene_->failed && (!scene_->task || scene_->task->State().leaf != sa::task_type::SimpleFall)) {
                Fail("the exe starts CTaskSimpleFall here");
            }
        }
    }
    std::cout << "ped jump: " << modifiers_ << " modifiers, " << scenes_ << " scenes, " << frames_ << " frames ("
              << leaves_[sa::task_type::SimpleJump] << " launching, " << leaves_[sa::task_type::HitHead]
              << " hitting the head, " << leaves_[sa::task_type::SimpleInAir] << " in the air, "
              << leaves_[sa::task_type::SimpleLand] << " landing), " << falls_ << " falls, " << checks_ << " checks, "
              << failures_ << " mismatches in " << failedScenes_ << " scenes\n";
    return failures_ == 0 && frames_ > 0 ? 0 : 1;
}

}

int RunPedJumpComparison(const char* fixture, const char* content) {
    std::ifstream in(fixture);
    if (!in) {
        std::cerr << "cannot read " << fixture << '\n';
        return 1;
    }
    auto comparison = std::make_unique<Comparison>(content);
    return comparison->Run(in);
}

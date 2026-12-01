// Behaviour of the jump port on synthetic clips and geometry, from the gta_sa.exe 1.0 US
// disassembly of CTaskComplexJump and its subtasks. With a fixture from
// tools/prepare_ped_jump_oracle.py and the content folder the test replays the executable.
#include "PedJump.h"
#include "ExeTablesForTests.h"

#include <cctype>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

int RunPedJumpComparison(const char* fixture, const char* content);

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// A still clip: the root keyed at 0 and at the length.
sa::AnimBlendHierarchy Clip(const std::string& name, float length) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.boneId = 0;
    root.hasTranslation = true;
    root.frames.push_back({{0, 0, 0, 1}, 0.0f, {0, 0, 0}});
    root.frames.push_back({{0, 0, 0, 1}, length, {0, 0, 0}});
    h.sequences.push_back(root);
    h.totalTime = length;
    return h;
}

void LoadPed(sa::AnimManager& manager) {
    std::vector<sa::AnimBlendHierarchy> clips;
    std::set<std::string> seen;
    for (const char* name : sa::StockAnimAssocDefinitions()[0].animNames) {
        std::string upper(name);
        for (char& c : upper) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        if (*name && seen.insert(upper).second) {
            clips.push_back(Clip(name, upper.starts_with("JUMP_LAUNCH") ? 0.25f : 0.4f));
        }
    }
    manager.LoadAnimBlock("PED", std::move(clips));
    manager.CreateAnimAssocGroups();
}

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

// A horizontal quad facing up (or down) at height z.
void Quad(sa::ColModel& m, float half, float z, bool down) {
    const auto base = static_cast<std::uint16_t>(m.vertices.size());
    const sa::Vector3 corners[4] = {{-half, -half, z}, {half, -half, z}, {half, half, z}, {-half, half, z}};
    const int up[4] = {0, 3, 2, 1}, under[4] = {0, 1, 2, 3};
    for (int i = 0; i < 4; ++i) {
        const auto& p = corners[down ? under[i] : up[i]];
        m.vertices.push_back(Vertex(p.x, p.y, p.z));
    }
    m.triangles.push_back({base, static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2), 0, 0});
    m.triangles.push_back({base, static_cast<std::uint16_t>(base + 2), static_cast<std::uint16_t>(base + 3), 0, 0});
}

sa::ColModel Room(float ceiling) {
    sa::ColModel m;
    Quad(m, 20.0f, 0.0f, false);
    if (ceiling > 0.0f) {
        Quad(m, 20.0f, ceiling, true);
    }
    m.boxMin = {-20, -20, 0};
    m.boxMax = {20, 20, ceiling > 0.0f ? ceiling : 0.1f};
    m.sphereCentre = {0, 0, 0};
    m.sphereRadius = 30.0f;
    return m;
}

struct World {
    explicit World(float ceiling) {
        world.AddBuilding({world.AddModel(Room(ceiling)), sa::Matrix{}, true});
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        LoadPed(anims);
        std::vector<sa::AnimBlendFrame> frames;
        for (const sa::PedBone& bone : sa::PedBones()) {
            sa::AnimBlendFrame frame;
            frame.boneId = bone.boneId;
            frames.push_back(frame);
        }
        clump.InitFrames(std::move(frames));
        sa::SetRotateZOnly(ped.matrix, heading);
        ped.matrix.position = {0, 0, 1.0f};
        ped.currentRotation = heading;
        player.aimingRotation = 1.0f;
        context = std::make_unique<sa::PedJumpContext>(
            sa::PedJumpContext{ped, player, &pad, clump, anims, *physics, sa::PedJumpInputs{}});
    }

    // One CWorld::Process frame: animations, then the ped with its task.
    void Frame() {
        clump.Update(0.02f, true);
        sa::PedPhysicsFrameInput input;
        ms += 20;
        input.timeInMilliseconds = ms;
        context->in.timeInMilliseconds = ms;
        physics->ProcessFrame(ped, input, [&](sa::PedPhysicsState&, sa::PedPhysicsFrameInput&) {
            if (task) {
                status = task->Process(*context);
                if (status == sa::PedJumpStatus::Finished) {
                    task.reset();
                }
            }
        });
    }

    float heading{0.7f};
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    sa::AnimManager anims;
    sa::AnimBlendClump clump;
    sa::PedPhysicsState ped;
    sa::PlayerPedState player;
    sa::PadInput pad;
    std::unique_ptr<sa::PedJumpContext> context;
    std::uint32_t ms{1000};
    sa::PedJumpStatus status{sa::PedJumpStatus::Running};
    std::optional<sa::PedJumpTask> task;
};

void Modifier() {
    Check(sa::JumpStatModifier(200.0f, 50.0f) == 1.0f, "start stats give 1");
    Check(std::fabs(sa::JumpStatModifier(1000.0f, 50.0f) - 0.8f) < 1e-6f, "full fat gives 0.8");
    Check(std::fabs(sa::JumpStatModifier(200.0f, 1000.0f) - 0.9f) < 1e-6f, "full muscle gives 0.9");
    Check(sa::JumpStatModifier(1000.0f, 1000.0f) == 0.8f, "never below 0.8");
    Check(sa::JumpStatModifier(0.0f, 0.0f) > 1.0f, "thin and weak jump higher");
}

void FlatJump() {
    World w(0.0f);
    for (int i = 0; i < 5; ++i) {
        w.Frame();
    }
    Check(w.ped.IsStanding(), "the ped stands before the jump");
    w.task.emplace(*w.context);
    Check(w.task->State().leaf == sa::task_type::SimpleJump, "the jump starts with CTaskSimpleJump");
    w.Frame();
    const auto launch = w.task->State();
    Check(launch.launchAnimStarted && launch.jumpAnim != nullptr, "the launch animation plays");
    Check(launch.jumpAnim && launch.jumpAnim->animId == sa::jump_anim::JumpLaunch, "JUMP_LAUNCH without a move anim");
    Check(w.player.aimingRotation == w.heading, "the aim is the current heading");
    Check(sa::IdentifyJumpCallback(*launch.jumpAnim) == sa::JumpCallback::JumpFinish, "launch finish callback");
    int frames = 0;
    while (w.task && w.task->State().leaf == sa::task_type::SimpleJump && frames++ < 40) {
        w.Frame();
    }
    Check(w.task && w.task->State().leaf == sa::task_type::SimpleInAir, "in the air after the launch clip");
    Check((w.ped.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0, "bIsInTheAir");
    Check(w.ped.moveSpeed.z > 0.0f, "launched upwards");
    const float horizontal = std::sqrt(w.ped.moveSpeed.x * w.ped.moveSpeed.x + w.ped.moveSpeed.y * w.ped.moveSpeed.y);
    Check(std::fabs(horizontal - 0.1f) < 0.01f, "standing launch speed 0.1 forward");
    Check(w.ped.moveSpeed.y * std::cos(w.heading) - w.ped.moveSpeed.x * std::sin(w.heading) > 0.0f, "along the heading");
    bool sawLand = false, sawLanding = false;
    float top = 0.0f;
    frames = 0;
    while (w.task && frames++ < 200) {
        w.Frame();
        top = std::fmax(top, w.ped.matrix.position.z);
        if (w.task && w.task->State().leaf == sa::task_type::SimpleLand) {
            sawLand = true;
            sawLanding = sawLanding || (w.ped.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;
        }
    }
    Check(sawLand && sawLanding, "CTaskSimpleLand sets bIsLanding");
    Check(!w.task && w.status == sa::PedJumpStatus::Finished, "the task finishes");
    Check((w.ped.pedFlags[0] & (sa::PedFlag::kIsInTheAir | sa::PedFlag::kIsLanding)) == 0, "flags cleared");
    Check(top > 1.5f && top < 2.5f, "the jump rises about a metre: " + std::to_string(top));
    for (int i = 0; i < 5; ++i) {
        w.Frame();
    }
    Check(w.ped.IsStanding(), "standing after the landing");
}

void BlockedJump() {
    World w(2.2f);
    for (int i = 0; i < 5; ++i) {
        w.Frame();
    }
    w.task.emplace(*w.context);
    int frames = 0;
    while (w.task && w.task->State().leaf == sa::task_type::SimpleJump && frames++ < 40) {
        w.Frame();
    }
    Check(w.task && w.task->State().leaf == sa::task_type::HitHead, "a low ceiling blocks the jump");
    Check((w.ped.pedFlags[0] & sa::PedFlag::kIsLanding) != 0, "a blocked jump sets bIsLanding");
    Check(w.ped.moveSpeed.z <= 0.0f, "no launch force");
    frames = 0;
    while (w.task && frames++ < 60) {
        w.Frame();
    }
    Check(!w.task, "CTaskSimpleHitHead ends with its clip");
    Check((w.ped.pedFlags[0] & (sa::PedFlag::kIsInTheAir | sa::PedFlag::kIsLanding)) == 0, "flags cleared");
}

void LaunchAlreadyPlaying() {
    World w(0.0f);
    w.anims.AddAnimation(w.clump, 0, sa::jump_anim::JumpLaunch);
    w.task.emplace(*w.context);
    w.Frame();
    Check(!w.task && w.status == sa::PedJumpStatus::Finished, "an old JUMP_LAUNCH ends the jump at once");
    Check(w.player.aimingRotation == 1.0f, "no aim change");
    Check(sa::IdentifyJumpCallback(w.clump.associations.front()) == sa::JumpCallback::None,
        "the task's destructor resets the old clip's callback");
}

void StuckInAir() {
    World w(0.0f);
    w.context->in.currentEventType = 0x5D;
    w.task.emplace(*w.context);
    int frames = 0;
    while (w.task && w.task->State().leaf == sa::task_type::SimpleJump && frames++ < 40) {
        w.Frame();
    }
    Check(w.task && w.task->State().leaf == sa::task_type::SimpleInAir && !w.task->State().jumpBlocked,
        "EVENT_STUCK_IN_AIR skips the blocked test");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc == 3) {
        return RunPedJumpComparison(argv[1], argv[2]);
    }
    Modifier();
    FlatJump();
    BlockedJump();
    LaunchAlreadyPlaying();
    StuckInAir();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ped jump behaviour ok\n";
    return 0;
}

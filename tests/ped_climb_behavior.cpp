// Behaviour of the climb port on synthetic clips and geometry, from the gta_sa.exe 1.0 US
// disassembly of CTaskSimpleClimb and the climb branches of the jump. With a fixture from
// tools/prepare_ped_climb_oracle.py and the content folder the test replays the executable.
#include "PedClimb.h"
#include "PedJump.h"
#include "ExeTablesForTests.h"

#include <cctype>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

int RunPedClimbComparison(const char* fixture, const char* content);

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

// A surfinfo.dat with one record for surface 0 whose only set column makes it climbable.
bool ClimbableSurfaces(sa::SurfaceInfos& surfaces) {
    for (int column = 0; column < 29; ++column) {
        std::ostringstream line;
        line << "DEFAULT SAND 1.29 -0.29 SANDY SPARKS";
        for (int i = 0; i < 29; ++i) {
            line << ' ' << (i == column ? 1 : 0);
        }
        line << " WOOD";
        sa::SurfaceInfos candidate;
        if (candidate.LoadSurfaceInfos(line.str()) && candidate.CanClimb(0) && !candidate.IsSteepSlope(0)) {
            surfaces = candidate;
            return true;
        }
    }
    return false;
}

// A floor and, from y = near on, a solid block of the given height (boxes, surface 0).
sa::ColModel Ledge(float near, float height) {
    sa::ColModel m;
    sa::ColBox floor;
    floor.min = {-20, -20, -1};
    floor.max = {20, 20, 0};
    sa::ColBox block;
    block.min = {-4, near, -0.5f};
    block.max = {4, near + 4.0f, height};
    m.boxes = {floor, block};
    m.boxMin = {-20, -20, -1};
    m.boxMax = {20, 20, height};
    m.sphereCentre = {0, 0, 0};
    m.sphereRadius = 30.0f;
    return m;
}

struct World {
    World(float near, float height, std::int32_t area) {
        Check(ClimbableSurfaces(surfaces), "a climbable surface record");
        world.AddBuilding({world.AddModel(Ledge(near, height)), sa::Matrix{}, true});
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        LoadPed(anims);
        std::vector<sa::AnimBlendFrame> frames;
        for (const sa::PedBone& bone : sa::PedBones()) {
            sa::AnimBlendFrame frame;
            frame.boneId = bone.boneId;
            frames.push_back(frame);
        }
        clump.InitFrames(std::move(frames));
        sa::SetRotateZOnly(ped.matrix, 0.0f);
        ped.matrix.position = {0, 0, 1.0f};
        sa::PedJumpInputs in;
        in.climb.currArea = area;
        context = std::make_unique<sa::PedJumpContext>(
            sa::PedJumpContext{ped, player, &pad, clump, anims, *physics, in});
    }

    void Frame() {
        clump.Update(0.02f, true);
        sa::PedPhysicsFrameInput input;
        ms += 20;
        input.timeInMilliseconds = ms;
        context->in.timeInMilliseconds = ms;
        physics->ProcessFrame(ped, input, [&](sa::PedPhysicsState&, sa::PedPhysicsFrameInput&) {
            if (task && task->Process(*context) == sa::PedJumpStatus::Finished) {
                task.reset();
            }
        });
    }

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
    std::optional<sa::PedJumpTask> task;
};

void Modifiers() {
    Check(sa::ClimbFatModifier(200.0f) == 0 && sa::ClimbFatModifier(400.0f) == 0 &&
          sa::ClimbFatModifier(401.0f) == 1 && sa::ClimbFatModifier(800.0f) == 1 && sa::ClimbFatModifier(801.0f) == 2,
          "fat modifier steps above 400 and 800");
    Check(sa::ClimbSpeedModifier(200.0f, 50.0f) == 1.0f, "climb speed 1 at the starting stats");
    Check(sa::ClimbSpeedModifier(1000.0f, 0.0f) == 0.7f, "climb speed at least 0.7");
    Check(sa::ClimbSpeedModifier(200.0f, 1000.0f) > 1.19f, "muscle climbs faster");
}

void Models() {
    const sa::ColModel climb = sa::MakeClimbColModel(0);
    Check(climb.spheres.size() == 22 && climb.sphereRadius == 2.02f && climb.spheres[21].surface.flag == 21,
          "the climb model: 22 spheres, piece = index");
    Check(sa::MakeClimbColModel(1).spheres.size() == 7 && sa::MakeClimbColModel(2).spheres.size() == 6 &&
          sa::MakeClimbColModel(3).spheres.size() == 16, "stand-up, vault and edge models");
}

// Runs a player's jump at a ledge and reports the climb heights it reached.
std::set<int> Climb(World& w, int frames) {
    std::set<int> heights;
    w.task.emplace(*w.context);
    w.pad.newState.buttonSquare = 255; // holds jump: pulls up from the hang
    w.pad.oldState.buttonSquare = 255;
    for (int i = 0; i < frames; ++i) {
        w.Frame();
        if (w.task && sa::PedClimbActive(&*w.task)) {
            heights.insert(sa::ClimbTaskState(*w.task).heightForPos);
        }
    }
    return heights;
}

void ClimbsALedge() {
    World w(0.8f, 1.6f, 0);
    const auto heights = Climb(w, 400);
    Check(heights.count(sa::climb_height::StandUp) == 1, "a 1.6 m ledge is climbed to the stand-up pose");
    Check(!w.task, "the climb ends");
    Check(w.ped.matrix.position.z > 2.4f && w.ped.IsStanding(), "the ped stands on the ledge");
    Check(w.ped.climbTaskHeight == -1, "GetTaskClimb is clear after the climb");
}

// Bug 137: the camera's target per step (CCam::Process 0x527332: the ped's position, the climb's
// GetCameraTargetPos while it climbs) moves without a jump through the climb and its end, while
// the ped's own position is far from it while CJ hangs. A drawn frame that mixed the last climb
// target with the interpolated ped position jumped by that distance; the host now interpolates
// the target itself (FPedPose::CameraTarget).
void CameraTargetThroughClimb() {
    World w(0.8f, 1.6f, 0);
    w.task.emplace(*w.context);
    w.pad.newState.buttonSquare = 255;
    w.pad.oldState.buttonSquare = 255;
    auto distance = [](const sa::Vector3& a, const sa::Vector3& b) {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    };
    sa::Vector3 previous = w.ped.matrix.position, lastClimbPosition{};
    float startJump = 0.0f, endJump = -1.0f, oldMix = 0.0f, largestDuring = 0.0f;
    bool wasClimbing = false;
    for (int i = 0; i < 400; ++i) {
        w.Frame();
        const sa::PedJumpTask* tree = w.task ? &*w.task : nullptr;
        const bool climbing = sa::PedClimbActive(tree);
        sa::Vector3 target = w.ped.matrix.position;
        if (climbing) {
            sa::PedClimbCameraHooks(tree, w.ped, *w.physics).ClimbCameraTargetPos(target);
        }
        const float step = distance(previous, target);
        if (climbing && !wasClimbing) {
            startJump = std::max(startJump, step);
        } else if (climbing) {
            largestDuring = std::max(largestDuring, step);
        } else if (wasClimbing) {
            endJump = step;
            // The old drawn frame went from the last climb target towards the hanging ped.
            oldMix = distance(previous, lastClimbPosition);
        }
        if (climbing) {
            lastClimbPosition = w.ped.matrix.position;
        }
        previous = target;
        wasClimbing = climbing;
    }
    std::cout << "camera target: climb start " << startJump << " m, during " << largestDuring << " m, end " << endJump
              << " m; the old drawn frame at the end " << oldMix << " m\n";
    Check(endJump >= 0.0f && endJump < 0.35f, "the camera target goes on from the climb's last target");
    Check(largestDuring < 0.35f, "the camera target moves without a jump during the climb");
    Check(oldMix > 0.5f, "the ped hangs far from the climb's camera target");
}

void IndoorsNoClimb() {
    for (const std::int32_t area : {0, 1}) {
        World w(0.8f, 2.6f, area);
        const auto heights = Climb(w, 400);
        if (area == 0) {
            Check(!heights.empty() && w.ped.matrix.position.z > 3.4f, "outside, a 2.6 m ledge is climbed");
        } else {
            Check(heights.empty(), "no ledge search outside CGame::currArea 0");
            Check(w.ped.matrix.position.z < 3.0f, "indoors the ped stays below a 2.6 m ledge");
        }
    }
}

void TooHigh() {
    World w(0.8f, 6.0f, 0);
    const auto heights = Climb(w, 200);
    Check(heights.empty(), "a 6 m wall is not grabbed");
}

void CameraHooksNeedClimb() {
    World w(0.8f, 1.6f, 0);
    sa::PedClimbCameraHooks hooks(nullptr, w.ped, *w.physics);
    sa::Vector3 target{1, 2, 3};
    hooks.ClimbCameraTargetPos(target);
    float a = 0.1f, b = 0.2f, sa1 = 0.3f, sb = 0.4f;
    hooks.ClimbCameraStickModifier(a, b, sa1, sb);
    Check(target.x == w.ped.matrix.position.x && sa1 == 0.3f && sb == 0.4f, "hooks without a climb task");
    Check(!sa::PedClimbActive(nullptr), "no task, no climb");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc == 3) {
        return RunPedClimbComparison(argv[1], argv[2]);
    }
    Modifiers();
    Models();
    ClimbsALedge();
    IndoorsNoClimb();
    TooHigh();
    CameraHooksNeedClimb();
    CameraTargetThroughClimb();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ped climb behaviour ok\n";
    return 0;
}

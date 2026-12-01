// Behaviour of a player ped in water (CPed::ProcessBuoyancy, CEventInWater, CTaskComplexInWater,
// CTaskSimpleSwim, CPlayerPed::HandlePlayerBreath and drowning) on synthetic water and floors.
#include "PedFall.h"
#include "ExeTablesForTests.h"

#include <cctype>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// A clip whose root moves forward by `forward` metres (the swim strokes carry the ped).
sa::AnimBlendHierarchy Clip(const std::string& name, float length, float forward = 0.0f) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.boneId = 0;
    root.hasTranslation = true;
    root.frames.push_back({{0, 0, 0, 1}, 0.0f, {0, 0, 0}});
    root.frames.push_back({{0, 0, 0, 1}, length, {0, forward, 0}});
    h.sequences.push_back(root);
    h.totalTime = length;
    return h;
}

void LoadBlock(sa::AnimManager& manager, const char* block, std::size_t definition, float forward = 0.0f) {
    std::vector<sa::AnimBlendHierarchy> clips;
    std::set<std::string> seen;
    for (const char* name : sa::StockAnimAssocDefinitions()[definition].animNames) {
        std::string upper(name);
        for (char& c : upper) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        if (*name && seen.insert(upper).second) {
            clips.push_back(Clip(name, 0.6f, forward));
        }
    }
    manager.LoadAnimBlock(block, std::move(clips));
}

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

sa::ColModel Floor(float half, float z) {
    sa::ColModel m;
    const sa::Vector3 corners[4] = {{-half, -half, z}, {-half, half, z}, {half, half, z}, {half, -half, z}};
    for (const auto& p : corners) {
        m.vertices.push_back(Vertex(p.x, p.y, p.z));
    }
    m.triangles.push_back({0, 1, 2, 0, 0});
    m.triangles.push_back({0, 2, 3, 0, 0});
    m.boxMin = {-half, -half, z - 0.1f};
    m.boxMax = {half, half, z + 0.1f};
    m.sphereCentre = {0, 0, z};
    m.sphereRadius = half * 1.5f;
    return m;
}

// Water at z = 10 over a 60 m square; the floor at floorZ.
struct World {
    World(float floorZ, float startZ) {
        world.AddBuilding({world.AddModel(Floor(30.0f, floorZ)), sa::Matrix{}, true});
        const std::string v = " 10 0 0 0 0";
        const std::string quad = "-30 -30" + v + " 30 -30" + v + " -30 30" + v + " 30 30" + v + " 1\n";
        Check(water.ReadWaterLevels("processed\n" + quad), "water.dat");
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        physics->water = &water;
        LoadBlock(anims, "ped", 0);
        std::size_t swim = 0;
        for (std::size_t i = 0; i < sa::StockAnimAssocDefinitions().size(); ++i) {
            if (std::string(sa::StockAnimAssocDefinitions()[i].groupName) == "swim") {
                swim = i;
            }
        }
        Check(swim == static_cast<std::size_t>(sa::swim_anim::Group), "ANIM_GROUP_SWIM is 71");
        LoadBlock(anims, "swim", swim, 1.0f);
        anims.CreateAnimAssocGroups();
        std::vector<sa::AnimBlendFrame> frames;
        for (const sa::PedBone& bone : sa::PedBones()) {
            sa::AnimBlendFrame frame;
            frame.boneId = bone.boneId;
            frames.push_back(frame);
        }
        clump.InitFrames(std::move(frames));
        sa::SetRotateZOnly(ped.matrix, 0.0f);
        ped.matrix.position = {0, 0, startZ};
        ped.pedFlags[1] |= 0x100000; // bDrownsInWater
        ped.breath = sa::AirInLungModifier(0, 0.0f);
        context = std::make_unique<sa::PedJumpContext>(
            sa::PedJumpContext{ped, player.State(), &pad, clump, anims, *physics, sa::PedJumpInputs{}});
        context->in.water = &water;
        context->control = &player;
        context->damage = &damage;
        context->in.airInLung = ped.breath;
    }

    void Frame(bool dive = false, bool sprint = false) {
        sa::ControllerState state;
        state.buttonCircle = dive ? 255 : 0;
        state.buttonCross = sprint ? 255 : 0;
        pad.Update(state);
        clump.Update(0.02f, true);
        // RpAnimBlendClumpUpdateAnimations writes m_vecAnimMovingShiftLocal (the host does this too).
        ped.animMovingShiftLocalX = clump.movement.x;
        ped.animMovingShiftLocalY = clump.movement.y;
        sa::PedPhysicsFrameInput input;
        ms += 20;
        input.timeInMilliseconds = ms;
        input.headZ = ped.matrix.position.z + 0.7f;
        input.airInLung = context->in.airInLung;
        context->in.timeInMilliseconds = ms;
        physics->ProcessFrame(ped, input, [&](sa::PedPhysicsState&, sa::PedPhysicsFrameInput&) {
            intelligence.Process(*context);
        });
        intelligence.ReceiveLandingDamage(*context, damage);
        physics->fallDamage.clear();
    }

    sa::PedJumpTask::SwimState Swim() const {
        sa::PedJumpTask::SwimState s{-1};
        if (intelligence.PersistentTask()) {
            intelligence.PersistentTask()->Swim(s);
        }
        return s;
    }

    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    sa::WaterLevel water;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    sa::AnimManager anims;
    sa::AnimBlendClump clump;
    sa::PedPhysicsState ped;
    sa::PlayerControl player;
    sa::PadInput pad;
    sa::PedDamageWorld damage;
    std::unique_ptr<sa::PedJumpContext> context;
    std::uint32_t ms{1000};
    sa::PedIntelligence intelligence; // last: destroyed before the clump it points into
};

// Dropped into deep water: CEventInWater makes CTaskComplexInWater > CTaskSimpleSwim, the ped
// treads at the surface and keeps its breath.
void DeepWater() {
    World w(0.0f, 14.0f);
    bool swimming = false;
    for (int i = 0; i < 400; ++i) {
        w.Frame();
        swimming = swimming || w.Swim().state >= 0;
    }
    Check(swimming, "the in-water event starts the swim");
    Check(w.intelligence.ActiveTaskType() == sa::task_type::ComplexInWater, "CTaskComplexInWater is active");
    Check(w.ped.swimming, "GetTaskSwim");
    Check((w.ped.physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0, "submerged");
    const float z = w.ped.matrix.position.z;
    Check(z > 8.8f && z < 10.0f, "treading at the surface: " + std::to_string(z));
    Check(w.ped.breath == sa::AirInLungModifier(0, 0.0f), "breath kept at the surface: " + std::to_string(w.ped.breath));
    Check(w.ped.health == 100.0f, "no damage from the water");
}

// Diving (fire) under water and swimming down (the camera looks down, sprint tapped): the breath
// runs out, then drowning damage (a tenth of a third of 3 per frame) until CTaskSimpleDrown.
void Drowning() {
    World w(0.0f, 9.5f);
    for (int i = 0; i < 100; ++i) {
        w.Frame();
    }
    w.Frame(true);
    w.context->in.cameraFront = {0.0f, 0.5f, -0.8660254f};
    bool under = false, drowned = false;
    float lowest = 1e9f;
    for (int i = 0; i < 4000 && !drowned; ++i) {
        w.Frame(false, (i & 1) != 0);
        under = under || w.Swim().state == sa::swim_state::UnderwaterSprinting;
        lowest = std::fmin(lowest, w.ped.breath);
        if (std::getenv("SA_WATER_TRACE") && i % 50 == 0) {
            const auto s = w.Swim();
            std::cerr << i << " state " << s.state << " z " << w.ped.matrix.position.z << " vz " << w.ped.moveSpeed.z
                      << " rx " << s.rotationX << " breath " << w.ped.breath << " health " << w.ped.health
                      << " task " << w.intelligence.ActiveTaskType() << std::endl;
        }
        drowned = w.intelligence.Dying();
    }
    Check(under, "the dive goes under water");
    Check(lowest == 0.0f, "the breath runs out: " + std::to_string(lowest));
    Check(drowned, "drowning kills");
    Check(w.ped.health == 0.0f, "no health left");
    Check(w.ped.lastWeaponDamage == sa::weapon_type::Drowning, "the last damage is drowning");
}

// Shallow water: the ped stands, the swim stops after m_fSwimStopTime passes 15.
void Shallow() {
    World w(9.2f, 11.0f);
    int frames = 0;
    for (; frames < 300; ++frames) {
        w.Frame();
    }
    Check(!w.ped.swimming, "standing in shallow water does not swim");
    Check(w.ped.IsStanding(), "standing");
}

// Above dry ground no buoyancy and no event.
void Dry() {
    World w(12.0f, 13.0f);
    for (int i = 0; i < 50; ++i) {
        w.Frame();
    }
    Check(!w.intelligence.HasActiveTask(), "no task on dry ground");
    Check((w.ped.physicalFlags & sa::PedPhysicalFlag::kTouchingWater) == 0, "not touching water");
}

}

int main() {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    DeepWater();
    Drowning();
    Shallow();
    Dry();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ped water behaviour ok\n";
    return 0;
}

// Behaviour of the fall port on synthetic clips and geometry, from the gta_sa.exe 1.0 US
// disassembly of CTaskSimpleFall, CTaskSimpleGetUp, the in-air event and the landing damage. With a
// fixture from tools/prepare_ped_fall_oracle.py and the content folder the test replays the
// executable.
#include "PedFall.h"
#include "ExeTablesForTests.h"

#include <cctype>
#include <cmath>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <vector>

int RunPedFallComparison(const char* fixture, const char* content);

namespace sa::pedphys {
std::uint8_t GetLocalDirection(float x, float y, float currentRotation);
}

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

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

// A floor facing up at height z.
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

struct World {
    explicit World(float startZ) {
        world.AddBuilding({world.AddModel(Floor(30.0f, 0.0f)), sa::Matrix{}, true});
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
        ped.matrix.position = {0, 0, startZ};
        context = std::make_unique<sa::PedJumpContext>(
            sa::PedJumpContext{ped, player, &pad, clump, anims, *physics, sa::PedJumpInputs{}});
    }

    void Frame() {
        clump.Update(0.02f, true);
        sa::PedPhysicsFrameInput input;
        ms += 20;
        input.timeInMilliseconds = ms;
        context->in.timeInMilliseconds = ms;
        physics->ProcessFrame(ped, input, [&](sa::PedPhysicsState&, sa::PedPhysicsFrameInput&) {
            intelligence.Process(*context);
        });
        if (damage) {
            for (const sa::PedFallDamage& d : physics->fallDamage) {
                maxLanding = std::fmax(maxLanding, d.damage);
            }
            // CPed::ProcessEntityCollision: the landing's CEventDamage, its response and the event group.
            intelligence.ReceiveLandingDamage(*context, damageWorld);
            physics->fallDamage.clear();
        }
    }

    bool damage{};
    float maxLanding{};
    sa::PedDamageWorld damageWorld;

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
    sa::PedIntelligence intelligence; // last: destroyed before the clump it points into
};

bool Has(const sa::PedJumpTask* tree, std::int32_t type) {
    if (!tree) {
        return false;
    }
    for (const std::int32_t t : tree->State().chain) {
        if (t == type) {
            return true;
        }
    }
    return false;
}

// Dropped from 30 m: the in-air event starts CTaskComplexInAirAndLand, FALL_FALL plays, the ped
// falls over (minimum speed below -0.4), lies 700 ms after KO_SKID_BACK and gets up.
void LongDrop() {
    World w(31.0f);
    w.Frame();
    const sa::PedJumpTask* response = w.intelligence.ResponseTask();
    Check(response && response->Type() == sa::task_type::InAirAndLand, "the in-air event starts the response");
    Check(w.intelligence.ActiveTaskType() == sa::task_type::InAirAndLand, "the response is the active task");
    Check(w.intelligence.Events().currentTempEvent, "the in-air event is the current event");
    bool fellOver = false, gotUp = false, fallFall = false, slope = false;
    float damage = 0.0f;
    int frames = 0;
    while (w.intelligence.HasActiveTask() && frames++ < 600) {
        w.Frame();
        fallFall = fallFall || sa::RpAnimBlendClumpGetAssociation(w.clump, sa::jump_anim::FallFall);
        fellOver = fellOver || Has(w.intelligence.ResponseTask(), sa::task_type::SimpleFall);
        gotUp = gotUp || Has(w.intelligence.ResponseTask(), sa::task_type::SimpleGetUp);
        slope = slope || w.context->slopePitch;
        for (const sa::PedFallDamage& d : w.physics->fallDamage) {
            damage = std::fmax(damage, d.damage);
        }
        w.physics->fallDamage.clear();
    }
    Check(fallFall, "FALL_FALL plays on the way down");
    Check(fellOver, "a fast landing ends in CTaskSimpleFall");
    Check(gotUp, "CTaskSimpleGetUp follows the fall");
    Check(slope, "the fall and the get-up set the IK slope flag");
    Check(!w.intelligence.HasActiveTask(), "the response ends with the get-up");
    Check(damage > 50.0f, "the landing raises a damage event: " + std::to_string(damage));
    Check(w.ped.IsStanding(), "standing at the end");
    Check(w.ped.pedState == 1, "CTaskSimpleGetUp sets PEDSTATE_IDLE");
    Check((w.ped.pedFlags[0] & sa::PedFlag::kIsInTheAir) == 0, "bIsInTheAir cleared");
}

// With the damage response: a 15 m drop costs about a third of the player's health and leaves no
// response task; a 30 m drop (landing faster than 0.6 per step: 500, a third of it 165) kills. The
// CEventDamage waits until a task agrees to abort (CTaskSimpleFall once the health is below 1),
// then CTaskComplexDie plays the death animation and CTaskSimpleDie raises CEventDeath.
void Damage() {
    {
        World w(16.0f);
        w.damage = true;
        int frames = 0;
        while ((frames < 2 || w.intelligence.HasActiveTask()) && frames++ < 600) {
            w.Frame();
        }
        Check(w.ped.health < 100.0f && w.ped.health > 50.0f,
              "a 15 m fall hurts: " + std::to_string(w.ped.health) + " from " + std::to_string(w.maxLanding));
        Check(w.ped.lastWeaponDamage == sa::weapon_type::Fall, "the last damage is a fall");
        Check(!w.intelligence.Dying() && w.ped.pedState == 1, "the ped survives and gets up");
        Check(w.damageWorld.said == 0x158 || w.damageWorld.said == 0x159, "a pain sound");
    }
    {
        World w(31.0f);
        w.damage = true;
        bool dying = false, deathEvent = false, fallBeforeDeath = false;
        std::int32_t dieAnim = -1;
        for (int frames = 0; frames < 800 && !deathEvent; ++frames) {
            const bool wasFalling = Has(w.intelligence.ResponseTask(), sa::task_type::SimpleFall);
            w.context->headZ = w.ped.matrix.position.z + 0.6f; // an upright head (no skinned pose here)
            w.context->said = -1;
            w.context->pedAudioEvent = 0;
            w.Frame();
            if (!dying && w.intelligence.Dying()) {
                dying = true;
                // CTaskComplexDie::SayDeathSample (0x630100) for WEAPON_FALL with blood on.
                Check(w.context->said == 0x156, "the death sample: CTX_GLOBAL_PAIN_DEATH_HIGH");
                Check(w.context->pedAudioEvent == 0x77, "the death crunch: AE_PED_CRUNCH");
                fallBeforeDeath = wasFalling;
                const sa::PedJumpTaskState s = w.intelligence.PersistentTask()->State();
                Check(s.root == sa::task_type::ComplexDie && s.leaf == sa::task_type::SimpleDie, "CTaskComplexDie > CTaskSimpleDie");
            }
            if (dying && dieAnim < 0) {
                for (const sa::AnimBlendAssociation& a : w.clump.associations) {
                    if (a.blendDelta > 0.0f) {
                        dieAnim = a.animId;
                        break;
                    }
                }
            }
            deathEvent = deathEvent || w.context->deathEvent;
        }
        Check(dying, "a 30 m fall kills");
        Check(fallBeforeDeath, "the death waits for CTaskSimpleFall to agree");
        Check(w.ped.health == 0.0f && w.ped.pedState == 0x36, "dead: no health, PEDSTATE_DIE");
        Check(w.intelligence.ResponseTask() == nullptr, "the in-air response is gone");
        // CTaskSimpleFall::MakeAbortable has already let go of its animation and finished when
        // ComputeDamageResponse looks (0x4C0938): the floor hit, front or back.
        Check(dieAnim == sa::jump_anim::FloorHitF || dieAnim == sa::jump_anim::FloorHit,
              "the death animation is FLOOR_HIT(_F): " + std::to_string(dieAnim));
        Check(deathEvent, "CTaskSimpleDie raises CEventDeath after its animation");
        Check(w.intelligence.ActiveTaskType() == sa::task_type::ComplexDie, "the die task stays");
    }
}

// A short drop lands on the feet: CTaskSimpleLand, no fall.
void ShortDrop() {
    World w(3.0f);
    w.Frame();
    Check(w.intelligence.ResponseTask() != nullptr, "2 m above the floor is in the air");
    bool landed = false, fellOver = false;
    int frames = 0;
    while (w.intelligence.HasActiveTask() && frames++ < 300) {
        w.Frame();
        landed = landed || Has(w.intelligence.ResponseTask(), sa::task_type::SimpleLand);
        fellOver = fellOver || Has(w.intelligence.ResponseTask(), sa::task_type::SimpleFall);
    }
    Check(landed && !fellOver, "a short drop lands on the feet");
}

// A ped 1 m above the floor stands (the line 1.5 m down hits): no event, no task.
void OnTheGround() {
    World w(1.0f);
    for (int i = 0; i < 10; ++i) {
        w.Frame();
    }
    Check(!w.intelligence.HasActiveTask(), "no task for a standing ped");
    Check(w.intelligence.ActiveTaskType() == sa::task_type::PlayerOnFoot, "the default task is active");
    w.ped.pedFlags[0] |= sa::PedFlag::kIsInTheAir;
    w.Frame();
    Check((w.ped.pedFlags[0] & sa::PedFlag::kIsInTheAir) == 0, "the scan clears bIsInTheAir of a standing ped");
}

// No scans before CEventScanner::m_nNextScanTime.
void ScanTime() {
    World w(20.0f);
    w.intelligence.nextScanTime = w.ms + 200;
    for (int i = 0; i < 9; ++i) {
        w.Frame();
    }
    Check(!w.intelligence.HasActiveTask(), "no in-air event before the scan time");
    w.Frame();
    w.Frame();
    Check(w.intelligence.ResponseTask() != nullptr, "the event once the scan time passed");
}

// A jump on the floor runs as before; the jump's own in-air phase is not interrupted.
void Jump() {
    World w(1.0f);
    for (int i = 0; i < 5; ++i) {
        w.Frame();
    }
    w.intelligence.StartJump(*w.context);
    Check(w.intelligence.ActiveTaskType() == sa::task_type::ComplexJump, "the jump is the active task");
    int frames = 0;
    bool inAir = false;
    while (w.intelligence.HasActiveTask() && frames++ < 200) {
        w.Frame();
        inAir = inAir || Has(w.intelligence.PrimaryTask(), sa::task_type::SimpleInAir);
        Check(w.intelligence.ResponseTask() == nullptr, "no in-air response during a jump");
    }
    Check(inAir && !w.intelligence.HasActiveTask(), "the jump flies and ends");
}

// A precomputed melee knock-down must occupy the existing physical response slot.
void MeleeKnockdown() {
    World w(1.f);
    w.ped.pedType = 4;
    w.context->in.hasPlayerData = false;
    sa::PedDamageEvent event;
    event.sourceType = sa::DamageSource::Ped;
    event.source = -100;
    event.weapon = sa::weapon_type::Unarmed;
    event.animId = 0x18;
    event.fallDown = true;
    event.response.damageCalculated = true;
    w.intelligence.AddDamageEvent(event, w.damageWorld);
    w.intelligence.ProcessEvents(*w.context);
    Check(w.intelligence.PhysicalTask() != nullptr, "melee knock-down uses physical response");
    Check(Has(w.intelligence.PhysicalTask(), sa::task_type::SimpleFall), "melee starts the fall animation");
    Check(w.ped.health == 100.f, "response does not apply calculated melee damage twice");
}

void Direction() {
    // The quadrant of a vector relative to heading 0 (facing +y): front, left, back, right.
    Check(sa::pedphys::GetLocalDirection(0.0f, 1.0f, 0.0f) == 0, "ahead is 0");
    Check(sa::pedphys::GetLocalDirection(-1.0f, 0.0f, 0.0f) == 1, "left is 1");
    Check(sa::pedphys::GetLocalDirection(0.0f, -1.0f, 0.0f) == 2, "behind is 2");
    Check(sa::pedphys::GetLocalDirection(1.0f, 0.0f, 0.0f) == 3, "right is 3");
    Check(sa::pedphys::GetLocalDirection(1.0f, 0.0f, -1.5707964f) == 0, "the heading turns the quadrants");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc == 3) {
        return RunPedFallComparison(argv[1], argv[2]);
    }
    LongDrop();
    ShortDrop();
    Damage();
    OnTheGround();
    ScanTime();
    Jump();
    Direction();
    MeleeKnockdown();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ped fall behaviour ok\n";
    return 0;
}

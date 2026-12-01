// Behaviour of the "vehicle knocks a ped down" port (CarHitsPed.h) on synthetic clips and a flat
// floor, from the gta_sa.exe 1.0 US disassembly of CPed::KillPedWithCar, the vehicle case of
// CCollisionEventScanner::ScanForCollisionEvents and CEventHandler::ComputeDamageResponse. With a
// fixture from tools/prepare_car_hits_ped_oracle.py and the content folder the test replays the
// executable (tests/ped_fall_comparison.cpp).
#include "CarHitsPed.h"
#include "ExeTablesForTests.h"

#include <cctype>
#include <cmath>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <vector>

int RunPedFallComparison(const char* fixture, const char* content);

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

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

sa::ColModel Floor(float half) {
    sa::ColModel m;
    const sa::Vector3 corners[4] = {{-half, -half, 0}, {-half, half, 0}, {half, half, 0}, {half, -half, 0}};
    for (const auto& p : corners) {
        m.vertices.push_back(Vertex(p.x, p.y, p.z));
    }
    m.triangles.push_back({0, 1, 2, 0, 0});
    m.triangles.push_back({0, 2, 3, 0, 0});
    m.boxMin = {-half, -half, -0.1f};
    m.boxMax = {half, half, 0.1f};
    m.sphereRadius = half * 1.5f;
    return m;
}

// A ped standing at the origin of a floor, facing +y, and a vehicle 3 m behind it that drives
// along +y.
struct World {
    explicit World(std::int32_t pedType) {
        world.AddBuilding({world.AddModel(Floor(30.0f)), sa::Matrix{}, true});
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        std::vector<sa::AnimBlendHierarchy> clips;
        std::set<std::string> seen;
        for (const char* name : sa::StockAnimAssocDefinitions()[0].animNames) {
            std::string upper(name);
            for (char& c : upper) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            if (*name && seen.insert(upper).second) {
                clips.push_back(Clip(name, 0.4f));
            }
        }
        anims.LoadAnimBlock("PED", std::move(clips));
        anims.CreateAnimAssocGroups();
        std::vector<sa::AnimBlendFrame> frames;
        for (const sa::PedBone& bone : sa::PedBones()) {
            sa::AnimBlendFrame frame;
            frame.boneId = bone.boneId;
            frames.push_back(frame);
        }
        clump.InitFrames(std::move(frames));
        sa::SetRotateZOnly(ped.matrix, 0.0f);
        ped.matrix.position = {0, 0, 1.0f};
        ped.pedType = pedType;
        ped.status = pedType == 0 ? 0 : 4;
        sa::PedJumpInputs inputs;
        inputs.hasPlayerData = pedType == 0;
        context = std::make_unique<sa::PedJumpContext>(
            sa::PedJumpContext{ped, player, pedType == 0 ? &pad : nullptr, clump, anims, *physics, inputs});
        damage.playerPed = pedType == 0 ? sa::PedDamageWorld::PlayerPed::Self : sa::PedDamageWorld::PlayerPed::None;
        car.entity = 500000;
        car.matrix.position = {0, -3.0f, 1.0f};
        car.moveSpeed = {0, 0.3f, 0};
        car.boxMin = {-1.0f, -2.4f, -0.7f};
        car.boxMax = {1.0f, 2.4f, 0.8f};
        car.hasDriver = true;
        physics->processFirst = [this](sa::PedPhysicsState& p) {
            if (p.damageEntity == car.entity) {
                sa::CarHitPed hit = Hit();
                sa::ScanVehicleCollisionEvent(hit, car, effects);
            } else {
                intelligence.alreadyHitByCar = false;
            }
        };
        for (int i = 0; i < 10; ++i) {
            Frame();
        }
    }

    sa::CarHitPed Hit() {
        sa::CarHitPed hit{ped, intelligence, damage};
        hit.rand = [this] { return rand; };
        hit.timeInMilliseconds = ms;
        return hit;
    }

    // The collision record the vehicle's touch leaves for the next frame's scan.
    void Touch(float intensity) {
        ped.damageIntensity = intensity;
        ped.damageEntity = car.entity;
        ped.lastCollisionImpactVelocity = {0, 1.0f, 0};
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
    sa::PedDamageWorld damage;
    sa::CarHitVehicle car;
    sa::CarHitEffects effects;
    std::int32_t rand{};
    std::uint32_t ms{1000};
    sa::PedIntelligence intelligence; // last: destroyed before the clump its tasks point into
};

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

// The player hit from behind by a vehicle at 0.3 per step: 30 damage scaled by a player's 0.33,
// three quarters of the vehicle's speed, the fall and the get-up.
void PlayerKnockedDown() {
    World w(0);
    w.Touch(15.0f);
    w.Frame();
    Check(w.effects.killCalls == 1 && w.effects.events.size() == 1, "the scan calls KillPedWithCar for the player");
    Check(Near(w.ped.health, 100.0f - 30.0f * 0.33f), "the player loses 30 * 0.33 health");
    const sa::PedDamageEvent& e = w.effects.events.front();
    Check(e.weapon == sa::weapon_type::RammedByCar && e.sourceType == sa::DamageSource::Vehicle, "rammed by a vehicle");
    // The vehicle's speed reversed points behind the ped: direction 2, clip 24 + 2.
    Check(e.direction == 2 && e.animId == 26 && e.animBlend == 8.0f, "knocked forwards with the back clip");
    Check(w.intelligence.PhysicalTask() != nullptr, "CTaskComplexFallAndGetUp is the physical response");
    const sa::PedJumpTaskState s = w.intelligence.PhysicalTask()->State();
    Check(s.root == sa::task_type::FallAndGetUp && s.leaf == sa::task_type::SimpleFall && s.fallAnimId == 26 &&
              s.fallAndGetUpDownTime == 500,
          "the fall plays the clip, half the time on the ground for a player");
    // Half the approach speed, scaled by mass / 1600 for a vehicle lighter than that.
    Check(Near(w.car.moveSpeed.y, 0.3f - 0.15f * (1500.0f / 1600.0f)), "the ped slows the vehicle down");
    Check(w.ped.entityIgnoredCollision < 0, "the player keeps colliding with the vehicle");
    Check(w.effects.said.size() == 2 && w.effects.said.back() == 0x159 && w.effects.vehicleAudio.size() == 1 &&
              w.effects.vehicleAudio.front() == 0x79,
          "pain and the light hit sound");
    Check(!w.intelligence.alreadyHitByCar, "the scan clears the hit flag on its way out");
    bool gotUp = false;
    for (int i = 0; i < 400 && w.intelligence.PhysicalTask(); ++i) {
        w.Frame();
        gotUp = gotUp || w.intelligence.PhysicalTask() == nullptr ||
                w.intelligence.PhysicalTask()->State().leaf == sa::task_type::SimpleGetUp;
    }
    Check(gotUp && !w.intelligence.PhysicalTask() && !w.intelligence.Dying(), "the player gets up again");
}

// What the scan lets through for the player: an intensity above 10, a vehicle faster than 0.05 per
// step that moves towards the ped.
void PlayerThresholds() {
    {
        World w(0);
        w.Touch(9.0f);
        w.Frame();
        Check(w.effects.killCalls == 1 && w.effects.events.empty() && w.ped.health == 100.0f,
              "an intensity of 9 does not knock the player down");
    }
    {
        World w(0);
        w.car.moveSpeed = {0, 0.04f, 0};
        w.Touch(15.0f);
        w.Frame();
        Check(w.effects.killCalls == 0, "a crawling vehicle is no hit");
    }
    {
        World w(0);
        w.car.moveSpeed = {0, -0.3f, 0};
        w.Touch(15.0f);
        w.Frame();
        Check(w.effects.killCalls == 0, "a vehicle driving away is no hit");
    }
    {
        World w(0);
        w.ped.health = 5.0f;
        w.Touch(15.0f);
        w.Frame();
        Check(w.ped.health == 0.0f && w.intelligence.Dying() && !w.intelligence.PhysicalTask(), "a weak player dies");
    }
}

// A ped that is not the player: above an intensity of 12 the hit is fatal (1000 damage), run over
// in front of a vehicle unless it goes over the bonnet; below, 30 damage and a fall.
void OtherPeds() {
    {
        World w(7);
        w.rand = 1; // roll 1: run over
        w.Touch(20.0f);
        w.Frame();
        Check(w.effects.events.size() == 1 && w.effects.events.front().weapon == sa::weapon_type::RunOverByCar,
              "run over");
        Check(w.ped.health == 0.0f && w.intelligence.Dying(), "the ped dies");
        Check(w.ped.entityIgnoredCollision == w.car.entity, "the vehicle drives through the ped");
        Check(w.effects.crime == 10 && w.effects.said.back() == 0x156, "the driver's crime and the scream");
    }
    {
        World w(7);
        w.rand = 0; // roll 0 with the ped above the vehicle's origin: onto the bonnet
        w.car.matrix.position.z = 0.7f;
        w.Touch(20.0f);
        w.Frame();
        Check(!w.effects.events.empty() && w.effects.events.front().weapon == sa::weapon_type::RammedByCar,
              "thrown over the bonnet");
        Check(!w.effects.vehicleAudio.empty() && w.effects.vehicleAudio.front() == 0x7A, "the bonnet sound");
    }
    {
        World w(7);
        w.Touch(8.0f);
        w.Frame();
        Check(Near(w.ped.health, 70.0f) && w.intelligence.PhysicalTask() != nullptr, "a light hit: 30 damage and a fall");
        Check(w.intelligence.knockedOverByCarEvents == 1, "CEventGotKnockedOverByCar would be added");
        Check(w.intelligence.PhysicalTask()->State().fallAndGetUpDownTime == 1000, "a second on the ground");
        // Hit again while lying: the ped only starts to ignore the vehicle.
        const float health = w.ped.health;
        w.Touch(8.0f);
        w.Frame();
        Check(w.ped.health == health && w.ped.entityIgnoredCollision == w.car.entity, "a lying ped is not hit again");
    }
}

// The vehicle's own pass (CPhysical::ProcessCollisionSectorList 0x54C5CC) calls KillPedWithCar for
// a player pressed against a wall; the scan then skips the vehicle once.
void VehiclePass() {
    World w(0);
    sa::CarHitPed hit = w.Hit();
    w.ped.entityFlags |= sa::PedEntityFlag::kHasHitWall;
    sa::KillPedWithCar(hit, w.car, 15.0f, false, w.effects);
    Check(w.effects.killCalls == 1 && w.effects.events.size() == 1 && w.intelligence.alreadyHitByCar,
          "a player against a wall is hit by the pass");
    Check(w.ped.entityIgnoredCollision == w.car.entity && w.ped.moveSpeed.y == 0.0f,
          "against the wall the player ignores the vehicle and takes no speed");
    w.Touch(15.0f);
    w.Frame();
    Check(w.effects.killCalls == 1 && !w.intelligence.alreadyHitByCar, "the scan skips a ped the pass has hit");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc == 3) {
        return RunPedFallComparison(argv[1], argv[2]);
    }
    PlayerKnockedDown();
    PlayerThresholds();
    OtherPeds();
    VehiclePass();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "car hits ped behaviour: ok\n";
    return 0;
}

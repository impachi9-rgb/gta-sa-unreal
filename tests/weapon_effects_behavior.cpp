// Behaviour of the thrown and area-effect weapons on made-up data (no game files): a grenade held
// and released by the player (CTaskSimpleThrowProjectile with ProcessPlayerWeapon's throw part),
// the drop behind the ped when the throw line is blocked, and an extinguisher shot putting out a
// fire through CShotInfo::Update and ExtinguishPointWithWater.
#include "Fire.h"
#include "ShotInfo.h"
#include "ThrowProjectile.h"
#include "ExeTablesForTests.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

sa::AnimBlendHierarchy Clip(const std::string& name, float total) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    h.totalTime = total;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.nameKey = sa::UppercaseKey(root.name);
    root.boneId = 0;
    root.frames.resize(2);
    root.frames[1].deltaTime = total;
    h.sequences.push_back(root);
    return h;
}

class Host final : public sa::ThrowProjectileHost {
public:
    int fired{};
    bool withTarget{};
    sa::Vector3 RightHandPoint(const sa::Vector3& offset) override { return {offset.x + 1.0f, offset.y, offset.z + 1.0f}; }
    void Fire(const sa::Vector3&, const sa::Vector3* target) override {
        ++fired;
        withTarget = target != nullptr;
    }
};

class LineWorld final : public sa::ThrownFireWorld {
public:
    bool clear{true}, pedBehind{};
    bool LineOfSightClear(const sa::Vector3&, const sa::Vector3&) override { return clear; }
    bool SphereHitsPed(const sa::Vector3&, float) override { return pedBehind; }
};

class Fires final : public sa::FireWorld {
public:
    std::int32_t Rand() override { return 0x4000; }
    bool Read(std::int32_t, sa::FireEntity&) override { return false; }
    void SetEntityFire(std::int32_t, std::int32_t) override {}
};

class Shots final : public sa::AreaShotWorld {
public:
    sa::FireManager* fires{};
    Fires* fireWorld{};
    std::int32_t Rand() override { return 0; }
    bool IsPed(std::int32_t) override { return true; }
    bool IsValidPed(std::int32_t) override { return true; }
    std::array<std::int32_t, 16> NearbyPeds(std::int32_t) override {
        std::array<std::int32_t, 16> none{};
        none.fill(-1);
        return none;
    }
    bool ReadPed(std::int32_t, sa::ShotPed&) override { return false; }
    sa::Vector3 Position(std::int32_t) override { return {}; }
    std::int32_t LocalDirection(std::int32_t, float, float) override { return 0; }
    void GenerateDamageEvent(std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t) override {}
    void StartFireOnPed(std::int32_t, std::int32_t) override {}
    bool ExtinguishPointWithWater(const sa::Vector3& p, float r, float s) override {
        return fires->ExtinguishPointWithWater(p, r, s, *fireWorld);
    }
    void SetCarsOnFire(const sa::Vector3&, float, std::int32_t) override {}
    void SetWorldOnFire(const sa::Vector3&, float, std::int32_t) override {}
};

void ThrowGrenade() {
    sa::AnimManager anims;
    std::int32_t group = -1;
    std::vector<sa::AnimBlendHierarchy> clips;
    for (std::size_t i = 0; i < anims.Definitions().size(); ++i) {
        const sa::AnimAssocDefinition& d = anims.Definitions()[i];
        if (sa::UppercaseKey(d.groupName) == sa::UppercaseKey("grenade")) {
            group = static_cast<std::int32_t>(i);
            for (const std::string& name : d.animNames) {
                if (!name.empty()) {
                    clips.push_back(Clip(name, 0.6f));
                }
            }
            anims.LoadAnimBlock(d.blockName, std::move(clips));
            break;
        }
    }
    anims.CreateAnimAssocGroups();
    Check(group >= 0, "the grenade animation group exists");
    sa::WeaponInfoTable table;
    sa::WeaponInfo& grenade = *table.Get(16);
    grenade.fire = sa::WeaponFire::Projectile;
    grenade.flags = sa::kWeaponFlagThrow;
    grenade.animGroup = group;
    grenade.animLoopFire = 0.3f;
    grenade.animLoop2Fire = 0.3f;
    sa::PedWeapons weapons;
    weapons.hasPlayerData = true;
    weapons.slots[8].type = 16;
    weapons.activeSlot = weapons.chosenWeapon = 8;
    sa::AnimBlendClump clump;
    std::vector<sa::AnimBlendFrame> frames(1);
    frames[0].boneId = 0;
    clump.InitFrames(std::move(frames));
    sa::ThrowPed ped{clump, weapons};
    Host host;
    std::unique_ptr<sa::ThrowProjectileTask> task;
    std::uint32_t now = 1000;
    sa::PlayerThrowInputs in;
    in.padWeapon = in.padWeaponJustDown = true;
    in.nowMs = now;
    Check(sa::ProcessPlayerThrow(weapons, false, task, in).created && task, "fire creates the throw task");
    in.padWeaponJustDown = false;
    bool ended = false;
    for (int step = 0; step < 90 && !ended; ++step) {
        now += 33;
        in.nowMs = now;
        in.padWeapon = now < 1300; // held for 300 ms
        if (task) {
            sa::ProcessPlayerThrow(weapons, false, task, in);
            if (task->ProcessPed(ped, anims, table, now, host)) {
                task.reset();
                ended = true;
            }
        }
        clump.Update(1.0f * 0.02f * 1.65f, true);
    }
    Check(host.fired == 1, "the grenade is thrown once");
    Check(!host.withTarget, "without a target the throw has no target position");
    Check(weapons.attackButtonCounter > 14.0f && weapons.attackButtonCounter < 18.0f,
          "the hold time (about 300 ms) becomes the throw strength counter");
    Check(ended, "the task ends after the throw clip");

    LineWorld world;
    sa::Vector3 origin{0.0f, 0.1f, 1.0f};
    sa::ThrownFireResult r = sa::FireThrownProjectile(16, {0, 0, 1}, {0, 1, 0}, origin, 0.6f, world);
    Check(r.kind == sa::ThrownFireResult::Kind::Added && origin.y == 0.3f, "the muzzle moves 0.3 m in front of the ped");
    world.clear = false;
    origin = {0.0f, 0.5f, 1.2f};
    r = sa::FireThrownProjectile(16, {0, 0, 1}, {0, 1, 0}, origin, 0.6f, world);
    Check(r.kind == sa::ThrownFireResult::Kind::Added && r.force == 0.0f && r.position.y == -1.0f,
          "a blocked grenade drops behind the ped");
    world.pedBehind = true;
    r = sa::FireThrownProjectile(16, {0, 0, 1}, {0, 1, 0}, origin, 0.6f, world);
    Check(r.kind == sa::ThrownFireResult::Kind::RemoveNotAdd && sa::RemoveNotAddExplosion(16) == 0,
          "with a ped behind it the grenade explodes in the hand");
    Check(sa::RemoveNotAddExplosion(17) == -1 && sa::RemoveProjectileExplosion(18) == 1,
          "tear gas makes no explosion, a molotov the molotov one");
}

void Extinguish() {
    sa::WeaponInfoTable table;
    sa::WeaponInfo& ex = *table.Get(42);
    ex.speed = 0.3f;
    ex.radius = 1.0f;
    ex.lifespan = 1000.0f;
    sa::FireManager fires;
    fires.Init();
    Fires fireWorld;
    sa::Fire& f = fires.fires[0];
    f.flags = sa::fire_flag::Active;
    f.position = {0.0f, 1.0f, 0.0f};
    f.strength = 0.03f;
    sa::ShotInfos shots;
    Shots world;
    world.fires = &fires;
    world.fireWorld = &fireWorld;
    Check(shots.AddShot(1, 42, ex, {0, 0, 0}, {0, 1, 0}, world), "the extinguisher adds a shot");
    for (int step = 0; step < 10; ++step) {
        shots.Update(table, world);
    }
    Check(!fires.fires[0].Active(), "the shot puts the fire out");
    Check(shots.shots[0].executed, "the shot is spent");
}

}

int main() {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    ThrowGrenade();
    Extinguish();
    std::printf("weapon_effects_behavior: %s\n", failures ? "FAILED" : "pass");
    return failures ? 1 : 0;
}

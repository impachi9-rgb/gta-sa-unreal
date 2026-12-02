// Behaviour of the instant-hit shot (WeaponFire: CWeapon::FireInstantHit with
// Find3rdPersonCamTargetVector and TargetWeaponRangeMultiplier) from the gta_sa.exe 1.0 US
// disassembly. With weapon.dat and a fixture from tools/prepare_weapon_fire_oracle.py every scene
// is replayed and the line test, the events, the DoBulletImpact call, the shotgun spread, the
// recoil and the random numbers used are compared with the executable's.
#include "AnimManager.h"
#include "Weapon.h"
#include "WeaponFire.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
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

std::string ReadFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) { parts.push_back(part); }
    return parts;
}

float Bits(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

std::string Hex(const sa::Vector3& v) { return Hex(v.x) + "," + Hex(v.y) + "," + Hex(v.z); }

sa::Vector3 Vec(const std::string& text, int offset = 0) {
    const auto f = Split(text, ',');
    return {Bits(f[offset]), Bits(f[offset + 1]), Bits(f[offset + 2])};
}

class World : public sa::ShotWorld {
public:
    World(const std::map<std::string, std::string>& s, std::vector<std::string>& calls) : s_(s), calls_(calls) {
        for (const std::string& r : Split(s.at("rand"), ',')) { rand_.push_back(std::stoi(r)); }
    }
    bool ProcessLineOfSight(const sa::Vector3& start, const sa::Vector3& end, sa::ColPoint& point, sa::ShotEntity& entity,
                            std::int32_t ignore, bool bikers, bool tyres) override {
        calls_.push_back("los:" + Hex(start) + ":" + Hex(end) + ":" + std::to_string(ignore == -2 ? 99 : ignore) + ":1" +
                         (tyres ? "1" : "0") + (bikers ? "1" : "0"));
        if (s_.at("hit") != "1") { return false; }
        point.point = Vec(s_.at("cpPoint"));
        point.normal = Vec(s_.at("cpNormal"));
        point.pieceB = static_cast<std::uint8_t>(std::stoi(s_.at("cpPiece")));
        entity.id = 3;
        entity.kind = static_cast<sa::ShotEntityKind>(std::stoi(s_.at("hitKind")));
        entity.isBike = s_.at("hitBike") == "1";
        entity.pedInCarNotBike = entity.kind == sa::ShotEntityKind::Ped && s_.at("hitInCar") == "1";
        return true;
    }
    std::int32_t Rand() override { return rand_[used++ % rand_.size()]; }
    void DoDoomAiming(const sa::Vector3&, sa::Vector3&) override { calls_.push_back("doom"); }
    int used{};

private:
    const std::map<std::string, std::string>& s_;
    std::vector<std::string>& calls_;
    std::vector<int> rand_;
};

bool Scene(const sa::WeaponInfoTable& table, const std::map<std::string, std::string>& s, int line, int& shown) {
    const auto I = [&](const char* key) { return std::stoi(s.at(key)); };
    const std::int32_t weapon = I("weapon");
    const std::string branch = s.at("branch");
    const std::int32_t pedType = I("pedType");
    const float stat = I("skill") == 0 ? 0.0f : I("skill") == 1 ? 40.0f : 1000.0f;
    const std::int32_t skill = sa::PedWeaponSkill(table, weapon, pedType, stat, 0);
    const sa::WeaponInfo& info = *table.Get(weapon, skill);
    sa::ShotShooter shooter;
    shooter.id = 1;
    shooter.forward = Vec(s.at("forward"));
    shooter.weaponAccuracy = static_cast<std::uint8_t>(I("accuracy"));
    shooter.pedType = pedType;
    shooter.hasPlayerData = I("playerData") != 0;
    shooter.ducking = I("ducking") != 0;
    shooter.doomAim = I("doomAim") != 0;
    shooter.inVehicle = I("inVehicle") != 0;
    shooter.vehicle = I("vehicle") ? 4 : -1;
    shooter.vehicleNoIgnore = I("vehBit") != 0;
    shooter.attachedTo = I("attached") ? 5 : -1;
    shooter.attachedIsVehicle = I("attached") == 2;
    shooter.attachedNoIgnore = I("attBit") != 0;
    shooter.gunPointedSuccessfully = I("pointed") != 0;
    shooter.useGunSkipAim = branch == "skip";
    shooter.skipAimBone.right = Vec(s.at("bone"), 0);
    shooter.skipAimBone.forward = Vec(s.at("bone"), 3);
    shooter.skipAimBone.up = Vec(s.at("bone"), 6);
    shooter.skipAimBone.position = Vec(s.at("bone"), 9);
    sa::ShotCamera camera;
    camera.activeMode = static_cast<std::int16_t>(I("camMode"));
    camera.cam0Mode = static_cast<std::int16_t>(I("cam0Mode"));
    camera.activeFront = Vec(s.at("front"));
    camera.activeUp = Vec(s.at("up"));
    camera.activeSource = Vec(s.at("source"));
    camera.activeFov = Bits(s.at("fov"));
    camera.cam0Front = camera.activeMode == camera.cam0Mode ? camera.activeFront : Vec(s.at("front0"));
    camera.cam0Up = camera.activeMode == camera.cam0Mode ? camera.activeUp : Vec(s.at("up0"));
    camera.aspectRatio = Bits(s.at("aspect"));
    camera.crosshairMultX = Bits(s.at("multX"));
    camera.crosshairMultY = Bits(s.at("multY"));
    sa::ShotEntity target;
    target.id = 2;
    target.kind = static_cast<sa::ShotEntityKind>(I("targetKind"));
    target.position = Vec(s.at("targetPos"));
    target.isBike = target.kind == sa::ShotEntityKind::Vehicle && I("targetBike") != 0;
    target.pedInCarNotBike = target.kind == sa::ShotEntityKind::Ped && I("targetInCar") != 0;
    target.isPlayerPed = target.kind == sa::ShotEntityKind::Ped && I("targetPlayer") != 0;
    target.moveSpeed = Vec(s.at("targetSpeed"));
    target.aimPoint = Vec(s.at("aimPoint"));
    const sa::Vector3 point = Vec(s.at("targetPos"));
    std::vector<std::string> calls;
    World world(s, calls);
    const bool pointed = shooter.gunPointedSuccessfully || I("pointedArg") != 0;
    if (branch == "entity" && pointed && target.kind == sa::ShotEntityKind::Ped && !shooter.useGunSkipAim) {
        calls.push_back(shooter.hasPlayerData ? "bone:0" : "bone:3"); // the aim point's bone query
    }
    const sa::InstantHitResult r = sa::FireInstantHit(info, weapon, shooter, Bits(s.at("recoil")), Vec(s.at("origin")),
        Vec(s.at("muzzle")), branch == "entity" ? &target : nullptr, branch == "point" ? &point : nullptr,
        I("pointedArg") != 0, camera, static_cast<std::uint32_t>(std::stoul(s.at("time"))), world);
    if (r.occupantCheck) { calls.push_back("occupant"); }
    calls.push_back("gunshot:1:" + Hex(r.shotStart) + ":" + Hex(r.shotEnd) + ":" + (r.silenced ? "1" : "0"));
    calls.push_back("whizzed:" + Hex(r.shotStart) + ":" + Hex(r.shotEnd) + ":" + (weapon == sa::weapon::PistolSilenced ? "1" : "0"));
    // The exe's colpoint is stack contents without a hit: it is compared only with a hit.
    std::string impact = "impact:1:" + std::to_string(r.hit.id) + ":" + Hex(r.impactStart) + ":" + Hex(r.impactEnd);
    if (r.hit.id >= 0) { impact += ":" + Hex(r.point.point) + ":0"; }
    calls.push_back(impact);
    std::string joined;
    for (std::size_t i = 0; i < calls.size(); ++i) { joined += (i ? "|" : "") + calls[i]; }
    std::string expected = s.at("calls");
    if (const auto pos = expected.rfind("impact:"); pos != std::string::npos && Split(expected.substr(pos), ':')[2] == "-1") {
        expected = expected.substr(0, expected.rfind(':', expected.rfind(':') - 1));
    }
    const std::string spread = r.shotgunSpreadSet ? Hex(r.shotgunSpread) : "bf800000";
    const std::vector<std::pair<std::string, std::string>> got = {
        {"calls", joined}, {"spread", spread}, {"recoilOut", Hex(r.recoil)}, {"rands", std::to_string(world.used)}};
    for (const auto& [key, value] : got) {
        const std::string want = key == "calls" ? expected : s.at(key);
        if (want != value) {
            if (++shown <= 10) {
                std::cerr << "line " << line << " " << branch << " " << key << ":\n  exe  " << want << "\n  port " << value << '\n';
            }
            return false;
        }
    }
    return true;
}

void Behaviour(const sa::WeaponInfoTable& table) {
    // TargetWeaponRangeMultiplier: cars (not bikes) and peds in them triple the range.
    sa::ShotEntity car;
    car.id = 1;
    car.kind = sa::ShotEntityKind::Vehicle;
    Check(sa::TargetWeaponRangeMultiplier(&car, true, false, 0) == 3.0f, "car triples");
    car.isBike = true;
    Check(sa::TargetWeaponRangeMultiplier(&car, true, true, 0x2D) == 3.0f, "helicannon triples for the player");
    Check(sa::TargetWeaponRangeMultiplier(&car, true, false, 0x2D) == 1.0f, "not for others");
    Check(sa::TargetWeaponRangeMultiplier(nullptr, true, true, 0x31) == 1.0f, "no target");
    // The crosshair line goes through the camera's front at the screen centre, range long.
    sa::ShotCamera camera;
    camera.activeFront = {0, 1, 0};
    camera.activeUp = {0, 0, 1};
    camera.activeSource = {0, -5, 1};
    camera.crosshairMultX = 0.5f;
    camera.crosshairMultY = 0.5f;
    sa::Vector3 source, target;
    sa::Find3rdPersonCamTargetVector(camera, 100.0f, {0, 0, 1}, source, target);
    Check(source.x == 0.0f && source.y == 0.0f && source.z == 1.0f, "source moved onto the muzzle's projection");
    Check(target.y == 100.0f && target.z == 1.0f, "target range ahead");
    // A pistol in the free aim camera: a 3× range line from the crosshair source.
    const sa::WeaponInfo& pistol = *table.Get(sa::weapon::Pistol, 1);
    struct None : sa::ShotWorld {
        bool ProcessLineOfSight(const sa::Vector3&, const sa::Vector3&, sa::ColPoint&, sa::ShotEntity&, std::int32_t,
                                bool, bool) override { return false; }
        std::int32_t Rand() override { return 0; }
    } none;
    sa::ShotShooter cj;
    cj.id = 1;
    cj.hasPlayerData = true;
    cj.weaponAccuracy = 100;
    camera.activeMode = camera.cam0Mode = 0x35;
    const auto r = sa::FireInstantHit(pistol, sa::weapon::Pistol, cj, 0.0f, {0, 0, 1}, {0, 0.3f, 1.2f}, nullptr, nullptr,
                                      false, camera, 1000, none);
    Check(r.lineTested && r.lineEnd.y == pistol.weaponRange * 3.0f && r.ignoreEntity == 1 && r.hit.id == -1,
          "free aim line of three ranges, ignoring the shooter");

    // Bug 319: a script ped's drive-by at the player, whose host id is -2 (kPedPhysicsPed). The
    // target pointer is set, so the line goes to the target's spine at the weapon's range, not
    // along the shooter's forward vector.
    sa::ShotShooter ballas;
    ballas.id = -300;
    ballas.forward = {1, 0, 0};
    ballas.weaponAccuracy = 100;
    ballas.inVehicle = true;
    ballas.vehicle = 77;
    ballas.gunPointedSuccessfully = true;
    sa::ShotEntity player;
    player.id = -2;
    player.kind = sa::ShotEntityKind::Ped;
    player.isPlayerPed = true;
    player.position = {0, 10, 0};
    player.aimPoint = {0, 10, 1};
    const auto d = sa::FireInstantHit(pistol, sa::weapon::Pistol, ballas, 0.0f, {0, 0, 1}, {0, 0, 1}, &player, nullptr,
                                      false, camera, 1000, none);
    Check(d.lineTested && d.lineEnd.x == 0.0f && d.lineEnd.y == pistol.weaponRange + 0.0f && d.ignoreEntity == 77,
          "a target with a negative host id is aimed at");
    Check(sa::TargetWeaponRangeMultiplier(&player, true, false, 0) == 1.0f, "a ped target on foot keeps the range");
    sa::ShotEntity targetCar = player;
    targetCar.kind = sa::ShotEntityKind::Vehicle;
    targetCar.isPlayerPed = false;
    targetCar.id = -4;
    Check(sa::TargetWeaponRangeMultiplier(&targetCar, true, false, 0) == 3.0f, "a car target with a negative id triples it");
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cout << "weapon_fire_behavior: needs data/weapon.dat (skipped)\n";
        return 0;
    }
    sa::AnimManager anims;
    sa::WeaponInfoTable table;
    table.LoadWeaponData(ReadFile(argv[1]), anims);
    Behaviour(table);
    if (argc > 2) {
        std::ifstream fixture(argv[2]);
        int count = 0, mismatches = 0, shown = 0;
        for (std::string line; std::getline(fixture, line);) {
            if (!line.empty() && line.back() == '\r') { line.pop_back(); }
            if (line.empty()) { continue; }
            ++count;
            std::map<std::string, std::string> scene;
            for (const std::string& field : Split(line, ' ')) {
                const auto eq = field.find('=');
                if (eq != std::string::npos) { scene[field.substr(0, eq)] = field.substr(eq + 1); }
            }
            if (!Scene(table, scene, count, shown)) { ++mismatches; }
        }
        Check(count > 0, "fixture scenes present");
        Check(mismatches == 0, std::to_string(mismatches) + " of " + std::to_string(count) + " scenes differ");
        std::cout << count << " scenes compared, " << mismatches << " differ\n";
    }
    if (failures) { std::cerr << failures << " failures\n"; return 1; }
    std::cout << "weapon_fire_behavior: ok\n";
    return 0;
}

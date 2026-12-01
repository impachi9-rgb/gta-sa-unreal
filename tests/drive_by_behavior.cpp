// Behaviour of the driver's drive-by (DriveBy: CVehicle::DoDriveByShootings, CWeapon::FireFromCar,
// the shot line of FireInstantHitFromCar and DoDriveByAutoAiming) from the gta_sa.exe 1.0 US
// disassembly. With weapon.dat and a fixture from tools/prepare_drive_by_oracle.py every scene is
// replayed and the calls, the line, the weapon and the anims are compared with the executable's.
#include "AnimManager.h"
#include "DriveBy.h"
#include "ExeTablesForTests.h"

#include <array>
#include <bit>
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

sa::Vector3 Vec(const std::vector<std::string>& f, std::size_t offset = 0) {
    return {Bits(f[offset]), Bits(f[offset + 1]), Bits(f[offset + 2])};
}
sa::Vector3 Vec(const std::string& text) { return Vec(Split(text, ',')); }

std::string Join(const std::vector<std::string>& calls) {
    if (calls.empty()) { return "-"; }
    std::string out;
    for (const std::string& c : calls) { out += (out.empty() ? "" : "|") + c; }
    return out;
}

class RandWorld : public sa::ShotWorld {
public:
    explicit RandWorld(std::vector<std::int32_t> values) : values_(std::move(values)) {}
    bool ProcessLineOfSight(const sa::Vector3&, const sa::Vector3&, sa::ColPoint&, sa::ShotEntity&, std::int32_t, bool,
                            bool) override { return false; }
    std::int32_t Rand() override { return values_[used++ % values_.size()]; }
    std::size_t used{};

private:
    std::vector<std::int32_t> values_;
};

constexpr std::array<std::int32_t, 7> kAnimIds{0x4A, 0x4B, 0x4C, 0x4D, 0xCA, 0xCB, 0xCC};

class Anims : public sa::PlayerMoveAnims {
public:
    explicit Anims(std::vector<std::string>& calls) : calls_(calls) {}
    sa::AnimAssociationState* GetAssociation(std::int32_t id) override {
        char text[16];
        std::snprintf(text, sizeof text, "get:%x", id);
        calls_.push_back(text);
        for (std::size_t i = 0; i < kAnimIds.size(); ++i) {
            if (kAnimIds[i] == id && present[i]) { return &states[i]; }
        }
        return nullptr;
    }
    sa::AnimAssociationState* AddAnimation(std::int32_t, std::int32_t) override { return nullptr; }
    sa::AnimAssociationState* BlendAnimation(std::int32_t group, std::int32_t id, float delta) override {
        char text[48];
        std::snprintf(text, sizeof text, "blend:%d:%x:%s", group, id, Hex(delta).c_str());
        calls_.push_back(text);
        return &blendRet;
    }
    void SetCurrentTime(sa::AnimAssociationState&, float) override {}
    void SetRestoreHeadingRateOnDelete(sa::AnimAssociationState&) override {}
    void DeleteAssociation(sa::AnimAssociationState&) override {}
    std::array<bool, 7> present{};
    std::array<sa::AnimAssociationState, 7> states{};
    sa::AnimAssociationState blendRet{};

private:
    std::vector<std::string>& calls_;
};

class Hooks : public sa::DriveByShootingHooks {
public:
    explicit Hooks(std::vector<std::string>& calls) : calls_(calls) {}
    void UpdateWeapon(sa::Weapon&) override { calls_.push_back("update:0"); }
    void FireFromCar(sa::Weapon&, bool left, bool right) override {
        calls_.push_back(std::string("fire:") + (left ? "1" : "0") + (right ? "1" : "0"));
    }
    void GunFlash(std::int32_t time) override { calls_.push_back("flash:" + std::to_string(time)); }

private:
    std::vector<std::string>& calls_;
};

std::string WeaponOut(const sa::Weapon& w) {
    return std::to_string(w.type) + "," + std::to_string(static_cast<std::uint32_t>(w.state)) + "," +
           std::to_string(w.ammoInClip) + "," + std::to_string(w.totalAmmo) + "," + std::to_string(w.timeForNextShot);
}

int I(const std::map<std::string, std::string>& s, const char* key) { return std::stoi(s.at(key)); }
std::uint32_t U(const std::map<std::string, std::string>& s, const char* key) {
    return static_cast<std::uint32_t>(std::stoul(s.at(key)));
}

// Returns the scene's outputs as the fixture writes them.
std::vector<std::string> RunScene(const sa::WeaponInfoTable& table, const std::map<std::string, std::string>& s) {
    std::vector<std::string> calls;
    const std::string op = s.at("op");
    const std::int32_t type = I(s, "weapon");
    const std::uint32_t now = U(s, "now");
    if (op == "line") {
        const sa::WeaponInfo* info = table.Get(type, 1);
        sa::DriveByLineInputs in;
        in.bike = I(s, "bike") != 0;
        in.vehicle = {Vec(s.at("vright")), Vec(s.at("vforward")), Vec(s.at("vup")), Vec(s.at("vpos"))};
        in.moveSpeed = Vec(s.at("speed"));
        in.timeStep = Bits(s.at("ts"));
        const auto hand = Split(s.at("hand"), ',');
        in.rightHand = {Vec(hand, 0), Vec(hand, 3), Vec(hand, 6), Vec(hand, 9)};
        std::vector<std::int32_t> rands;
        for (const std::string& r : Split(s.at("rand"), ',')) { rands.push_back(std::stoi(r)); }
        RandWorld world(rands);
        calls.push_back("node:6");
        sa::DriveByLine line = sa::DriveByShotLine(*info, in, I(s, "left") != 0, I(s, "right") != 0, world);
        const bool player = I(s, "player") != 0;
        std::vector<sa::DriveByAimCandidate> cands;
        if (s.at("cands") != "-") {
            for (const std::string& c : Split(s.at("cands"), ';')) {
                const auto f = Split(c, ':');
                sa::DriveByAimCandidate a;
                a.position = Vec(f[0]);
                a.player = f[1] == "1";
                a.ped = f[2] == "1";
                a.dyingOrDead = f[3] == "54" || f[3] == "55";
                a.attachedToVehicle = f[4] == "1";
                if (a.player) { a.position = Vec(s.at("playerPos")); }
                cands.push_back(a);
            }
        }
        if (player) {
            calls.push_back("find:" + Hex(sa::DriveByAimRadius(line.start, line.end)) + ":1");
        }
        const int vclass = I(s, "vclass");
        sa::DoDriveByAutoAiming(player, Vec(s.at("playerPos")), I(s, "model"), vclass == 3 || vclass == 4, in.vehicle.position,
                                cands, line.start, line.end);
        calls.push_back("car2:" + Hex(line.start) + ":" + Hex(line.end));
        return {"rands=" + std::to_string(world.used), "calls=" + Join(calls)};
    }
    if (op == "fire") {
        sa::Weapon w;
        w.type = type;
        w.state = static_cast<sa::WeaponState>(U(s, "state"));
        w.ammoInClip = U(s, "clip");
        w.totalAmmo = U(s, "total");
        w.timeForNextShot = U(s, "next");
        sa::FireFromCarInputs in;
        in.driver = I(s, "driver") != 0;
        in.infiniteAmmoCheat = I(s, "cheat") != 0;
        in.vehicleStatusNotPlayer = I(s, "status") != 0;
        in.statsProgress = Bits(s.at("progress"));
        in.timeInMilliseconds = now;
        sa::WeaponEvents events;
        const bool left = I(s, "left") != 0, right = I(s, "right") != 0;
        const bool instant = I(s, "instant") != 0;
        const bool ret = sa::FireFromCar(w, table, in, [&] {
            calls.push_back(std::string("instant:") + (left ? "1" : "0") + (right ? "1" : "0"));
            return instant;
        }, events);
        for (std::int32_t a : events.audio) {
            char text[16];
            std::snprintf(text, sizeof text, "audio:%x", a);
            calls.push_back(text);
        }
        return {"ret=" + std::to_string(ret ? 1 : 0), "out=" + WeaponOut(w), "calls=" + Join(calls)};
    }
    sa::DriveByShootingInputs in;
    in.playerDriver = I(s, "info") != 0;
    in.canDoDriveBy = I(s, "driveBy") != 0;
    in.pad = I(s, "pad") != 0;
    in.carGunFired = static_cast<std::int16_t>(I(s, "gun"));
    in.bmx = I(s, "bmx") != 0;
    in.rideAnimData = I(s, "ride") != 0;
    in.rideAnimGroup = I(s, "rideGroup");
    in.lowVehicle = I(s, "low") != 0;
    in.cameraMode = static_cast<std::int16_t>(I(s, "camMode"));
    in.obbeCinematicCarCam = I(s, "obbe") != 0;
    in.padLookLeft = I(s, "padLeft") != 0;
    in.padLookRight = I(s, "padRight") != 0;
    in.camLookingLeft = I(s, "camLeft") != 0;
    in.camLookingRight = I(s, "camRight") != 0;
    in.timeInMilliseconds = now;
    sa::Weapon w;
    w.type = type;
    w.ammoInClip = U(s, "clip");
    w.totalAmmo = U(s, "total");
    w.timeForNextShot = U(s, "next");
    Anims anims(calls);
    const auto assoc = Split(s.at("assoc"), ';');
    for (std::size_t i = 0; i < kAnimIds.size(); ++i) {
        const auto f = Split(assoc[i], ':');
        anims.present[i] = f[0] == "1";
        anims.states[i].blendAmount = Bits(f[1]);
        anims.states[i].blendDelta = Bits(f[2]);
        anims.states[i].flags = static_cast<std::uint16_t>(std::stoi(f[3]));
    }
    const auto ret = Split(s.at("blendRet"), ':');
    anims.blendRet.blendAmount = Bits(ret[0]);
    anims.blendRet.blendDelta = Bits(ret[1]);
    anims.blendRet.flags = static_cast<std::uint16_t>(std::stoi(ret[2]));
    Hooks hooks(calls);
    sa::DoDriveByShootings(in, w, table, anims, hooks);
    std::string deltas;
    for (std::size_t i = 0; i < kAnimIds.size(); ++i) { deltas += (i ? "," : "") + Hex(anims.states[i].blendDelta); }
    return {"out=" + WeaponOut(w), "deltas=" + deltas, "calls=" + Join(calls)};
}

void Behaviour(const sa::WeaponInfoTable& table) {
    // FireFromCar: a shot takes one round from the clip and the total below 100% progress.
    sa::Weapon w;
    w.type = 28;
    w.ammoInClip = 2;
    w.totalAmmo = 10;
    sa::FireFromCarInputs in;
    in.driver = true;
    in.timeInMilliseconds = 1000;
    sa::WeaponEvents events;
    Check(sa::FireFromCar(w, table, in, [] { return true; }, events), "FireFromCar fires");
    Check(w.ammoInClip == 1 && w.totalAmmo == 9 && w.timeForNextShot == 2000, "FireFromCar takes a round");
    in.statsProgress = 100.0f;
    sa::FireFromCar(w, table, in, [] { return true; }, events);
    Check(w.ammoInClip == 0 && w.totalAmmo == 9 && w.state == sa::WeaponState::Reloading, "100% keeps the total, reloads");

    // The line: looking left fires along -right from the hand.
    if (const sa::WeaponInfo* info = table.Get(28, 1)) {
        sa::DriveByLineInputs line;
        RandWorld world({128, 128, 128});
        const sa::DriveByLine l = sa::DriveByShotLine(*info, line, true, false, world);
        Check(l.end.x < l.start.x - info->weaponRange + 2.0f, "a left shot goes to -x");
        Check(world.used == 3, "three rand calls");
    }

    // Auto-aim: a ped 1 m off the line pulls the end onto it.
    sa::Vector3 end{0.0f, 40.0f, 0.0f};
    const std::vector<sa::DriveByAimCandidate> c{{{1.0f, 10.0f, 0.0f}}};
    sa::DoDriveByAutoAiming(true, {0.0f, 10.0f, 0.0f}, 400, false, {}, c, {}, end);
    Check(end.x > 3.9f && end.x < 4.0f, "auto-aim moves the end onto the ped");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cout << "drive_by_behavior: needs data/weapon.dat (skipped)\n";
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
            bool same = true;
            for (const std::string& out : RunScene(table, scene)) {
                const auto eq = out.find('=');
                const std::string want = scene[out.substr(0, eq)];
                if (out.substr(eq + 1) != want) {
                    same = false;
                    if (shown++ < 8) {
                        std::cerr << "scene " << count << " (" << scene["op"] << ") " << out.substr(0, eq) << ": port "
                                  << out.substr(eq + 1) << "\n    exe  " << want << '\n';
                    }
                }
            }
            if (!same) { ++mismatches; }
        }
        Check(count > 0, "fixture scenes present");
        Check(mismatches == 0, std::to_string(mismatches) + " of " + std::to_string(count) + " scenes differ");
        std::cout << count << " scenes compared, " << mismatches << " differ\n";
    }
    if (failures) { std::cerr << failures << " failures\n"; return 1; }
    std::cout << "drive_by_behavior: ok\n";
    return 0;
}

// Behaviour of the CWeapon and ped weapon slot port (Weapon, PedWeapons) from the gta_sa.exe
// 1.0 US disassembly. With weapon.dat and a fixture from tools/prepare_weapon_oracle.py the test
// replays every scene (CWeapon::Update, Fire, GiveWeapon, SetCurrentWeapon, ClearWeapon(s),
// ProcessWeaponSwitch) and compares the slots, return values and recorded calls with the
// executable's.
#include "AnimManager.h"
#include "PedWeapons.h"
#include "ExeTablesForTests.h"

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

float Bits(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) { parts.push_back(part); }
    return parts;
}

std::string Hex(std::uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof text, "%x", value);
    return text;
}

std::string Hex8(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

sa::Weapon ParseWeapon(const std::string& text) {
    const auto f = Split(text, ',');
    sa::Weapon w;
    w.type = std::stoi(f[0]);
    w.state = static_cast<sa::WeaponState>(std::stoul(f[1]));
    w.ammoInClip = static_cast<std::uint32_t>(std::stoul(f[2]));
    w.totalAmmo = static_cast<std::uint32_t>(std::stoul(f[3]));
    w.timeForNextShot = static_cast<std::uint32_t>(std::stoul(f[4]));
    w.fxActive = f[5] == "1";
    return w;
}

std::string Format(const sa::Weapon& w) {
    return std::to_string(w.type) + "," + std::to_string(static_cast<std::uint32_t>(w.state)) + "," +
           std::to_string(w.ammoInClip) + "," + std::to_string(w.totalAmmo) + "," + std::to_string(w.timeForNextShot) +
           "," + (w.fxActive ? "1" : "0");
}

// CVector::Magnitude of a - b, every step in single precision.
float Distance(const sa::Vector3& a, const sa::Vector3& b) {
    volatile float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    volatile float sum = x * x;
    sum = sum + y * y;
    sum = sum + z * z;
    return std::sqrt(static_cast<float>(sum));
}

sa::Vector3 Vec(const std::string& text) {
    const auto f = Split(text, ',');
    return {Bits(f[0]), Bits(f[1]), Bits(f[2])};
}

class Paths : public sa::WeaponFirePaths {
public:
    Paths(bool result, std::int16_t mode, std::int16_t camMode, std::vector<std::string>& calls)
        : result_(result), mode_(mode), camMode_(camMode), calls_(calls) {}
    bool InstantHit() override { calls_.push_back("instant"); return result_; }
    bool FirstPerson() override { calls_.push_back("m16"); return result_; }
    bool Sniper() override { calls_.push_back("sniper"); return result_; }
    bool Projectile(float force) override { calls_.push_back("projectile:" + Hex8(force)); return result_; }
    bool AreaEffect() override { calls_.push_back("area"); return result_; }
    bool Photograph() override { calls_.push_back("photo"); return result_; }
    void UseDetonator() override { calls_.push_back("detonate"); }
    std::int16_t PlayerWeaponMode() const override { return mode_; }
    std::int16_t ActiveCameraMode() const override { return camMode_; }
private:
    bool result_;
    std::int16_t mode_, camMode_;
    std::vector<std::string>& calls_;
};

void Scene(const sa::WeaponInfoTable& table, const std::map<std::string, std::string>& s, int line, int& mismatches) {
    const auto I = [&](const char* key) { return std::stoi(s.at(key)); };
    const auto F = [&](const char* key) { return Bits(s.at(key)); };
    const std::string op = s.at("op");
    std::vector<sa::Weapon> slots;
    for (const std::string& w : Split(s.at("slots"), ';')) { slots.push_back(ParseWeapon(w)); }
    const std::int32_t pedType = I("pedType");
    const auto skillOf = [&](std::int32_t type) { return sa::PedWeaponSkill(table, type, pedType, F("stat"), I("pedSkill")); };
    sa::WeaponOwner owner;
    owner.present = true;
    owner.pedType = pedType;
    owner.focusPlayer = I("focus") != 0;
    owner.fastReload = I("fastReload") != 0;
    owner.ducking = I("ducking") != 0;
    owner.inVehicle = I("inVehicle") != 0;
    owner.activeTaskType = I("activeTask");
    owner.hasTaskUseGun = I("useGun") != 0;
    owner.reloadAnim = I("anim") != 0;
    owner.reloadAnimTime = F("animTime");
    owner.reloadAnimStep = F("animStep");
    owner.reloadAnimLength = F("animLen");
    owner.statsProgress = F("progress");
    owner.satchelSlotAmmo = slots.size() > 8 ? static_cast<std::int32_t>(slots[8].totalAmmo) : 0;
    sa::WeaponClock clock{static_cast<std::uint32_t>(std::stoul(s.at("now"))), static_cast<std::uint32_t>(std::stoul(s.at("prev")))};
    std::vector<std::string> calls;
    std::vector<std::string> got;
    if (op == "update" || op == "fire") {
        sa::Weapon w = slots[0];
        owner.skill = skillOf(w.type);
        sa::WeaponEvents events;
        if (op == "update") {
            if (I("owner") == 0) { owner = sa::WeaponOwner{}; }
            w.Update(table, owner, clock, events);
            for (std::int32_t audio : events.audio) { calls.push_back("audio:" + Hex(static_cast<std::uint32_t>(audio))); }
            if (events.stopEffect) { calls.push_back("fxkill"); }
        } else {
            Paths paths(I("pathResult") != 0, static_cast<std::int16_t>(I("mode")), static_cast<std::int16_t>(I("camMode")), calls);
            sa::WeaponFireTarget target;
            const sa::Vector3 pos = Vec(s.at("pos")), targetPos = Vec(s.at("targetPos"));
            target.entity = I("targetEnt") != 0;
            target.entityIsPed = I("targetType") == 3;
            target.position = I("targetPosn") != 0;
            target.entityDistance = Distance(targetPos, pos);
            target.positionDistance = Distance(targetPos, pos);
            target.attackButtonCounter = F("counterIn");
            target.infiniteAmmoCheat = I("cheat") != 0;
            target.positionPointerLowByte = 0; // the oracle's target vector is at 0x6008000
            const bool result = w.Fire(table, owner, clock, paths, target, events);
            for (std::int32_t audio : events.audio) { calls.push_back("audio:" + Hex(static_cast<std::uint32_t>(audio))); }
            if (events.said >= 0) { calls.push_back("say:" + Hex(static_cast<std::uint32_t>(events.said))); }
            if (events.giveDetonator) { calls.push_back("give:28"); }
            if (events.switchToDetonator) { calls.push_back("setcurrent:28"); }
            if (events.statIncrement >= 0) { calls.push_back("stat:" + Hex(static_cast<std::uint32_t>(events.statIncrement))); }
            if (events.padCleared) { calls.push_back("padclear"); }
            got.push_back("ret=" + std::to_string(result ? 1 : 0));
        }
        got.push_back("out=" + Format(w));
    } else if (op == "enter" || op == "exit") {
        sa::PedWeapons ped;
        for (std::size_t i = 0; i < slots.size(); ++i) { ped.slots[i] = slots[i]; }
        ped.activeSlot = static_cast<std::int8_t>(I("active"));
        ped.chosenWeapon = static_cast<std::int8_t>(I("chosen"));
        ped.hasPlayerData = I("playerData") != 0;
        ped.playerFlags = static_cast<std::uint32_t>(std::stoul(s.at("pflags")));
        ped.savedWeapon = I("saved");
        ped.trace = &calls;
        const bool player = I("pedType") == 0 || I("pedType") == 1;
        if (op == "enter") {
            ped.RemoveWeaponWhenEnteringVehicle(table, I("opSlot"), player, I("driveBy") != 0);
        } else {
            ped.ReplaceWeaponWhenExitingVehicle(table, player);
        }
        std::string out;
        for (int i = 0; i < sa::PedWeapons::kSlotCount; ++i) { out += (i ? ";" : "") + Format(ped.slots[i]); }
        got.push_back("out=" + out);
        got.push_back("activeOut=" + std::to_string(ped.activeSlot));
        got.push_back("chosenOut=" + std::to_string(ped.chosenWeapon));
        // Without CPlayerPedData neither side touches the flags the scene wrote.
        got.push_back("pflagsOut=" + std::to_string(ped.playerFlags));
        got.push_back("savedOut=" + std::to_string(ped.savedWeapon));
    } else {
        sa::PedWeapons ped;
        for (std::size_t i = 0; i < slots.size(); ++i) { ped.slots[i] = slots[i]; }
        ped.activeSlot = static_cast<std::int8_t>(I("active"));
        ped.chosenWeapon = static_cast<std::int8_t>(I("chosen"));
        ped.hasPlayerData = true;
        ped.attackButtonCounter = F("counterIn");
        ped.playerFlags = static_cast<std::uint32_t>(std::stoul(s.at("pflags")));
        ped.trace = &calls;
        const std::int32_t type = I("opType");
        std::int32_t result = 0;
        if (op == "give") {
            owner.skill = skillOf(type);
            result = ped.GiveWeapon(table, type, static_cast<std::uint32_t>(std::stoul(s.at("opAmmo"))), owner, owner.inVehicle);
        } else if (op == "set") {
            ped.SetCurrentWeaponSlot(table, I("opSlot"));
        } else if (op == "settype") {
            ped.SetCurrentWeapon(table, type);
        } else if (op == "clear") {
            ped.ClearWeapon(table, type);
        } else if (op == "clearall") {
            ped.ClearWeapons(table);
        } else {
            sa::PedWeapons::SwitchInputs in;
            in.blocked = I("blocked") != 0;
            in.attached = I("attached") != 0;
            in.jetPack = I("jetpack") != 0;
            in.targetedObject = I("targetedObject") != 0;
            in.playerData85 = static_cast<std::uint8_t>(I("pd85"));
            in.cycleRight = I("right") != 0;
            in.cycleLeft = I("left") != 0;
            in.firing = I("targeting") != 0; // the fixture key is the stub of 0x540180 (GetWeapon)
            in.playerWeaponMode = static_cast<std::int16_t>(I("mode"));
            in.coopGame = I("coop") != 0;
            in.useGunTask = I("useGun") != 0;
            in.useGunCommand = static_cast<std::uint8_t>(I("useGunCmd"));
            in.useGunTarget = I("useGunTarget") != 0;
            in.pedState = I("pedState");
            ped.ProcessWeaponSwitch(table, in, skillOf);
        }
        std::string out;
        for (int i = 0; i < sa::PedWeapons::kSlotCount; ++i) { out += (i ? ";" : "") + Format(ped.slots[i]); }
        got.push_back("ret=" + std::to_string(result));
        got.push_back("out=" + out);
        got.push_back("activeOut=" + std::to_string(ped.activeSlot));
        got.push_back("chosenOut=" + std::to_string(ped.chosenWeapon));
        got.push_back("counter=" + Hex8(ped.attackButtonCounter));
        got.push_back("pflagsOut=" + std::to_string(ped.playerFlags));
    }
    std::string joined;
    for (std::size_t i = 0; i < calls.size(); ++i) { joined += (i ? "," : "") + calls[i]; }
    got.push_back("calls=" + (calls.empty() ? std::string("-") : joined));
    for (const std::string& item : got) {
        const auto eq = item.find('=');
        const std::string key = item.substr(0, eq), value = item.substr(eq + 1);
        if (s.at(key) != value) {
            if (++mismatches <= 12) {
                std::cerr << "line " << line << " " << op << " " << key << ": exe " << s.at(key) << " port " << value << '\n';
            }
            return;
        }
    }
}

void Behaviour(const sa::WeaponInfoTable& table) {
    // A new game's CJ: pistol skill stat 0 is below the std row's 40, so poor.
    Check(sa::PedWeaponSkill(table, sa::weapon::Pistol, 0, 0.0f, 0) == 0, "new game pistol is poor");
    Check(sa::PedWeaponSkill(table, sa::weapon::Pistol, 0, 40.0f, 0) == 1, "pistol std at 40");
    Check(sa::PedWeaponSkill(table, sa::weapon::Pistol, 6, 0.0f, 0) == 3, "cop pistol");
    Check(sa::PedWeaponSkill(table, sa::weapon::Knife, 0, 0.0f, 2) == 1, "no skills for melee");
    // A pistol clip of 17 from 50 rounds; firing on foot sets no shot delay.
    sa::WeaponOwner cj;
    cj.present = true;
    cj.focusPlayer = true;
    cj.skill = 1;
    sa::Weapon pistol;
    pistol.Initialise(table, sa::weapon::Pistol, 50, cj);
    Check(pistol.ammoInClip == 17 && pistol.totalAmmo == 50, "pistol clip");
    struct Hit : sa::WeaponFirePaths {
        int shots{};
        bool InstantHit() override { ++shots; return true; }
    } paths;
    sa::WeaponClock clock{1000, 984};
    sa::WeaponEvents events;
    sa::WeaponFireTarget target;
    Check(pistol.Fire(table, cj, clock, paths, target, events) && paths.shots == 1, "pistol fires");
    Check(pistol.ammoInClip == 16 && pistol.totalAmmo == 49 && pistol.state == sa::WeaponState::Firing &&
          pistol.timeForNextShot == 1000, "ammo and no delay on foot");
    Check(events.statIncrement == 0x7E && events.audio.size() == 1 && events.audio[0] == sa::weapon_audio::Fire,
          "bullets stat, fire audio");
    for (int i = 0; i < 16; ++i) { sa::WeaponEvents e; pistol.Fire(table, cj, clock, paths, target, e); }
    Check(pistol.ammoInClip == 0 && pistol.state == sa::WeaponState::Reloading && pistol.timeForNextShot == 1000 + 1000,
          "empty clip reloads for GetWeaponReloadTime");
    sa::Weapon copy = pistol;
    sa::WeaponEvents e;
    copy.Update(table, cj, {2001, 1990}, e);
    Check(copy.state == sa::WeaponState::Ready && copy.ammoInClip == 17 && copy.totalAmmo == 33, "reload done");
    // Slots: GiveWeapon puts the pistol in slot 2, switching right finds it.
    sa::PedWeapons ped;
    ped.hasPlayerData = true;
    Check(ped.GiveWeapon(table, sa::weapon::Pistol, 30, cj, false) == 2 && ped.slots[2].totalAmmo == 30, "give pistol");
    sa::PedWeapons::SwitchInputs in;
    in.cycleRight = true;
    Check(ped.ProcessWeaponSwitch(table, in, [](std::int32_t) { return 1; }) && ped.activeSlot == 2 &&
          ped.weaponModel == table.Get(sa::weapon::Pistol)->modelId1, "switch to the pistol, its model in the hand");

    // GIVE_WEAPON_TO_CHAR (0x47D307): a script ped seated in a car gets the Micro SMG as its
    // current weapon without the model in the hand; INTRO1's Ballas passenger (28, 30000).
    sa::WeaponOwner passenger;
    passenger.present = true;
    passenger.pedType = 8;
    passenger.inVehicle = true;
    sa::PedWeapons ballas;
    const std::int32_t smgSlot = ballas.ScriptGiveWeapon(table, sa::weapon::MicroUzi, 30000, passenger, false, true);
    Check(smgSlot == 4 && ballas.activeSlot == 4 && ballas.Active().type == sa::weapon::MicroUzi &&
          ballas.Active().totalAmmo == 30000 && ballas.Active().state == sa::WeaponState::Ready,
          "script weapon in a car: slot 4 current, ammo kept");
    Check(!ballas.weaponObject && ballas.weaponModel == -1, "script weapon in a car: no model in the hand");
    sa::WeaponOwner onFoot = passenger;
    onFoot.inVehicle = false;
    sa::PedWeapons walker;
    walker.ScriptGiveWeapon(table, sa::weapon::Pistol, 10, onFoot, false, false);
    Check(walker.activeSlot == 2 && walker.weaponObject && walker.weaponModel == table.Get(sa::weapon::Pistol)->modelId1,
          "script weapon on foot: current with its model");
    // A player only chooses the slot: the weapon switch makes the change.
    sa::PedWeapons player;
    player.hasPlayerData = true;
    Check(player.ScriptGiveWeapon(table, sa::weapon::Pistol, 10, cj, true, false) == 2 && player.chosenWeapon == 2 &&
          player.activeSlot == 0, "script weapon for the player: chosen, not yet active");
    // SET_CURRENT_CHAR_WEAPON (0x47D4A8): unarmed picks slot 0; a type not held changes nothing.
    walker.ScriptSetCurrentWeapon(table, sa::weapon::MicroUzi, false);
    Check(walker.activeSlot == 2, "set current weapon: a type not held changes nothing");
    walker.ScriptSetCurrentWeapon(table, sa::weapon::Unarmed, false);
    Check(walker.activeSlot == 0 && !walker.weaponObject, "set current weapon: unarmed, model out of the hand");
    walker.ScriptSetCurrentWeapon(table, sa::weapon::Pistol, false);
    Check(walker.activeSlot == 2 && walker.weaponObject, "set current weapon: the pistol back");
    player.ScriptSetCurrentWeapon(table, sa::weapon::Unarmed, true);
    Check(player.chosenWeapon == 0 && player.activeSlot == 0, "set current weapon for the player: chosen slot 0");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    // CPlayerPed::ProcessControl's gate before ProcessWeaponSwitch (0x60F2B0, bug 210): the enter-car
    // stages keep the on-foot state (1); DRIVING (50), PASSENGER (51), ENTER_TRAIN (47), DEAD (55),
    // ANSWER_MOBILE (36) and a remote vehicle stop it. 46 (STATES_CAN_SHOOT) is the last that passes.
    Check(sa::PedWeapons::PlayerMaySwitchWeapon(1, false), "switch on foot and while entering a car");
    Check(sa::PedWeapons::PlayerMaySwitchWeapon(46, false), "switch at state 46");
    Check(!sa::PedWeapons::PlayerMaySwitchWeapon(47, false), "no switch at state 47");
    Check(!sa::PedWeapons::PlayerMaySwitchWeapon(50, false), "no switch once seated as driver");
    Check(!sa::PedWeapons::PlayerMaySwitchWeapon(51, false), "no switch as passenger");
    Check(!sa::PedWeapons::PlayerMaySwitchWeapon(55, false), "no switch when dead");
    Check(!sa::PedWeapons::PlayerMaySwitchWeapon(36, false), "no switch answering the phone");
    Check(!sa::PedWeapons::PlayerMaySwitchWeapon(1, true), "no switch with a remote vehicle");
    if (argc < 2) {
        if (failures) { std::cerr << failures << " failures\n"; return 1; }
        std::cout << "weapon_behavior: needs data/weapon.dat (skipped)\n";
        return 0;
    }
    sa::AnimManager anims;
    sa::WeaponInfoTable table;
    table.LoadWeaponData(ReadFile(argv[1]), anims);
    Behaviour(table);
    if (argc > 2) {
        std::ifstream fixture(argv[2]);
        int lineNumber = 0, mismatches = 0;
        for (std::string line; std::getline(fixture, line);) {
            if (!line.empty() && line.back() == '\r') { line.pop_back(); }
            if (line.empty()) { continue; }
            ++lineNumber;
            std::map<std::string, std::string> scene;
            for (const std::string& field : Split(line, ' ')) {
                const auto eq = field.find('=');
                if (eq != std::string::npos) { scene[field.substr(0, eq)] = field.substr(eq + 1); }
            }
            Scene(table, scene, lineNumber, mismatches);
        }
        Check(lineNumber > 0, "fixture scenes present");
        Check(mismatches == 0, std::to_string(mismatches) + " of " + std::to_string(lineNumber) + " scenes differ");
        std::cout << lineNumber << " scenes compared, " << mismatches << " differ\n";
    }
    if (failures) { std::cerr << failures << " failures\n"; return 1; }
    std::cout << "weapon_behavior: ok\n";
    return 0;
}

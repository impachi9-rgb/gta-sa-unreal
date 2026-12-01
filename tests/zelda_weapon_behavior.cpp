// CTaskSimplePlayerOnFoot::PlayerControlZeldaWeapon (0x687C20, sa::PlayerControlZeldaWeapon) and the
// ped overloads of CPad::GetPedWalkUpDown / LeftRight (0x540E20 / 0x540DC0). Without arguments:
// behaviour cases. With a fixture from tools/prepare_zelda_weapon_oracle.py: every case is run
// through the port and the calls (the ControlGunMove vector bit for bit, CanPedDuck, the duck
// request) are compared with the executable's.
#include "UseGun.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

struct Case {
    bool useGun{true}, attached{}, firstPerson{}, using1st{}, mouse{true}, b73403{}, noDuck{}, canDuck{};
    std::int16_t mode{}, disable{}, lx{}, ly{}, rx{}, ry{}, duckNew{}, duckOld{};
};

// The port's calls in the fixture's notation.
std::string Run(const Case& c) {
    sa::WeaponInfo info;
    info.flags = c.firstPerson ? sa::weapon_flag::FirstPerson : 0u;
    sa::UseGunTask task(nullptr, sa::Vector3{}, sa::gun_command::Aim, 1, false);
    task.weaponInfo = &info;
    sa::PadInput pad;
    pad.mode = c.mode;
    pad.disablePlayerControls = c.disable;
    pad.disablePlayerDuck = c.noDuck;
    pad.newState.leftStickX = c.lx;
    pad.newState.leftStickY = c.ly;
    pad.newState.rightStickX = c.rx;
    pad.newState.rightStickY = c.ry;
    pad.newState.shockButtonL = c.duckNew;
    pad.oldState.shockButtonL = c.duckOld;
    sa::ZeldaWeaponInputs in;
    in.attached = c.attached;
    in.using1stPersonWeaponMode = c.using1st;
    in.mouseOrB73403 = c.mouse || c.b73403;
    in.canDuck = c.canDuck;
    const sa::ZeldaWeaponOutputs out = sa::PlayerControlZeldaWeapon(c.useGun ? &task : nullptr, pad, in);
    std::string calls;
    if (out.ran) {
        calls = "move:" + Hex(out.moveX) + "," + Hex(out.moveY);
        if (pad.DuckJustDown()) {
            calls += ",canduck";
            if (out.duckRequested) {
                calls += ",duck:0";
            }
        }
    }
    return calls.empty() ? "-" : calls;
}

void Behaviour() {
    Case walk;
    walk.lx = 128;
    walk.ly = -128;
    // Diagonal keys: cut to length 1 (0.70710677 each).
    Check(Run(walk) == "move:3f3504f3,bf3504f3", "diagonal is cut to length 1: " + Run(walk));
    walk.lx = 64;
    walk.ly = 0;
    Check(Run(walk) == "move:3f000000,00000000", "half stick stays half: " + Run(walk));
    Case sniper = walk;
    sniper.firstPerson = true;
    Check(Run(sniper) == "move:00000000,00000000", "a first-person weapon out of its camera stands");
    sniper.using1st = true;
    Check(Run(sniper) == "move:3f000000,00000000", "in its camera it walks with the left stick");
    sniper.mouse = false;
    Check(Run(sniper) == "move:00000000,00000000", "without mouse aiming the ped overloads read nothing");
    sniper.mode = 4; // the ped overloads ignore Mode, the plain ones do not
    sniper.mouse = true;
    Check(Run(sniper) == "move:3f000000,00000000", "ped overload ignores Mode");
    Case attached = walk;
    attached.attached = true;
    Check(Run(attached) == "-", "attached: nothing");
    Case duck = walk;
    duck.duckNew = 255;
    duck.canDuck = true;
    Check(Run(duck) == "move:3f000000,00000000,canduck,duck:0", "C ducks: " + Run(duck));
    duck.noDuck = true;
    Check(Run(duck) == "move:3f000000,00000000", "duck disabled");
    Case twoPlayers = walk;
    sa::UseGunTask task(nullptr, sa::Vector3{}, sa::gun_command::Aim, 1, false);
    sa::ZeldaWeaponInputs in;
    in.use2PlayerControls = true;
    const sa::ZeldaWeaponOutputs out = sa::PlayerControlZeldaWeapon(&task, sa::PadInput{}, in);
    Check(!out.ran && out.twoPlayerNotPorted, "two-player branch is reported, not run");
}

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot read " << path << '\n';
        return 1;
    }
    std::string line;
    int cases = 0;
    while (std::getline(file, line)) {
        if (line.empty()) {
            continue;
        }
        std::map<std::string, std::string> f;
        std::istringstream words(line);
        std::string word;
        while (words >> word) {
            const auto eq = word.find('=');
            f[word.substr(0, eq)] = word.substr(eq + 1);
        }
        const auto I = [&](const char* key) { return static_cast<std::int16_t>(std::stoi(f.at(key))); };
        Case c;
        c.useGun = I("useGun") != 0;
        c.attached = I("attached") != 0;
        c.firstPerson = I("firstPerson") != 0;
        c.using1st = I("using1st") != 0;
        c.mouse = I("mouse") != 0;
        c.b73403 = I("b73403") != 0;
        c.mode = I("mode");
        c.disable = I("disable");
        c.noDuck = I("noDuck") != 0;
        c.canDuck = I("canDuck") != 0;
        c.lx = I("lx");
        c.ly = I("ly");
        c.rx = I("rx");
        c.ry = I("ry");
        c.duckNew = I("duckNew");
        c.duckOld = I("duckOld");
        const std::string port = Run(c);
        Check(port == f.at("calls"), "case " + std::to_string(cases) + ": exe " + f.at("calls") + ", port " + port +
                                         " (" + line + ")");
        ++cases;
    }
    std::cout << cases << " cases compared\n";
    Check(cases > 0, "fixture has cases");
    return 0;
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1 && Compare(argv[1]) != 0) {
        return 1;
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "zelda weapon: ok\n";
    return 0;
}

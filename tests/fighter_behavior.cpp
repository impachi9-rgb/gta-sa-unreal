// CTaskSimplePlayerOnFoot::PlayerControlFighter (0x687530, sa::PlayerControl::PlayerControlFighter).
// Without arguments: behaviour cases. With a fixture from tools/prepare_fighter_oracle.py: every
// frame is run through the port on the same ped state, and the ControlFight command, the duck
// calls, the stance's step, the aiming rotation and the timer are compared bit for bit.
#include "PlayerControl.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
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

float Float(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

std::vector<std::string> Split(const std::string& text) {
    std::vector<std::string> parts;
    std::istringstream in(text);
    for (std::string part; std::getline(in, part, ',');) {
        parts.push_back(part);
    }
    return parts;
}

void SetState(sa::ControllerState& state, const std::string& text) {
    const auto parts = Split(text);
    std::int16_t words[24]{};
    for (std::size_t i = 0; i < 24 && i < parts.size(); ++i) {
        words[i] = static_cast<std::int16_t>(std::stoi(parts[i]));
    }
    static_assert(sizeof(sa::ControllerState) == sizeof words);
    std::memcpy(&state, words, sizeof words);
}

std::string Calls(const sa::FighterOutputs& out) {
    std::string calls;
    const auto add = [&](const std::string& call) { calls += (calls.empty() ? "" : ",") + call; };
    if (out.canDuckAsked) {
        add("canduck");
    }
    if (out.duckRequested) {
        add("duck:0");
    }
    if (out.command >= 0) {
        add("control:" + std::to_string(out.command));
    }
    return calls.empty() ? "-" : calls;
}

void Behaviour() {
    sa::FighterInputs in;
    // Target button held, no lock-on target, stick still: the stance stays, no command (bug 256:
    // the enter button's kick is ProcessPlayerWeapon's, not this one's).
    {
        sa::PlayerControl control;
        sa::PadInput pad;
        pad.newState.rightShoulder1 = 255;
        const auto out = control.PlayerControlFighter(pad, in);
        Check(out.command == -1, "targeting, still: no command, got " + Calls(out));
    }
    // Target button held, stick forward: the step builds up 0.07 a time step and steps forward.
    {
        sa::PlayerControl control;
        sa::PadInput pad;
        pad.newState.rightShoulder1 = 255;
        pad.newState.leftStickY = -128;
        const auto out = control.PlayerControlFighter(pad, in);
        Check(out.command == 3, "targeting, forward: command 3, got " + Calls(out));
        Check(Hex(control.State().fightMoveY) == Hex(-0.07f), "step -0.07: " + Hex(control.State().fightMoveY));
    }
    // Targeting and sprint: run away.
    {
        sa::PlayerControl control;
        sa::PadInput pad;
        pad.newState.rightShoulder1 = 255;
        pad.newState.buttonCross = 255;
        Check(control.PlayerControlFighter(pad, in).command == 17, "sprint while targeting runs away");
    }
    // No target button: the timer adds 20 ms a 1.0 time step (0.02f * 1000 rounds to 20 at float precision); the fight
    // ends with 15 once it reaches 2000.
    {
        sa::PlayerControl control;
        sa::PadInput pad;
        int frames = 0;
        sa::FighterOutputs out;
        while ((out = control.PlayerControlFighter(pad, in)).command == -1 && frames < 1000) {
            ++frames;
        }
        Check(frames == 99 && out.command == 15, "idle ends after 2000 ms: frames " + std::to_string(frames) + " " + Calls(out));
    }
    // No target button, stick pulled back: walk away at once.
    {
        sa::PlayerControl control;
        sa::PadInput pad;
        pad.newState.leftStickY = 128;
        Check(control.PlayerControlFighter(pad, in).command == 16, "stick back walks away");
    }
    // C while leaving: duck out (CanPedDuck asked, the duck task set, command 18).
    {
        sa::PlayerControl control;
        sa::PadInput pad;
        pad.newState.leftStickY = 128;
        pad.newState.shockButtonL = 255;
        const auto out = control.PlayerControlFighter(pad, in);
        Check(Calls(out) == "canduck,duck:0,control:18", "duck out: " + Calls(out));
    }
    sa::FighterInputs two;
    two.use2PlayerControls = true;
    sa::PlayerControl control;
    const auto out = control.PlayerControlFighter(sa::PadInput{}, two);
    Check(out.twoPlayerNotPorted && out.command == -1, "two-player branch is reported, not run");
}

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot read " << path << '\n';
        return 1;
    }
    std::string line;
    int frames = 0;
    std::string currentCase;
    sa::PlayerControl control;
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
        if (f.at("case") != currentCase) {
            currentCase = f.at("case");
            control = sa::PlayerControl{};
        }
        const auto I = [&](const char* key) { return std::stoi(f.at(key)); };
        sa::FighterInputs in;
        const auto heading = Split(f.at("heading"));
        in.rightX = Float(heading[0]);
        in.rightY = Float(heading[1]);
        in.rightZ = Float(heading[2]);
        in.forwardX = Float(heading[3]);
        in.forwardY = Float(heading[4]);
        in.forwardZ = Float(heading[5]);
        const auto pos = Split(f.at("pos"));
        in.positionX = Float(pos[0]);
        in.positionY = Float(pos[1]);
        in.positionZ = Float(pos[2]);
        in.targetX = Float(pos[3]);
        in.targetY = Float(pos[4]);
        in.targetZ = Float(pos[5]);
        in.hasTarget = I("target") != 0;
        in.weaponFires = I("fire") != 0;
        in.lastCommand = static_cast<std::int8_t>(I("last"));
        in.mouse3rdPerson = I("mouse") != 0;
        in.canDuck = I("canDuck") != 0;
        in.timeStep = Float(f.at("step"));
        in.cameraOrientation = Float(f.at("camera"));
        sa::PadInput pad;
        pad.mode = static_cast<std::int16_t>(I("mode"));
        pad.disablePlayerControls = static_cast<std::int16_t>(I("disable"));
        pad.disablePlayerDuck = I("noDuck") != 0;
        SetState(pad.newState, f.at("new"));
        SetState(pad.oldState, f.at("old"));
        const auto out = control.PlayerControlFighter(pad, in);
        const auto& s = control.State();
        const std::string actual = "calls=" + Calls(out) + " out=" + Hex(s.fightMoveX) + "," + Hex(s.fightMoveY) + "," +
                                   Hex(s.aimingRotation) + "," + std::to_string(s.onFootTimer);
        const std::string expected = "calls=" + f.at("calls") + " out=" + f.at("out");
        Check(actual == expected, "case " + currentCase + " frame " + f.at("frame") + ": " + actual + " != " + expected);
        ++frames;
    }
    std::cout << frames << " fighter frames, " << failures << " differences\n";
    return failures || frames == 0 ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        return Compare(argv[1]);
    }
    Behaviour();
    std::cout << (failures ? "FAILED" : "passed") << '\n';
    return failures ? 1 : 0;
}

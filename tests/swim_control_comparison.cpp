#include "AnimBlendClump.h"
#include "AnimManager.h"
#include "CollisionWorld.h"
#include "PedJump.h"
#include "PedPhysics.h"
#include "PlayerControl.h"
#include "SurfaceInfos.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

// sa::SwimControlInput (CTaskSimpleSwim::ProcessControlInput) against gta_sa.exe 1.0 US run in
// Unicorn (tools/prepare_swim_control_oracle.py) with the real CPad, ControlButtonSprint and
// HandleSprintEnergy: the swim state, its five angles, the ped's aim and the player's move blend
// ratio, energy and sprint counter, bit for bit. Argument: fixture file.
namespace {

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

std::string Hex(float v) {
    std::ostringstream out;
    out << std::hex << std::setw(8) << std::setfill('0') << std::bit_cast<std::uint32_t>(v);
    return out.str();
}

sa::ControllerState Pad(std::istream& in) {
    std::int16_t words[24]{};
    for (std::int16_t& w : words) {
        int v = 0;
        in >> v;
        w = static_cast<std::int16_t>(v);
    }
    static_assert(sizeof(sa::ControllerState) == sizeof(words));
    return std::bit_cast<sa::ControllerState>(words);
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: swim_control_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    sa::PedPhysicsWorld physics(world, surfaces);
    sa::AnimManager anims;
    sa::AnimBlendClump clump;
    int cases = 0, failed = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string tag;
        int state = 0, finished = 0, block = 0, disabled = 0, adrenaline = 0;
        in >> tag >> state >> finished >> block;
        sa::SwimControlTask task;
        task.state = static_cast<std::int16_t>(state);
        task.finishedBlending = finished != 0;
        task.animBlockRef = block != 0;
        task.rotationX = F(in);
        task.turningRotationY = F(in);
        task.upperTorsoRotationX = F(in);
        task.aimingRotation = F(in);
        task.stateChanger = F(in);
        sa::PedPhysicsState ped;
        sa::PlayerControl player;
        sa::PlayerPedState& data = player.State();
        ped.currentRotation = F(in);
        data.currentRotation = ped.currentRotation;
        data.aimingRotation = F(in);
        data.moveBlendRatio = F(in);
        data.timeCanRun = F(in);
        data.moveSpeed = F(in);
        in >> disabled >> adrenaline;
        data.sprintDisabled = disabled != 0;
        data.adrenaline = adrenaline != 0;
        sa::PedJumpInputs inputs;
        inputs.cameraFront.x = F(in);
        inputs.cameraFront.y = F(in);
        inputs.cameraFront.z = F(in);
        inputs.timeStep = F(in);
        in >> inputs.timeInMilliseconds;
        inputs.timeCanRunMax = F(in);
        sa::PadInput pad;
        pad.newState = Pad(in);
        pad.oldState = Pad(in);
        std::string equals;
        in >> equals;
        std::string expected;
        std::getline(in, expected);
        if (!expected.empty() && expected[0] == ' ') {
            expected.erase(0, 1);
        }
        if (tag != "swim" || equals != "=") {
            std::cerr << "bad fixture line\n";
            return 1;
        }
        sa::PedJumpContext context{ped, data, &pad, clump, anims, physics, inputs};
        context.control = &player;
        sa::SwimControlInput(task, context);
        const std::string actual = std::to_string(task.state) + ' ' + Hex(task.rotationX) + ' ' +
            Hex(task.turningRotationY) + ' ' + Hex(task.upperTorsoRotationX) + ' ' + Hex(task.aimingRotation) + ' ' +
            Hex(task.stateChanger) + ' ' + Hex(data.aimingRotation) + ' ' + Hex(data.moveBlendRatio) + ' ' +
            Hex(data.timeCanRun) + ' ' + Hex(data.moveSpeed);
        ++cases;
        if (actual != expected) {
            if (++failed <= 8) {
                std::cerr << line.substr(0, 200) << "\n  exe:  " << expected << "\n  port: " << actual << '\n';
            }
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " swim control inputs match the executable\n";
    return failed == 0 ? 0 : 1;
}

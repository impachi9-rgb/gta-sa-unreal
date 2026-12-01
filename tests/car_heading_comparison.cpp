#include "CarAIMission.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// CCarCtrl::SteerAICarWithPhysicsHeadingForTarget (sa::CarAIMission) against gta_sa.exe 1.0 US
// run in Unicorn (tools/prepare_car_heading_oracle.py): the steering angle, the pedals, the
// handbrake and a BMX's pedalling, bit for bit. Argument: the fixture file.
namespace {

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in), y = F(in), z = F(in);
    return {x, y, z};
}

std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: car_heading_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0, handbrakes = 0, pedalled = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind != "call") {
            continue;
        }
        int style = 0, cruise = 0, bmx = 0;
        in >> style >> cruise >> bmx;
        float pedalling = F(in);
        sa::CarAIState car;
        car.forward = V(in);
        car.position = V(in);
        car.moveSpeed = V(in);
        const float tx = F(in), ty = F(in);
        in >> separator;
        const float steer = F(in), gas = F(in), brake = F(in);
        int handbrake = 0;
        in >> handbrake;
        const float pedallingAfter = F(in);
        sa::AutoPilot pilot;
        pilot.drivingStyle = static_cast<sa::DrivingStyle>(style);
        pilot.cruiseSpeed = static_cast<std::uint8_t>(cruise);
        const float pedallingBefore = pedalling;
        const sa::CarAIControls out = sa::CarAIMission::SteerAICarWithPhysicsHeadingForTarget(
            car, pilot, tx, ty, {}, bmx ? &pedalling : nullptr);
        ++cases;
        handbrakes += handbrake != 0;
        pedalled += bmx && B(pedallingAfter) != B(pedallingBefore);
        const bool same = B(out.steerAngle) == B(steer) && B(out.gasPedal) == B(gas) && B(out.brakePedal) == B(brake) &&
                          static_cast<int>(out.handbrake) == handbrake && (!bmx || B(pedalling) == B(pedallingAfter));
        if (!same && failed++ < 10) {
            std::cerr << "case " << cases - 1 << " style " << style << " cruise " << cruise << ": steer "
                      << out.steerAngle << " / " << steer << ", gas " << out.gasPedal << " / " << gas << ", brake "
                      << out.brakePedal << " / " << brake << ", handbrake " << out.handbrake << " / " << handbrake
                      << ", pedalling " << pedalling << " / " << pedallingAfter << '\n';
        }
    }
    std::cout << cases << " cases, " << handbrakes << " with the handbrake, " << pedalled << " BMX pedalling set, "
              << failed << " different\n";
    return failed == 0 && cases > 0 ? 0 : 1;
}

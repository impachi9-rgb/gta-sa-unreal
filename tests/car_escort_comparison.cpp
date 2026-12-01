#include "CarAIMission.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

// CCarCtrl::SteerAICarWithPhysics_OnlyMission (sa::CarAIMission) for the escort missions 29..32
// (SteerAICarTowardsPointInEscort with the offsets from both collision models) and for missions
// 0, 9, 10, 11, 13, against gta_sa.exe 1.0 US run in Unicorn (tools/prepare_car_escort_oracle.py):
// the four controls bit for bit. Argument: the fixture file.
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
        std::cerr << "usage: car_escort_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    sa::PathFind paths;
    int cases = 0, failed = 0;
    std::map<int, int> perMission, failedPerMission;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind != "call") {
            continue;
        }
        int mission = 0, style = 0, cruise = 0;
        in >> mission >> style >> cruise;
        sa::CarAIState car;
        car.boxMax = V(in);
        const sa::Vector3 right = V(in);
        (void)right;
        car.forward = V(in);
        car.position = V(in);
        car.moveSpeed = V(in);
        const sa::Vector3 destination = V(in);
        in >> separator;
        sa::CarMissionTarget target;
        target.boxMax = V(in);
        target.matrix.right = V(in);
        target.matrix.forward = V(in);
        target.matrix.up = V(in);
        target.matrix.position = V(in);
        target.moveSpeed = V(in);
        in >> separator;
        const float steer = F(in), gas = F(in), brake = F(in);
        int handbrake = 0;
        in >> handbrake;
        sa::AutoPilot pilot;
        pilot.mission = static_cast<std::uint8_t>(mission);
        pilot.drivingStyle = static_cast<sa::DrivingStyle>(style);
        pilot.cruiseSpeed = static_cast<std::uint8_t>(cruise);
        pilot.destination = destination;
        pilot.targetCar = 7;
        sa::CarMissionInputs mission_inputs;
        mission_inputs.target = [&target](std::int32_t handle) -> std::optional<sa::CarMissionTarget> {
            return handle == 7 ? std::optional<sa::CarMissionTarget>(target) : std::nullopt;
        };
        sa::CarAIInputs inputs;
        inputs.mission = &mission_inputs;
        sa::CrtRandom random(1);
        const sa::CarAIControls out = sa::CarAIMission::SteerAICarWithPhysicsOnlyMission(paths, car, pilot, inputs, random);
        ++cases;
        ++perMission[mission];
        const bool same = B(out.steerAngle) == B(steer) && B(out.gasPedal) == B(gas) && B(out.brakePedal) == B(brake) &&
                          static_cast<int>(out.handbrake) == handbrake;
        if (!same) {
            ++failedPerMission[mission];
            if (failed++ < 10) {
                std::cerr << "case " << cases - 1 << " mission " << mission << ": steer " << out.steerAngle << " / "
                          << steer << ", gas " << out.gasPedal << " / " << gas << ", brake " << out.brakePedal << " / "
                          << brake << ", handbrake " << out.handbrake << " / " << handbrake << '\n';
            }
        }
    }
    std::cout << cases << " cases (";
    for (const auto& [mission, count] : perMission) {
        std::cout << ' ' << mission << ':' << count;
    }
    std::cout << " ), " << failed << " different\n";
    return failed == 0 && cases > 0 ? 0 : 1;
}

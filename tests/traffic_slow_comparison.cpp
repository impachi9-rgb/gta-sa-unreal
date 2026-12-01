#include "CarAI.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// CCarCtrl::SlowCarDownForOtherCar (sa::CarAI) against gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_traffic_slow_oracle.py): the speed limit a car ahead leaves, bit for bit, and
// the driving style and temporary action time of the nose-to-nose rule, and for a car on rails
// (STATUS_SIMPLE) whether the rule put it under real physics and when. The other car is a vehicle
// of any status (bug 8: script cars, played back or driven by their tasks). Argument: fixture file.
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

struct Car {
    sa::Vector3 forward, position, move, boxMin, boxMax;
    std::uint32_t lastMoved{};
};

Car ReadCar(std::istream& in) {
    Car c;
    c.forward = V(in);
    c.position = V(in);
    c.move = V(in);
    c.boxMin = V(in);
    c.boxMax = V(in);
    in >> c.lastMoved;
    return c;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: traffic_slow_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0, limited = 0, avoiding = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind != "case") {
            continue;
        }
        const float cruise = F(in);
        std::uint32_t timeMs = 0;
        int lower = 0;
        in >> timeMs >> lower >> separator;
        const Car a = ReadCar(in);
        in >> separator;
        const Car b = ReadCar(in);
        in >> separator;
        const float expected = F(in);
        int style = 0;
        std::uint32_t actionTime = 0, movedAfter = 0;
        int carStatus = 3, otherStatus = 3, statusAfter = 3;
        in >> style >> actionTime >> carStatus >> otherStatus >> statusAfter >> movedAfter;
        sa::CarAIState car;
        car.id = lower ? 1 : 2;
        car.position = a.position;
        car.forward = a.forward;
        car.moveSpeed = a.move;
        car.boxMin = a.boxMin;
        car.boxMax = a.boxMax;
        sa::TrafficCar other;
        other.id = lower ? 2 : 1;
        other.position = b.position;
        other.forward = b.forward;
        other.moveSpeed = b.move;
        other.boxMin = b.boxMin;
        other.boxMax = b.boxMax;
        other.timeSwitchedToRealPhysics = b.lastMoved;
        other.isVehicle = true;      // any status: an entry of the sector's vehicle list
        other.playerVehicle = false; // FindPlayerVehicle is null in the oracle
        sa::AutoPilot pilot;
        pilot.timeSwitchedToRealPhysics = a.lastMoved;
        pilot.tempActionTime = 0;
        pilot.onRails = carStatus == 2;
        float limit = cruise;
        sa::CarAI::SlowCarDownForOtherCar(other, car, pilot, limit, cruise, timeMs);
        ++cases;
        limited += expected != cruise;
        avoiding += style == 2;
        const bool same = std::bit_cast<std::uint32_t>(limit) == std::bit_cast<std::uint32_t>(expected) &&
                          static_cast<int>(pilot.drivingStyle) == style && pilot.tempActionTime == actionTime &&
                          (pilot.onRails ? 2 : carStatus == 2 ? 3 : carStatus) == statusAfter &&
                          pilot.timeSwitchedToRealPhysics == movedAfter;
        if (!same && failed++ < 12) {
            std::fprintf(stderr, "case %d: limit port %08x (%g) exe %08x (%g), style %d / %d, action time %u / %u, "
                         "on rails %d / status %d, moved %u / %u\n", cases - 1,
                         std::bit_cast<std::uint32_t>(limit), limit, std::bit_cast<std::uint32_t>(expected), expected,
                         static_cast<int>(pilot.drivingStyle), style, pilot.tempActionTime, actionTime,
                         static_cast<int>(pilot.onRails), statusAfter, pilot.timeSwitchedToRealPhysics, movedAfter);
        }
    }
    std::cout << cases << " cases, " << limited << " with a lower limit, " << avoiding << " that start avoiding, " << failed
              << " differ\n";
    return failed == 0 && cases > 0 ? 0 : 1;
}

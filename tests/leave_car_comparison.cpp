// How the player gets out of a moving car against the executable (tools/prepare_leave_car_oracle.py,
// docs/notes/leave-car.ru.md): CVehicle::CanPedJumpOutCar's answer and the speeds it leaves,
// CTaskSimpleCarWaitToSlowDown::ProcessPed of each type, bit for bit.
#include "LeaveCar.h"

#include <bit>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa;

float F(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }
std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

// The case after the kind: type, subtype, up.z, move, turn, time, collision time, step, passenger.
struct Case {
    JumpOutVehicle vehicle;
    std::uint32_t time{};
    float step{};
};

Case Read(const std::vector<std::string>& w, std::size_t at) {
    Case c;
    c.vehicle.vehicleType = std::stoi(w[at]);
    c.vehicle.vehicleSubType = std::stoi(w[at + 1]);
    c.vehicle.stepOut.upZ = F(w[at + 2]);
    c.vehicle.stepOut.moveSpeed = {F(w[at + 3]), F(w[at + 4]), F(w[at + 5])};
    c.vehicle.stepOut.turnSpeed = {F(w[at + 6]), F(w[at + 7]), F(w[at + 8])};
    c.vehicle.stepOut.boat = c.vehicle.vehicleType == 5;
    c.time = static_cast<std::uint32_t>(std::stoul(w[at + 9]));
    c.vehicle.lastCollisionTime = static_cast<std::uint32_t>(std::stoul(w[at + 10]));
    c.step = F(w[at + 11]);
    c.vehicle.bikePassengerIsSomeoneElse = w[at + 12] == "2";
    return c;
}

std::string Speeds(const JumpOutVehicle& v) {
    const Vector3& m = v.stepOut.moveSpeed;
    const Vector3& t = v.stepOut.turnSpeed;
    return H(m.x) + " " + H(m.y) + " " + H(m.z) + " " + H(t.x) + " " + H(t.y) + " " + H(t.z);
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: leave_car_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find(" = ");
        std::vector<std::string> w;
        std::istringstream words(line.substr(0, eq));
        for (std::string s; words >> s;) {
            w.push_back(s);
        }
        const std::string expected = line.substr(eq + 3);
        std::string got;
        if (w[0] == "jump") {
            Case c = Read(w, 1);
            const bool result = CanPedJumpOutCar(c.vehicle, c.time, c.step);
            got = std::string(result ? "1" : "0") + " " + Speeds(c.vehicle);
        } else if (w[0] == "wait") {
            const auto type = static_cast<WaitToSlowDownType>(std::stoi(w[1]));
            Case c = Read(w, 2);
            const bool result = WaitToSlowDownDone(type, c.vehicle, c.time, c.step);
            got = std::string(result ? "1" : "0") + " " + Speeds(c.vehicle);
        } else {
            std::fprintf(stderr, "unknown case: %s\n", line.c_str());
            return 2;
        }
        ++cases;
        if (got != expected) {
            if (++failures <= 10) {
                std::fprintf(stderr, "mismatch: %s\n  got      %s\n", line.c_str(), got.c_str());
            }
        }
    }
    std::printf("leave car comparison: %d cases, %d mismatches\n", cases, failures);
    return failures == 0 && cases > 0 ? 0 : 1;
}

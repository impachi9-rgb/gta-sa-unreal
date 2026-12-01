// Compares the police car functions of CCarAI with gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_police_cars_oracle.py), and checks the police car generation rules.
#include "CarAI.h"
#include "PoliceCars.h"
#include "Weather.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace sa;
using namespace sa::police;

namespace {

float Float(std::uint32_t b) { float v; std::memcpy(&v, &b, 4); return v; }

int Behaviour()
{
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "behaviour: " << what << '\n';
            ++failures;
        }
    };
    PoliceCarGeneration g;
    g.wantedLevel = 2;
    g.maxCopCarsInPursuit = 2;
    g.maxCopsInPursuit = 3;
    g.timeInMs = 10000;
    g.lastTimePoliceCarCreated = 2000;
    expect(!GeneratePoliceCarNow(g), "two stars wait more than 8 s");
    g.timeInMs = 10001;
    expect(GeneratePoliceCarNow(g), "two stars after 8 s");
    g.wantedLevel = 3;
    g.timeInMs = 7001;
    expect(GeneratePoliceCarNow(g), "three stars after 5 s");
    g.wantedLevel = 4;
    g.timeInMs = 2000;
    expect(GeneratePoliceCarNow(g), "four stars at once");
    g.numLawEnforcerCars = 2;
    expect(!GeneratePoliceCarNow(g), "law enforcer cars at the maximum");
    g.numLawEnforcerCars = 0;
    g.numCopsInPursuit = 3;
    expect(!GeneratePoliceCarNow(g), "cops in pursuit at the maximum");
    g.numCopsInPursuit = 0;
    g.currentArea = 1;
    expect(!GeneratePoliceCarNow(g), "not in an interior");
    g.currentArea = 0;
    g.gangWarFighting = true;
    expect(!GeneratePoliceCarNow(g), "not during a gang war");
    g.gangWarFighting = false;
    g.wantedLevel = 1;
    expect(!GeneratePoliceCarNow(g), "not at one star");
    expect(RejectRandomPoliceClass(13, 1) && !RejectRandomPoliceClass(13, 0) && !RejectRandomPoliceClass(12, 3),
           "random police classes while wanted");
    CrtRandom random(1);
    expect(!RiotPoliceCar(false, false, random) && random.State() == 1, "no rand() without riots");
    return failures;
}

}  // namespace

int main(int argc, char** argv)
{
    int failures = Behaviour();
    if (argc < 2) {
        std::puts("police_cars_comparison: no fixture (SA_WANTED_EXE empty), behaviour only");
        return failures == 0 ? 0 : 1;
    }
    std::ifstream in(argv[1]);
    if (!in) { std::cerr << "cannot open " << argv[1] << '\n'; return 1; }
    std::string line, calls;
    int cases = 0;
    while (std::getline(in, line) && std::getline(in, calls)) {
        std::istringstream s(line);
        std::string op;
        std::int32_t level, cruise, model;
        std::uint32_t seed, f428, f42d, f42a, maxv, always, v[9], vehicle, distance;
        s >> op >> std::dec >> level >> std::hex >> seed >> std::dec >> cruise >> std::hex >> f428 >> f42d >> f42a
          >> maxv >> std::dec >> model >> std::hex >> always;
        for (auto& x : v) s >> x;
        s >> vehicle >> distance;
        std::uint32_t expected[7];
        for (auto& x : expected) s >> x;
        CrtRandom random(seed);
        AutoPilot pilot;
        pilot.mission = 0;
        pilot.cruiseSpeed = static_cast<std::uint8_t>(cruise);
        pilot.carFollowDistance = 0x77;
        pilot.targetCar = 0;
        std::uint32_t flags428 = f428, flags42a = f42a, result = 0;
        std::ostringstream c;
        bool siren = (f428 & 0x10) != 0;
        const bool sirenDisabled = (f42d & 2) != 0;
        if (op == "mission") {
            result = FindPoliceCarMissionForWantedLevel(level, random);
        } else if (op == "speed") {
            result = static_cast<std::uint32_t>(FindPoliceCarSpeedForWantedLevel(level, Float(maxv), random));
        } else if (op == "mellow") {
            MellowInputs m;
            m.wantedLevel = level;
            m.playerPosition = {Float(v[0]), Float(v[1]), Float(v[2])};
            m.carPosition = {Float(v[3]), Float(v[4]), Float(v[5])};
            m.playerPedMoveSpeed = {Float(v[6]), Float(v[7]), Float(v[8])};
            m.playerInVehicle = vehicle != 0;
            MellowOutChaseSpeed(m, pilot.cruiseSpeed);
        } else if (op == "boat") {
            MellowOutChaseSpeedBoat(level, pilot.cruiseSpeed);
        } else if (op == "ram" || op == "block" || op == "follow") {
            if (op == "ram")
                TellCarToRamOtherCar(pilot, 0x201A000, sirenDisabled, siren);
            else if (op == "block")
                TellCarToBlockOtherCar(pilot, 0x201A000, sirenDisabled, siren);
            else
                TellCarToFollowOtherCar(pilot, 0x201A000, sirenDisabled, siren, Float(distance));
            flags428 = (f428 & ~0x10u) | (siren ? 0x10u : 0u);
            c << " join";
        } else if (op == "occupants") {
            const PoliceCarOccupants o = AddPoliceCarOccupants(model, level, always != 0, (f42a & 0x40) != 0, random);
            flags42a = f42a | 0x40;
            if (o.driver)
                c << " driver";
            if (o.boatGunner)
                c << " gunner gunner2 attach task gunner3 driver";
            for (int i = 0; i < o.passengers; ++i)
                c << " passenger" << i;
            if (o.driverShotgun)
                c << " weapon1-25-1000";
            if (o.passengerShotgun)
                c << " weapon2-25-1000";
            if (o.copInCarTasks)
                c << " clear task clear task";
        }
        const std::uint32_t actual[7] = {pilot.mission, pilot.cruiseSpeed, flags428 & 0xFF, pilot.carFollowDistance,
                                         static_cast<std::uint32_t>(pilot.targetCar), flags42a & 0xFF, result};
        std::ostringstream cs;
        cs << std::hex << random.State() << ' ' << (c.str().empty() ? "-" : c.str().substr(1));
        ++cases;
        bool same = cs.str() == calls;
        for (int i = 0; i < 7; ++i)
            same = same && actual[i] == expected[i];
        if (!same && ++failures <= 8) {
            std::cerr << "case " << cases << ": " << line << "\n  exe  " << calls << "\n  port " << cs.str() << " |";
            for (auto x : actual) std::cerr << ' ' << std::hex << x << std::dec;
            std::cerr << '\n';
        }
    }
    std::cout << "police_cars_comparison: " << cases << " cases, " << failures << " mismatches\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}

// Compares the CWanted port with gta_sa.exe 1.0 US run in Unicorn (tools/prepare_wanted_oracle.py).
#include "Wanted.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace sa;

namespace {

std::uint32_t Bits(float v) { std::uint32_t b; std::memcpy(&b, &v, 4); return b; }
float Float(std::uint32_t b) { float v; std::memcpy(&v, &b, 4); return v; }

std::string Snapshot(const WantedState& w, const WantedLimits& l, const WantedEvents& e)
{
    std::ostringstream s;
    s << std::hex;
    const std::uint32_t flags = (w.policeBackOff ? 1u : 0u) | (w.policeBackOffGarage ? 2u : 0u) |
                                (w.everybodyBackOff ? 4u : 0u) | (w.swatRequired ? 8u : 0u) |
                                (w.fbiRequired ? 16u : 0u) | (w.armyRequired ? 32u : 0u);
    const std::uint32_t fields[] = {w.chaosLevel, w.chaosLevelBeforeParole, w.lastTimeWantedDecreased,
        w.lastTimeWantedLevelChanged, w.timeOfParole, Bits(w.multiplier), w.numCopsInPursuit,
        w.maxCopsInPursuit, w.maxCopCarsInPursuit, w.chanceOnRoadBlock, flags, w.currentChaseTime,
        w.currentChaseTimeCounter, w.timeCounting ? 1u : 0u, static_cast<std::uint32_t>(w.wantedLevel),
        static_cast<std::uint32_t>(w.wantedLevelBeforeParole)};
    bool first = true;
    for (std::uint32_t v : fields) { s << (first ? "" : " ") << v; first = false; }
    for (const QueuedCrime& c : w.crimes)
        s << ' ' << c.type << ' ' << c.id << ' ' << c.startTime << ' ' << (c.alreadyReported ? 1 : 0) << ' '
          << (c.policeDontReallyCare ? 1 : 0);
    s << ' ' << (w.leavePlayerAlone ? 1 : 0) << ' ' << static_cast<std::uint32_t>(l.maximumWantedLevel) << ' '
      << static_cast<std::uint32_t>(l.maximumChaosLevel) << ' ' << Bits(e.starsAttained) << ' '
      << static_cast<std::uint32_t>(e.starsEvaded) << ' ' << static_cast<std::uint32_t>(e.scannerEvents) << ' '
      << e.lastScannerCrime << ' ' << static_cast<std::uint32_t>(e.forbiddenTerritoryChecks) << ' '
      << static_cast<std::uint32_t>(e.chaseStatWrites);
    return s.str();
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::puts("wanted_comparison: no fixture (SA_WANTED_EXE empty), skipped");
        return 0;
    }
    std::ifstream in(argv[1]);
    if (!in) { std::cerr << "cannot open " << argv[1] << '\n'; return 1; }
    std::string line;
    WantedState wanted;
    WantedLimits limits;
    WantedEvents events;
    int steps = 0, failures = 0, sequences = 0;
    const float position[3] = {0.0f, 0.0f, 0.0f};
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string op;
        s >> op;
        if (op == "begin") {
            std::uint32_t time = 0;
            s >> std::hex >> time;
            wanted = WantedState{};
            limits = WantedLimits{};
            events = WantedEvents{};
            WantedInitialise(wanted);
            ++sequences;
            continue;
        }
        if (op == "end" || op.empty())
            continue;
        std::uint32_t a[4];
        s >> std::hex >> a[0] >> a[1] >> a[2] >> a[3];
        WantedWorld world;
        std::int64_t v[10];
        s >> std::dec;
        for (auto& x : v) s >> x;
        std::uint32_t expectedResult = 0;
        s >> std::hex >> expectedResult;
        world.timeInMs = static_cast<std::uint32_t>(v[0]);
        world.doAsIPleaseCheat = v[1] != 0;
        world.frenzyOnGoing = v[2] != 0;
        world.gangWarFighting = v[3] != 0;
        world.weatherRegion = static_cast<std::uint16_t>(v[4]);
        world.currentArea = static_cast<std::int32_t>(v[5]);
        const bool vehicle = v[6] != 0;
        world.playerVehicleEludes = vehicle && (v[7] != 0 || v[8] == 4 || v[8] == 3);
        world.policePresence = static_cast<std::int32_t>(v[9]);
        std::uint32_t result = 0;
        const std::uint32_t type = a[0];
        if (op == "poke") {
            wanted.multiplier = Float(a[0]);
            wanted.policeBackOff = (a[1] & 1) != 0;
            wanted.policeBackOffGarage = (a[1] & 2) != 0;
            wanted.everybodyBackOff = (a[1] & 4) != 0;
            wanted.swatRequired = (a[1] & 8) != 0;
            wanted.fbiRequired = (a[1] & 16) != 0;
            wanted.armyRequired = (a[1] & 32) != 0;
            wanted.chaosLevel = a[2];
            wanted.chaosLevelBeforeParole = a[3];
            wanted.timeOfParole = world.timeInMs;
        } else if (op == "report") {
            WantedReportCrimeNow(wanted, limits, world, events, type, a[2] != 0);
            result = expectedResult;  // void: EAX is whatever was left
        } else if (op == "register") {
            WantedRegisterCrime(wanted, world, type, position, a[1], a[2] != 0);
            result = expectedResult;
        } else if (op == "immediately") {
            WantedRegisterCrimeImmediately(wanted, limits, world, events, type, position, a[1], a[2] != 0);
            result = expectedResult;
        } else if (op == "set") {
            WantedSetWantedLevel(wanted, limits, world, events, static_cast<std::int32_t>(a[3]));
            result = expectedResult;
        } else if (op == "cheat") {
            WantedCheatWantedLevel(wanted, limits, world, events, static_cast<std::int32_t>(a[3]));
            result = expectedResult;
        } else if (op == "set_max") {
            WantedSetMaximumWantedLevel(limits, static_cast<std::int32_t>(a[3]));
        } else if (op == "helis") {
            result = static_cast<std::uint32_t>(WantedNumOfHelisRequired(wanted));
        } else if (op == "swat") {
            result = WantedAreSwatRequired(wanted) ? 1u : 0u;
        } else if (op == "fbi") {
            result = WantedAreFbiRequired(wanted) ? 1u : 0u;
        } else if (op == "army") {
            result = WantedAreArmyRequired(wanted) ? 1u : 0u;
        } else if (op == "update") {
            WantedUpdate(wanted, limits, world, events);
        } else if (op == "crimes_q") {
            WantedUpdateCrimesQ(wanted, limits, world, events);
        } else if (op == "update_level") {
            WantedUpdateWantedLevel(wanted, limits, world, events);
        } else {
            std::cerr << "unknown op " << op << '\n';
            return 1;
        }
        std::string expected;
        std::getline(in, expected);
        const std::string actual = Snapshot(wanted, limits, events);
        ++steps;
        if (actual != expected || result != expectedResult) {
            if (++failures <= 5)
                std::cerr << "sequence " << sequences << " step " << steps << " op " << line << "\n  exe  "
                          << expected << " -> " << std::hex << expectedResult << "\n  port " << actual << " -> "
                          << result << std::dec << '\n';
            // Resynchronise is not possible without the full state; stop this sequence's checks.
        }
    }
    std::cout << "wanted_comparison: " << steps << " steps in " << sequences << " sequences, " << failures
              << " mismatches\n";
    return failures == 0 ? 0 : 1;
}

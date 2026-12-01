// Compares CWanted's cop pursuit list, WorkOutPolicePresence, parole and CCrime::ReportCrime with
// gta_sa.exe 1.0 US run in Unicorn (tools/prepare_police_pursuit_oracle.py).
#include "Wanted.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;

namespace {

float Float(std::uint32_t b) { float v; std::memcpy(&v, &b, 4); return v; }
std::uint32_t Bits(float v) { std::uint32_t b; std::memcpy(&b, &v, 4); return b; }

struct FakePed {
    float position[3]{};
    std::int32_t state = 0;
    std::int32_t type = 0;
};

struct Run {
    WantedState wanted;
    WantedLimits limits;
    WantedEvents events;
    std::int32_t big = 0, money = 0;
    std::vector<std::uint32_t> ranges;
};

std::string Snapshot(const Run& r)
{
    const WantedState& w = r.wanted;
    std::ostringstream s;
    s << std::hex << w.chaosLevel << ' ' << w.chaosLevelBeforeParole << ' ' << w.lastTimeWantedDecreased << ' '
      << w.timeOfParole << ' ' << unsigned(w.numCopsInPursuit) << ' ' << unsigned(w.maxCopsInPursuit) << ' '
      << static_cast<std::uint32_t>(w.wantedLevel) << ' ' << static_cast<std::uint32_t>(w.wantedLevelBeforeParole);
    for (std::uint32_t c : w.copsInPursuit)
        s << ' ' << c;
    for (const QueuedCrime& c : w.crimes)
        s << ' ' << c.type << ' ' << c.id << ' ' << c.startTime << ' ' << (c.alreadyReported ? 1 : 0) << ' '
          << (c.policeDontReallyCare ? 1 : 0);
    s << ' ' << static_cast<std::uint32_t>(r.events.starsEvaded) << ' ' << static_cast<std::uint32_t>(r.events.scannerEvents)
      << ' ' << static_cast<std::uint32_t>(r.events.pursuitTotalResets) << ' '
      << static_cast<std::uint32_t>(r.events.pursuitListResorts) << ' ' << static_cast<std::uint32_t>(r.big) << ' '
      << static_cast<std::uint32_t>(r.money) << ' ' << r.ranges.size();
    for (std::uint32_t v : r.ranges)
        s << ' ' << v;
    return s.str();
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::puts("police_pursuit_comparison: no fixture (SA_WANTED_EXE empty), skipped");
        return 0;
    }
    std::ifstream in(argv[1]);
    if (!in) { std::cerr << "cannot open " << argv[1] << '\n'; return 1; }
    std::array<FakePed, 13> peds{};
    float player[3]{};
    Run run;
    std::vector<PresenceVehicle> vehicles;
    std::array<std::uint8_t, 12> pedFree{};
    std::uint32_t crime[9]{};
    std::string line;
    int steps = 0, failures = 0, sequences = 0;
    std::uint32_t time = 0;
    auto check = [&](const std::string& op, std::uint32_t result, bool hasResult) {
        std::string expected;
        std::getline(in, expected);
        const std::string actual = Snapshot(run);
        std::uint32_t expectedResult = result;
        if (hasResult) {
            std::string r;
            std::getline(in, r);
            std::istringstream rs(r.substr(7));
            rs >> std::hex >> expectedResult;
        }
        ++steps;
        if (actual != expected || result != expectedResult) {
            if (++failures <= 8)
                std::cerr << "sequence " << sequences << " step " << steps << ": " << op << "\n  exe  " << expected
                          << " -> " << std::hex << expectedResult << "\n  port " << actual << " -> " << result
                          << std::dec << '\n';
        }
    };
    PursuitWorld pursuit;
    pursuit.ped = [&](std::uint32_t id) {
        PursuitPed p;
        const FakePed& f = peds.at(id);
        std::memcpy(p.position, f.position, sizeof p.position);
        p.alive = f.state != 0x36 && f.state != 0x37;
        return p;
    };
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string op;
        s >> op;
        if (op == "begin") {
            std::uint32_t b[3];
            s >> std::hex >> time >> b[0] >> b[1] >> b[2];
            for (int i = 0; i < 3; ++i)
                player[i] = Float(b[i]);
            std::memcpy(pursuit.playerPosition, player, sizeof player);
            run = Run{};
            WantedInitialise(run.wanted);
            ++sequences;
            continue;
        }
        if (op == "end" || op.empty())
            continue;
        s >> std::hex;
        if (op == "peds" || op == "list")
            run.ranges.clear();
        if (op == "peds") {
            for (int i = 1; i <= 12; ++i) {
                std::uint32_t v[5];
                for (auto& x : v) s >> x;
                for (int k = 0; k < 3; ++k)
                    peds[i].position[k] = Float(v[k]);
                peds[i].state = static_cast<std::int32_t>(v[3]);
                peds[i].type = static_cast<std::int32_t>(v[4]);
            }
            check(line.substr(0, 4), 0, false);
            continue;
        }
        if (op == "list") {
            std::uint32_t ids[10], count, max, flags;
            for (auto& x : ids) s >> x;
            s >> count >> max >> flags;
            for (int i = 0; i < 10; ++i)
                run.wanted.copsInPursuit[i] = ids[i];
            run.wanted.numCopsInPursuit = static_cast<std::uint8_t>(count);
            run.wanted.maxCopsInPursuit = static_cast<std::uint8_t>(max);
            run.wanted.policeBackOff = (flags & 1) != 0;
            run.wanted.policeBackOffGarage = (flags & 2) != 0;
            run.wanted.everybodyBackOff = (flags & 4) != 0;
            check(line, 0, false);
            continue;
        }
        if (op == "pools") {
            std::uint32_t playerVehicle, n;
            s >> playerVehicle >> n;
            for (auto& f : pedFree) { std::uint32_t x; s >> x; f = static_cast<std::uint8_t>(x); }
            vehicles.clear();
            for (std::uint32_t i = 0; i < n; ++i) {
                std::uint32_t v[7];
                for (auto& x : v) s >> x;
                if (v[0] & 0x80)
                    continue;
                PresenceVehicle pv;
                pv.lawEnforcer = v[1] != 0;
                pv.modelIndex = static_cast<std::int32_t>(v[2]);
                pv.status = static_cast<std::uint8_t>(v[3]);
                for (int k = 0; k < 3; ++k)
                    pv.position[k] = Float(v[4 + k]);
                pv.isPlayerVehicle = playerVehicle != 0 && i == 0;
                vehicles.push_back(pv);
            }
            continue;
        }
        if (op == "crime") {
            for (auto& x : crime) s >> x;
            continue;
        }
        std::uint32_t a[4];
        s >> a[0] >> a[1] >> a[2] >> a[3] >> time;
        WantedWorld world;
        world.timeInMs = time;
        run.ranges.clear();
        std::uint32_t result = 0;
        WantedState& w = run.wanted;
        if (op == "level") {
            WantedSetWantedLevel(w, run.limits, world, run.events, static_cast<std::int32_t>(a[0]));
        } else if (op == "set") {
            result = WantedSetPursuitCop(w, pursuit, a[0]) ? 1u : 0u;
        } else if (op == "can") {
            result = WantedCanCopJoinPursuit(w, pursuit, a[0]) ? 1u : 0u;
        } else if (op == "remove") {
            WantedRemovePursuitCop(w, a[0]);
        } else if (op == "inpursuit") {
            result = WantedIsInPursuit(w, a[0]) ? 1u : 0u;
        } else if (op == "excess") {
            WantedRemoveExcessPursuitCops(w, pursuit);
        } else if (op == "closest") {
            result = WantedIsClosestCop(w, pursuit, a[0], static_cast<std::int32_t>(a[1])) ? 1u : 0u;
        } else if (op == "displace") {
            result = WantedComputePursuitCopToDisplace(pursuit, a[0], w.copsInPursuit.data());
        } else if (op == "parole") {
            WantedClearWantedLevelAndGoOnParole(w, world, run.events);
        } else if (op == "presence") {
            std::vector<PresencePed> list;
            for (int i = 1; i <= 12; ++i) {
                if (pedFree[i - 1] & 0x80)
                    continue;
                PresencePed p;
                p.pedType = peds[i].type;
                p.alive = peds[i].state != 0x36 && peds[i].state != 0x37;
                std::memcpy(p.position, peds[i].position, sizeof p.position);
                list.push_back(p);
            }
            result = static_cast<std::uint32_t>(
                WantedWorkOutPolicePresence(player, Float(a[0]), list.data(), list.size(), vehicles.data(), vehicles.size()));
        } else if (op == "report") {
            CrimeReport report;
            report.type = a[0];
            const std::uint32_t kind = a[1];
            const bool criminalIsPlayerPed = (a[2] & 1) != 0;
            const std::int32_t playerType = static_cast<std::int32_t>(a[2] >> 4);
            w.multiplier = Float(a[3]);
            report.criminalIsPlayer = criminalIsPlayerPed ? (playerType == 0 || playerType == 1)
                                                          : (peds[1].type == 0 || peds[1].type == 1);
            std::memcpy(report.criminalPosition, criminalIsPlayerPed ? player : peds[1].position, sizeof player);
            report.victim.present = kind != 0;
            report.victim.isPed = kind == 1;
            report.victim.pedType = static_cast<std::int32_t>(crime[0]);
            report.victim.beingChasedByPolice = (crime[1] & 0x800000) != 0;
            report.victim.pedState = static_cast<std::int32_t>(crime[2]);
            report.victim.validPed = crime[3] != 0;
            report.criminalWantedLevel = static_cast<std::int32_t>(crime[4]);
            report.germanGame = crime[5] != 0;
            const std::int32_t presence = static_cast<std::int32_t>(crime[6]);
            report.victim.id = kind != 0 ? crime[7] : 0;
            report.policePresence = [&](const float[3], float range) {
                run.ranges.push_back(Bits(range));
                return presence;
            };
            if (CrimeReportCrime(w, run.limits, world, run.events, report).goodCitizenBonus) {
                ++run.big;
                run.money += 50;
            }
        } else if (op == "update") {
            world.weatherRegion = static_cast<std::uint16_t>(a[0]);
            world.policePresence = static_cast<std::int32_t>(a[1]);
            WantedUpdate(w, run.limits, world, run.events);
        } else {
            std::cerr << "unknown op " << op << '\n';
            return 1;
        }
        check(line, result, true);
    }
    std::cout << "police_pursuit_comparison: " << steps << " steps in " << sequences << " sequences, " << failures
              << " mismatches\n";
    return failures == 0 && steps > 0 ? 0 : 1;
}

#include "ExeTablesForTests.h"
#include "PopulationTest.h"
#include <cmath>
#include <numeric>

using namespace population_test;
namespace {
void ClockBehavior(sa::PopCycle& cycle, sa::TheZones& zones, sa::CrtRandom& random,
                   sa::PopCycleInputs& in) {
    in.weekday = 1;
    in.hour = 19;
    Check(cycle.Update(zones, in, random) && cycle.State().weekIndex == 1 &&
              cycle.State().timeIndex == 9,
          "clock day one before 20 is weekend");
    in.hour = 20;
    Check(cycle.Update(zones, in, random) && cycle.State().weekIndex == 0,
          "clock day one at 20 switches to working week");
    in.weekday = 6;
    Check(cycle.Update(zones, in, random) && cycle.State().weekIndex == 1,
          "clock day six at 20 switches to weekend");
    in.rain = 0.25f;
    Check(cycle.Update(zones, in, random) && cycle.GetCurrentPercOtherPeds(in) == 60,
          "rain multiplier truncates to integer percentage");
    in.taxiMission = true;
    Check(cycle.GetCurrentPercOtherPeds(in) == 100, "taxi mission bypasses rain");
    in.taxiMission = false;
    in.frenzy = true;
    Check(cycle.GetCurrentPercOtherPeds(in) == 100, "frenzy bypasses rain");
}
void Behavior() {
    sa::PopCycle cycle;
    sa::TheZones zones;
    sa::CrtRandom random(1);
    Check(cycle.Load(Table()), "480 popcycle rows");
    Check(!cycle.State().infoZone && cycle.State().zoneType == unsigned(-1),
          "native initialise clears current zone and sets type minus one");
    const auto* row = cycle.Entry(0, 0, 0);
    Check(row && row->groups[0] == 5 && row->groups[17] == 15,
          "float normalization with residual assigned to last tied maximum");
    Check(!cycle.Load("1 2") && cycle.Entry(0, 0, 0)->groups[17] == 15,
          "malformed load is transactional");
    Check(!cycle.Entry(12, 0, 0) && !cycle.Entry(0, 2, 0) && !cycle.Entry(0, 0, 20),
          "safe table bounds");
    sa::PopCycleInputs in;
    ClockBehavior(cycle, zones, random, in);
    auto& info = *zones.GetZoneInfo(0);
    info.gangDensity[0] = 3;
    info.dealerDensity = 1;
    cycle.Update(zones, in, random);
    Check(std::bit_cast<unsigned>(cycle.State().dodgyness) == 0x3dcccccd,
          "0x610560 fractional dodgyness, dealer one and gang three");
    const float normalDealerCars = cycle.State().dealerCars;
    in.riots = true;
    cycle.Update(zones, in, random);
    Check(cycle.State().dealerCars > 0 && cycle.State().dealerCars < normalDealerCars,
          "riots reduce nonzero dealer car target");
    in.riots = false;
    info.gangDensity[0] = 21;
    info.dealerDensity = 255;
    in.frenzy = false;
    Check(cycle.Update(zones, in, random) && cycle.State().gangArea &&
              cycle.State().dodgyness == 1 && cycle.State().percDealers == 0.1f,
          "gang area, dodgyness cap, dealer fraction capped at ten percent");
    const auto next = random;
    in.gangWarsActive = true;
    in.previous = 59999;
    in.now = 60000;
    cycle.UpdateDealerStrengths(zones, in, random);
    auto expected = next;
    expected.Next();
    Check(random.Next() == expected.Next() && info.dealerDensity == 255,
          "minute boundary consumes random even for capped dealers");
    info.dealerDensity = 1;
    Check(cycle.PlayerKilledADealer(zones) && info.dealerDensity == 0 &&
              cycle.PlayerKilledADealer(zones) && info.dealerDensity == 0,
          "dealer kill saturates at zero");
    info.raceFlags = 1;
    cycle.Update(zones, in, random);
    Check(cycle.IsRaceAllowedInCurrentZone(zones, 0) &&
              cycle.IsRaceAllowedInCurrentZone(zones, 1) &&
              !cycle.IsRaceAllowedInCurrentZone(zones, 2),
          "race mask and neutral race");
    info.raceFlags = 2;
    Check(cycle.IsRaceAllowedInCurrentZone(zones, 2) && !cycle.IsRaceAllowedInCurrentZone(zones, 1),
          "queries observe live zone edits between population updates");
    info.flags = 2;
    in.playerPosition.z = 950;
    cycle.Update(zones, in, random);
    Check(cycle.State().zoneType == 5, "zone type retained at altitude 950");
    in.playerPosition.z = 949;
    cycle.Update(zones, in, random);
    Check(cycle.State().zoneType == 2, "zone refreshed below altitude 950");
    in.hour = 24;
    Check(!cycle.Update(zones, in, random), "invalid clock rejected");
    for (int i = 0; i < 100; ++i) {
        const int gang = cycle.PickGangToCreateMembersOf(zones, {}, true, random);
        Check(gang >= 7 && gang <= 14, "gang cheat selects native eight gangs");
    }
}
}
int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behavior();
    if (argc == 3) PopOracle(argv[1], argv[2]);
    std::cout << "popcycle failures=" << failures << '\n';
    return failures ? 1 : 0;
}

#include "PopulationTest.h"
using namespace population_test;
namespace {
void CompareState(std::istream& input, const sa::PopCycleState& s, const sa::TheZones& zones) {
    for (float value : {s.otherCars, s.copCars, s.gangCars, s.dealerCars, s.otherPeds, s.copPeds,
                        s.gangPeds, s.dealerPeds, s.percOther, s.percCops, s.percGangs,
                        s.percDealers, s.dodgyness, s.riotLighting}) {
        unsigned expected{};
        input >> expected;
        if (std::bit_cast<unsigned>(value) != expected && failures < 10)
            std::cerr << "state actual=" << std::bit_cast<unsigned>(value)
                      << " expected=" << expected << '\n';
        Check(std::bit_cast<unsigned>(value) == expected, "native state float bits");
    }
    Check(s.timeIndex == unsigned(Int(input)), "native time index");
    Check(s.weekIndex == unsigned(Int(input)), "native week index");
    Check(s.zoneType == unsigned(Int(input)), "native retained zone type");
    Check(s.gangArea == bool(Int(input)), "native gang area");
    Check(zones.GetZoneInfo(0)->dealerDensity == Int(input), "native dealer density");
}
void Update(std::istream& input, sa::PopCycle& cycle, sa::TheZones& zones, sa::PopCycleInputs& in) {
    unsigned seed{};
    input >> seed >> in.hour >> in.weekday;
    in.playerPosition.z = Float(input);
    in.rain = Float(input);
    in.dayNightBalance = Float(input);
    input >> in.riots >> in.gangWarsActive >> in.taxiMission >> in.frenzy >> in.now >> in.previous;
    Info(input, *zones.GetZoneInfo(0));
    sa::CrtRandom random(seed);
    Check(cycle.Update(zones, in, random), "native update succeeds");
    CompareState(input, cycle.State(), zones);
    Check(random.Next() == Int(input), "native update random consumption");
}
void Selection(std::istream& input, const sa::PopCycle& cycle, const sa::TheZones& zones,
               const sa::PopulationGroups& groups, float rain) {
    unsigned seed{};
    sa::PedSelectionInputs in;
    input >> seed >> in.worldZone >> in.counts.dealers >> in.counts.cops >>
        in.counts.civilianFemale >> in.counts.civilianMale;
    for (auto& count : in.counts.gangs)
        input >> count;
    bool interior{};
    input >> in.policeStation >> in.onlyGangs >> in.dontCreateGangs >> in.dontCreateCops >>
        in.noGangs >> in.noCops >> in.gangWarActive >> in.gangsControlStreets >> interior;
    in.civilian.currentArea = interior;
    in.civilian.rain = rain;
    for (auto& slot : in.civilian.loadedPeds)
        input >> slot;
    sa::CrtRandom random(seed);
    const auto result = cycle.FindNewPedType(zones, groups, in, random);
    Check(result.success == bool(Int(input)), "native ped success");
    Check(result.type == Int(input), "native selected ped type");
    Check(result.model == Int(input), "native selected ped model");
    Check(random.Next() == Int(input), "native ped random consumption");
}
void Car(std::istream& input, const sa::PopCycle& cycle, const sa::TheZones& zones,
         const sa::PopulationGroups& groups) {
    unsigned seed{};
    sa::CarSelectionInputs in;
    input >> seed >> in.emptyStreets >> in.gangsControlStreets >> in.dontCreateGangs >>
        in.dontCreateCops >> in.gangWarActive;
    std::array<int, 23> cars;
    for (int& id : cars)
        input >> id;
    in.loadedCars = cars;
    std::vector<int> gangPool(Int(input));
    for (auto& id : gangPool)
        input >> id;
    in.loadedGangCars.fill(gangPool);
    sa::CrtRandom random(seed);
    const auto result = cycle.ChooseCarModel(zones, groups, in, random);
    Check(result.type == Int(input), "native car category");
    Check(result.model == Int(input), "native car model");
    Check(random.Next() == Int(input), "native car random consumption");
}
std::string Decode(const std::string& hex) {
    std::string output;
    for (unsigned i = 0; i < hex.size(); i += 2)
        output += char(std::stoi(hex.substr(i, 2), nullptr, 16));
    return output;
}
}

namespace population_test {
void PopOracle(const std::filesystem::path& fixture, const std::filesystem::path& data) {
    sa::PopCycle cycle;
    sa::TheZones zones;
    sa::PopulationGroups groups;
    std::vector<sa::PopulationModel> models;
    sa::PopCycleInputs in;
    Check(cycle.Load(Read(data / "popcycle.dat")), "real popcycle loads");
    bool loaded = false;
    std::istringstream file(Read(fixture));
    std::string line;
    while (std::getline(file, line)) {
        ++operation;
        std::istringstream row(line);
        char tag{};
        row >> tag;
        if (tag == 'M') {
            sa::PopulationModel m;
            row >> m.id >> m.name >> m.pedType >> m.pedStat >> m.animGroup >> m.race;
            m.references = std::int16_t(Int(row));
            m.frequency = std::int16_t(Int(row));
            m.vehicleClass = std::int8_t(Int(row));
            m.timesUsed = std::int8_t(Int(row));
            row >> m.loaded >> m.onFootEligible >> m.attractorAllowed;
            models.push_back(m);
        } else if (tag == 'T') {
            const auto time = Int(row), week = Int(row), zone = Int(row);
            const auto* e = cycle.Entry(time, week, zone);
            for (unsigned value : {e->maxPeds, e->maxCars, e->dealers, e->gangs, e->cops, e->other})
                Check(value == unsigned(Int(row)), "native table scalar");
            for (auto weight : e->groups)
                Check(weight == Int(row), "native normalized group weight");
        } else if (tag == 'L') {
            std::string hex;
            row >> hex;
            Check(cycle.Load(Decode(hex)), "synthetic popcycle loads");
        } else {
            if (!loaded) {
                Check(groups.SetModels(models) && groups.LoadPedGroups(Read(data / "pedgrp.dat")) &&
                          groups.LoadCarGroups(Read(data / "cargrp.dat")),
                      "population registry loads");
                loaded = true;
            }
            if (tag == 'U') Update(row, cycle, zones, in);
            else if (tag == 'R' || tag == 'G') {
                unsigned seed{};
                row >> seed;
                sa::CrtRandom random(seed);
                int result;
                if (tag == 'R') result = cycle.PickARandomGroupOfOtherPeds(zones, random);
                else {
                    const bool cheat = bool(Int(row));
                    sa::PopulationCounts counts;
                    for (auto& count : counts.gangs)
                        row >> count;
                    result = cycle.PickGangToCreateMembersOf(zones, counts, cheat, random);
                }
                Check(result == Int(row), "native chosen group/gang");
                Check(random.Next() == Int(row), "native group/gang random consumption");
            } else if (tag == 'A') {
                const auto model = Int(row), world = Int(row), expected = Int(row);
                Check(cycle.IsPedAppropriateForCurrentZone(model, world, groups, zones) ==
                          bool(expected),
                      "native zone appropriateness");
            } else if (tag == 'F') Selection(row, cycle, zones, groups, in.rain);
            else if (tag == 'V') Car(row, cycle, zones, groups);
            else Check(false, "unknown fixture tag");
        }
        Check(!row.fail(), "fixture row parses");
    }
    Check(operation > 6000, "full popcycle oracle exercised");
}
}

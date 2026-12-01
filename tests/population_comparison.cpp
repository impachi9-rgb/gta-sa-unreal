#include "PopulationTest.h"
using namespace population_test;
namespace {
sa::PopulationModel Model(std::istream& row) {
    sa::PopulationModel m;
    row >> m.id >> m.name >> m.pedType >> m.pedStat >> m.animGroup >> m.race;
    m.references = std::int16_t(Int(row));
    m.frequency = std::int16_t(Int(row));
    m.vehicleClass = std::int8_t(Int(row));
    m.timesUsed = std::int8_t(Int(row));
    row >> m.loaded >> m.onFootEligible >> m.attractorAllowed;
    return m;
}
void Civilian(std::istream& row, sa::PopulationGroups& groups) {
    sa::CivilianOccupationInputs in;
    row >> in.currentArea >> in.interiorPedBudget;
    in.rain = Float(row);
    const int races = Int(row);
    row >> in.zoneStreamingAllowed >> in.mustBeMale >> in.mustBeFemale >> in.animGroup >>
        in.excludedModel >> in.compatibleStat >> in.onlyOnFoot >> in.testUsedOccupations >>
        in.atAttractor;
    for (auto& id : in.loadedPeds)
        row >> id;
    sa::TheZones zones;
    zones.GetZoneInfo(0)->raceFlags = std::uint8_t(races);
    sa::PopCycle cycle;
    sa::CrtRandom random;
    cycle.Update(zones, {}, random);
    Check(groups.ChooseCivilianOccupation(in, cycle, zones) == Int(row),
          "native civilian occupation");
}
void Cars(std::istream& row, const sa::PopulationGroups& groups) {
    unsigned seed{};
    bool many{}, normal{};
    int limit{}, count{};
    row >> seed >> many >> normal >> limit >> count;
    std::vector<int> cars(count);
    for (auto& id : cars)
        row >> id;
    sa::CrtRandom random(seed);
    Check(groups.PickRandomCar(cars, many, normal, random) == Int(row), "native weighted car");
    Check(random.Next() == Int(row), "native weighted car random consumption");
    Check(groups.PickLeastUsedCar(cars, limit) == Int(row), "native least used car");
}
void Police(std::istream& row, const sa::PopulationGroups& groups) {
    unsigned seed{};
    sa::PoliceCarInputs in;
    row >> seed >> in.currentLevel >> in.swatRequired >> in.fbiRequired >> in.armyRequired >>
        in.copBikeLoaded >> in.ignoreCopBike;
    sa::CrtRandom random(seed);
    Check(groups.ChoosePoliceCarModel(in, random) == Int(row), "native police model");
    Check(random.Next() == Int(row), "native police random consumption");
    Check(groups.GetDefaultCopCarModel(in) == Int(row), "native default police model");
}
void GroupSnapshot(std::istream& row, char tag, const sa::PopulationGroups& groups) {
    const unsigned index = unsigned(Int(row));
    if (tag == 'P') {
        const auto& group = *groups.PedGroup(index);
        Check(group.count == Int(row), "native ped count");
        for (auto id : group.models)
            Check(id == Int(row), "native ped group slot");
    } else {
        const auto& group = *groups.CarGroup(index);
        Check(group.count == Int(row), "native car count");
        for (auto id : group.models)
            Check(id == Int(row), "native car group slot");
    }
}
void GroupQuery(std::istream& row, char tag, const sa::PopulationGroups& groups) {
    unsigned seed{};
    row >> seed;
    sa::CrtRandom random(seed);
    int result{};
    if (tag == 'G') {
        const auto gang = Int(row), world = Int(row), over = Int(row);
        result = groups.ChooseGangOccupation(gang, world, bool(over), random);
    } else result = groups.ChooseCarModelToLoad(unsigned(Int(row)), random);
    Check(result == Int(row), "native gang/car group selection");
    Check(random.Next() == Int(row), "native gang/car selection random consumption");
}
std::string Decode(const std::string& hex) {
    std::string output;
    for (unsigned i = 0; i < hex.size(); i += 2)
        output += char(std::stoi(hex.substr(i, 2), nullptr, 16));
    return output;
}
}

namespace population_test {
void GroupsOracle(const std::filesystem::path& fixture, const std::filesystem::path& data) {
    sa::PopulationGroups groups;
    std::vector<sa::PopulationModel> models;
    std::istringstream file(Read(fixture));
    std::string line;
    bool loaded = false;
    while (std::getline(file, line)) {
        ++operation;
        std::istringstream row(line);
        char tag{};
        row >> tag;
        if (tag == 'M') models.push_back(Model(row));
        else {
            if (!loaded) {
                Check(groups.SetModels(models) && groups.LoadPedGroups(Read(data / "pedgrp.dat")) &&
                          groups.LoadCarGroups(Read(data / "cargrp.dat")),
                      "real population groups load");
                loaded = true;
            }
            if (tag == 'P' || tag == 'C') GroupSnapshot(row, tag, groups);
            else if (tag == 'm') {
                const auto m = Model(row);
                auto* target = groups.Model(m.id);
                Check(target != nullptr, "metadata model exists");
                if (target) *target = m;
            } else if (tag == 'b') {
                auto* model = groups.Model(Int(row));
                row >> model->suppressed >> model->blocked >> model->phasedOut;
            } else if (tag == 'O') Civilian(row, groups);
            else if (tag == 'G' || tag == 'D') GroupQuery(row, tag, groups);
            else if (tag == 'W') Cars(row, groups);
            else if (tag == 'Q') Police(row, groups);
            else if (tag == 'H') {
                const auto first = Int(row), second = Int(row), expected = Int(row);
                Check(groups.ArePedStatsCompatible(first, second) == bool(expected),
                      "native stat compatibility");
            } else if (tag == 'B') {
                const auto id = Int(row), group = Int(row), expected = Int(row);
                Check(groups.IsPedInGroup(id, group) == bool(expected), "native group membership");
            } else if (tag == 'L') {
                const bool pedestrians = bool(Int(row));
                std::string hex;
                row >> hex;
                const auto text = Decode(hex);
                Check(pedestrians ? groups.LoadPedGroups(text) : groups.LoadCarGroups(text),
                      "native partial reload");
            } else Check(false, "unknown fixture tag");
        }
        Check(!row.fail(), "fixture row parses");
    }
    Check(operation > 20000, "full population oracle exercised");
}
}

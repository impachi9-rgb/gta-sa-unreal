#include "ExeTablesForTests.h"
#include "PopulationTest.h"
using namespace population_test;
namespace {
void Behavior() {
    sa::PopulationGroups groups;
    std::vector<sa::PopulationModel> models;
    for (int i : {10, 11, 12, 280, 283, 284, 285, 286, 287, 427, 432, 433, 490, 523, 596, 599}) {
        sa::PopulationModel m;
        m.name = "model" + std::to_string(i);
        m.id = i;
        m.loaded = true;
        models.push_back(m);
    }
    Check(groups.SetModels(models) && groups.FindModel("MODEL10") == 10, "explicit model registry");
    Check(groups.LoadPedGroups("# head\nunknown\nmodel10, unknown model11 # comment\nmodel12\n") &&
              groups.PedGroup(0)->count == 0 && groups.PedGroup(1)->count == 2,
          "ped rows advance even when every name is unknown");
    Check(groups.LoadCarGroups("unknown\nmodel10 model11\nmodel12\n") &&
              groups.CarGroup(0)->count == 2 && groups.CarGroup(1)->models[0] == 12,
          "empty car rows do not advance");
    Check(groups.LoadCarGroups("model11\n") && groups.CarGroup(1)->models[0] == 12 &&
              groups.CarGroup(0)->models[1] == 2000,
          "reload retains later groups and pads active rows");
    std::string row;
    for (int i = 0; i < 23; ++i)
        row += "unknown ";
    row += "model12\nmodel10\n";
    Check(groups.LoadCarGroups(row) && groups.CarGroup(0)->models[0] == 10,
          "unknown tokens consume native row capacity");
    Check(groups.TranslatePedGroup(17, 2) == 41 && groups.TranslatePedGroup(28, 1) == 52 &&
              groups.TranslatePedGroup(33, 0) == -1,
          "translation table and bounds");
    Check(!groups.ArePedStatsCompatible(0, 14) && !groups.ArePedStatsCompatible(14, 0) &&
              !groups.ArePedStatsCompatible(18, 14) && groups.ArePedStatsCompatible(14, 18) &&
              groups.ArePedStatsCompatible(18, 24),
          "native stats check is asymmetric");
    sa::PopCycle cycle;
    sa::TheZones zones;
    sa::CrtRandom random;
    cycle.Load(Table());
    cycle.Update(zones, {}, random);
    sa::CivilianOccupationInputs civilian;
    civilian.loadedPeds = {10, 11, 12, -1, -1, -1, -1, -1};
    groups.Model(10)->references = 1;
    Check(groups.ChooseCivilianOccupation(civilian, cycle, zones) == 11,
          "lower references win before slot order");
    groups.Model(11)->references = 4;
    groups.Model(12)->loaded = false;
    civilian.excludedModel = 10;
    Check(groups.ChooseCivilianOccupation(civilian, cycle, zones) == -1,
          "three passes exclude reference four");
    civilian.testUsedOccupations = false;
    Check(groups.ChooseCivilianOccupation(civilian, cycle, zones) == 11,
          "false test flag expands to seven passes");
    groups.Model(11)->pedStat = 38;
    civilian.rain = 0.1f;
    Check(groups.ChooseCivilianOccupation(civilian, cycle, zones) == 7,
          "rain excludes sunbathers; fallback seven");
    sa::PoliceCarInputs police;
    Check(groups.GetDefaultCopCarModel(police) == 599, "countryside cop pair");
    police.copBikeLoaded = true;
    Check(groups.GetDefaultCopCarModel(police) == 523, "loaded bike preference");
    police.ignoreCopBike = true;
    police.fbiRequired = true;
    Check(groups.ChoosePoliceCarModel(police, random) == 490, "FBI loaded pair");
    std::array cars{10, 11};
    groups.Model(10)->frequency = 0;
    groups.Model(11)->frequency = 1;
    groups.Model(11)->blocked = true;
    Check(groups.PickRandomCar(cars, false, false, random) == 10,
          "inclusive native boundary allows zero-weight first candidate");
    std::array blockedCars{11};
    Check(groups.PickRandomCar(blockedCars, false, false, random) == -1,
          "weighted retries reject blocked model");
    groups.Model(11)->blocked = false;
    groups.Model(10)->references = 1;
    Check(groups.PickLeastUsedCar(cars, 1) == 10, "least used prioritizes references");
}
}
int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behavior();
    if (argc == 3) GroupsOracle(argv[1], argv[2]);
    std::cout << "population groups failures=" << failures << '\n';
    return failures ? 1 : 0;
}

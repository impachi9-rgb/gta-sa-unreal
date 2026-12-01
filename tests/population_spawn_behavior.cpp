#include "Population.h"

#include <algorithm>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

// Expectations from CPopulation::AddToPopulation (0x614720), CPathFind::GeneratePedCreationCoors
// (0x44E790) and TakeWidthIntoAccountForCoors (0x44DA30) in the gta_sa.exe 1.0 US disassembly,
// and CPopulation::ManagePed / PedCreationDistMultiplier (gta-reversed). SA_CONTENT (the
// converted content folder) enables the checks on the real path nodes.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

void Budget() {
    Check(sa::Population::PedCreationDistMultiplier(-1.0f) == 1.0f, "on foot the creation distances are unscaled");
    Check(sa::Population::PedCreationDistMultiplier(0.3f) == 1.2f, "speed 0.3 -> 1.2");
    Check(sa::Population::PedCreationDistMultiplier(2.0f) == 1.5f, "the multiplier stops at 1.5");
    sa::PopCycleState cycle;
    cycle.otherPeds = 10;
    cycle.copPeds = 2;
    cycle.gangPeds = 3;
    cycle.dealerPeds = 1;
    Check(sa::Population::PedBudget(cycle, 0, false, 1.0f) == 16.0f, "the popcycle sum below 25 is the budget");
    cycle.otherPeds = 40;
    Check(sa::Population::PedBudget(cycle, 0, false, 1.0f) == 25.0f, "MaxNumberOfPedsInUse caps it at 25");
    Check(sa::Population::PedBudget(cycle, 0, true, 1.0f) == 0.6f * 25.0f, "CCullZones::FewerPeds: x 0.6");
    Check(sa::Population::PedBudget(cycle, 5, false, 1.0f) == 40.0f, "interiors use NumberOfPedsInUseInterior");
}

void ManagePed() {
    sa::Population population;
    sa::PopulationInputs in;
    in.timeInMs = 1000;
    sa::PopulationPed ped;
    ped.pedType = 4;
    ped.position = {60, 0, 0};
    Check(!population.ManagePed(ped, in), "an off-screen ped beyond 54.5 m is removed");
    ped.onScreen = true;
    Check(population.ManagePed(ped, in) && ped.fadeOut, "an on-screen one fades out instead");
    ped = {};
    ped.pedType = 7;
    ped.position = {80, 0, 0};
    ped.timeTillWeNeedThisPed = 5000;
    Check(population.ManagePed(ped, in), "gang peds count 30 m closer");
    ped = {};
    ped.position = {20, 0, 0};
    Check(population.ManagePed(ped, in) && ped.timeTillWeNeedThisPed == 5000, "near peds are needed for 4 s more");
    ped.pedType = 6;
    population.ManagePed(ped, in);
    Check(ped.timeTillWeNeedThisPed == 11000, "cops for 10 s");
    ped = {};
    ped.position = {40, 0, 0};
    ped.timeTillWeNeedThisPed = 500;
    Check(!population.ManagePed(ped, in), "an unneeded off-screen ped between 25 and 54.5 m goes");
    in.cameraLookingAround = true;
    Check(population.ManagePed(ped, in), "unless the camera looks around");
}

// Every ped of the population holds a reference to its model, as the exe's CPed does through
// CEntity::CreateRwObject / DeleteRwObject; ChooseCivilianOccupation (0x612F90) prefers the
// loaded models with the fewest references, so without them it picks the same model each time.
void ModelReferences() {
    std::vector<sa::PopulationModel> models;
    for (int id = 10; id < 14; ++id) {
        sa::PopulationModel model;
        model.id = id;
        model.name = "model" + std::to_string(id);
        model.pedType = 4;
        model.loaded = true;
        models.push_back(model);
    }
    sa::PopulationGroups groups;
    Check(groups.SetModels(models), "the test models load");
    sa::TheZones zones;
    sa::PopCycle cycle;
    sa::CrtRandom random;
    cycle.Update(zones, {}, random);
    sa::CivilianOccupationInputs in;
    for (int i = 0; i < 4; ++i) {
        in.loadedPeds[static_cast<std::size_t>(i)] = 10 + i;
    }
    std::vector<int> picks;
    for (int i = 0; i < 8; ++i) {
        const int id = groups.ChooseCivilianOccupation(in, cycle, zones);
        picks.push_back(id);
        if (auto* model = groups.Model(id)) {
            ++model->references;
        }
    }
    Check(picks == std::vector<int>{10, 11, 12, 13, 10, 11, 12, 13},
          "referenced models spread the civilians over the loaded slots");

    sa::Population population;
    population.SetGenerationCountdown(0);
    sa::PopulationPed ped;
    ped.model = 11;
    ped.pedType = 4;
    ped.position = {100, 0, 0};
    population.Peds().push_back(ped);
    sa::PopulationInputs inputs;
    inputs.dontCreateCivilians = true;
    const sa::PathFind paths;
    population.Update(inputs, cycle, zones, groups, paths, {}, random);
    Check(population.Peds().empty() && groups.Model(11)->references == 1,
          "a removed ped releases its model reference");

    // The ReducedTraffic cheat (0x614783): AddToPopulation creates nobody and draws nothing.
    sa::PopulationInputs ghost;
    ghost.reducedTraffic = true;
    const sa::CrtRandom before = random;
    Check(population.Update(ghost, cycle, zones, groups, paths, {}, random).empty() && random.Next() == sa::CrtRandom(before).Next(),
          "ReducedTraffic: no ped and no rand()");
}

void ThemedPedSlots() {
    // CStreaming::StreamPedsIntoRandomSlots (0x15703E0): >= 0 takes the slot, -2 empties it,
    // -1 keeps it.
    sa::PedStreaming streaming;
    streaming.pedsLoaded = {7, 8, -1, 9, 10, -1, -1, 11};
    streaming.numPedsLoaded = 5;
    const auto requests = streaming.StreamPedsIntoRandomSlots({82, 83, 84, -2, -1, -2, -1, -2});
    Check(requests == std::vector<std::int32_t>{82, 83, 84}, "ElvisLives requests its three models");
    Check(streaming.pedsLoaded == std::array<std::int32_t, 8>{82, 83, 84, -1, 10, -1, -1, -1} &&
              streaming.numPedsLoaded == 4,
          "the slots after ElvisLives");
    sa::PopCycle cycle;
    sa::TheZones zones;
    sa::PopulationGroups groups;
    sa::CrtRandom random(1);
    Check(streaming.StreamZoneModels(cycle, zones, groups, 0, random, true).empty() &&
              streaming.pedsLoaded[0] == 82,
          "a themed-ped cheat stops the zone streaming (0x40A575)");
}

// CWorld::ClearExcitingStuffFromArea (0x56A0D0): 2D distance, strictly inside, height ignored;
// a ped of the player's group stays; a cutscene stops creation (0x61673B).
void ClearArea() {
    std::vector<sa::PopulationModel> models(1);
    models[0].id = 20;
    models[0].name = "model20";
    models[0].pedType = 4;
    models[0].loaded = true;
    sa::PopulationGroups groups;
    Check(groups.SetModels(models), "the clear-area model loads");
    Check(sa::IsInClearAreaRadius({3, 4, 500}, {0, 0, 0}, 5.01f), "the height does not count");
    Check(!sa::IsInClearAreaRadius({3, 4, 0}, {0, 0, 0}, 5.0f), "exactly on the radius stays");
    Check(!sa::IsInClearAreaRadius({0, 0, 0}, {0, 0, 0}, std::nanf("")), "a NaN radius clears nothing");
    sa::Population population;
    for (const sa::Vector3& at : {sa::Vector3{1, 1, 0}, sa::Vector3{10, 0, 0}, sa::Vector3{0, 2, 0}, sa::Vector3{60, 0, 0}}) {
        sa::PopulationPed ped;
        ped.model = 20;
        ped.position = at;
        population.Peds().push_back(ped);
        ++groups.Model(20)->references;
    }
    population.Peds()[0].id = 1;
    population.Peds()[1].id = 2;
    population.Peds()[2].id = 3;
    population.Peds()[3].id = 4;
    const auto cleared = population.ClearArea({0, 0, 0}, 50.0f, groups,
        [](const sa::PopulationPed& ped) { return ped.id == 3; });
    const auto removed = population.TakeRemoved();
    Check(cleared == 2 && removed == std::vector<std::int32_t>{1, 2}, "the peds inside go, the follower and the far one stay");
    Check(population.Peds().size() == 2 && groups.Model(20)->references == 2, "cleared peds release their model");

    sa::TheZones zones;
    sa::PopCycle cycle;
    sa::CrtRandom random;
    sa::PopulationInputs inputs;
    inputs.cutscene = true;
    const sa::PathFind paths;
    population.SetGenerationCountdown(0);
    Check(population.Update(inputs, cycle, zones, groups, paths, {}, random).empty(), "no ped is made while a cutscene is processing");
}

// CPopulation::Update (0x616650): Initialise leaves a countdown of 5; while it runs nothing is
// added and nothing drawn; when it ends GeneratePedsAtStartOfGame (0x615C90) runs.
void StartGeneration() {
    sa::Population population;
    Check(population.GenerationCountdown() == 5, "Initialise sets the start countdown to 5");
    sa::TheZones zones;
    sa::PopCycle cycle;
    sa::PopulationGroups groups;
    const sa::PathFind paths;
    sa::CrtRandom random(7);
    sa::PopulationInputs inputs;
    inputs.currArea = 1; // NumberOfPedsInUseInterior: a budget without a popcycle
    for (int frame = 0; frame < 4; ++frame) {
        population.Update(inputs, cycle, zones, groups, paths, {}, random);
    }
    Check(population.GenerationCountdown() == 1 && random.State() == 7, "four frames count down without rand()");
    population.Update(inputs, cycle, zones, groups, paths, {}, random);
    Check(population.GenerationCountdown() == 0, "the fifth frame ends the countdown (GeneratePedsAtStartOfGame)");
    population.SetGenerationCountdown(10);
    Check(population.GenerationCountdown() == 10, "a resurrection restarts it with 10 frames");
}

bool LoadNodes(sa::PathFind& paths, const std::filesystem::path& content) {
    for (std::uint16_t area = 0; area < 64; ++area) {
        std::ifstream file(content / "paths" / ("nodes" + std::to_string(area) + ".dat"), std::ios::binary);
        if (!file) {
            return false;
        }
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        if (!paths.LoadPathFindData(area, bytes)) {
            return false;
        }
    }
    return true;
}

void RealNodes() {
    const char* content = std::getenv("SA_CONTENT");
    if (!content) {
        std::cout << "SA_CONTENT not set: real path node checks skipped\n";
        return;
    }
    sa::PathFind paths;
    if (!LoadNodes(paths, content)) {
        Check(false, "content path nodes load");
        return;
    }
    sa::PopulationWorld world;
    world.isSphereVisible = [](const sa::Vector3&, float) { return false; };
    world.groundZ = [](const sa::Vector3& point) { return std::optional<float>(point.z - 2.0f); };
    sa::CrtRandom random(7);
    int found = 0;
    for (int run = 0; run < 50; ++run) {
        const auto coors = sa::GeneratePedCreationCoors(paths, 2495.0f, -1685.0f, 42.5f, 50.5f, 15.0f, 25.0f, false,
                                                        world, random);
        if (!coors) {
            continue;
        }
        ++found;
        const float d = std::hypot(coors->position.x - 2495.0f, coors->position.y + 1685.0f);
        const auto* first = paths.GetPathNode(coors->first);
        const auto* second = paths.GetPathNode(coors->second);
        Check(d > 15.0f && d < 25.0f, "off-screen points lie in the 15..25 m ring");
        Check(first && second && coors->first.node >= paths.Areas()[coors->first.area].vehicleNodes,
              "the first node is a pedestrian node");
        if (first && second) {
            const auto a = first->Position(), b = second->Position();
            const auto f = coors->fraction;
            Check(std::fabs(coors->position.x - (b.x * f + a.x * (1 - f))) < 1e-3f, "the point lies on the link");
            float x = coors->position.x, y = coors->position.y;
            sa::TakeWidthIntoAccountForCoors(paths, coors->first, coors->second, 0x00F0, x, y);
            const int width = std::min(first->width, second->width);
            Check(x == coors->position.x + static_cast<float>(-7 * width) * 0.00775f &&
                      y == coors->position.y + static_cast<float>(8 * width) * 0.00775f,
                  "TakeWidthIntoAccountForCoors offsets by (rand & 15 - 7) and (rand >> 4 & 15 - 7) x width");
        }
    }
    Check(found > 10, "Grove Street has pedestrian nodes to spawn on");
    // A ground more than 3 m away ends the search at once.
    world.groundZ = [](const sa::Vector3& point) { return std::optional<float>(point.z + 10.0f); };
    bool failedOnGround = false;
    const auto none = sa::GeneratePedCreationCoors(paths, 2495.0f, -1685.0f, 42.5f, 50.5f, 15.0f, 25.0f, false,
                                                   world, random, &failedOnGround);
    Check(!none && failedOnGround, "a ground over 3 m from the node height fails the whole call");
}

}

void PedModels() {
    sa::PedStats stats;
    stats.LoadPedStats("STAT_COWARD 1 2 3 4 5 6 7 8 9 10\nSTAT_STREET_GIRL 1 2 3 4 5 6 7 8 9 10\n");
    std::vector<sa::PopulationModel> models;
    sa::LoadPedModels("peds\n"
                      "9, BFORI, BFORI, CIVFEMALE, STAT_COWARD, woman, 120C,0, man,7,3,PED_TYPE_GEN,V,V\n"
                      "10, WMOST, WMOST, CIVMALE, STAT_STREET_GIRL, man, 0003,0, null,9,3,PED_TYPE_GEN,V,V\n"
                      "end\n",
                      stats, models);
    Check(models.size() == 2 && models[0].id == 9 && models[0].name == "BFORI", "peds lines");
    Check(models[0].pedType == 5 && models[1].pedType == 4, "CIVFEMALE and CIVMALE ped types");
    Check(models[0].pedStat == 0 && models[1].pedStat == 1, "ped stats by name");
    Check(models[0].onFootEligible && !models[1].onFootEligible, "cars-can-drive bit 0x1000 marks peds that walk");
    Check(models[0].race == 1 && models[1].race == 2, "FindPedRaceFromName: B black, W white");
}

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// Bug 38: many identical passers-by in one place. CPopulation run for five minutes at a spot
// with the real data (the zones, popcycle.dat, pedgrp.dat, PEDS.IDE and the path nodes), the
// streamed models loading at once, the player moving along a 150 m line at 4 m/s. Prints the
// models created per minute; checks that the civilians spread over the ped slots and that the
// zone's gang members stream in.
// gang < 0: no gang. Otherwise the info zone at the spot gets that gang at strength 40, as
// main.scm's SET_ZONE_GANG_STRENGTH would set it (the test does not run the script; 40 is an
// assumed value, not the script's).
void RealPopulationAt(const std::filesystem::path& content, const sa::PathFind& paths, const char* name,
                      float x, float y, float z, int gang) {
    const bool expectGangs = gang >= 0;
    sa::TheZones zones;
    zones.Init();
    zones.LoadZonesFromIpl(ReadText(content / "data" / "map.zon"));
    zones.LoadZonesFromIpl(ReadText(content / "data" / "info.zon"));
    zones.InitZonesPopulationSettings();
    if (gang >= 0) {
        unsigned index = 0;
        if (zones.GetZoneInfo(sa::Vector3{x, y, z}, &index)) {
            zones.GetZoneInfo(index)->gangDensity[static_cast<std::size_t>(gang)] = 40;
        }
    }
    sa::PopCycle cycle;
    sa::PedStats stats;
    std::vector<sa::PopulationModel> models;
    sa::PopulationGroups groups;
    if (!cycle.Load(ReadText(content / "data" / "popcycle.dat")) ||
        !stats.LoadPedStats(ReadText(content / "data" / "pedstats.dat"))) {
        Check(false, "popcycle.dat and pedstats.dat load");
        return;
    }
    sa::LoadPedModels(ReadText(content / "maps" / "PEDS.IDE"), stats, models);
    if (!groups.SetModels(models) || !groups.LoadPedGroups(ReadText(content / "data" / "pedgrp.dat"))) {
        Check(false, "the ped models and pedgrp.dat load");
        return;
    }
    sa::PedStreaming streaming;
    sa::Population population;
    sa::CrtRandom random(38);
    sa::PopulationWorld world;
    world.isSphereVisible = [](const sa::Vector3&, float) { return false; };
    world.groundZ = [](const sa::Vector3& point) { return std::optional<float>(point.z - 2.0f); };
    std::uint32_t previous = 0;
    std::map<int, int> minute;
    int worstCivilians = 0, worstSameModel = 0, gangSpawns = 0, spawns = 0;
    std::cout << name << ":\n";
    for (int step = 1; step <= 30 * 300; ++step) {
        const std::uint32_t now = static_cast<std::uint32_t>(step) * 33u;
        const float along = std::fmod(static_cast<float>(step) * (4.0f / 30.0f), 300.0f);
        const sa::Vector3 centre{x + (along < 150.0f ? along : 300.0f - along), y, z};
        auto requests = streaming.StreamZoneModelsGangs(cycle, zones, groups, false);
        for (int id : streaming.StreamZoneModels(cycle, zones, groups, 0, random)) {
            requests.push_back(id);
        }
        for (int id : requests) {
            if (auto* model = groups.Model(id)) {
                model->loaded = true;
                model->hasRenderObject = true;
            }
        }
        sa::ZoneUpdateInputs zoneInputs;
        zoneInputs.playerPosition = centre;
        zoneInputs.timeInMilliseconds = now;
        zones.Update(zoneInputs);
        sa::PopCycleInputs cycleInputs;
        cycleInputs.playerPosition = centre;
        cycleInputs.now = now;
        cycleInputs.previous = previous;
        cycleInputs.hour = 10;
        cycleInputs.weekday = 1;
        cycle.Update(zones, cycleInputs, random);
        previous = now;
        sa::PopulationInputs in;
        in.playerCentre = centre;
        in.timeInMs = now;
        for (const auto& ped : population.Peds()) {
            auto& counts = in.selection.counts;
            if (ped.pedType == 4) ++counts.civilianMale;
            else if (ped.pedType == 5) ++counts.civilianFemale;
            else if (ped.pedType == 6) ++counts.cops;
            else if (ped.pedType >= 7 && ped.pedType <= 16) ++counts.gangs[static_cast<std::size_t>(ped.pedType - 7)];
            else if (ped.pedType == 17) ++counts.dealers;
        }
        in.selection.civilian.loadedPeds = streaming.pedsLoaded;
        for (const auto& spawn : population.Update(in, cycle, zones, groups, paths, world, random)) {
            ++minute[spawn.model];
            ++spawns;
            if (spawn.pedType >= 7 && spawn.pedType <= 16) {
                ++gangSpawns;
            }
        }
        std::map<int, int> living;
        int civilians = 0;
        for (const auto& ped : population.Peds()) {
            if (ped.pedType == 4 || ped.pedType == 5) {
                ++living[ped.model];
                ++civilians;
            }
        }
        int same = 0;
        for (const auto& [model, count] : living) {
            same = std::max(same, count);
        }
        if (civilians > worstCivilians || (civilians == worstCivilians && same > worstSameModel)) {
            worstCivilians = civilians;
            worstSameModel = same;
        }
        if (step % (30 * 60) == 0) {
            std::cout << "  minute " << step / (30 * 60) << ", " << population.TotalPeds() << " peds, slots";
            for (int id : streaming.pedsLoaded) {
                std::cout << ' ' << id;
            }
            std::cout << ", gangs 0x" << std::hex << streaming.loadedGangs << std::dec << "; created:";
            for (const auto& [model, count] : minute) {
                const auto* info = groups.Model(model);
                std::cout << ' ' << (info ? info->name : "?") << 'x' << count;
            }
            std::cout << '\n';
            minute.clear();
        }
    }
    std::cout << "  most civilians at once " << worstCivilians << ", at most " << worstSameModel
              << " of one model; " << gangSpawns << " of " << spawns << " created were gang members\n";
    Check(spawns > 20, "the population creates peds at the spot");
    // ChooseCivilianOccupation hands out the least referenced slot first: with four or more
    // civilian models the living civilians differ.
    Check(worstSameModel * 2 <= worstCivilians + 2, "no single model makes up the crowd of civilians");
    if (expectGangs) {
        Check(streaming.loadedGangs != 0 && gangSpawns > 0, "the zone's gang members stream in and are created");
    }
}

void RealPopulation() {
    const char* content = std::getenv("SA_CONTENT");
    if (!content) {
        std::cout << "SA_CONTENT not set: real population checks skipped\n";
        return;
    }
    sa::PathFind paths;
    if (!LoadNodes(paths, content)) {
        Check(false, "content path nodes load");
        return;
    }
    RealPopulationAt(content, paths, "Glen Park", 1960.0f, -1190.0f, 20.0f, 0);
    RealPopulationAt(content, paths, "Grove Street", 2420.0f, -1680.0f, 13.5f, 1);
    RealPopulationAt(content, paths, "Downtown", 1450.0f, -1740.0f, 13.5f, -1);
}

int main() {
    ThemedPedSlots();
    PedModels();
    Budget();
    ManagePed();
    ModelReferences();
    ClearArea();
    StartGeneration();
    RealNodes();
    RealPopulation();
    if (failures) {
        std::cerr << failures << " population checks failed\n";
        return 1;
    }
    std::cout << "population spawn behaviour: all checks passed\n";
    return 0;
}

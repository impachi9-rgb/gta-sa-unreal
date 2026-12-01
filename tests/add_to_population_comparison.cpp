// CPopulation::AddToPopulation (0x614720) against the gta_sa.exe 1.0 US instructions: the fixture of
// tools/prepare_add_to_population_oracle.py holds each case, the calls the exe made (with their
// arguments as float bits) and its return value and next rand(). The port gets the same answers
// through AddToPopulationSteps and PopulationWorld and must make the same calls in the same order.
// PlaceGangMembers is not ported: for gang cases the calls are compared up to it, and the rand()
// state when it is called.
#include "Population.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::uint32_t B(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

struct Case {
    std::uint32_t seed{};
    std::int32_t total{};
    std::uint32_t cycle[4]{}, density{};
    int interior{}, fewer{};
    std::uint32_t centre[3]{}, ped[3]{};
    int inVehicle{};
    std::uint32_t speed[2]{};
    int dontCreate{}, reduced{}, wanted{}, hour{}, found{}, type{}, model{}, couple[2]{}, coors{};
    std::uint32_t position[3]{};
    int densities[2]{}, visible{}, clear{}, groundFound{};
    std::uint32_t ground{};
    int skateable{};
    std::uint32_t minDist{}, maxDist{}, minOff{}, maxOff{};
    std::vector<sa::PopulationModel> models;
};

Case ReadCase(std::istringstream& row) {
    Case c;
    row >> c.seed >> c.total;
    for (auto& v : c.cycle) row >> v;
    row >> c.density >> c.interior >> c.fewer;
    for (auto& v : c.centre) row >> v;
    for (auto& v : c.ped) row >> v;
    row >> c.inVehicle >> c.speed[0] >> c.speed[1] >> c.dontCreate >> c.reduced >> c.wanted >> c.hour >> c.found >>
        c.type >> c.model >> c.couple[0] >> c.couple[1] >> c.coors;
    for (auto& v : c.position) row >> v;
    row >> c.densities[0] >> c.densities[1] >> c.visible >> c.clear >> c.groundFound >> c.ground >> c.skateable >>
        c.minDist >> c.maxDist >> c.minOff >> c.maxOff;
    int id, loaded, type, stat;
    while (row >> id >> loaded >> type >> stat) {
        sa::PopulationModel model;
        model.id = id;
        model.name = "model" + std::to_string(id);
        model.pedType = type;
        model.pedStat = stat;
        model.loaded = loaded != 0;
        model.hasRenderObject = loaded != 0;
        c.models.push_back(model);
    }
    return c;
}

std::string Join(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& line : lines) out += "  " + line + "\n";
    return out;
}

}

int main(int argc, char** argv) {
    if (argc < 2 || std::string(argv[1]).empty()) {
        std::cout << "add_to_population_comparison: no fixture, skipped\n";
        return 0;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::cerr << "cannot open " << argv[1] << '\n';
        return 1;
    }
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) lines.push_back(line);
    int cases = 0, failures = 0, gangCases = 0, created = 0;
    for (std::size_t i = 0; i < lines.size();) {
        std::istringstream head(lines[i]);
        std::string tag;
        head >> tag;
        if (tag != "C") {
            std::cerr << "unexpected row " << lines[i] << '\n';
            return 1;
        }
        const Case c = ReadCase(head);
        ++i;
        std::vector<std::string> expected;
        std::string result;
        bool gang = false;
        std::uint32_t gangState = 0;
        for (; i < lines.size(); ++i) {
            std::istringstream row(lines[i]);
            row >> tag;
            if (tag == "C") break;
            if (tag == "R") {
                result = lines[i];
                ++i;
                break;
            }
            if (tag == "M") {
                std::uint32_t type, count, x, y, z;
                row >> type >> count >> x >> y >> z >> gangState;
                gang = true;
                continue;
            }
            if (tag == "L") {
                // IsPositionClearForPed(point, radius, maxNum): -1 is 0.75 m inside it (0x616860).
                std::uint32_t x, y, z, radius;
                row >> x >> y >> z >> radius;
                if (F(radius) == -1.0f) radius = B(0.75f);
                expected.push_back("L " + std::to_string(x) + ' ' + std::to_string(y) + ' ' + std::to_string(z) + ' ' +
                                   std::to_string(radius));
                continue;
            }
            expected.push_back(lines[i]);
        }
        ++cases;

        std::vector<std::string> actual;
        sa::PopulationGroups groups;
        if (!groups.SetModels(c.models)) {
            std::cerr << "models do not load\n";
            return 1;
        }
        sa::CrtRandom random(c.seed);
        std::uint32_t stateAfterWidth = 0;
        sa::AddToPopulationSteps steps;
        steps.findNewPedType = [&](bool noGangs, bool noCops) {
            actual.push_back("N " + std::to_string(noGangs ? 1 : 0) + ' ' + std::to_string(noCops ? 1 : 0));
            sa::PopulationSelection selection;
            selection.success = c.found != 0;
            selection.type = c.type;
            selection.model = c.model;
            return selection;
        };
        steps.chooseCoupleOccupations = [&] {
            actual.push_back("P");
            return std::pair<std::int32_t, std::int32_t>(c.couple[0], c.couple[1]);
        };
        steps.generateCoors = [&](float minDist, float maxDist, float minOff, float maxOff, bool allowSwitchedOff)
            -> std::optional<sa::PedCreationCoors> {
            actual.push_back("G " + std::to_string(B(minDist)) + ' ' + std::to_string(B(maxDist)) + ' ' +
                             std::to_string(B(minOff)) + ' ' + std::to_string(B(maxOff)) + ' ' +
                             std::to_string(allowSwitchedOff ? 1 : 0));
            if (!c.coors) return std::nullopt;
            sa::PedCreationCoors coors;
            coors.position = {F(c.position[0]), F(c.position[1]), F(c.position[2])};
            coors.first = {0, 3};
            coors.second = {1, 5};
            coors.fraction = 0.25f;
            return coors;
        };
        steps.nodeDensity = [&](sa::PathNodeAddress address) {
            return static_cast<unsigned>(address.area == 0 ? c.densities[0] : c.densities[1]);
        };
        steps.takeWidth = [&](sa::PathNodeAddress, sa::PathNodeAddress, std::uint16_t value, float&, float&) {
            actual.push_back("W " + std::to_string(value));
            stateAfterWidth = random.State();
        };
        sa::PopulationWorld world;
        world.pedColRadius = 0.0f; // the oracle's model has no CColModel: its radius reads 0
        world.isSphereVisible = [&](const sa::Vector3& p, float radius) {
            actual.push_back("V " + std::to_string(B(p.x)) + ' ' + std::to_string(B(p.y)) + ' ' +
                             std::to_string(B(p.z)) + ' ' + std::to_string(B(radius)));
            return c.visible != 0;
        };
        world.isPositionClearForPed = [&](const sa::Vector3& p, float radius) {
            actual.push_back("L " + std::to_string(B(p.x)) + ' ' + std::to_string(B(p.y)) + ' ' +
                             std::to_string(B(p.z)) + ' ' + std::to_string(B(radius)));
            return c.clear != 0;
        };
        world.groundZ = [&](const sa::Vector3& p) -> std::optional<float> {
            actual.push_back("Z " + std::to_string(B(p.x)) + ' ' + std::to_string(B(p.y)) + ' ' +
                             std::to_string(B(p.z)));
            if (!c.groundFound) return std::nullopt;
            return F(c.ground);
        };
        world.isSkateable = [&](const sa::Vector3& p) {
            actual.push_back("K " + std::to_string(B(p.x)) + ' ' + std::to_string(B(p.y)) + ' ' +
                             std::to_string(B(p.z)));
            return c.skateable != 0;
        };
        sa::PopulationInputs in;
        in.playerCentre = {F(c.centre[0]), F(c.centre[1]), F(c.centre[2])};
        in.playerPedPosition = {F(c.ped[0]), F(c.ped[1]), F(c.ped[2])};
        in.currArea = static_cast<std::uint8_t>(c.interior);
        if (c.inVehicle) {
            const float x = F(c.speed[0]), y = F(c.speed[1]);
            in.vehicleSpeed2D = std::sqrt(y * y + x * x);
        }
        in.pedDensityMultiplier = F(c.density);
        in.fewerPeds = c.fewer != 0;
        in.dontCreateCivilians = c.dontCreate != 0;
        in.reducedTraffic = c.reduced != 0;
        in.wantedLevel = c.wanted;
        in.hour = static_cast<std::uint8_t>(c.hour);
        in.extraPeds = static_cast<std::uint32_t>(c.total);
        sa::PopCycleState cycle;
        cycle.otherPeds = F(c.cycle[0]);
        cycle.copPeds = F(c.cycle[1]);
        cycle.gangPeds = F(c.cycle[2]);
        cycle.dealerPeds = F(c.cycle[3]);
        sa::Population population;
        std::vector<sa::PopulationSpawn> spawns;
        const bool below = population.AddToPopulation(in, cycle, F(c.minDist), F(c.maxDist), F(c.minOff), F(c.maxOff),
                                                      steps, groups, world, random, spawns);
        for (const auto& spawn : spawns) {
            actual.push_back("A " + std::to_string(spawn.pedType) + ' ' + std::to_string(spawn.model) + ' ' +
                             std::to_string(B(spawn.position.x)) + ' ' + std::to_string(B(spawn.position.y)) + ' ' +
                             std::to_string(B(spawn.position.z)));
        }
        created += static_cast<int>(spawns.size());
        // AddPed is pushed when the port makes the ped; the exe's 'A' follows the checks too, so
        // the order of the events is the same.
        bool same;
        if (gang) {
            ++gangCases;
            actual.resize(std::min(actual.size(), expected.size()));
            same = actual == expected && stateAfterWidth == gangState && below;
        } else {
            std::istringstream r(result);
            std::string t;
            int exeResult = 0;
            int exeNext = 0;
            r >> t >> exeResult >> exeNext;
            same = actual == expected && (below ? 1 : 0) == exeResult && random.Next() == exeNext;
        }
        if (!same) {
            if (++failures <= 10) {
                std::cerr << "case " << cases << " seed " << c.seed << " differs\n exe:\n" << Join(expected) << "  "
                          << result << "\n port:\n" << Join(actual) << "  R " << below << '\n';
            }
        }
    }
    std::cout << "add_to_population_comparison: " << cases << " cases (" << gangCases << " gang, " << created
              << " peds made), " << failures << " differ\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}

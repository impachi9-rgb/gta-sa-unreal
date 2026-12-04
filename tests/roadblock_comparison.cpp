// CRoadBlocks::CreateRoadBlockBetween2Points (0x4619C0) against gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_roadblock_oracle.py): the cars, wrecks and barriers of a block, bit for bit.
// Without a fixture: behaviour checks of the layout and of RoadBlockPedsForCar.
#include "RoadBlocks.h"
#include "Weather.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(std::uint32_t b) { float f; std::memcpy(&f, &b, 4); return f; }
std::uint32_t B(float f) { std::uint32_t b; std::memcpy(&b, &f, 4); return b; }

// The oracle's world (prepare_roadblock_oracle.py: clear_space, ground_found).
bool ClearSpace(const sa::Vector3& mn, const sa::Vector3& mx)
{
    const std::uint32_t h = B(mn.x) + 3u * B(mx.z) + B(mx.y);
    return ((h >> 5) & 7u) != 0;
}
bool GroundFound(float x, float y) { return (((B(x) ^ B(y)) >> 7) & 3u) != 0; }

std::string Hex(std::uint32_t v) { char s[16]; std::snprintf(s, sizeof s, "%x", v); return s; }
std::string MatrixHex(const sa::Matrix& m)
{
    std::string s;
    for (const sa::Vector3* v : {&m.right, &m.forward, &m.up, &m.position})
        s += Hex(B(v->x)) + " " + Hex(B(v->y)) + " " + Hex(B(v->z)) + " ";
    s.pop_back();
    return s;
}

int CompareFixture(const char* path)
{
    std::ifstream in(path);
    if (!in) { std::cerr << "no fixture " << path << "\n"; return 1; }
    int cases = 0;
    in >> cases;
    int failures = 0, entities = 0;
    for (int c = 0; c < cases; ++c) {
        std::uint32_t p[9];
        for (auto& v : p) in >> std::hex >> v;
        int gang, army, fbi, swat, def, riot;
        in >> std::dec >> gang >> army >> fbi >> swat >> def >> riot;
        std::uint32_t height, dz;
        std::string upz;
        int siren;
        std::uint32_t drop, time, seed;
        int boxes;
        in >> std::hex >> height >> dz >> upz >> std::dec >> siren >> std::hex >> drop >> time >> seed >> boxes;
        std::map<int, std::pair<sa::Vector3, sa::Vector3>> box;
        std::map<int, bool> loaded;
        for (int i = 0; i < boxes; ++i) {
            int model, isLoaded;
            std::uint32_t b[6];
            in >> std::dec >> model >> isLoaded;
            for (auto& v : b) in >> std::hex >> v;
            box[model] = {{F(b[0]), F(b[1]), F(b[2])}, {F(b[3]), F(b[4]), F(b[5])}};
            loaded[model] = isLoaded != 0;
        }
        std::uint32_t endSeed;
        int lines;
        in >> std::hex >> endSeed >> std::dec >> lines;
        std::string rest;
        std::getline(in, rest);
        std::vector<std::string> expected(lines);
        for (auto& l : expected) std::getline(in, l);

        sa::RoadBlockWorld world;
        world.playerCoors = {F(p[0]), F(p[1]), F(p[2])};
        world.armyRequired = army; world.fbiRequired = fbi; world.swatRequired = swat;
        world.defaultCopCarModel = def;
        world.riotRoadBlockCar = riot;
        world.timeInMs = time;
        world.barrierModel = 1459;
        world.wreckModel = 3593;
        world.modelLoaded = [&](std::int32_t m) { return loaded.count(m) && loaded[m]; };
        world.boundingBox = [&](std::int32_t m, sa::Vector3& mn, sa::Vector3& mx) {
            auto it = box.find(m);
            if (it == box.end()) return false;
            mn = it->second.first; mx = it->second.second;
            return true;
        };
        world.clearSpace = ClearSpace;
        world.heightAboveRoad = [&](std::int32_t) { return F(height); };
        world.placeOnRoadProperly = [&](std::int32_t, sa::Matrix& m) {
            m.position.z = m.position.z + F(dz);
            if (upz != "-") m.up.z = F(static_cast<std::uint32_t>(std::stoul(upz, nullptr, 16)));
        };
        world.usesSiren = [&](std::int32_t) { return siren != 0; };
        world.findGroundZ = [&](float x, float y, float z, bool& found) {
            found = GroundFound(x, y);
            return z - F(drop);
        };
        sa::CrtRandom random(seed);
        const sa::RoadBlockLayout layout = sa::RoadBlocks::CreateRoadBlockBetween2Points(
            {F(p[3]), F(p[4]), F(p[5])}, {F(p[6]), F(p[7]), F(p[8])}, gang != 0, world, random);
        std::vector<std::string> got;
        for (const sa::RoadBlockCar& car : layout.cars) {
            if (car.wreckObject) {
                got.push_back("W " + std::to_string(car.model) + " " + MatrixHex(car.matrix) + " " + Hex(car.objectEndOfLife));
                continue;
            }
            got.push_back("C " + std::to_string(car.model) + " " + MatrixHex(car.matrix) + " " + std::to_string(car.kept) +
                " " + std::to_string(car.siren) + " " + std::to_string(car.totalDamage) + " " + std::to_string(car.blownUp) +
                " " + std::to_string(car.numPeds) + " " + std::to_string(car.pedsPosition) + " " + Hex(car.keepUntil));
        }
        if (layout.deleteTempObjects)
            got.push_back("D " + Hex(B(layout.deleteCentre.x)) + " " + Hex(B(layout.deleteCentre.y)) + " " +
                Hex(B(layout.deleteCentre.z)) + " " + Hex(B(layout.deleteRadius)));
        for (const sa::Matrix& m : layout.barriers)
            got.push_back("B 1459 " + MatrixHex(m) + " " + Hex(layout.barrierEndOfLife));
        entities += lines;
        if (got != expected || random.State() != endSeed) {
            if (++failures <= 5) {
                std::cerr << "case " << c << ": seed " << Hex(random.State()) << " expected " << Hex(endSeed) << "\n";
                for (const auto& l : expected) std::cerr << "  exe  " << l << "\n";
                for (const auto& l : got) std::cerr << "  port " << l << "\n";
            }
        }
    }
    std::cout << "roadblock: " << cases - failures << "/" << cases << " cases, " << entities << " entities\n";
    return failures == 0 ? 0 : 1;
}

int Behaviour()
{
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { if (!ok) { ++failures; std::cerr << "FAIL " << what << "\n"; } };
    sa::RoadBlockWorld world;
    world.playerCoors = {0.0f, -40.0f, 0.0f};
    world.defaultCopCarModel = 596;
    world.barrierModel = 1459;
    world.modelLoaded = [](std::int32_t) { return true; };
    world.boundingBox = [](std::int32_t m, sa::Vector3& mn, sa::Vector3& mx) {
        if (m == 1459) { mn = {-0.9f, -0.1f, 0.0f}; mx = {0.9f, 0.1f, 1.0f}; }
        else { mn = {-1.2f, -2.6f, -0.8f}; mx = {1.2f, 2.6f, 1.0f}; }
        return true;
    };
    world.findGroundZ = [](float, float, float z, bool& found) { found = true; return z - 2.0f; };
    sa::CrtRandom random(7);
    const sa::RoadBlockLayout l = sa::RoadBlocks::CreateRoadBlockBetween2Points({-10, 0, 0}, {10, 0, 0}, false, world, random);
    check(l.built && l.model == 596, "police block uses the default cop car");
    check(l.numCars >= 3 && l.numCars <= 5, "a 20 m road holds 3 to 5 cars");
    check(static_cast<int>(l.cars.size()) == l.numCars, "every car finds space in an empty world");
    check(l.barriers.size() == 8, "eight barriers across 20 m");
    for (const auto& b : l.barriers) check(b.position.y < -4.0f, "barriers stand 5 m toward the player");
    world.armyRequired = true;
    const sa::RoadBlockLayout army = sa::RoadBlocks::CreateRoadBlockBetween2Points({-10, 0, 0}, {10, 0, 0}, false, world, random);
    check(army.model == 433, "army level: Barracks");
    for (const auto& c : army.cars) check(!c.facingPlayer, "Barracks are never turned toward the player");
    world.armyRequired = false;
    world.defaultCopCarModel = 523;
    check(!sa::RoadBlocks::CreateRoadBlockBetween2Points({-10, 0, 0}, {10, 0, 0}, false, world, random).built,
        "no block with the cop bike");
    const sa::Matrix identity{};
    const auto peds = sa::RoadBlocks::RoadBlockPedsForCar(427, identity, 2, 2, 5.0f, 5.0f);
    check(peds.size() == 2 && peds[0].copType == 2 && peds[0].model == 285 && !peds[0].crouchWhenShooting,
        "SWAT van facing the player: two standing SWAT");
    check(peds[0].position.x == -1.5f && peds[1].position.x == 1.5f, "facing: the van's peds stand at its sides");
    const auto cops = sa::RoadBlocks::RoadBlockPedsForCar(596, identity, 1, 0, 2.5f, 5.0f);
    check(cops.size() == 1 && cops[0].crouchWhenShooting && cops[0].position.x == -0.75f, "a car's cop crouches, scaled");
    std::cout << "roadblock behaviour: " << (failures ? "FAILED" : "ok") << "\n";
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv)
{
    int result = Behaviour();
    if (argc > 1)
        result |= CompareFixture(argv[1]);
    return result;
}

#include "CullZones.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// sa::CullZones against the CCullZones functions of gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_cullzones_exe_oracle.py): the stored zones after each scene, every query and
// Update's flags and wanted level. Argument: fixture file.
namespace {

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in), y = F(in), z = F(in);
    return {x, y, z};
}

std::string Words(const sa::CullZoneDefinition& d) {
    std::ostringstream out;
    out << d.cornerX << ' ' << d.cornerY << ' ' << d.vector1X << ' ' << d.vector1Y << ' ' << d.vector2X << ' '
        << d.vector2Y << ' ' << d.minimumZ << ' ' << d.maximumZ;
    return out.str();
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: cullzones_exe_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    auto zones = std::make_unique<sa::CullZones>();
    int cases = 0, failed = 0;
    std::string line;
    const auto fail = [&](const std::string& expected, const std::string& actual) {
        if (++failed <= 10) {
            std::cerr << expected << "\n  port: " << actual << '\n';
        }
    };
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        if (op == "reset") {
            zones = std::make_unique<sa::CullZones>();
        } else if (op == "add" || op == "tunnel" || op == "mirror") {
            const sa::Vector3 centre = V(in);
            const float v1x = F(in), v1y = F(in), minZ = F(in), v2x = F(in), v2y = F(in), maxZ = F(in);
            unsigned flags = 0;
            in >> flags;
            const auto word = static_cast<std::uint16_t>(flags);
            if (op == "add") {
                zones->AddCullZone(centre, v1x, v1y, minZ, v2x, v2y, maxZ, word);
            } else if (op == "tunnel") {
                zones->AddTunnelAttributeZone(centre, v1x, v1y, minZ, v2x, v2y, maxZ, word);
            } else {
                const float mirrorV = F(in), nx = F(in), ny = F(in), nz = F(in);
                zones->AddMirrorAttributeZone(centre, v1x, v1y, minZ, v2x, v2y, maxZ, word, mirrorV, nx, ny, nz);
            }
        } else if (op == "area") {
            const float x = F(in), y = F(in);
            std::array<std::array<float,2>,4> corners;
            for (auto& corner : corners) { corner[0] = F(in); corner[1] = F(in); }
            std::string equals;
            int expected{};
            in >> equals >> expected;
            const bool actual = sa::IsPointWithinArbitraryArea(x,y,corners);
            ++cases;
            if (actual != (expected != 0)) { fail(line,std::to_string(actual)); }
        } else if (op == "queries") {
            std::string equals;
            in >> equals;
            const std::array answers{zones->CamStairsForPlayer(),zones->Cam1stPersonForPlayer(),zones->NoPolice(),
                zones->PoliceAbandonCars(),zones->InRoomForAudio(),zones->FewerCars(),zones->DoINeedToLoadCollision(),
                zones->CamNoRain(),zones->PlayerNoRain()};
            for (const bool actual : answers) {
                int expected{};
                in >> expected;
                ++cases;
                if (actual != (expected != 0)) { fail(line,std::to_string(actual)); }
            }
        } else if (op == "init") {
            zones->Init();
        } else if (op == "attr" || op == "tun") {
            std::size_t index = 0;
            in >> index;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, 1);
            const auto list = op == "attr" ? zones->AttributeZones() : zones->TunnelZones();
            ++cases;
            const std::string actual = index < list.size()
                ? Words(list[index].definition) + ' ' + std::to_string(list[index].flags)
                : std::string("missing");
            if (actual != expected) {
                fail(line, actual);
            }
        } else if (op == "mir") {
            std::size_t index = 0;
            in >> index;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, 1);
            const auto list = zones->MirrorZones();
            ++cases;
            std::string actual = "missing";
            if (index < list.size()) {
                const sa::CullMirrorZone& m = list[index];
                std::ostringstream out;
                out << Words(m.definition) << ' ' << std::hex;
                out.width(8);
                out.fill('0');
                out << std::bit_cast<std::uint32_t>(m.mirrorV) << std::dec << ' ' << int(m.normalX) << ' '
                    << int(m.normalY) << ' ' << int(m.normalZ) << ' ' << int(m.flags);
                actual = out.str();
            }
            if (actual != expected) {
                fail(line, actual);
            }
        } else if (op == "find") {
            const sa::Vector3 p = V(in);
            std::string equals;
            in >> equals;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, 1);
            const sa::CullMirrorZone* mirror = zones->FindMirrorAttributesForCoors(p);
            const sa::CullAttributeZone* stairs = zones->FindZoneWithStairsAttributeForPlayer(p);
            const long long mirrorIndex = mirror ? mirror - zones->MirrorZones().data() : -1;
            const long long stairsIndex = stairs ? stairs - zones->AttributeZones().data() : -1;
            const std::string actual = std::to_string(zones->FindAttributesForCoors(p)) + ' ' +
                std::to_string(zones->FindTunnelAttributesForCoors(p)) + ' ' + std::to_string(mirrorIndex) + ' ' +
                std::to_string(stairsIndex);
            ++cases;
            if (actual != expected) {
                fail(line, actual);
            }
        } else if (op == "update") {
            sa::CullZoneInputs inputs;
            unsigned frame = 0;
            int militaryOff = 0, alive = 0;
            in >> frame >> militaryOff >> alive;
            inputs.frameCounter = frame;
            inputs.playerAlive = alive != 0;
            inputs.cameraPosition = V(in);
            inputs.playerPosition = V(in);
            std::string equals;
            in >> equals;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, 1);
            zones->SetMilitaryZonesDisabled(militaryOff != 0);
            const sa::CullZoneEvents events = zones->Update(inputs);
            const std::string actual = std::to_string(zones->State().currentFlagsCamera) + ' ' +
                std::to_string(zones->State().currentFlagsPlayer) + ' ' + (events.setWantedLevel5NoDrop ? "5" : "0");
            ++cases;
            if (actual != expected) {
                fail(line, actual);
            }
        } else {
            std::cerr << "unknown line: " << line << '\n';
            return 1;
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " CCullZones cases match the executable\n";
    return failed == 0 ? 0 : 1;
}

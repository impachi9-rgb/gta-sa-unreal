#include "CarWeave.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

// CCarCtrl::FindAngleToWeaveThroughTraffic and its parts (sa::CarWeave) against gta_sa.exe 1.0 US
// run in Unicorn (tools/prepare_car_weave_oracle.py), bit for bit. Argument: the fixture file.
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

sa::Matrix M(std::istream& in) {
    sa::Matrix m;
    m.right = V(in);
    m.forward = V(in);
    m.up = V(in);
    m.position = V(in);
    return m;
}

std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }

sa::WeaveWorld ReadScene(std::istream& in) {
    sa::WeaveWorld world;
    int count = 0;
    in >> count;
    for (int i = 0; i < count; ++i) {
        sa::WeaveVehicle v;
        int mission = 0, uses = 0, convoy = 0;
        in >> v.id >> mission >> v.target >> uses >> convoy;
        v.mission = static_cast<std::uint8_t>(mission);
        v.usesCollision = uses != 0;
        v.partOfConvoy = convoy != 0;
        v.matrix = M(in);
        v.moveSpeed = V(in);
        v.boxMin = V(in);
        v.boxMax = V(in);
        v.boundCentre = V(in);
        v.boundRadius = F(in);
        world.vehicles.push_back(v);
    }
    in >> count;
    for (int i = 0; i < count; ++i) {
        sa::WeavePed p;
        int uses = 0;
        in >> p.id >> uses >> p.contactEntity >> p.attachedTo;
        p.usesCollision = uses != 0;
        p.position = V(in);
        p.boundCentre = V(in);
        p.boundRadius = F(in);
        world.peds.push_back(p);
    }
    in >> count;
    for (int i = 0; i < count; ++i) {
        sa::WeaveObject o;
        int uses = 0, kind = 0;
        in >> o.id >> uses >> kind;
        o.usesCollision = uses != 0;
        o.model = static_cast<sa::WeaveObjectModel>(kind);
        o.matrix = M(in);
        o.boundCentre = V(in);
        o.boundRadius = F(in);
        world.objects.push_back(o);
    }
    return world;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: car_weave_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    std::map<std::string, int> cases, failed, changed;
    int failures = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        bool same = true;
        std::string what = kind;
        std::ostringstream detail;
        if (kind == "line") {
            float a[8];
            for (float& v : a) {
                v = F(in);
            }
            int expected = 0;
            in >> separator >> expected;
            const bool got = sa::CarWeave::Test2DLineAgainst2DLine(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
            same = static_cast<int>(got) == expected;
            changed[what] += expected;
            detail << got << " / " << expected;
        } else if (kind == "rects") {
            const float angle = F(in);
            sa::Vector3 v[8];
            for (sa::Vector3& x : v) {
                x = V(in);
            }
            const float vx = F(in), vy = F(in), s = F(in);
            int flag = 0, expected = 0;
            in >> flag >> separator >> expected;
            const bool got = sa::CarWeave::TestMovingRects(angle, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], vx, vy,
                                                           s, flag != 0);
            same = static_cast<int>(got) == expected;
            changed[what] += expected;
            detail << got << " / " << expected;
        } else if (kind == "scene") {
            int style = 0, ignore = -1, playerPed = -1, playerVehicle = -1;
            in >> what >> style >> ignore >> playerPed >> playerVehicle;
            const float angle = F(in), heading = F(in), factor = F(in);
            float lower = F(in), upper = F(in);
            sa::WeaveWorld world = ReadScene(in);
            world.playerPed = playerPed;
            world.playerVehicle = playerVehicle;
            in >> separator;
            const float first = F(in), second = F(in);
            const sa::WeaveVehicle& car = world.vehicles.front();
            const float lowerBefore = lower, upperBefore = upper;
            if (what == "find") {
                const float got = sa::CarWeave::FindAngleToWeaveThroughTraffic(car, static_cast<std::uint8_t>(style),
                                                                               ignore, angle, heading, factor, world);
                same = B(got) == B(first);
                changed[what] += B(first) != B(angle);
                detail << got << " / " << first << " (target " << angle << ", heading " << heading << ")";
            } else {
                if (what == "vehicle") {
                    sa::CarWeave::WeaveForOtherCar(world.vehicles[1], car, world, lower, upper);
                } else if (what == "ped") {
                    sa::CarWeave::WeaveForPed(world.peds[0], car, world, lower, upper);
                } else {
                    sa::CarWeave::WeaveForObject(world.objects[0], car, lower, upper);
                }
                same = B(lower) == B(first) && B(upper) == B(second);
                changed[what] += B(first) != B(lowerBefore) || B(second) != B(upperBefore);
                detail << lower << ' ' << upper << " / " << first << ' ' << second << " (from " << lowerBefore << ' '
                       << upperBefore << ")";
            }
        } else {
            continue;
        }
        ++cases[what];
        if (!same) {
            ++failed[what];
            if (failures++ < 12) {
                std::cerr << what << " case " << cases[what] - 1 << ": " << detail.str() << '\n';
            }
        }
    }
    int total = 0;
    for (const auto& [what, count] : cases) {
        total += count;
        std::cout << what << ": " << count << " cases, " << changed[what] << " changed or hit, " << failed[what]
                  << " different\n";
    }
    return failures == 0 && total > 0 ? 0 : 1;
}

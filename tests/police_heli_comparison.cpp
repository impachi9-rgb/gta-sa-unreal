// The police heli AI against gta_sa.exe 1.0 US run in Unicorn (tools/prepare_police_heli_oracle.py):
// CHeli::GenerateHeli (0x6C6520), CCarCtrl::FlyAIHeliInCertainDirection (0x429A70),
// SteerAIHeliAsPoliceHeli (0x42AAD0) and SteerAIHeliFlyingAwayFromPlayer (0x42ACB0), bit for bit.
// Without a fixture: behaviour checks.
#include "PoliceHelis.h"
#include "Weather.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(std::uint32_t b) { float f; std::memcpy(&f, &b, 4); return f; }
std::uint32_t B(float f) { std::uint32_t b; std::memcpy(&b, &f, 4); return b; }

// The oracle's world (prepare_police_heli_oracle.py: los_hit, los_point, ground_z).
bool LineOfSight(const sa::Vector3& s, const sa::Vector3& e, sa::Vector3& hit)
{
    if ((((B(s.x) ^ B(e.y) ^ (B(e.z) >> 3)) >> 9) & 1u) == 0)
        return false;
    hit = {s.x + (e.x - s.x) * 0.5f, s.y + (e.y - s.y) * 0.5f, s.z + (e.z - s.z) * 0.5f};
    return true;
}
float GroundZ(float x, float y) { return static_cast<float>(((B(x) ^ B(y)) >> 12) & 0xFFu) * 0.5f; }

std::string Join(const std::vector<std::uint32_t>& v)
{
    std::string s;
    char b[16];
    for (std::uint32_t x : v) { std::snprintf(b, sizeof b, "%x ", x); s += b; }
    if (!s.empty()) s.pop_back();
    return s;
}

int CompareFixture(const char* path)
{
    std::ifstream in(path);
    if (!in) { std::cerr << "no fixture " << path << "\n"; return 1; }
    std::string line;
    std::getline(in, line);
    const int cases = std::stoi(line);
    int failures = 0, counts[4] = {};
    for (int c = 0; c < cases; ++c) {
        std::string caseLine, expected;
        std::getline(in, caseLine);
        std::getline(in, expected);
        std::istringstream cs(caseLine);
        std::string kind;
        cs >> kind;
        std::vector<std::uint32_t> v;
        std::uint32_t x;
        while (cs >> std::hex >> x) v.push_back(x);
        std::vector<std::uint32_t> got;
        sa::CrtRandom random;
        if (kind == "G") {
            ++counts[0];
            random.Seed(v[4]);
            const sa::HeliAi h = sa::PoliceHeliAI::GenerateHeli({F(v[0]), F(v[1]), F(v[2])}, v[3] != 0, random, GroundZ);
            for (const sa::Vector3* r : {&h.matrix.right, &h.matrix.forward, &h.matrix.up, &h.matrix.position})
                got.insert(got.end(), {B(r->x), B(r->y), B(r->z)});
            got.insert(got.end(), {h.mission, h.cruiseSpeed, B(h.lowestFlightHeight), B(h.minHeightAboveTerrain),
                                   B(h.rotorSpeed)});
        } else {
            sa::HeliAi h;
            std::size_t i = 0;
            const auto vec = [&] { sa::Vector3 r{F(v[i]), F(v[i + 1]), F(v[i + 2])}; i += 3; return r; };
            h.matrix.right = vec(); h.matrix.forward = vec(); h.matrix.up = vec(); h.matrix.position = vec();
            h.moveSpeed = vec();
            h.randomSeed = static_cast<std::uint16_t>(v[i++]);
            h.mission = static_cast<std::uint8_t>(v[i++]);
            h.cruiseSpeed = static_cast<std::uint8_t>(v[i++]);
            h.speedCheat = static_cast<std::int8_t>(v[i++]);
            h.targetReachedDist = static_cast<std::uint8_t>(v[i++]);
            h.targetCoors = vec();
            h.isRCVehicle = v[i++] != 0;
            h.health = F(v[i++]);
            h.yawControl = F(v[i++]); h.pitchControl = F(v[i++]); h.rollControl = F(v[i++]); h.throttleControl = F(v[i++]);
            h.lowestFlightHeight = F(v[i++]); h.desiredHeight = F(v[i++]); h.minHeightAboveTerrain = F(v[i++]);
            h.stopFlyingForAWhile = v[i++] != 0;
            sa::HeliAiWorld world;
            world.timeInMs = v[i++];
            world.previousTimeInMs = v[i++];
            world.timeStep = F(v[i++]);
            const sa::Vector3 target = vec();
            world.playerCoors = target;
            world.lineOfSight = LineOfSight;
            const float orientation = F(v[i++]), distance = F(v[i++]);
            const bool slow = v[i++] != 0;
            random.Seed(v[i++]);
            if (kind == "F") {
                ++counts[1];
                sa::PoliceHeliAI::FlyAIHeliInCertainDirection(h, orientation, distance, slow, world, random);
            } else if (kind == "P") {
                ++counts[2];
                sa::PoliceHeliAI::SteerAIHeliAsPoliceHeli(h, target, world, random);
            } else {
                ++counts[3];
                sa::PoliceHeliAI::SteerAIHeliFlyingAwayFromPlayer(h, world, random);
            }
            got = {B(h.yawControl), B(h.pitchControl), B(h.rollControl), B(h.throttleControl),
                   B(h.lowestFlightHeight), B(h.desiredHeight), B(h.minHeightAboveTerrain),
                   h.stopFlyingForAWhile ? 1u : 0u, h.mission, B(h.moveSpeed.x), B(h.moveSpeed.y), B(h.moveSpeed.z),
                   B(h.targetCoors.x), B(h.targetCoors.y), B(h.targetCoors.z)};
        }
        char seed[16];
        std::snprintf(seed, sizeof seed, "%x ", random.State());
        const std::string port = seed + Join(got);
        if (port != expected && ++failures <= 8)
            std::cerr << "case " << c << " " << kind << "\n  exe  " << expected << "\n  port " << port << "\n";
    }
    std::cout << "police heli: " << cases - failures << "/" << cases << " cases (generate " << counts[0] << ", fly "
              << counts[1] << ", police " << counts[2] << ", fly away " << counts[3] << ")\n";
    return failures == 0 ? 0 : 1;
}

int Behaviour()
{
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { if (!ok) { ++failures; std::cerr << "FAIL " << what << "\n"; } };
    sa::CrtRandom random(3);
    const sa::Vector3 player{100.0f, 200.0f, 10.0f};
    sa::HeliAi heli = sa::PoliceHeliAI::GenerateHeli(player, false, random, [](float, float) { return 0.0f; });
    const float dx = heli.matrix.position.x - player.x, dy = heli.matrix.position.y - player.y;
    check(std::fabs(std::sqrt(dx * dx + dy * dy) - 250.0f) < 0.01f, "the heli appears 250 m from the player");
    check(heli.matrix.position.z == 60.0f, "50 m above the player");
    check(heli.mission == 40 && heli.cruiseSpeed == 70, "police mission at cruise speed 70");
    check(dx * heli.matrix.forward.x + dy * heli.matrix.forward.y < 0.0f, "it faces the player");
    const sa::HeliAi chiliad = sa::PoliceHeliAI::GenerateHeli({-2322.0f, -1653.0f, 500.0f}, true, random,
                                                             [](float, float) { return 0.0f; });
    check(chiliad.matrix.position.x == -2322.0f && chiliad.matrix.position.z == 700.0f && chiliad.mission == 41,
          "over Mount Chiliad the news heli appears straight above");
    sa::HeliAiWorld world;
    world.timeInMs = 1000;
    world.previousTimeInMs = 999;
    world.lineOfSight = [](const sa::Vector3&, const sa::Vector3&, sa::Vector3&) { return false; };
    sa::PoliceHeliAI::SteerAIHeliAsPoliceHeli(heli, player, world, random);
    check(heli.pitchControl < 0.0f || heli.yawControl != 0.0f, "far away it turns or flies toward the player");
    check(heli.throttleControl < 0.0f, "60 m up, above its 25 m flight height, it descends");
    heli.health = 200.0f;
    sa::PoliceHeliAI::SteerAIHeliAsPoliceHeli(heli, player, world, random);
    check(heli.mission == 42, "a damaged heli flies away");
    std::cout << "police heli behaviour: " << (failures ? "FAILED" : "ok") << "\n";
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

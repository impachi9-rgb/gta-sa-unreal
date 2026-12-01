#include "PedJump.h"
#include "PedPhysics.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// The swim's water physics against gta_sa.exe 1.0 US run in Unicorn (tools/prepare_ped_swim_oracle.py):
// CTaskSimpleSwim::ProcessSwimmingResistance (0x68A1D0, sa::ProcessSwimmingResistance) and
// CPlayerPed::HandlePlayerBreath (0x60A8D0, sa::HandlePlayerBreath with sa::AirInLungModifier),
// bit for bit, with the points the exe asked CWaterLevel about. Argument: fixture file.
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

std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }

bool Same(const sa::Vector3& a, const sa::Vector3& b) {
    return B(a.x) == B(b.x) && B(a.y) == B(b.y) && B(a.z) == B(b.z);
}

std::string Hex(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", B(v));
    return text;
}

std::string Hex(const sa::Vector3& v) { return Hex(v.x) + ' ' + Hex(v.y) + ' ' + Hex(v.z); }

// Count the fields that differ; print the first failures.
int resistFailures = 0, breathFailures = 0;

bool Resist(std::istringstream& in, int line) {
    sa::SwimResistanceState s;
    std::int32_t state = 0;
    in >> state;
    s.state = static_cast<std::int16_t>(state);
    s.rotationX = F(in);
    s.stateChanger = F(in);
    s.position = V(in);
    s.moveSpeed = V(in);
    sa::SwimResistanceInputs input;
    input.timeStep = F(in);
    input.mass = F(in);
    in >> input.physicalFlags;
    input.animShiftX = F(in);
    input.animShiftY = F(in);
    input.right = V(in);
    input.forward = V(in);
    for (sa::SwimAnimSample* a : {&input.breast, &input.crawl, &input.diveUnder, &input.jumpOut, &input.climbJump}) {
        int present = 0;
        in >> present;
        a->present = present != 0;
        a->blendAmount = F(in);
        a->blendDelta = F(in);
        a->currentTime = F(in);
        a->totalTime = F(in);
    }
    std::string water, separator;
    in >> water >> separator;
    const bool hasWater = water != "none";
    const float level = hasWater ? std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(water, nullptr, 16))) : 0.0f;
    std::int32_t expectedState = 0;
    in >> expectedState;
    const float expectedRotation = F(in), expectedChanger = F(in);
    const sa::Vector3 expectedPosition = V(in), expectedSpeed = V(in);
    std::string queryCount;
    in >> queryCount;
    std::vector<sa::Vector3> expectedQueries;
    for (int i = 0, n = std::stoi(queryCount.substr(1)); i < n; ++i) {
        expectedQueries.push_back(V(in));
        int touching = 0, waves = 0;
        in >> touching >> waves;
        if (touching != 1 || waves != 0) {
            std::cerr << "line " << line << ": GetWaterLevel asked with " << touching << ' ' << waves << '\n';
            return false;
        }
    }
    std::vector<sa::Vector3> queries;
    input.waterLevel = [&](const sa::Vector3& p, float& out) {
        queries.push_back(p);
        if (hasWater) {
            out = level;
        }
        return hasWater;
    };
    sa::ProcessSwimmingResistance(s, input);
    bool ok = s.state == expectedState && B(s.rotationX) == B(expectedRotation) &&
              B(s.stateChanger) == B(expectedChanger) && Same(s.position, expectedPosition) &&
              Same(s.moveSpeed, expectedSpeed) && queries.size() == expectedQueries.size();
    for (std::size_t i = 0; ok && i < queries.size(); ++i) {
        ok = Same(queries[i], expectedQueries[i]);
    }
    if (!ok && ++resistFailures <= 10) {
        std::cerr << "line " << line << " resist: state " << s.state << '/' << expectedState << " rx "
                  << Hex(s.rotationX) << '/' << Hex(expectedRotation) << " sc " << Hex(s.stateChanger) << '/'
                  << Hex(expectedChanger) << "\n  pos " << Hex(s.position) << " / " << Hex(expectedPosition)
                  << "\n  speed " << Hex(s.moveSpeed) << " / " << Hex(expectedSpeed) << "\n  queries "
                  << queries.size() << '/' << expectedQueries.size()
                  << (queries.empty() ? "" : " " + Hex(queries[0]))
                  << (expectedQueries.empty() ? "" : " / " + Hex(expectedQueries[0])) << '\n';
    }
    return ok;
}

bool Breath(std::istringstream& in, int line) {
    int decrease = 0, cheat = 0;
    in >> decrease >> cheat;
    const float breath = F(in), timeStep = F(in), multiplier = F(in);
    std::int32_t lung = 0;
    in >> lung;
    const float stamina = F(in);
    std::uint32_t pedFlags = 0, dataFlags = 0;
    std::string separator, damageCount;
    in >> pedFlags >> dataFlags >> separator;
    const float expectedBreath = F(in);
    std::uint32_t expectedFlags = 0;
    in >> expectedFlags >> damageCount;
    std::vector<std::int32_t> expectedDamage;
    for (int i = 0, n = std::stoi(damageCount.substr(1)); i < n; ++i) {
        int victim = 0, attacker = 0, weapon = 0, piece = 0, direction = 0;
        std::int32_t amount = 0;
        in >> victim >> attacker >> weapon >> amount >> piece >> direction;
        if (victim != 1 || attacker != 1 || weapon != 0x35 || piece != 3 || direction != 0) {
            std::cerr << "line " << line << ": unexpected damage event arguments\n";
            return false;
        }
        expectedDamage.push_back(amount);
    }
    sa::CollisionWorld collisions;
    sa::SurfaceInfos surfaces;
    sa::PedPhysicsWorld world(collisions, surfaces);
    sa::PedPhysicsState ped;
    ped.breath = breath;
    ped.pedFlags[1] = pedFlags;
    ped.requireHandleBreath = (dataFlags & 0x80) != 0;
    sa::HandlePlayerBreath(ped, world, timeStep, decrease != 0, multiplier, sa::AirInLungModifier(lung, stamina),
                           cheat != 0);
    const bool ok = B(ped.breath) == B(expectedBreath) && (expectedFlags & 0x80) == 0 && !ped.requireHandleBreath &&
                    expectedFlags == (dataFlags & ~0x80u) && world.drowningDamage == expectedDamage;
    if (!ok && ++breathFailures <= 10) {
        std::cerr << "line " << line << " breath: " << Hex(ped.breath) << '/' << Hex(expectedBreath) << " damage "
                  << world.drowningDamage.size() << '/' << expectedDamage.size() << '\n';
    }
    return ok;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: ped_swim_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int resists = 0, breaths = 0, line = 0;
    std::string text;
    while (std::getline(fixture, text)) {
        ++line;
        std::istringstream in(text);
        std::string kind;
        in >> kind;
        if (kind == "resist") {
            ++resists;
            Resist(in, line);
        } else if (kind == "breath") {
            ++breaths;
            Breath(in, line);
        }
    }
    std::cout << resists << " resistance cases, " << resistFailures << " differ; " << breaths << " breath cases, "
              << breathFailures << " differ\n";
    return resists > 0 && breaths > 0 && resistFailures == 0 && breathFailures == 0 ? 0 : 1;
}

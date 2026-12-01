// The weapons' particles (WeaponFx.h) against the executable (tools/prepare_weapon_fx_oracle.py,
// docs/notes/weapon-fx.ru.md): every particle with its arguments, the FX system calls, the rand
// calls, the matrix of CreateMatFromVec and the gunshot switch of FireInstantHit, bit for bit.
// Without arguments: checks that need no data.
#include "Blood.h"
#include "SurfaceInfos.h"
#include "WeaponFx.h"
#include "WeaponInfo.h"

#include <bit>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa;

std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

std::string HU(std::uint32_t v) { return H(std::bit_cast<float>(v)); }

struct Tokens {
    std::istringstream in;
    explicit Tokens(const std::string& s) : in(s) {}
    std::string Next() {
        std::string w;
        in >> w;
        return w;
    }
    std::uint32_t U() { return static_cast<std::uint32_t>(std::stoul(Next())); }
    std::int32_t I() { return static_cast<std::int32_t>(std::stol(Next())); }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(Next(), nullptr, 16))); }
    Vector3 V() {
        Vector3 v;
        v.x = F();
        v.y = F();
        v.z = F();
        return v;
    }
};

std::string MatrixText(const AnimRwMatrix& m) {
    std::string s;
    for (const Vector3* row : {&m.right, &m.up, &m.at, &m.pos}) {
        s += H(row->x) + " " + H(row->y) + " " + H(row->z) + " ";
        s += row == &m.right ? HU(m.flags) : HU(0);
        s += row == &m.pos ? "" : " ";
    }
    return s;
}

bool RunCase(const std::string& line, const SurfaceInfos& surfaces, int number) {
    const auto eq = line.find(" = ");
    Tokens t(line.substr(0, eq));
    const std::string right = line.substr(eq + 3);
    const auto bar = right.find(" | ");
    const std::string randText = bar == std::string::npos ? right : right.substr(0, bar);
    const std::string expected = bar == std::string::npos ? std::string() : right.substr(bar + 3);

    std::vector<std::int32_t> rands;
    {
        std::istringstream r(randText);
        std::string w;
        while (r >> w) {
            rands.push_back(std::stoi(w));
        }
    }
    std::size_t randAt = 0;
    bool overrun = false;
    const auto next = [&]() -> std::int32_t {
        if (randAt >= rands.size()) {
            overrun = true;
            return 0;
        }
        return rands[randAt++];
    };
    std::vector<std::string> events;

    const std::string kind = t.Next();
    vehfx::World world;
    world.camera = t.V();
    world.frameCounter = t.U();
    world.timeStep = t.F();
    world.rand = next;
    world.addParticle = [&](const vehfx::Particle& p) {
        std::string e = "P " + std::to_string(static_cast<int>(p.system));
        for (float f : {p.position.x, p.position.y, p.position.z, p.velocity.x, p.velocity.y, p.velocity.z, p.timeSince,
                        p.mult.colour[0], p.mult.colour[1], p.mult.colour[2], p.mult.colour[3], p.mult.size,
                        p.mult.rotation, p.mult.life, p.rotZ, p.brightness, p.lightMult}) {
            e += " " + H(f);
        }
        e += p.local ? " 1" : " 0";
        events.push_back(e);
        next(); // FxSystem_c::AddParticle's own rand
    };

    if (kind == "impact") {
        const Vector3 point = t.V();
        const Vector3 normal = t.V();
        const std::uint32_t surface = t.U();
        const std::int32_t amount = t.I();
        const float brightness = t.F();
        weaponfx::AddBulletImpact(point, normal, surface, amount, brightness, surfaces, world);
    } else if (kind == "wood") {
        const Vector3 point = t.V();
        const Vector3 normal = t.V();
        const std::int32_t amount = t.I();
        const float brightness = t.F();
        weaponfx::AddWood(point, normal, amount, brightness, world);
    } else if (kind == "gunshot") {
        const Vector3 point = t.V();
        const Vector3 direction = t.V();
        const bool entity = t.U() != 0;
        const bool hasRw = t.U() != 0;
        const bool flash = t.U() != 0;
        Matrix m;
        m.right = t.V();
        m.forward = t.V();
        m.up = t.V();
        m.position = t.V();
        const bool createOk = t.U() != 0; // the oracle's CreateFxSystem returns a system
        const weaponfx::Gunshot g = weaponfx::TriggerGunshot(world.camera, point, direction, entity ? &m : nullptr, hasRw, flash);
        if (g.inRange && !entity) {
            events.push_back("N");
        }
        for (int which = 0; which < 2; ++which) {
            if (!(which == 0 ? g.gunflash : g.gunsmoke)) {
                continue;
            }
            std::string e = std::string("C ") + (which == 0 ? "gunflash " : "gunsmoke ") + H(g.point.x) + " " + H(g.point.y) +
                            " " + H(g.point.z) + " ";
            e += g.onEntity ? std::string("E") : "W " + MatrixText(g.matrix);
            events.push_back(e + " 0");
            if (createOk) {
                if (!g.onEntity) {
                    events.push_back("M");
                }
                events.push_back("K");
            }
        }
        if (g.inRange && !entity) {
            events.push_back("D 1");
        }
    } else if (kind == "matrix") {
        const Vector3 point = t.V();
        const Vector3 direction = t.V();
        const AnimRwMatrix m = weaponfx::CreateMatFromVec(point, direction);
        events.push_back("X " + MatrixText(m) + " " + std::to_string(m.flags));
    } else if (kind == "switch") {
        const std::int32_t weapon = t.I();
        WeaponInfo info;
        info.animLoopStart = t.F();
        info.animLoopEnd = t.F();
        std::uint8_t counter = static_cast<std::uint8_t>(t.U());
        const bool muzzle = t.U() != 0;
        // The block runs only after FireInstantHit's muzzle test; the oracle starts at the test.
        const bool light = weaponfx::InstantHitTriggersGunshot(weapon, info, muzzle, counter);
        events.push_back(std::string("L ") + (light ? "1 " : "0 ") + std::to_string(counter));
    } else if (kind == "shadowlight") {
        const float dn = t.F();
        const auto type = static_cast<std::uint8_t>(t.U());
        const auto lighting = static_cast<std::uint8_t>(t.U());
        const auto r = static_cast<std::uint8_t>(t.U());
        const auto g = static_cast<std::uint8_t>(t.U());
        const auto b = static_cast<std::uint8_t>(t.U());
        std::uint8_t outR{}, outG{}, outB{};
        AffectColourWithLighting(type, lighting, dn, r, g, b, outR, outG, outB);
        events.push_back("A " + std::to_string(outR) + " " + std::to_string(outG) + " " + std::to_string(outB));
    } else {
        std::printf("case %d: unknown kind %s\n", number, kind.c_str());
        return false;
    }

    std::string got;
    for (const std::string& e : events) {
        got += got.empty() ? e : " ; " + e;
    }
    if (got != expected || overrun || randAt != rands.size()) {
        std::printf("case %d (%s) differs:\n  exe:  %s\n  port: %s\n  rand %zu of %zu%s\n", number, kind.c_str(),
                    expected.c_str(), got.c_str(), randAt, rands.size(), overrun ? " (overrun)" : "");
        return false;
    }
    return true;
}

std::string ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

int SelfChecks() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            std::printf("FAIL: %s\n", what);
            ++failed;
        }
    };
    // CreateMatFromVec: straight north gives right = (1, 0, 0), up = (0, 1, 0), at = (0, 0, 1).
    const AnimRwMatrix m = weaponfx::CreateMatFromVec({1, 2, 3}, {0, 5, 0});
    check(m.up.y > 0.999f && m.up.y < 1.001f && m.right.x > 0.999f && m.at.z > 0.999f && m.pos.z == 3.0f,
          "CreateMatFromVec of a northward direction");
    // The rifle every second shot below 50 / 900 s of fire loop, always above.
    WeaponInfo fast;
    fast.animLoopStart = 0.0f;
    fast.animLoopEnd = 1.0f / 30.0f;
    std::uint8_t counter = 0;
    const bool first = weaponfx::InstantHitTriggersGunshot(30, fast, true, counter);
    const bool second = weaponfx::InstantHitTriggersGunshot(30, fast, true, counter);
    check(!first && second && counter == 2, "AK-47 with a short loop flashes every second shot");
    WeaponInfo slow;
    slow.animLoopEnd = 0.1f;
    check(weaponfx::InstantHitTriggersGunshot(31, slow, true, counter) && counter == 2, "M4 with a long loop always");
    check(weaponfx::InstantHitTriggersGunshot(22, slow, true, counter), "pistol");
    check(!weaponfx::InstantHitTriggersGunshot(33, slow, true, counter), "no country rifle");
    check(!weaponfx::InstantHitTriggersGunshot(22, slow, false, counter), "no muzzle, no flash");
    // TriggerGunshot: out of 25 m nothing; on a ped the point in its space.
    Matrix ped;
    ped.position = {10, 0, 0};
    const weaponfx::Gunshot far = weaponfx::TriggerGunshot({0, 0, 0}, {30, 0, 0}, {1, 0, 0}, &ped, true, true);
    check(!far.inRange && !far.gunsmoke, "gunshot beyond 25 m");
    const weaponfx::Gunshot near = weaponfx::TriggerGunshot({0, 0, 0}, {11, 2, 0}, {1, 0, 0}, &ped, true, false);
    check(near.onEntity && near.gunsmoke && !near.gunflash && near.point.x == 1.0f && near.point.y == 2.0f,
          "gunshot on a ped: smoke only, local point");
    std::printf("weapon fx self checks: %d failed\n", failed);
    return failed == 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        return SelfChecks();
    }
    SurfaceInfos surfaces;
    const std::string data = argv[2];
    std::string error;
    if (!surfaces.LoadAdhesiveLimits(ReadFile(data + "/surface.dat"), &error) ||
        !surfaces.LoadSurfaceInfos(ReadFile(data + "/surfinfo.dat"), &error)) {
        std::printf("cannot load the surfaces: %s\n", error.c_str());
        return 1;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int number = 0;
    int failed = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        ++number;
        if (!RunCase(line, surfaces, number) && ++failed >= 10) {
            break;
        }
    }
    std::printf("weapon fx comparison: %d cases, %d differ\n", number, failed);
    return failed == 0 && number > 0 ? 0 : 1;
}

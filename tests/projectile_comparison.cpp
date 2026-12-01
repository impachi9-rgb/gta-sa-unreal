// Compares sa::projectile::ThrownLaunch with the fixture of tools/prepare_projectile_oracle.py,
// bit for bit. Without a fixture argument only the behaviour checks run.
#include "Projectile.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(std::uint32_t v) { return std::bit_cast<float>(v); }
std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }

int Behaviour() {
    using namespace sa::projectile;
    Creator c{};
    c.matrix.forward = {0.0f, 1.0f, 0.0f};
    Launch out{};
    int failures = 0;
    if (!ThrownLaunch(c, kGrenade, {1, 2, 3}, 1.0f, 100, out) || out.fuseTime != 2100 || out.elasticity != 0.5f ||
        out.moveSpeed.x != 0.0f || out.moveSpeed.y != 0.37f || out.matrix.position.x != 1.0f) {
        std::printf("grenade straight ahead: wrong launch\n");
        ++failures;
    }
    if (ThrownLaunch(c, 19, {}, 1.0f, 0, out)) {
        std::printf("rocket must be refused by the thrown port\n");
        ++failures;
    }
    ThrownLaunch(c, kMolotov, {}, -5.0f, 0, out);
    if (out.moveSpeed.y != 0.2f) {
        std::printf("molotov speed must be clamped to 0.2\n");
        ++failures;
    }
    {
        ThrownState st{kGrenade, 3000, 0.5f, {0.01f, 0.0f, -0.04f}, {5, 5, 5}, {1, 1, 1}};
        ThrownInputs in{};
        in.nowMs = 2999;
        const ThrownResult r = UpdateThrown(st, in);
        if (st.elasticity != 0.03f || r.remove || st.lastPosition.x != 5.0f) {
            std::printf("grenade at rest: elasticity/last position wrong\n");
            ++failures;
        }
        in.nowMs = 3001;
        if (!UpdateThrown(st, in).remove) {
            std::printf("grenade fuse must explode\n");
            ++failures;
        }
    }
    {
        ThrownState st{kSatchel, 100, 0.03f};
        ThrownInputs in{};
        in.nowMs = 200;
        in.hasCreator = in.creatorIsPlayerPed = in.creatorHasDetonator = true;
        if (UpdateThrown(st, in).remove || st.fuseTime != 100) {
            std::printf("satchel with detonator keeps its fuse and does not explode\n");
            ++failures;
        }
        in.creatorHasDetonator = false;
        UpdateThrown(st, in);
        if (st.fuseTime != 0) {
            std::printf("satchel without detonator loses its fuse\n");
            ++failures;
        }
    }
    {
        ThrownState st{kTeargas, 20000, 0.5f, {1, 0, 0}};
        ThrownInputs in{};
        in.nowMs = 2500;
        in.random100 = 5;
        if (UpdateThrown(st, in).drewRandom) {
            std::printf("teargas must not choke before 2.5 s\n");
            ++failures;
        }
        in.nowMs = 2501;
        if (!UpdateThrown(st, in).choke) {
            std::printf("teargas must choke after 2.5 s on a draw below 10\n");
            ++failures;
        }
    }
    {
        ThrownState st{kMolotov, 5000, 0.75f, {}, {3, 0, 0}, {1, 0, 0}};
        ThrownInputs in{};
        in.nowMs = 10;
        in.hasCreator = true;
        if (UpdateThrown(st, in).testedLineOfSight) {
            std::printf("molotov near its creator is not tested\n");
            ++failures;
        }
        in.lineOfSightClear = false;
        if (!UpdateThrown(st, in).remove) {
            std::printf("molotov must break when the line of sight is blocked\n");
            ++failures;
        }
    }
    return failures;
}

int CompareUpdate(const std::vector<std::uint32_t>& v, int index) {
    using namespace sa::projectile;
    if (v.size() != 24 + 9) {
        std::printf("bad update fixture line\n");
        return 1;
    }
    ThrownState st{};
    st.type = static_cast<std::int32_t>(v[0]);
    ThrownInputs in{};
    in.nowMs = v[1];
    st.fuseTime = v[2];
    st.elasticity = F(v[3]);
    st.moveSpeed = {F(v[4]), F(v[5]), F(v[6])};
    st.position = {F(v[7]), F(v[8]), F(v[9])};
    st.lastPosition = {F(v[10]), F(v[11]), F(v[12])};
    st.hasCollided = v[13] != 0;
    in.hasCreator = v[14] != 0;
    in.creatorIsPlayerPed = v[15] == 3 && v[19] != 0;
    in.creatorPosition = {F(v[16]), F(v[17]), F(v[18])};
    in.creatorHasDetonator = v[20] == 40 && v[21] != 0;
    in.random100 = static_cast<std::int32_t>(v[22]);
    in.lineOfSightClear = v[23] != 0;
    const ThrownResult r = UpdateThrown(st, in);
    const std::uint32_t got[9] = {B(st.elasticity), st.fuseTime, B(st.lastPosition.x), B(st.lastPosition.y),
                                  B(st.lastPosition.z), r.remove ? 1u : 0u, r.choke ? 1u : 0u,
                                  r.drewRandom ? 1u : 0u, r.testedLineOfSight ? 1u : 0u};
    int failures = 0;
    for (int i = 0; i < 9; ++i) {
        if (got[i] != v[24 + i]) {
            if (failures < 3) {
                std::printf("update case %d type %u field %d: port %08x exe %08x\n", index, v[0], i, got[i], v[24 + i]);
            }
            ++failures;
        }
    }
    return failures;
}

} // namespace

int main(int argc, char** argv) {
    int failures = Behaviour();
    if (argc < 2) {
        std::printf("behaviour: %d failures (no fixture)\n", failures);
        return failures ? 1 : 0;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::vector<std::uint32_t> v;
        std::string word;
        const bool update = !line.empty() && line[0] == 'u';
        if (update) {
            s >> word;
        }
        while (s >> word) {
            v.push_back(static_cast<std::uint32_t>(std::stoul(word, nullptr, 16)));
        }
        if (update) {
            failures += CompareUpdate(v, cases);
            ++cases;
            continue;
        }
        if (v.size() != 16 + 19) {
            std::printf("bad fixture line\n");
            return 1;
        }
        sa::projectile::Creator c{};
        const auto type = static_cast<std::int32_t>(v[0]);
        const sa::Vector3 origin{F(v[1]), F(v[2]), F(v[3])};
        const float force = F(v[4]);
        const std::uint32_t now = v[5];
        c.placementHeading = F(v[6]);
        c.hasMatrix = v[7] != 0;
        c.modelIndex = static_cast<std::int16_t>(v[8]);
        c.entityType = static_cast<std::uint8_t>(v[9]);
        c.moveSpeed = {F(v[10]), F(v[11]), F(v[12])};
        c.matrix.forward = {F(v[13]), F(v[14]), F(v[15])};
        sa::projectile::Launch out{};
        sa::projectile::ThrownLaunch(c, type, origin, force, now, out);
        const sa::Matrix& m = out.matrix;
        const std::uint32_t got[19] = {B(m.right.x), B(m.right.y), B(m.right.z), B(m.forward.x), B(m.forward.y),
                                       B(m.forward.z), B(m.up.x), B(m.up.y), B(m.up.z), B(m.position.x),
                                       B(m.position.y), B(m.position.z), B(out.moveSpeed.x), B(out.moveSpeed.y),
                                       B(out.moveSpeed.z), out.fuseTime, B(out.elasticity),
                                       out.explosiveFlag ? 5u : 0u, out.usesGravity ? 1u : 0u};
        for (int i = 0; i < 19; ++i) {
            if (got[i] != v[16 + i]) {
                if (failures < 10) {
                    std::printf("case %d type %d field %d: port %08x exe %08x\n", cases, type, i, got[i], v[16 + i]);
                }
                ++failures;
            }
        }
        ++cases;
    }
    std::printf("%d cases, %d mismatches\n", cases, failures);
    return failures ? 1 : 0;
}

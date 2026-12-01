// The odd jobs' systems against gta_sa.exe 1.0 US: the fixture of tools/prepare_odd_jobs_oracle.py
// (CGeneral::GetATanOfXY, COnscreenTimerEntry::Process, CFireManager::StartScriptFire run in
// Unicorn) replayed on the port, bit for bit. Usage: odd_jobs_comparison <fixture>
#include "Fire.h"
#include "OnscreenTimer.h"
#include "ScriptWorldOddJobs.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

struct NoWorld : sa::FireWorld {
    std::int32_t Rand() override { return 0; }
    bool Read(std::int32_t, sa::FireEntity&) override { return false; }
    void SetEntityFire(std::int32_t, std::int32_t) override {}
};

std::string Atan(std::istringstream& in)
{
    std::uint32_t x, y, expected;
    in >> std::hex >> x >> y >> expected;
    const std::uint32_t got = B(sa::scm::GetATanOfXY(F(x), F(y)));
    if (got == expected)
    {
        return {};
    }
    char text[96];
    std::snprintf(text, sizeof(text), "atan %g %g: %08X, the exe %08X", F(x), F(y), got, expected);
    return text;
}

std::string Clock(std::istringstream& in)
{
    std::int32_t value, down, beepSecs, beepOff, hasVar;
    std::uint32_t step;
    std::string sep;
    in >> std::dec >> value >> down >> beepSecs >> std::hex >> step >> std::dec >> beepOff >> hasVar >> sep;
    std::int32_t after, varId, label0, enabled, direction, beeps;
    in >> after >> varId >> label0 >> enabled >> direction >> beeps;
    std::map<std::uint32_t, std::int32_t> vars{{0x400, value}};
    sa::OnscreenTimer t;
    t.Init();
    t.clock.varId = hasVar ? 0x400 : 0;
    t.clock.label = {'T', 'X', '_', 'T', 'I', 'M', 'E'};
    t.clock.enabled = true;
    t.clock.countDown = down != 0;
    t.clock.beepCountdownSecs = static_cast<std::uint32_t>(beepSecs);
    const sa::OnscreenTimer::Vars access{[&](std::uint32_t v) { return vars[v]; },
                                         [&](std::uint32_t v, std::int32_t x) { vars[v] = x; }};
    const bool beep = t.Process(access, {F(step), false, beepOff != 0});
    std::ostringstream got;
    got << vars[0x400] << ' ' << t.clock.varId << ' ' << static_cast<int>(static_cast<unsigned char>(t.clock.label[0])) << ' '
        << (t.clock.enabled ? 1 : 0) << ' ' << (t.clock.countDown ? 1 : 0) << ' ' << (beep ? 1 : 0);
    std::ostringstream want;
    want << after << ' ' << varId << ' ' << label0 << ' ' << enabled << ' ' << direction << ' ' << (beeps ? 1 : 0);
    if (got.str() == want.str())
    {
        return {};
    }
    return "clock " + std::to_string(value) + " step " + std::to_string(F(step)) + ": " + got.str() + ", the exe " + want.str();
}

std::string StartFire(std::istringstream& in)
{
    sa::FireManager m;
    m.Init();
    for (int i = 0; i < 60; ++i)
    {
        unsigned flags, ident;
        in >> std::hex >> flags >> ident;
        m.fires[i].flags = static_cast<std::uint8_t>(flags);
        m.fires[i].scriptReferenceIndex = static_cast<std::int16_t>(ident);
    }
    std::string sep;
    std::int32_t maxGenerations, generations, strength;
    std::uint32_t px, py, pz;
    in >> sep >> std::dec >> maxGenerations >> std::hex >> px >> py >> pz >> std::dec >> generations >> strength >> sep;
    std::uint32_t handle;
    in >> std::hex >> handle >> sep;
    m.maxGenerationsAllowed = maxGenerations;
    NoWorld world;
    const std::int32_t slot = m.StartScriptFire({F(px), F(py), F(pz)}, -1, static_cast<std::int8_t>(generations), strength, world);
    const std::int32_t got = slot < 0 ? -1 : m.NewScriptHandle(slot);
    std::string error;
    if (static_cast<std::uint32_t>(got) != handle)
    {
        char text[64];
        std::snprintf(text, sizeof(text), "fire handle %08X, the exe %08X", static_cast<unsigned>(got), handle);
        return text;
    }
    for (int i = 0; i < 60; ++i)
    {
        std::string bar;
        if (i > 0)
        {
            in >> bar;
        }
        unsigned flags, ident, sbits, x, y, z;
        int gens;
        in >> std::hex >> flags >> ident >> std::dec >> gens >> std::hex >> sbits >> x >> y >> z;
        const sa::Fire& f = m.fires[i];
        const bool same = f.flags == flags && static_cast<std::uint16_t>(f.scriptReferenceIndex) == ident &&
                          f.numGenerationsAllowed == gens && B(f.strength) == sbits && B(f.position.x) == x &&
                          B(f.position.y) == y && B(f.position.z) == z;
        if (!same)
        {
            char text[160];
            std::snprintf(text, sizeof(text), "fire %d: flags %02X id %X gens %d strength %08X, the exe %02X %X %d %08X", i,
                f.flags, static_cast<unsigned>(static_cast<std::uint16_t>(f.scriptReferenceIndex)), f.numGenerationsAllowed,
                B(f.strength), flags, ident, gens, sbits);
            return text;
        }
    }
    return {};
}

}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: odd_jobs_comparison <fixture>\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    if (!file)
    {
        std::cerr << "no fixture " << argv[1] << '\n';
        return 2;
    }
    std::map<std::string, int> cases, failures;
    std::string line;
    int printed = 0;
    while (std::getline(file, line))
    {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        std::string error = kind == "atan" ? Atan(in) : kind == "clock" ? Clock(in) : StartFire(in);
        ++cases[kind];
        if (!error.empty())
        {
            ++failures[kind];
            if (printed++ < 20)
            {
                std::cerr << "MISMATCH " << error << '\n';
            }
        }
    }
    int total = 0;
    for (const auto& [kind, n] : cases)
    {
        std::cout << kind << ": " << n - failures[kind] << "/" << n << " match\n";
        total += failures[kind];
    }
    return total == 0 && !cases.empty() ? 0 : 1;
}

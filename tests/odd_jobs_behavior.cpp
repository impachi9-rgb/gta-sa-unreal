// The odd jobs' systems: CUserDisplay::OnscnTimer (OnscreenTimer.h) and CFireManager's script
// fires (Fire.h): behaviour and edge cases from the gta_sa.exe 1.0 US disassembly. Headless.
#include "Fire.h"
#include "OnscreenTimer.h"

#include <cstring>
#include <iostream>
#include <map>
#include <string>

using namespace sa;

namespace {

int failures{};

void Check(bool ok, const char* what)
{
    if (!ok)
    {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

std::map<std::uint32_t, std::int32_t> g_vars;
OnscreenTimer::Vars Vars()
{
    return {[](std::uint32_t v) { return g_vars[v]; }, [](std::uint32_t v, std::int32_t x) { g_vars[v] = x; }};
}

void Timer()
{
    OnscreenTimer t;
    t.Init();
    g_vars.clear();
    g_vars[100] = 13000;
    t.AddClock(100, "TX_TIME", true);
    t.AddClock(200, "OTHER", true);
    Check(t.clock.varId == 100 && std::strcmp(t.clock.label.data(), "TX_TIME") == 0, "a second clock is refused");
    // 30 FPS: ms_fTimeStep 5/3 -> 33 ms (truncated), the same as the executable's _ftol.
    OnscreenTimer::Step step{50.0f / 30.0f, false, false};
    bool beep = t.Process(Vars(), step);
    Check(g_vars[100] == 13000 - 33, "the clock counts 33 ms down at 30 FPS");
    Check(!beep, "no beep at 13 s");
    g_vars[100] = 12000;
    beep = t.Process(Vars(), step);
    Check(!beep, "no beep while the seconds before the step are 12");
    beep = t.Process(Vars(), step);
    Check(beep, "a beep below 12 s");
    t.paused = true;
    const std::int32_t frozen = g_vars[100];
    t.Process(Vars(), step);
    Check(g_vars[100] == frozen, "a frozen clock does not run");
    t.paused = false;
    t.ProcessForDisplay(Vars(), true);
    Check(std::strcmp(t.clock.text.data(), "00:11") == 0 && t.clock.enabled && t.displayed, "the clock text");
    g_vars[100] = 20;
    t.Process(Vars(), step);
    Check(g_vars[100] == 0 && t.clock.varId == 0 && !t.clock.enabled, "the clock ends at zero and frees itself");
    // Counting up.
    g_vars[104] = 0;
    t.AddClock(104, nullptr, false);
    t.Process(Vars(), step);
    Check(g_vars[104] == 33 && t.clock.label[0] == '\0', "the clock counts up without a label");
    t.ClearClock(108);
    Check(t.clock.varId == 104, "ClearClock of another variable");
    t.ClearClock(104);
    Check(t.clock.varId == 0 && t.clock.countDown, "ClearClock resets the direction");
    // Replay playback stops the clock.
    t.AddClock(104, nullptr, true);
    t.Process(Vars(), {1.0f, true, false});
    Check(g_vars[104] == 33, "no clock in replay playback");

    // Counters.
    g_vars[300] = -5;
    g_vars[304] = 7;
    g_vars[308] = 9;
    t.AddCounter(300, 0, "TX_TOTL", 0);
    t.AddCounter(304, 0, "TX_ADDS", 0);
    Check(t.counters[0].varId == 300 && t.counters[0].colourId == 3, "a used counter slot is refused");
    t.AddCounterCounter(304, 308, "FIRELVL", 1);
    t.ProcessForDisplay(Vars(), true);
    Check(std::strcmp(t.counters[0].text.data(), "0") == 0, "a negative counter shows 0");
    Check(std::strcmp(t.counters[1].text.data(), "7 / 9") == 0, "a counter of a counter");
    t.ClearCounter(300);
    Check(t.counters[0].varId == 0 && !t.counters[0].enabled, "ClearCounter");
    t.SetCounterFlashWhenFirstDisplayed(304, false);
    Check(!t.counters[1].flashWhenFirstDisplayed, "SetCounterFlashWhenFirstDisplayed");
    t.counters[1].enabled = true;
    t.ProcessForDisplay(Vars(), false);
    Check(t.counters[1].enabled, "nothing changes before the frontend is ready");
}

struct World : FireWorld {
    std::map<std::int32_t, FireEntity> entities;
    std::int32_t engineSet{-1};
    std::int32_t Rand() override { return 0; }
    bool Read(std::int32_t id, FireEntity& e) override
    {
        auto it = entities.find(id);
        if (it == entities.end())
        {
            return false;
        }
        e = it->second;
        return true;
    }
    void SetEntityFire(std::int32_t id, std::int32_t fire) override { entities[id].fire = fire; }
    void SetEngineStatus(std::int32_t, std::uint32_t status) override { engineSet = static_cast<std::int32_t>(status); }
};

void ScriptFires()
{
    FireManager m;
    m.Init();
    World w;
    const std::int32_t a = m.StartScriptFire({1, 2, 3}, -1, 1, 2, w);
    Check(a == 0, "the first free fire");
    const Fire& f = m.fires[0];
    Check(f.Active() && (f.flags & fire_flag::CreatedByScript) && (f.flags & fire_flag::FirstGeneration) &&
              (f.flags & fire_flag::MakesNoise) && f.strength == 2.0f && f.timeToBurn == 0,
          "a script fire's flags and strength");
    const std::int32_t h = m.NewScriptHandle(a);
    Check(h == (2 << 16), "the first handle has id 2 (the id starts at 1)");
    Check(m.IndexOfScriptHandle(h) == 0 && m.IndexOfScriptHandle(h + 0x10000) == -1, "handle ids");
    Check(!m.IsScriptFireExtinguished(0), "burning");
    m.Extinguish(0, w);
    Check(m.IsScriptFireExtinguished(0) && m.IndexOfScriptHandle(h) == 0, "put out, still a script fire");
    m.RemoveScriptFire(0, w);
    Check(m.IndexOfScriptHandle(h) == -1, "removed: the handle is gone");

    // A burning vehicle: its old fire goes out, a burning engine is set back to 215.
    FireEntity car;
    car.type = 2;
    car.vehicleType = 0;
    car.engineStatus = 230;
    car.matrix.position = {10, 0, 0};
    w.entities[7] = car;
    const std::int32_t old = m.StartFire(7, -1, 1.0f, true, 1000, 1, w);
    Check(old == -1, "StartFire refuses a burning automobile engine");
    w.entities[7].engineStatus = 0;
    const std::int32_t first = m.StartFire(7, -1, 1.0f, true, 1000, 1, w);
    w.entities[7].engineStatus = 230;
    const std::int32_t s = m.StartScriptFire({0, 0, 0}, 7, 1, 1, w);
    Check(!m.fires[first].Active() || first == s, "the car's old fire goes out");
    Check(w.engineSet == 215, "engine status 215");
    Check(w.entities[7].fire == s && m.fires[s].entityOnFire == 7, "the car carries the script fire");

    // All sixty taken by script fires: a non-first-generation one is stolen.
    FireManager full;
    full.Init();
    World w2;
    for (int i = 0; i < 60; ++i)
    {
        full.StartScriptFire({0, 0, 0}, -1, 1, 1, w2);
    }
    Check(full.StartScriptFire({0, 0, 0}, -1, 1, 1, w2) == -1, "no fire to steal from first-generation script fires");
    full.fires[5].flags &= static_cast<std::uint8_t>(~fire_flag::FirstGeneration);
    Check(full.StartScriptFire({0, 0, 0}, -1, 1, 1, w2) == 5, "a later generation is stolen");
    full.ClearAllScriptFireFlags();
    Check(full.IndexOfScriptHandle(full.NewScriptHandle(3)) == -1, "no script flags left");
    FireManager rem;
    rem.Init();
    rem.StartScriptFire({0, 0, 0}, -1, 1, 1, w2);
    rem.StartFire({5, 5, 5}, 1.0f, true, -1, 1000, 1, true, w2);
    rem.RemoveAllScriptFires(w2);
    Check(!rem.fires[0].Active() && rem.fires[1].Active(), "RemoveAllScriptFires leaves other fires");
}

}

int main()
{
    Timer();
    ScriptFires();
    if (failures != 0)
    {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "odd jobs behaviour: ok\n";
    return 0;
}

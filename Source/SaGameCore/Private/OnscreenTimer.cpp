// CUserDisplay::OnscnTimer, ported from the gta_sa.exe 1.0 US disassembly (the SecuROM stubs'
// targets: Init 0x15701D0, AddClock 0x156E3E0, ClearClock 0x1565730, AddCounter 0x1561C50,
// ClearCounter 0x156AD90, SetCounterFlashWhenFirstDisplayed 0x156EC20, SetClockBeepCountdownSecs
// 0x1562130, ProcessForDisplay 0x1569FD0). docs/notes/odd-jobs.ru.md.
#include "OnscreenTimer.h"

#include <cstdio>
#include <cstring>

namespace sa {
namespace {

// strncpy(dst, src, 10): the label buffers are ten bytes.
void CopyLabel(std::array<char, 10>& dst, const char* src)
{
    if (src == nullptr)
    {
        dst[0] = '\0';
        return;
    }
    // strncpy: up to ten bytes, the rest of the buffer zeroed after a shorter key.
    std::size_t i = 0;
    for (; i < dst.size() && src[i] != '\0'; ++i)
    {
        dst[i] = src[i];
    }
    for (; i < dst.size(); ++i)
    {
        dst[i] = '\0';
    }
}

}

void OnscreenTimer::Init()
{
    paused = false;
    for (OnscreenCounter& c : counters)
    {
        c.varId = 0;
        c.maxVarId = 0;
        c.label.fill('\0');
        c.type = 0;
        c.enabled = false;
        c.flashWhenFirstDisplayed = true;
    }
    clock.varId = 0;
    clock.label.fill('\0');
    clock.enabled = false;
    clock.countDown = true;
    clock.beepCountdownSecs = 12;
}

void OnscreenTimer::AddClock(std::uint32_t varId, const char* label, bool countDown)
{
    if (clock.varId != 0)
    {
        return;
    }
    clock.varId = varId;
    clock.countDown = countDown;
    CopyLabel(clock.label, label);
}

void OnscreenTimer::ClearClock(std::uint32_t varId)
{
    if (clock.varId == varId)
    {
        clock.varId = 0;
        clock.label[0] = '\0';
        clock.enabled = false;
        clock.countDown = true;
    }
}

void OnscreenTimer::AddCounter(std::uint32_t varId, std::uint16_t type, const char* label, std::uint16_t slot)
{
    OnscreenCounter& c = counters[slot];
    if (c.varId != 0)
    {
        return;
    }
    c.varId = varId;
    CopyLabel(c.label, label);
    c.maxVarId = 0;
    c.type = type;
    c.flashWhenFirstDisplayed = true;
    c.colourId = 3;
}

void OnscreenTimer::AddCounterCounter(std::uint32_t varId, std::uint32_t maxVarId, const char* label, std::uint16_t slot)
{
    OnscreenCounter& c = counters[slot];
    if (c.varId != 0)
    {
        return;
    }
    c.varId = varId;
    c.maxVarId = maxVarId;
    CopyLabel(c.label, label);
    c.type = 2;
    c.flashWhenFirstDisplayed = true;
}

void OnscreenTimer::ClearCounter(std::uint32_t varId)
{
    for (OnscreenCounter& c : counters)
    {
        if (c.varId == varId)
        {
            c.varId = 0;
            c.maxVarId = 0;
            c.label[0] = '\0';
            c.type = 0;
            c.enabled = false;
        }
    }
}

void OnscreenTimer::SetCounterFlashWhenFirstDisplayed(std::uint32_t varId, bool flash)
{
    for (OnscreenCounter& c : counters)
    {
        if (c.varId == varId)
        {
            c.flashWhenFirstDisplayed = flash;
        }
    }
}

void OnscreenTimer::SetClockBeepCountdownSecs(std::uint32_t varId, std::uint32_t seconds)
{
    if (clock.varId == varId)
    {
        clock.beepCountdownSecs = seconds;
    }
}

bool OnscreenTimer::Process(const Vars& vars, const Step& step)
{
    if (step.replayPlayback || paused)
    {
        return false;
    }
    if (clock.varId == 0)
    {
        return false;
    }
    // _ftol(ms_fTimeStep * 0.02f * 1000.0f) at the game's 24-bit x87 precision.
    const float stepFraction = step.timeStep * 0.02f;
    const auto ms = static_cast<std::int32_t>(stepFraction * 1000.0f);
    const std::int32_t value = vars.get(clock.varId);
    const std::int32_t seconds = value / 1000;
    if (!clock.countDown)
    {
        vars.set(clock.varId, value + ms);
        return false;
    }
    const std::int32_t left = value - ms;
    vars.set(clock.varId, left);
    if (left < 0)
    {
        vars.set(clock.varId, 0);
        clock.varId = 0;
        clock.label[0] = '\0';
        clock.enabled = false;
        return false;
    }
    // The seconds before this step, compared unsigned.
    return static_cast<std::uint32_t>(seconds) < clock.beepCountdownSecs && !step.beepSuppressed;
}

void OnscreenTimer::ProcessForDisplay(const Vars& vars, bool frontendReady)
{
    if (!frontendReady)
    {
        return;
    }
    displayed = false;
    clock.enabled = false;
    if (clock.varId != 0)
    {
        const std::int32_t seconds = vars.get(clock.varId) / 1000;
        std::snprintf(clock.text.data(), clock.text.size(), "%02d:%02d", seconds / 60 % 100, seconds % 60);
        clock.enabled = true;
        displayed = true;
    }
    for (OnscreenCounter& c : counters)
    {
        c.enabled = false;
        if (c.varId == 0)
        {
            continue;
        }
        const std::int32_t raw = vars.get(c.varId);
        const std::int32_t value = raw < 0 ? 0 : raw;
        if (c.type <= 1)
        {
            std::snprintf(c.text.data(), c.text.size(), "%d", value);
        }
        else if (c.type == 2)
        {
            std::snprintf(c.text.data(), c.text.size(), "%d / %d", value, vars.get(c.maxVarId));
        }
        c.enabled = true;
        displayed = true;
    }
}

} // namespace sa

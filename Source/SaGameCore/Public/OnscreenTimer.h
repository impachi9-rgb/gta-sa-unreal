#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>

// CUserDisplay::OnscnTimer (COnscreenTimer at 0xBA1788) as gta_sa.exe 1.0 US runs it: the mission
// clock that counts a script variable down (or up) and the four counters the HUD shows under
// it. Most of COnscreenTimer's methods are SecuROM stubs in the executable (JMP 0x015xxxxx); the
// addresses below are the stubs, the code was read where they jump. docs/notes/odd-jobs.ru.md.
namespace sa {

// COnscreenTimerEntry (0x40 bytes).
struct OnscreenClock {
    std::uint32_t varId{};                    // +0x00: the byte offset of a global in script space
    std::array<char, 10> label{};             // +0x04: the GXT key of its description
    std::array<char, 42> text{};              // +0x0E: "%02d:%02d" (ProcessForDisplayClock)
    bool enabled{};                           // +0x38: shown this frame
    bool countDown{true};                     // +0x39: m_nTimerDirection, 1 counts down
    std::uint32_t beepCountdownSecs{12};      // +0x3C
};

// COnscreenCounterEntry (0x44 bytes).
struct OnscreenCounter {
    std::uint32_t varId{};                    // +0x00
    std::uint32_t maxVarId{};                 // +0x04: AddCounterCounter's second variable
    std::array<char, 10> label{};             // +0x08
    std::uint16_t type{};                     // +0x12: 0 number, 1 bar, 2 counter of a counter
    std::array<char, 42> text{};              // +0x14: "%d" or "%d / %d"
    bool enabled{};                           // +0x3E: shown this frame
    bool flashWhenFirstDisplayed{true};       // +0x3F
    std::uint8_t colourId{};                  // +0x40
};

class SA_CORE_API OnscreenTimer {
public:
    OnscreenClock clock;
    std::array<OnscreenCounter, 4> counters{};
    bool displayed{};                         // +0x150: anything shown
    bool paused{};                            // +0x151: FREEZE_ONSCREEN_TIMER

    // The script space as the timer reads and writes it (CTheScripts::ScriptSpace + varId).
    struct Vars {
        std::function<std::int32_t(std::uint32_t)> get;
        std::function<void(std::uint32_t, std::int32_t)> set;
    };

    void Init();                                                                   // 0x44CBC0
    // AddClock(varId, label, countDown) (0x44CD50): only when the clock is free.
    void AddClock(std::uint32_t varId, const char* label, bool countDown);
    void ClearClock(std::uint32_t varId);                                          // 0x44CE60
    // AddCounter(varId, type, label, slot) (0x44CDA0): only when that counter is free; colour 3.
    void AddCounter(std::uint32_t varId, std::uint16_t type, const char* label, std::uint16_t slot);
    // AddCounterCounter(varId, maxVarId, label, slot) (0x44CE00): type 2.
    void AddCounterCounter(std::uint32_t varId, std::uint32_t maxVarId, const char* label, std::uint16_t slot);
    void ClearCounter(std::uint32_t varId);                                        // 0x44CE80
    void SetCounterFlashWhenFirstDisplayed(std::uint32_t varId, bool flash);       // 0x44CEB0
    // SetClockBeepCountdownSecs(varId, seconds) (0x44CEE0). The executable walks four entries
    // with the clock's 0x40 stride from the clock, so the last three compare and write bytes
    // inside the counters; only the clock's own entry is ported (logged by the caller).
    void SetClockBeepCountdownSecs(std::uint32_t varId, std::uint32_t seconds);

    struct Step {
        float timeStep{1.0f};                 // CTimer::ms_fTimeStep
        bool replayPlayback{};                // CReplay::Mode == 1 (0xA43088)
        bool beepSuppressed{};                // the byte at 0xB6F065
    };
    // COnscreenTimer::Process (0x44CD30) -> COnscreenTimerEntry::Process (0x44CB10): true when
    // the frontend event 0x21 (the countdown beep) is reported this frame.
    bool Process(const Vars& vars, const Step& step);
    // COnscreenTimer::ProcessForDisplay (0x44CC20), the clock's part
    // (COnscreenTimerEntry::ProcessForDisplayClock 0x44CA40) and the enabled flags of the
    // counters. `frontendReady` is the byte at 0xBAA45D; without it nothing changes.
    void ProcessForDisplay(const Vars& vars, bool frontendReady);
};

} // namespace sa

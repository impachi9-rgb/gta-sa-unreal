// CClock of gta_sa.exe 1.0 US (0x52CD90..0x52D18F) as owned state: the clock globals of
// 0xB70144..0xB7015F, with the time and the cheats passed in. Private/GameClock.cpp cites each
// function; tests/clock_exe_comparison.cpp checks them against the executable.
#pragma once

#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

struct ClockState {
    std::uint32_t millisecondsPerMinute{1000};
    std::uint32_t lastTick{};
    std::uint16_t seconds{};
    std::uint8_t minutes{};
    std::uint8_t hours{12};
    std::uint8_t day{1};
    std::uint8_t month{1};
    std::uint8_t weekday{4};
};

struct ClockControls {
    bool freeze{};
    bool faster{};
    bool alwaysMidnight{};
    bool orangeSky{};
};

struct StoredClock {
    std::uint16_t seconds{};
    std::uint8_t minutes{};
    std::uint8_t hours{};
    std::uint8_t day{};
    std::uint8_t month{};
};

class SA_CORE_API GameClock {
public:
    bool Initialise(std::uint32_t millisecondsPerMinute, std::uint32_t now);
    std::uint32_t Update(std::uint32_t now, ClockControls controls = {});
    void SetTime(std::uint8_t hours, std::uint8_t minutes,
        std::uint8_t weekday, std::uint32_t now);
    void Normalise();
    void OffsetDay(bool forward);
    void Store();
    void Restore();
    // The full 32 bits: the script command (0x468298) stores EAX, which wraps when hours > 23.
    std::uint32_t MinutesUntil(std::uint8_t hours, std::uint8_t minutes) const;
    bool IsTimeInRange(std::uint8_t from, std::uint8_t to) const;
    ClockState& State() { return state_; }
    const ClockState& State() const { return state_; }
    bool HasStoredClock() const { return stored_; }
    // The stored clock (CClock::ms_Stored_*), which a saved game keeps.
    const StoredClock& Stored() const { return saved_; }
    void SetStored(const StoredClock& saved, bool stored) { saved_ = saved; stored_ = stored; }

private:
    std::uint32_t AdvanceMinute();

    ClockState state_{};
    StoredClock saved_{};
    bool stored_{};
};

}


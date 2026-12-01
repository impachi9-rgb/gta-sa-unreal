#include "GameClock.h"

// CClock of gta_sa.exe 1.0 US, read from its instructions (0x52CD90..0x52D18F). The clock
// globals live at 0xB70144..0xB7015F; the day table at 0x8CCF24. tools/prepare_clock_exe_oracle.py
// and tests/clock_exe_comparison.cpp compare every function here with the executable.

namespace sa {
namespace {

// 0x8CCF24: the executable reads it at month - 1 (0x8CCF23 + month), February with 29 days.
constexpr std::uint8_t kDaysInMonth[12]{31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

std::uint8_t DaysIn(std::uint8_t month) {
    return kDaysInMonth[month - 1];
}

}

// 0x52CD90. The zero check is the port's: Update divides by the minute length.
bool GameClock::Initialise(std::uint32_t millisecondsPerMinute, std::uint32_t now) {
    if (millisecondsPerMinute == 0) {
        return false;
    }
    state_.millisecondsPerMinute = millisecondsPerMinute;
    state_.month = 1;
    state_.day = 1;
    state_.lastTick = now;
    state_.hours = 12;
    state_.minutes = 0;
    state_.seconds = 0;
    stored_ = false;
    state_.weekday = 4;
    return true;
}

// 0x52CF10. A minute passes when the time since the last tick is greater than a minute's length
// (a signed compare, JG: a tick in the future waits), or every frame with the faster-clock cheat
// (0x96913B), unless always-midnight (0x969167) or the orange-sky cheat (0x969168) holds the
// clock. The seconds are then the share of the current minute: an unsigned 32-bit
// (now - lastTick) * 60 / length. controls.freeze is not in the executable: the host's
// -SaFreezeClock checks hold the time with it.
std::uint32_t GameClock::Update(std::uint32_t now, ClockControls controls) {
    std::uint32_t daysPassed = 0;
    if (controls.freeze) {
        state_.lastTick = now;
    } else {
        const std::int32_t sinceTick = static_cast<std::int32_t>(now - state_.lastTick);
        const bool minuteDue = sinceTick > static_cast<std::int32_t>(state_.millisecondsPerMinute);
        if ((minuteDue || controls.faster) && !controls.alwaysMidnight && !controls.orangeSky) {
            ++state_.minutes;
            state_.lastTick += state_.millisecondsPerMinute;
            if (controls.faster) {
                state_.lastTick = now;
            }
            daysPassed = AdvanceMinute();
        }
    }
    state_.seconds = static_cast<std::uint16_t>((now - state_.lastTick) * 60u / state_.millisecondsPerMinute);
    return daysPassed;
}

// The roll-over of 0x52CF71..0x52D001 after the minute was added. A new day counts the
// days-passed statistic (CStats::IncrementStat(0x86, 1.0)), returned here. The month rolls when
// the new day reaches the month's length (one day early: the 31st of January becomes the 1st of
// February), not when it passes it as in OffsetDay.
std::uint32_t GameClock::AdvanceMinute() {
    if (state_.minutes < 60) {
        return 0;
    }
    state_.minutes = 0;
    if (++state_.hours < 24) {
        return 0;
    }
    state_.hours = 0;
    ++state_.day;
    if (state_.weekday == 7) {
        state_.weekday = 1;
    } else {
        ++state_.weekday;
    }
    if (state_.day >= DaysIn(state_.month)) {
        state_.day = 1;
        ++state_.month;
        if (state_.month > 12) {
            state_.month = 1;
        }
    }
    return 1;
}

// 0x52CDE0: each unit carries whole multiples into the next (byte arithmetic, so a large carry
// wraps), then a day past 31 starts the next month and a month past 12 goes back to January.
void GameClock::Normalise() {
    if (state_.seconds >= 60) {
        const std::uint16_t carry = static_cast<std::uint16_t>(state_.seconds / 60);
        state_.minutes = static_cast<std::uint8_t>(state_.minutes + carry);
        state_.seconds = static_cast<std::uint16_t>(state_.seconds - carry * 60);
    }
    if (state_.minutes >= 60) {
        const std::uint8_t carry = static_cast<std::uint8_t>(state_.minutes / 60);
        state_.hours = static_cast<std::uint8_t>(state_.hours + carry);
        state_.minutes = static_cast<std::uint8_t>(state_.minutes - carry * 60);
    }
    if (state_.hours >= 24) {
        const std::uint8_t carry = static_cast<std::uint8_t>(state_.hours / 24);
        state_.day = static_cast<std::uint8_t>(state_.day + carry);
        state_.hours = static_cast<std::uint8_t>(state_.hours - carry * 24);
    }
    if (state_.day > 31) {
        ++state_.month;
        state_.day = 1;
    }
    if (state_.month > 12) {
        state_.month = 1;
    }
}

// 0x52D0B0: a day forwards (the month rolls once the day passes its length) or backwards (from
// the 1st to the last day of the month before), and the weekday with it.
void GameClock::OffsetDay(bool forward) {
    if (forward) {
        ++state_.day;
        if (state_.day > DaysIn(state_.month)) {
            state_.day = 1;
            ++state_.month;
            if (state_.month > 12) {
                state_.month = 1;
            }
        }
        ++state_.weekday;
        if (state_.weekday > 7) {
            state_.weekday = 1;
        }
        return;
    }
    --state_.day;
    if (state_.day == 0) {
        --state_.month;
        if (state_.month == 0) {
            state_.month = 12;
        }
        state_.day = DaysIn(state_.month);
    }
    --state_.weekday;
    if (state_.weekday == 0) {
        state_.weekday = 7;
    }
}

// 0x52D150: a nonzero weekday also moves on to the next day; then 0x52CDE0 tidies the result.
void GameClock::SetTime(std::uint8_t hours, std::uint8_t minutes, std::uint8_t weekday, std::uint32_t now) {
    state_.lastTick = now;
    state_.hours = hours;
    state_.minutes = minutes;
    if (weekday != 0) {
        state_.weekday = weekday;
        ++state_.day;
    }
    state_.seconds = 0;
    Normalise();
}

// 0x52D020: month, day, hours, minutes and seconds into 0xB70148..0xB7014D; 0xB70144 = 1.
void GameClock::Store() {
    saved_.month = state_.month;
    saved_.day = state_.day;
    saved_.hours = state_.hours;
    saved_.minutes = state_.minutes;
    saved_.seconds = state_.seconds;
    stored_ = true;
}

// 0x52D070: the stored fields back; the stored flag and the weekday stay as they are.
void GameClock::Restore() {
    state_.month = saved_.month;
    state_.day = saved_.day;
    state_.hours = saved_.hours;
    state_.minutes = saved_.minutes;
    state_.seconds = saved_.seconds;
}

// 0x52CEB0: minutes of the day from now to the given time, through midnight when it is earlier.
std::uint32_t GameClock::MinutesUntil(std::uint8_t hours, std::uint8_t minutes) const {
    const std::uint32_t now = state_.hours * 60u + state_.minutes;
    std::uint32_t target = hours * 60u + minutes;
    if (target < now) {
        target += 24u * 60u;
    }
    return target - now;
}

// 0x52CEE0 (body in the protected section): [from, to) of the hours, wrapping past midnight
// when from is after to.
bool GameClock::IsTimeInRange(std::uint8_t from, std::uint8_t to) const {
    const std::uint8_t hours = state_.hours;
    if (from > to) {
        return hours >= from || hours < to;
    }
    return hours >= from && hours < to;
}

}

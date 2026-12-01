#include "GameClock.h"

#include <cstdlib>
#include <iostream>

namespace {

void Check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void TickBoundaries() {
    sa::GameClock clock;
    Check(clock.Initialise(1000, 0), "initialization");
    Check(!clock.Initialise(0, 0), "zero duration must be rejected");
    clock.Update(1000);
    Check(clock.State().minutes == 0 && clock.State().seconds == 60,
        "the exact threshold must not advance a minute");
    clock.Update(1001);
    Check(clock.State().minutes == 1 && clock.State().lastTick == 1000,
        "the next millisecond must advance a minute");
    clock.Update(10000);
    Check(clock.State().minutes == 2 && clock.State().seconds == 480,
        "one update must not consume all accumulated minutes");
    clock.Initialise(1000, 0xFFFFFF00u);
    clock.Update(745);
    Check(clock.State().minutes == 1 && clock.State().lastTick == 744,
        "the injected 32-bit timer must wrap");
}

void CalendarQuirks() {
    sa::GameClock clock;
    auto& state = clock.State();
    state.day = 30;
    state.hours = 23;
    state.minutes = 59;
    state.weekday = 7;
    Check(clock.Update(1001) == 1, "midnight must emit one days-passed event");
    Check(state.month == 2 && state.day == 1 && state.weekday == 1,
        "Update rolls the month a day early, as 0x52CFE0 does");
    clock.Initialise(1000, 0);
    state.day = 30;
    clock.OffsetDay(true);
    Check(state.month == 1 && state.day == 31, "OffsetDay uses a different boundary");
    clock.OffsetDay(true);
    Check(state.month == 2 && state.day == 1, "OffsetDay next month");
    clock.OffsetDay(false);
    Check(state.month == 1 && state.day == 31, "OffsetDay previous month");
    state.month = 2;
    state.day = 1;
    state.hours = 25;
    state.minutes = 0;
    state.day = 31;
    state.month = 12;
    clock.Normalise();
    Check(state.hours == 1 && state.day == 1 && state.month == 1, "normalization");
}

void ControlsAndStorage() {
    sa::GameClock clock;
    sa::ClockControls controls;
    controls.faster = true;
    clock.Update(0, controls);
    Check(clock.State().minutes == 1, "faster clock advances once per call");
    controls.freeze = true;
    clock.Update(5000, controls);
    Check(clock.State().minutes == 1 && clock.State().seconds == 0,
        "freeze takes precedence over faster clock");
    controls = {};
    controls.alwaysMidnight = true;
    clock.Update(7000, controls);
    Check(clock.State().minutes == 1 && clock.State().seconds == 120,
        "always-midnight suppression retains accumulated seconds");
    clock.SetTime(23, 50, 0, 7000);
    Check(clock.MinutesUntil(0, 10) == 20, "minutes-until crosses midnight");
    Check(clock.IsTimeInRange(22, 6) && !clock.IsTimeInRange(23, 23),
        "time windows wrap and equal endpoints are empty");
    clock.Store();
    clock.SetTime(4, 5, 2, 9000);
    clock.Restore();
    Check(clock.HasStoredClock() && clock.State().hours == 23,
        "stored time must restore");
    Check(clock.State().weekday == 2 && clock.State().lastTick == 9000,
        "restore must not restore weekday or timer baseline");
}

}

int main() {
    static_assert(sizeof(void*) == 8);
    TickBoundaries();
    CalendarQuirks();
    ControlsAndStorage();
    std::cout << "Clock boundary, calendar, controls and storage checks passed (x64).\n";
}


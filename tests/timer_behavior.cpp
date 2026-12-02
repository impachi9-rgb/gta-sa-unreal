#include "GameTimer.h"

#include <iostream>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of CTimer (0x561B10, 0x5618D0).
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

}

int main() {
    sa::GameTimer timer;
    timer.Initialise(0, 1);
    Check(timer.State().timeStep == 1.f && timer.State().timeInMillisecondsNonClipped == 1, "initial values");
    timer.Update(16);
    Check(timer.State().timeInMilliseconds == 16 && timer.State().timeInMillisecondsNonClipped == 17,
        "a 16 ms frame advances both clocks");
    Check(timer.State().timeStep == 0.8f && timer.State().frameCounter == 1, "time step is in 1/50 s");

    timer.Update(16 + 5000);
    Check(timer.State().timeInMilliseconds == 316 && timer.State().timeInMillisecondsNonClipped == 5017,
        "a hitch advances game time by at most 300 ms");
    Check(timer.State().timeStep == 3.f && timer.State().oldTimeStep == 0.8f, "time step clips at 3");

    timer.Update(16 + 5000);
    Check(timer.State().timeStep == 0.01f, "an empty frame still steps 0.01");

    timer.SetUserPause(true);
    timer.Update(16 + 5000 + 100);
    Check(timer.State().timeInMilliseconds == 316 && timer.State().timeInMillisecondsPauseMode == 5117,
        "pause stops game time but not pause-mode time");
    Check(timer.State().timeStep == 0.00001f, "paused step is the 1e-5 floor");
    timer.SetUserPause(false);

    sa::GameTimer counter;
    counter.Initialise(0, 10000); // QueryPerformanceCounter at 10 MHz
    counter.Update(165000);
    Check(counter.State().timeInMilliseconds == 16 && counter.State().timeInMillisecondsNonClipped == 17,
        "fractional milliseconds truncate");
    counter.SetTimeScale(0.5f);
    counter.Update(165000 + 200000);
    Check(counter.State().timeInMilliseconds == 26, "time scale slows game time");

    // UpdateFixed: the host's 30 Hz step, 33/33/34 ms with the step 50/30 each time.
    sa::GameTimer fixed;
    fixed.Initialise(0, 1);
    for (std::uint32_t step = 0; step < 30; ++step) {
        fixed.UpdateFixed((step + 1) * 1000 / 30 - step * 1000 / 30, 50.0f / 30.0f);
        Check(fixed.State().timeStep == 50.0f / 30.0f, "a fixed step keeps its time step");
    }
    Check(fixed.State().timeInMilliseconds == 1000 && fixed.State().timeInMillisecondsNonClipped == 1001 &&
              fixed.State().timeInMillisecondsPauseMode == 1001,
        "thirty 30 Hz steps are one second on every clock");
    Check(fixed.State().frameCounter == 30 && fixed.State().previousTimeInMilliseconds == 966 &&
              fixed.State().pPreviousTimeInMilliseconds == 933,
        "fixed steps count frames and keep the previous times");
    Check(fixed.State().oldTimeStep == 50.0f / 30.0f, "the old step is the last fixed step");
    fixed.SetUserPause(true);
    fixed.UpdateFixed(33, 50.0f / 30.0f);
    Check(fixed.State().timeInMilliseconds == 1000 && fixed.State().timeInMillisecondsPauseMode == 1034 &&
              fixed.State().timeStep == 0.00001f,
        "a paused fixed step moves only pause-mode time");
    fixed.SetUserPause(false);
    fixed.SetTimeScale(0.5f);
    fixed.UpdateFixed(34, 50.0f / 30.0f);
    Check(fixed.State().timeInMilliseconds == 1017 && fixed.State().timeStep == 25.0f / 30.0f,
        "the time scale halves a fixed step");
    fixed.SetTimeScale(1.0f);
    fixed.UpdateFixed(1000, 50.0f);
    Check(fixed.State().timeInMilliseconds == 1317 && fixed.State().timeStep == 3.0f,
        "a long fixed step clips like Update");

    // Suspension compensates the frame origin; wall time spent suspended is
    // excluded from the next update, including nested suspension.
    sa::GameTimer suspension;
    suspension.Initialise(100, 10);
    unsigned reads = 0;
    suspension.Suspend([&] { ++reads; return std::uint64_t{150}; });
    suspension.Update(200);
    suspension.Suspend([&] { ++reads; return std::uint64_t{250}; });
    suspension.Suspend([&] { ++reads; return std::uint64_t{999}; });
    suspension.Resume([&] { ++reads; return std::uint64_t{999}; });
    suspension.Resume([&] { ++reads; return std::uint64_t{350}; });
    suspension.Update(450);
    Check(reads == 2 && suspension.State().timeInMilliseconds == 25,
        "nested suspension samples only the outer interval and excludes it from game time");

    if (failures) {
        return 1;
    }
    std::cout << "Timer behaviour checks passed.\n";
}

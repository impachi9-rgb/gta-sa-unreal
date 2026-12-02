#include "GameTimer.h"

#include <bit>

namespace sa {
namespace {

// _ftol2 (0x821B40): truncate through a 64-bit integer and keep the low 32 bits.
std::uint32_t Truncate(float value) {
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

constexpr float kMinimumStep = std::bit_cast<float>(0x3727C5ACu); // 0x858C14, 1e-5

}

void GameTimer::Initialise(std::uint64_t now, std::uint32_t ticksPerMillisecond) {
    state_ = {};
    state_.timerDivider = ticksPerMillisecond;
    state_.renderStartTime = now;
}

void GameTimer::Update(std::uint64_t now, bool snapShotActive) {
    auto& s = state_;
    s.timerActive = true; // CTimer::Update, 0x561B3C
    s.gameFps = 1000.0f / static_cast<float>(s.timeInMillisecondsNonClipped - s.previousTimeInMillisecondsNonClipped);
    s.pppPreviousTimeInMilliseconds = s.ppPreviousTimeInMilliseconds;
    s.ppPreviousTimeInMilliseconds = s.pPreviousTimeInMilliseconds;
    s.pPreviousTimeInMilliseconds = s.previousTimeInMilliseconds;
    s.previousTimeInMilliseconds = s.timeInMilliseconds;
    s.previousTimeInMillisecondsNonClipped = s.timeInMillisecondsNonClipped;

    const std::uint64_t before = s.renderStartTime;
    s.renderStartTime = now;
    float delta = static_cast<float>(static_cast<std::int64_t>(now - before));
    const bool paused = s.userPause || s.codePause;
    if (!paused) {
        delta = s.timeScale * delta;
    }
    s.timeInMillisecondsPauseMode = Truncate(
        static_cast<float>(s.timeInMillisecondsPauseMode) + delta / static_cast<float>(s.timerDivider));
    if (paused) {
        delta = 0.0f;
    }
    UpdateVariables(delta, snapShotActive);
    s.frameCounter++;
}

void GameTimer::UpdateFixed(std::uint32_t milliseconds, float timeStep) {
    auto& s = state_;
    s.timerActive = true; // the fixed-step host performs the same frame bookkeeping
    s.gameFps = 1000.0f / static_cast<float>(s.timeInMillisecondsNonClipped - s.previousTimeInMillisecondsNonClipped);
    s.pppPreviousTimeInMilliseconds = s.ppPreviousTimeInMilliseconds;
    s.ppPreviousTimeInMilliseconds = s.pPreviousTimeInMilliseconds;
    s.pPreviousTimeInMilliseconds = s.previousTimeInMilliseconds;
    s.previousTimeInMilliseconds = s.timeInMilliseconds;
    s.previousTimeInMillisecondsNonClipped = s.timeInMillisecondsNonClipped;

    const bool paused = s.userPause || s.codePause;
    const float scale = paused ? 0.0f : s.timeScale;
    s.timeInMillisecondsPauseMode +=
        paused || s.timeScale == 1.0f ? milliseconds : Truncate(static_cast<float>(milliseconds) * s.timeScale);
    const std::uint32_t elapsed = scale == 1.0f ? milliseconds : Truncate(static_cast<float>(milliseconds) * scale);
    s.timeInMillisecondsNonClipped += elapsed;
    s.timeInMilliseconds += elapsed > 300 ? 300 : elapsed;
    s.timeStepNonClipped = timeStep * scale;
    if (s.timeStepNonClipped < 0.01f && !paused) {
        s.timeStepNonClipped = 0.01f;
    }
    s.oldTimeStep = s.timeStep;
    const float step = s.timeStepNonClipped < 3.0f ? s.timeStepNonClipped : 3.0f;
    s.timeStep = step > kMinimumStep ? step : kMinimumStep;
    s.frameCounter++;
}

void GameTimer::UpdateVariables(float timeElapsed, bool snapShotActive) {
    auto& s = state_;
    const float delta = timeElapsed / static_cast<float>(s.timerDivider);
    // The executable truncates the float sum, so the counter loses precision past 2^24 ms.
    s.timeInMillisecondsNonClipped = Truncate(static_cast<float>(s.timeInMillisecondsNonClipped) + delta);
    s.timeStepNonClipped = 0.05f * delta;
    std::uint32_t clipped = Truncate(delta);
    if (clipped > 300) {
        clipped = 300;
    }
    s.timeInMilliseconds += clipped;
    if (s.timeStepNonClipped < 0.01f && !s.userPause && !s.codePause && !snapShotActive) {
        s.timeStepNonClipped = 0.01f;
    }
    s.oldTimeStep = s.timeStep;
    const float step = s.timeStepNonClipped < 3.0f ? s.timeStepNonClipped : 3.0f;
    s.timeStep = step > kMinimumStep ? step : kMinimumStep;
}

// CTimer::Shutdown, 0x5618C0.
void GameTimer::Shutdown() { state_.timerActive = false; }

// CTimer::Suspend, 0x5619D0. Unsigned wrap to zero also samples the counter.
void GameTimer::Suspend(const std::function<std::uint64_t()>& timerCounter) {
    if (!state_.timerActive) return;
    ++state_.suspendCount;
    if (state_.suspendCount <= 1) state_.suspendStart = timerCounter();
}

// CTimer::Resume, 0x561A00: no clamp for an unmatched resume.
void GameTimer::Resume(const std::function<std::uint64_t()>& timerCounter) {
    if (!state_.timerActive) return;
    --state_.suspendCount;
    if (state_.suspendCount == 0) {
        const auto now = timerCounter();
        state_.renderStartTime += now - state_.suspendStart;
    }
}

// CTimer::GetCyclesPerMillisecond, 0x561A40.
std::uint32_t GameTimer::GetCyclesPerMillisecond() const { return state_.timerDivider; }

// CTimer::GetCyclesPerFrame, 0x561A50. FILD is exact; only FADD/FMUL
// round at PC=24. Preserve the optional FADD before the multiplication.
std::uint32_t GameTimer::GetCyclesPerFrame() const {
    const auto signedDivider = std::bit_cast<std::int32_t>(state_.timerDivider);
    double divider = static_cast<double>(signedDivider);
    if (signedDivider < 0) divider = static_cast<float>(divider + 4294967296.0);
    return Truncate(static_cast<float>(divider * 20.0));
}

// CTimer::GetCurrentTimeInCycles, 0x561A80. This always reads QPC rather
// than the configurable timer function, and only its low 32 bits are used.
std::uint32_t GameTimer::GetCurrentTimeInCycles(
    const std::function<std::uint64_t()>& performanceCounter) const {
    const auto now = performanceCounter();
    return static_cast<std::uint32_t>(now) - static_cast<std::uint32_t>(state_.renderStartTime);
}

// CTimer::Stop, 0x561AA0.
void GameTimer::Stop() {
    auto& s = state_;
    s.pppPreviousTimeInMilliseconds = s.timeInMilliseconds;
    s.ppPreviousTimeInMilliseconds = s.timeInMilliseconds;
    s.pPreviousTimeInMilliseconds = s.timeInMilliseconds;
    s.previousTimeInMilliseconds = s.timeInMilliseconds;
    s.timerActive = false;
    s.previousTimeInMillisecondsNonClipped = s.timeInMillisecondsNonClipped;
}

// CTimer::GetIsSlowMotionActive, 0x561AD0: unordered comparison is false.
bool GameTimer::IsSlowMotionActive() const { return state_.timeScale < 1.0f; }

// CTimer::StartUserPause, 0x561AF0; EndUserPause, 0x561B00.
void GameTimer::StartUserPause() { state_.userPause = true; }
void GameTimer::EndUserPause() { state_.userPause = false; }

}

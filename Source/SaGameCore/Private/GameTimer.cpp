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

}

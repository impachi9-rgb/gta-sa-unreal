#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

namespace sa {

// CTimer globals, named as in gta-reversed.
struct TimerState {
    std::uint32_t timeInMilliseconds{};
    std::uint32_t timeInMillisecondsNonClipped{1};
    std::uint32_t timeInMillisecondsPauseMode{1};
    std::uint32_t previousTimeInMilliseconds{};
    std::uint32_t pPreviousTimeInMilliseconds{};
    std::uint32_t ppPreviousTimeInMilliseconds{};
    std::uint32_t pppPreviousTimeInMilliseconds{};
    std::uint32_t previousTimeInMillisecondsNonClipped{};
    std::uint32_t frameCounter{};
    std::uint32_t timerDivider{1};
    std::uint64_t renderStartTime{};
    float timeStep{1.0f};
    float timeStepNonClipped{};
    float oldTimeStep{1.0f};
    float timeScale{1.0f};
    float gameFps{};
    bool userPause{};
    bool codePause{};
    // Update activates the timer; Stop/Shutdown deactivate it. Initialise alone does not.
    bool timerActive{};
    std::uint32_t suspendCount{};
    std::uint64_t suspendStart{};
};

// CTimer::Initialise, Update and UpdateVariables (0x5617E0, 0x561B10, 0x5618D0), ported
// from the gta_sa.exe 1.0 US disassembly. The host passes its timer value and the
// timer ticks per millisecond, like ms_fnTimerFunction and m_snTimerDivider.
class SA_CORE_API GameTimer {
public:
    void Initialise(std::uint64_t now, std::uint32_t ticksPerMillisecond);
    void Update(std::uint64_t now, bool snapShotActive = false);
    void UpdateVariables(float timeElapsed, bool snapShotActive = false);
    void Shutdown();
    void Suspend(const std::function<std::uint64_t()>& timerCounter);
    void Resume(const std::function<std::uint64_t()>& timerCounter);
    std::uint32_t GetCyclesPerMillisecond() const;
    std::uint32_t GetCyclesPerFrame() const;
    std::uint32_t GetCurrentTimeInCycles(const std::function<std::uint64_t()>& performanceCounter) const;
    void Stop();
    bool IsSlowMotionActive() const;
    void StartUserPause();
    void EndUserPause();
    // Not in the exe: the host's fixed simulation step (docs/notes/fixed-step.ru.md). The same
    // bookkeeping as Update for a frame that lasted exactly `milliseconds` with the step
    // `timeStep` (50 / Hz), without reading a clock: a 30 Hz host passes 33, 33, 34 ms and
    // 50/30, the values of a steady 30 FPS frame without the truncation drift of Update.
    // Pauses and the time scale act as in Update; the step keeps Update's 1e-5 .. 3 range.
    void UpdateFixed(std::uint32_t milliseconds, float timeStep);
    void SetUserPause(bool paused) { state_.userPause = paused; }
    void SetCodePause(bool paused) { state_.codePause = paused; }
    void SetTimeScale(float scale) { state_.timeScale = scale; }
    const TimerState& State() const { return state_; }
    // For a loaded game (CSimpleVariablesSaveStructure::Extract writes the globals).
    TimerState& MutableState() { return state_; }

private:
    TimerState state_;
};

}

#pragma once

#include <cmath>
#include <cstdint>

namespace sa {

// Not in the executable: step-rate independence (docs/notes/sim-rate.ru.md).
//
// gta_sa.exe runs its game code once per drawn frame and was tuned at 30 FPS. Most of it scales
// with CTimer::ms_fTimeStep, but some of it does not: a factor applied once a frame, a random
// chance rolled once a frame, a counter of frames, a frame's milliseconds truncated to an
// integer. The port steps the game at a fixed rate that need not be 30 Hz; with `scaled` set,
// the sites listed in the note turn their per-frame quantity into this step's share of a
// 30 FPS frame, so that what happens per second is what the executable does at 30 FPS.
//
// A default StepRate is off: every site runs the executable's per-frame arithmetic unchanged,
// which is what the oracles compare and what the port does at 30 Hz.
struct StepRate {
    // The switch. The host sets it whenever the step is not 1/30 s.
    bool scaled{};
    // This step in frames of 30 FPS (30 / steps per second): 0.5 at 60 Hz.
    float frames{1.0f};
    // A frame of 30 FPS began in this step: the steps at which per-frame events (a frame
    // counter test, a per-frame random roll, a per-frame count) take place. Always true when
    // off; at 60 Hz every second step.
    bool frameTick{true};
    // CTimer::m_FrameCounter as it would count at 30 FPS: advances once per frameTick. The host
    // gives it to the sites that test the frame counter.
    std::uint32_t frameCounter{};
    // CTimer::GetTimeStepInMS truncated (_ftol(ms_fTimeStep * 0.02 * 1000)), the whole
    // milliseconds a timer of the executable adds per frame, as this step's share: the 30 FPS
    // frame's truncated milliseconds times `frames`, with the fraction carried to the next
    // step by the host. Over a second it adds what 30 frames add (33 each, 990 ms).
    std::uint32_t frameMs{};

    // True on the steps at which a once-a-frame event of the executable happens.
    bool Tick() const { return !scaled || frameTick; }
    // A factor applied once a frame (x *= k): its share for this step.
    float Decay(float k) const { return scaled ? std::pow(k, frames) : k; }
    // A fraction of a gap closed once a frame (x += (t - x) * f): its share for this step, so
    // that `frames` steps close what one frame closed.
    float Share(float f) const { return scaled ? 1.0f - std::pow(1.0f - f, frames) : f; }
    // An amount added once a frame without the time step: its share for this step.
    float PerFrame(float amount) const { return scaled ? amount * frames : amount; }
    // A truncated frame time: the executable's own value when off, this step's share when on.
    std::uint32_t FrameMs(std::uint32_t exeMilliseconds) const { return scaled ? frameMs : exeMilliseconds; }
};

}

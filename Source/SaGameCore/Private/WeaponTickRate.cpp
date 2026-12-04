#include "WeaponTickRate.h"

#include <cstdlib>

namespace sa {

namespace {

constexpr std::int32_t kWholeMsRates[] = {40, 50, 100, 125, 200, 250, 500, 1000};

std::uint32_t FrameMilliseconds(std::int32_t hz) { return static_cast<std::uint32_t>(1000 / hz); }

}

float ExeFrameTimeStep(float milliseconds) {
    // 0x561907: FLD 0.05 (0x858C28), FMUL: one single-precision product (PC 24).
    float step = milliseconds * 0.05f;
    // 0x561937: under 0.01 while not paused, 0.01 (0x3C23D70A); SetTimeStep's 3.0 (0x858B3C).
    if (step < 0.01f) {
        step = 0.01f;
    }
    return step < 3.0f ? step : 3.0f;
}

float ExeRateTimeStep(std::int32_t hz) {
    return ExeFrameTimeStep(1000.0f / static_cast<float>(hz));
}

std::int32_t NearestWholeMsRate(std::int32_t hz) {
    std::int32_t best = kWholeMsRates[0];
    for (const std::int32_t rate : kWholeMsRates) {
        if (std::abs(rate - hz) <= std::abs(best - hz)) {
            best = rate;
        }
    }
    return best;
}

float GunMoveTimeStep(float timeStep, bool sampGunMove) {
    // samp.dll R1 0x1009B6A0: FLD [esp+4], FMUL 3.0 (0x100D3E98), FSTP [0x10101758].
    return sampGunMove ? timeStep * 3.0f : timeStep;
}

WeaponTickConfig NormalisedWeaponTick(const WeaponTickConfig& config) {
    WeaponTickConfig out = config;
    out.weaponHz = NearestWholeMsRate(config.weaponHz);
    out.moveHz = NearestWholeMsRate(config.moveHz);
    if (out.moveHz > out.weaponHz) {
        out.moveHz = out.weaponHz;
    }
    // The aim walk's frame must hold whole sub-steps (125 Hz has 8 ms, 500 Hz 2 ms: 4 sub-steps).
    while (FrameMilliseconds(out.moveHz) % FrameMilliseconds(out.weaponHz) != 0) {
        std::int32_t lower = kWholeMsRates[0];
        for (const std::int32_t rate : kWholeMsRates) {
            if (rate < out.moveHz) {
                lower = rate;
            }
        }
        out.moveHz = lower;
    }
    return out;
}

void WeaponSubStepClock::Reset(std::uint32_t milliseconds) {
    cursor_ = milliseconds;
    moveCursor_ = milliseconds;
    lastTimeStep_ = 0.0f;
    pendingTick_ = false;
    pendingFrameMs_ = 0;
}

std::int32_t WeaponSubStepClock::Plan(const WeaponTickConfig& config, std::uint32_t stepMs, const StepRate& outer,
                                      std::uint32_t outerFrameMs, WeaponSubStep* out, std::int32_t capacity) {
    const std::uint32_t length = FrameMilliseconds(config.weaponHz);
    const std::uint32_t moveLength = FrameMilliseconds(config.moveHz);
    if (stepMs < cursor_ || capacity <= 0) {
        Reset(stepMs);
        return 0;
    }
    // A clock that jumped (a loaded game, a long pause of the host) keeps only the last sub-steps.
    const std::uint32_t due = (stepMs - cursor_) / length;
    if (due > static_cast<std::uint32_t>(capacity)) {
        Reset(stepMs - static_cast<std::uint32_t>(capacity) * length);
    }
    const float timeStep = ExeRateTimeStep(config.weaponHz);
    const float moveTimeStep = ExeRateTimeStep(config.moveHz);
    std::int32_t count = 0;
    while (cursor_ + length <= stepMs && count < capacity) {
        WeaponSubStep& s = out[count];
        s = WeaponSubStep{};
        s.previousTimeInMilliseconds = cursor_;
        cursor_ += length;
        s.timeInMilliseconds = cursor_;
        s.timeStep = timeStep;
        s.oldTimeStep = lastTimeStep_ > 0.0f ? lastTimeStep_ : timeStep;
        lastTimeStep_ = timeStep;
        if (cursor_ - moveCursor_ >= moveLength) {
            moveCursor_ += moveLength;
            s.moveTick = true;
            s.moveTimeStep = moveTimeStep;
        }
        ++count;
    }
    // A step without a sub-step (shorter than one) hands its 30 FPS event and milliseconds on.
    const bool tick = outer.Tick() || pendingTick_;
    const std::uint32_t frameMs = outerFrameMs + pendingFrameMs_;
    pendingTick_ = count == 0 && tick;
    pendingFrameMs_ = count == 0 ? frameMs : 0;
    for (std::int32_t k = 0; k < count; ++k) {
        WeaponSubStep& s = out[k];
        s.first = k == 0;
        s.last = k == count - 1;
        StepRate& r = s.rate;
        r.scaled = true;
        r.frames = 30.0f / static_cast<float>(config.weaponHz);
        r.frameTick = s.first && tick;
        r.frameCounter = outer.frameCounter;
        const std::uint64_t whole = frameMs;
        r.frameMs = static_cast<std::uint32_t>(whole * static_cast<std::uint64_t>(k + 1) / static_cast<std::uint64_t>(count) -
                                               whole * static_cast<std::uint64_t>(k) / static_cast<std::uint64_t>(count));
    }
    return count;
}

}

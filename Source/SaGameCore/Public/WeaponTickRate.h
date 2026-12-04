#pragma once

#include "SaCoreExport.h"
#include "StepRate.h"

#include <cstdint>

namespace sa {

// Not in the executable: the player's weapon tick rate (docs/notes/weapon-tick-rate.ru.md,
// docs/adr/0223-weapon-tick-rate.ru.md).
//
// gta_sa.exe runs the player's on-foot control and his gun task once per drawn frame, so how a
// weapon handles depends on the frame rate. Players of SA-MP knew it at 95..100 FPS, and with a
// sub-tick plugin (ModernTick) at 500..1000 Hz for the on-foot game. The port steps the world at
// a fixed rate (60 Hz by default); with this deviation on, the player's on-foot step (control,
// gun task, CWeapon::Update, animation, collision) runs as several sub-steps of exactly 1/weaponHz
// s inside it, each with the time step the executable has at that frame rate. The aim walk
// (CTaskSimpleUseGun::ControlGunMove and SetMoveAnim) runs on the sub-steps that close a frame of
// 1/moveHz s, with that frame's time step: the executable at moveHz FPS.
//
// Off, the port is unchanged: one ped step per fixed step.
struct WeaponTickConfig {
    bool enabled{};
    // Sub-steps per second of the player's on-foot step: a divisor of 1000 (whole milliseconds a
    // sub-step, as the executable's clock counts a frame of exactly that length).
    std::int32_t weaponHz{500};
    // Frames per second of the aim walk; a divisor of 1000 not above weaponHz whose frame is a
    // whole number of sub-steps.
    std::int32_t moveHz{100};
    // SA-MP 0.3.7 R1 points ControlGunMove's FLD (0x61E0C2, CTimer::ms_fTimeStep) at its own
    // float, three times the time step of its averaged frame rate (samp.dll 0x1009B6A0,
    // 0x1009D170). Without it the executable cannot aim-walk above ~35 FPS: one step of
    // timeStep * 0.07 stays under SetMoveAnim's 0.1 (0x61E3F0) and the vector is dropped.
    bool sampGunMove{true};
};

// CTimer::UpdateVariables (0x5618D0) for a frame of exactly `milliseconds`: ms_fTimeStep is the
// elapsed milliseconds times 0.05f (FMUL 0x858C28), within 0.01 .. 3 when not paused.
SA_CORE_API float ExeFrameTimeStep(float milliseconds);
// The time step of a frame of 1/hz s: ExeFrameTimeStep(1000.0f / hz).
SA_CORE_API float ExeRateTimeStep(std::int32_t hz);
// The divisor of 1000 in [30, 1000] nearest to hz (40, 50, 100, 125, 200, 250, 500, 1000).
SA_CORE_API std::int32_t NearestWholeMsRate(std::int32_t hz);
// The time step ControlGunMove multiplies by 0.07: the executable's, or SA-MP R1's three times it.
SA_CORE_API float GunMoveTimeStep(float timeStep, bool sampGunMove);
// The config with its rates made valid: weaponHz a divisor of 1000, moveHz a divisor of 1000
// whose frame holds a whole number of weaponHz sub-steps, moveHz <= weaponHz.
SA_CORE_API WeaponTickConfig NormalisedWeaponTick(const WeaponTickConfig& config);

// One sub-step: CTimer's values for a frame of 1/weaponHz s.
struct WeaponSubStep {
    std::uint32_t timeInMilliseconds{};          // the sub-step's end
    std::uint32_t previousTimeInMilliseconds{};  // the previous sub-step's end
    float timeStep{};                            // ExeRateTimeStep(weaponHz)
    float oldTimeStep{};                         // the previous sub-step's
    // A frame of 1/moveHz s ends with this sub-step: the aim walk runs, with moveTimeStep.
    bool moveTick{};
    float moveTimeStep{};
    // The sim-rate share of this sub-step (docs/notes/sim-rate.ru.md) for the sites that scale a
    // per-frame quantity: `frames` is the sub-step's share of a 30 FPS frame; the outer step's
    // per-frame event (frameTick) and its truncated milliseconds go to its sub-steps, the event
    // to the first, the milliseconds shared out.
    StepRate rate{};
    bool first{};
    bool last{};
};

// The sub-steps of each fixed step. A cursor holds the end of the last sub-step: a step that
// ends at `stepMs` gets the sub-steps of 1/weaponHz s that end at or before it, so the player
// runs at most one sub-step behind the world's clock and every sub-step lasts exactly as long.
class SA_CORE_API WeaponSubStepClock {
public:
    // Puts both cursors at `milliseconds` (the start of the step that begins sub-stepping).
    void Reset(std::uint32_t milliseconds);
    // The sub-steps of a step that ends at stepMs, with the outer step's sim-rate and the
    // truncated milliseconds of its 30 FPS frame (outer.frameMs when scaled, else the
    // executable's _ftol(ms_fTimeStep * 0.02 * 1000)). Writes at most `capacity` into `out` and
    // returns how many; a clock that jumped further keeps only the last `capacity`. A config
    // must be normalised (NormalisedWeaponTick).
    std::int32_t Plan(const WeaponTickConfig& config, std::uint32_t stepMs, const StepRate& outer, std::uint32_t outerFrameMs,
                      WeaponSubStep* out, std::int32_t capacity);
    std::uint32_t Cursor() const { return cursor_; }
    std::uint32_t MoveCursor() const { return moveCursor_; }

private:
    std::uint32_t cursor_{};
    std::uint32_t moveCursor_{};
    float lastTimeStep_{};
    // The 30 FPS event and milliseconds of steps that had no sub-step, for the next sub-step.
    bool pendingTick_{};
    std::uint32_t pendingFrameMs_{};
};

}

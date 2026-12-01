#include "AudioVehicle.h"

#include "AudioEngine.h"
#include "AudioJackExplosion.h"
#include "AudioVehiclePedHit.h"
#include "AudioWeather.h"
#include "ExeTablesInternal.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <utility>

// CAEVehicleAudioEntity of gta_sa.exe 1.0 US for cars, motorcycles and bicycles, written from the
// executable's instructions. The tuning values below are the executable's own data, read from the
// player's executable at start-up (exe_tables::LoadAudioVehicle) at the addresses given.
namespace sa {
namespace {

// --- the executable's data --------------------------------------------------------------------------

AudioVehicleSettings gVehicleSettings[212]{}; // 0x860AF0, per-process: read once by LoadAudioVehicle
std::uint8_t gHornPatterns[8][44]{};          // 0x862B70, per-process: read once by LoadAudioVehicle

using Curve = float[5][2];

// Every float CAEVehicleAudioEntity's engine code reads from .data, by address, and the spans the
// static initialisers 0x84CE30..0x84D062 work out of them at start-up. Per-process: read once by
// LoadAudioVehicle.
struct EngineData {
    // ProcessDummyStateTransition (0x4FCA10): the fade steps of the two traffic states.
    float revvingFadeOut{};   // 0x8CBBE0
    float idlingFadeIn{};     // 0x8CBBE4
    float idlingFadeOut{};    // 0x8CBBE8
    float revvingFadeIn{};    // 0x8CBBEC
    // The traffic loops (0x4F51F0..0x4F54F0).
    float idleSpeedRatio{};   // 0x8CBBF0
    float revSpeedRatio{};    // 0x8CBBF4
    float idlePitchLow{};     // 0x8CBBF8
    float idlePitchHigh{};    // 0x8CBBFC
    float idleVolumeLow{};    // 0x8CBC00
    float revPitchLow{};      // 0x8CBC0C
    float revPitchHigh{};     // 0x8CBC10
    float revVolumeLow{};     // 0x8CBC14
    float idlePitchSpan{};    // 0xB6BA20 = 0x8CBBFC - 0x8CBBF8
    float idleVolumeSpan{};   // 0xB6BA24 = 0xB6B9CC - 0x8CBC00
    float revPitchSpan{};     // 0xB6BA28 = 0x8CBC10 - 0x8CBC0C
    float revVolumeSpan{};    // 0xB6BA2C = 0xB6B9D0 - 0x8CBC14
    Curve idleVolumeCurve{};  // 0x8CC0C4
    Curve idlePitchCurve{};   // 0x8CC0EC
    Curve revVolumeCurve{};   // 0x8CC114
    Curve revPitchCurve{};    // 0x8CC13C
    // Roll-offs of the engine sounds.
    float idleRollOff{};      // 0x8CBC2C
    float revRollOff{};       // 0x8CBC30
    float accelRollOff{};     // 0x8CBC34
    float cruiseRollOff{};    // 0x8CBC38
    float offRollOff{};       // 0x8CBC3C
    float towingBoost{};      // 0x8CBC40
    float drowningCut{};      // 0x8CBC44
    float drowningPitch{};    // 0x8CBC48
    float nitroVolume{};      // 0x8CBC4C
    float nitroPitch{};       // 0x8CBC50
    std::int16_t kickPedal{}; // 0x8CBC54, the accelerate value that drives the engine hard
    // The player's engine (0x4F5D00, 0x4F8070).
    float accelPitchBase{};   // 0x8CBC60
    float accelVolumeLow{};   // 0x8CBC68
    float singleAccelPitch{}; // 0x8CBC6C
    float playerIdlePitchLow{};  // 0x8CBC70
    float playerIdlePitchHigh{}; // 0x8CBC74
    float playerIdleVolumeLow{}; // 0x8CBC78
    float playerIdleVolumeHigh{}; // 0x8CBC7C
    float cruisePitchLow{};   // 0x8CBC80
    float cruisePitchHigh{};  // 0x8CBC84
    float cruiseVolumeHigh{}; // 0x8CBC88
    std::int16_t cruiseCountTop{}; // 0x8CBC8C
    float cruiseSlowdown{};   // 0x8CBC90
    float offPitchLow{};      // 0x8CBC94
    float offPitchHigh{};     // 0x8CBC98
    float revPitchBase{};     // 0x8CBCA4
    float playerRevVolumeLow{}; // 0x8CBCA8
    float revSpinPitch{};     // 0x8CBCAC
    float revPitchSpinLow{};  // 0x8CBCB0
    float revPitchSpinHigh{}; // 0x8CBCB4
    float spinPitch{};        // 0x8CBCB8
    std::int16_t loopEndMargin{};  // 0x8CBCBC
    std::int16_t loopFrames{};     // 0x8CBCC0 (a dword read once: RequestNewPlayerCarEngineSound)
    std::int32_t loopFramesWide{}; // 0x8CBCC0
    std::int16_t resumeMaxPercent{}; // 0x8CBCC8
    std::uint32_t resumeWindow{};    // 0x8CBCCC
    float lowSpeed{};         // 0x8CBCD0
    float accelSpeedMargin{}; // 0x8CBD30
    float cruiseSpeedMargin{}; // 0x8CBD34
    float climbThreshold{};   // 0x8CBD38
    float climbPitch{};       // 0x8CBD3C
    float climbUp{};          // 0x8CBD40
    float climbDown{};        // 0x8CBD44
    float groundVolumeCut{};  // 0x8CBD50
    float leanPitch{};        // 0x8CBD6C
    float boostPitch{};       // 0x8CBD70
    float accelVolumeSpan{};  // 0xB6BA34 = 0xB6B9D4 - 0x8CBC68
    float accelVolumeStep{};  // 0xB6BA38 = 0xB6BA34 * 0x858CC4
    float singleGearVolume{}; // 0xB6BA3C = 0x8CBC68
    float playerIdlePitchSpan{}; // 0xB6BA40 = 0x8CBC74 - 0x8CBC70
    float playerIdleVolumeSpan{}; // 0xB6BA44 = 0x8CBC7C - 0x8CBC78
    float cruisePitchSpan{};  // 0xB6BA48 = 0x8CBC84 - 0x8CBC80
    float cruiseVolumeSpan{}; // 0xB6BA4C = 0x8CBC88 - 0xB6B9D8
    float cruisePitchStep{};  // 0xB6BA50 = 0xB6BA48 * 0x862D6C
    float cruiseVolumeStep{}; // 0xB6BA54 = 0xB6BA4C / 0x8CBC8C
    float singleCruisePitch{}; // 0xB6BA58 = 0x8CBC6C
    float offPitchSpan{};     // 0xB6BA5C = 0x8CBC98 - 0x8CBC94
    float playerRevVolumeSpan{}; // 0xB6BA64 = 0xB6B9DC - 0x8CBCA8
    float revPitchSpinSpan{}; // 0xB6BA68 = 0x8CBCB4 - 0x8CBCB0
    float cruiseVolumeLow{};  // 0xB6B9D8 (never written: 0)
    Curve playerIdlePitchCurve{}; // 0x8CC164, GetFreqForIdle
    float accelGearPitch[256]{};  // 0x8CC1C0, indexed by the acceleration gear byte
    // Horns, sirens, skids and engine damage.
    float hornDoppler{};      // 0x8CBEC4
    float sirenDoppler{};     // 0x8CBEC8
    float bellFade{};         // 0x8CBECC
    float skidRollOff{};      // 0x8CBCFC
    float damageRollOff{};    // 0x8CC008
    float fireRollOff{};      // 0x8CC01C
};
EngineData gData{};

// Shared constants of the executable's .rdata the engine code compares and scales with.
constexpr float kOne = 1.0f;                // 0x858624
constexpr float kZero = 0.0f;               // 0x858B50
constexpr float kHundred = 100.0f;          // 0x858628
constexpr float kTen = 10.0f;               // 0x85862C
constexpr float kFive = 5.0f;               // 0x858C80
constexpr float kFifth = 0.2f;              // 0x858CC4
constexpr float kQuarter = 0.25f;           // 0x858C84
constexpr float kCaddyCut = 30.0f;          // 0x858CA4
constexpr float kTwenty = 20.0f;            // 0x858BA4
constexpr float kAutopilotScale = 0.02f;    // 0x858B38
constexpr float kBackwards = -0.001f;       // 0x862CF0
constexpr float kFadeDone = 0.99f;          // 0x862CD0
constexpr double kFadeDoneWide = 0.99;      // 0x862CD8
constexpr double kGearNoteFrom = 0.65;      // 0x862D30
constexpr double kGearNoteTo = 0.75;        // 0x862CF8
constexpr double kOneWide = 1.0;            // 0x85A310
constexpr double kZeroWide = 0.0;           // 0x859EF8

constexpr std::int32_t kCaddy = 457;        // 0x1C9
constexpr std::int32_t kMrWhoopee = 423;    // 0x1A7
constexpr std::int32_t kEventGeneralVehicle = 0x4D, kEventStartEngine = 0x67, kEventBell = 0x60,
                       kEventHorn = 0x5F, kEventSiren = 0x61;
constexpr std::int16_t kBankVehicleGen = 138, kBankHornsSirens = 74, kBankWhoopee = 79, kBankTemporary = 129;
constexpr int kEngineSoundCount = 12;
// Engine sound types.
constexpr int kRev = 1, kIdle = 2, kCruise = 3, kAccel = 4, kOff = 5, kDamage = 9, kFire = 10;
// Engine states (entity +0xA9).
constexpr std::uint8_t kStateOff = 0, kStateIdling = 1, kStateRevving = 2, kStateAccel = 3, kStateSpin = 4,
                       kStateCruise = 5, kStatePlayerIdle = 6, kStateHandedBack = 10;

bool UsesOneGear(std::int32_t model) {
    // Initialise (0x4F7670): these ten set entity +0xB0.
    static constexpr std::int32_t models[] = {448, 457, 462, 485, 530, 539, 571, 572, 574, 583};
    return std::find(std::begin(models), std::end(models), model) != std::end(models);
}

// The executable's x87 clamp of a ratio to [0, 1]: from 1 up (and NaN) it is 1, below 0 it is 0.
float UnitClamp(float x) {
    if (!(x < kOne)) {
        return kOne;
    }
    return x < kZero ? kZero : x;
}

// AudioLog10 (0x4D9E50) leaves the logarithm unrounded on the x87 stack for the caller's multiply.
float ScaledLog10(float value, float scale) {
    if (value < 0.00001f) { // 0x858C14
        return -5.0f * scale; // 0x858FC8
    }
    return static_cast<float>(std::log10(static_cast<double>(value)) * static_cast<double>(scale));
}

// --- the traffic engine (0x4F51F0..0x4F54F0, 0x4FCA10, 0x501480) ------------------------------------

float TrafficLoudness(float base, float logPart, const AudioDummyEngineInputs& in) {
    // The common tail of 0x4F51F0 and 0x4F53D0: the drowning cut and the towing boost go into the
    // base, the offset into the logarithm, then the two are added.
    if (in.drowning) {
        base = base - gData.drowningCut;
    }
    if (in.towing) {
        base = gData.towingBoost + base;
    }
    return (logPart + in.volumeOffset) + base;
}

float TrafficIdleVolume(const AudioDummyEngine& e, const AudioDummyEngineInputs& in, float ratio, float fade) {
    // GetVolumeForDummyIdle (0x4F51F0)
    if (in.modelId == kCaddy) {
        return gData.idleVolumeLow - kCaddyCut;
    }
    const float base = gData.idleVolumeSpan * UnitClamp(ratio / gData.idleSpeedRatio) + gData.idleVolumeLow;
    float logPart = kZero;
    if (e.state == kStateRevving) {
        logPart = ScaledLog10(AudioPiecewiseLinear(fade, 5, gData.idleVolumeCurve), kTwenty);
    } else if (!(fade > kFadeDone)) {
        logPart = ScaledLog10(fade, kTen);
    }
    return TrafficLoudness(base, logPart, in);
}

float TrafficIdlePitch(const AudioDummyEngine& e, const AudioDummyEngineInputs& in, float ratio, float fade) {
    // GetFrequencyForDummyIdle (0x4F5310)
    if (in.modelId == kCaddy) {
        return kOne;
    }
    float pitch = gData.idlePitchSpan * UnitClamp(ratio / gData.idleSpeedRatio) + gData.idlePitchLow;
    const float shape = e.state == kStateRevving ? AudioPiecewiseLinear(fade, 5, gData.idlePitchCurve) : kOne;
    if (in.drowning) {
        pitch = gData.drowningPitch * pitch;
    }
    return shape * pitch;
}

float RevRatio(float ratio) {
    return UnitClamp((ratio - gData.revSpeedRatio) / (kOne - gData.revSpeedRatio));
}

float TrafficRevVolume(const AudioDummyEngine& e, const AudioDummyEngineInputs& in, float ratio, float fade) {
    // GetVolumeForDummyRev (0x4F53D0)
    const float base = gData.revVolumeSpan * RevRatio(ratio) + gData.revVolumeLow;
    float logPart = kZero;
    if (e.state != kStateRevving) {
        logPart = ScaledLog10(kOne - fade, kTen);
    } else if (!(static_cast<double>(fade) > kFadeDoneWide)) {
        logPart = ScaledLog10(AudioPiecewiseLinear(fade, 5, gData.revVolumeCurve), kTwenty);
    }
    return TrafficLoudness(base, logPart, in);
}

float TrafficRevPitch(const AudioDummyEngine& e, const AudioDummyEngineInputs& in, float ratio, float fade) {
    // GetFrequencyForDummyRev (0x4F54F0)
    float pitch = gData.revPitchSpan * RevRatio(ratio) + gData.revPitchLow;
    float shape = kOne;
    if (e.state == kStateRevving && !(static_cast<double>(fade) > kFadeDoneWide)) {
        shape = AudioPiecewiseLinear(fade, 5, gData.revPitchCurve);
    }
    if (in.drowning) {
        pitch = gData.drowningPitch * pitch;
    }
    return shape * pitch;
}

float StepFade(float fade, float step) {
    const float next = step + fade;
    return kOne <= next ? kOne : next;
}

class TrafficSounds {
public:
    TrafficSounds(AudioDummyEngine& e, const AudioDummyEngineInputs& in, AudioDummyEngineSink& sink, float ratio)
        : e_(e), in_(in), sink_(sink), ratio_(ratio) {}

    // The idle (type 2) or rev (type 1) loop at a fade, set on the held sound (UpdateVehicleEngineSound,
    // 0x4F56D0) or started (StartVehicleEngineSound, 0x4F7F20).
    void Set(int type, float fade, bool start) {
        const bool idle = type == kIdle;
        const float pitch = idle ? TrafficIdlePitch(e_, in_, ratio_, fade) : TrafficRevPitch(e_, in_, ratio_, fade);
        const float volume = idle ? TrafficIdleVolume(e_, in_, ratio_, fade) : TrafficRevVolume(e_, in_, ratio_, fade);
        const float level = volume + in_.generalVolume;
        if (sink_.HasEngineSound(type)) {
            sink_.SetEngineSound(type, pitch, level);
        } else if (start) {
            sink_.PlayEngineSound(type, e_.slot, idle ? 1 : 0, idle ? gData.idleRollOff : gData.revRollOff, pitch, level);
        }
    }
    void Stop(int type) {
        if (sink_.HasEngineSound(type)) {
            sink_.StopEngineSound(type);
        }
    }

private:
    AudioDummyEngine& e_;
    const AudioDummyEngineInputs& in_;
    AudioDummyEngineSink& sink_;
    float ratio_;
};

}

void AudioProcessDummyStateTransition(AudioDummyEngine& e, std::uint8_t newState, float ratio,
                                      const AudioDummyEngineInputs& in, AudioDummyEngineSink& sink) {
    // 0x4FCA10. The state is written before the volumes are asked for: they read it. The time of
    // the call (entity +0x144) is stored by the executable and read by nothing ported.
    TrafficSounds sounds(e, in, sink, ratio);
    const std::uint8_t from = e.state;
    const bool toIdle = newState == kStateIdling, toRev = newState == kStateRevving;
    if (from == kStateIdling || from == kStateRevving) {
        const bool stay = newState == from;
        const int mine = from == kStateIdling ? kIdle : kRev;  // the loop of the state left
        const int other = mine == kIdle ? kRev : kIdle;
        if (stay) {
            e.state = from;
            e.fadeIn = StepFade(e.fadeIn, from == kStateIdling ? gData.idlingFadeIn : gData.revvingFadeIn);
            sounds.Set(mine, e.fadeIn, false);
            e.fadeOut = StepFade(e.fadeOut, from == kStateIdling ? gData.idlingFadeOut : gData.revvingFadeOut);
            const double out = e.fadeOut;
            if (!(out < kFadeDoneWide)) {
                sounds.Stop(other);
                return;
            }
            if (from == kStateRevving && kGearNoteFrom < out && out < kGearNoteTo) {
                sink.AudioChangingGear();
            }
            sounds.Set(other, e.fadeOut, false);
            return;
        }
        if (toIdle || toRev) {
            // Over to the other loop: the old one fades from 0, the new one starts at 0.
            e.state = newState;
            e.fadeOut = kZero;
            sounds.Set(mine, e.fadeOut, false);
            e.fadeIn = kZero;
            sounds.Set(other, e.fadeIn, true);
            return;
        }
        e.state = kStateOff;
        sounds.Stop(mine);
        sounds.Stop(other);
        return;
    }
    if ((from == kStateOff || from == kStateHandedBack) && (toIdle || toRev)) {
        if (from == kStateOff) {
            sink.StartEngineEvent();
        }
        e.state = newState;
        e.fadeOut = kOne;
        e.fadeIn = kOne;
        sounds.Set(toIdle ? kIdle : kRev, kOne, true);
        return;
    }
    e.state = kStateOff;
}

void AudioProcessDummyVehicleEngine(AudioDummyEngine& e, const AudioDummyEngineInputs& in, AudioDummyEngineSink& sink) {
    // 0x501480
    if (e.slot == -1) {
        e.slot = sink.RequestBankSlot(e.bank);
        if (e.slot == -1) {
            return;
        }
    }
    if (!sink.IsSoundBankLoaded(e.bank, e.slot)) {
        // Still loading while the shared slot holds this bank; otherwise another vehicle took the
        // slot: ask for one again and start the engine over.
        const std::int16_t shared = static_cast<std::int16_t>(e.slot - 7);
        const bool ours = shared >= 0 && shared < 10 && sink.DummySlotBank(shared) == e.bank;
        if (!ours) {
            e.slot = sink.RequestBankSlot(e.bank);
            e.state = kStateOff;
        }
        return;
    }
    if (!in.engineOn) {
        AudioProcessDummyStateTransition(e, kStateOff, kZero, in, sink);
        return;
    }
    float ratio = kZero;
    if (in.hasTransmission) {
        const float r = std::fabs(in.speed / in.maxVelocity);
        ratio = kOne < r ? kOne : (r < kZero ? kZero : r); // NaN passes through
    }
    if (in.abandoned) {
        ratio = kZero;
    }
    std::uint8_t next = kStateOff;
    if (e.state == kStateOff || e.state == kStateIdling || e.state == kStateHandedBack) {
        next = ratio < gData.idleSpeedRatio ? kStateIdling : kStateRevving;
    } else if (e.state == kStateRevving) {
        next = ratio < gData.revSpeedRatio ? kStateIdling : kStateRevving;
    }
    AudioProcessDummyStateTransition(e, next, ratio, in, sink);
}

// --- the player's engine (0x4FBB10 and what it calls) ----------------------------------------------

namespace {

// What ProcessPlayerVehicleEngine works out into cVehicleParams before its switch.
struct PlayerFrame {
    float speed{}, absSpeed{}, speedRatio{}, revsRatio{}, climb{}, previousSpeed{}, wheelSpin{};
    std::int16_t accelerate{}, brake{};
    std::uint8_t gear{};
    std::int16_t gearCount{};
    bool handbrake{};
    std::uint8_t driveWheels{};
    bool backwards{};
};

float IdlePitchShape(float x) {
    // GetFreqForIdle (0x4F5C60): the first point beyond x, then a line from the point before.
    const Curve& c = gData.playerIdlePitchCurve;
    std::int16_t i = 0;
    while (i < 5 && !(c[i][0] > x)) {
        ++i;
    }
    if (static_cast<double>(x) > kOneWide || i == 5) {
        return c[4][1];
    }
    if (x < kZero || i == 0) {
        return c[0][1];
    }
    const float* from = c[i - 1];
    const float* to = c[i];
    const float along = (x - from[0]) / (to[0] - from[0]);
    return along * (to[1] - from[1]) + from[1];
}

bool NitroApplies(const AudioPlayerEngineInputs& in) {
    // Entity +0x248 between 0 and 1 (a NaN fails both tests).
    return in.nitroSound && in.nitroLevel <= kOne && in.nitroLevel >= kZero;
}

float PlayerVolume(const AudioPlayerEngine& e, const AudioPlayerEngineInputs& in, const PlayerFrame& f, int type) {
    // GetVolForPlayerEngineSound (0x4F5D00)
    float v;
    switch (type) {
    case kRev:
        v = gData.playerRevVolumeSpan * f.revsRatio + gData.playerRevVolumeLow;
        break;
    case kIdle:
        v = in.modelId == kCaddy ? gData.playerIdleVolumeLow - kCaddyCut
                                 : gData.playerIdleVolumeSpan * f.speedRatio + gData.playerIdleVolumeLow;
        break;
    case kCruise:
        v = e.singleGear ? gData.singleGearVolume : gData.cruiseVolumeStep * e.cruiseCount + gData.cruiseVolumeLow;
        break;
    case kAccel:
        v = e.singleGear ? gData.singleGearVolume
                         : static_cast<float>(e.accelGear) * gData.accelVolumeStep + gData.accelVolumeLow;
        break;
    case kOff:
        return PlayerVolume(e, in, f, kIdle);
    default:
        v = std::bit_cast<float>(static_cast<std::uint32_t>(type)); // the argument slot read as a float
        break;
    }
    if (in.drowning) {
        v = v - gData.drowningCut;
    }
    v = v + in.volumeOffset;
    if (in.towing) {
        v = v + gData.towingBoost;
    }
    if (NitroApplies(in)) {
        v = gData.nitroVolume * in.nitroLevel + v;
    }
    return v;
}

float PitchUnderwaterAndNitro(const AudioPlayerEngineInputs& in, float p) {
    if (in.drowning) {
        p = p * gData.drowningPitch;
    }
    if (NitroApplies(in)) {
        p = (gData.nitroPitch * in.nitroLevel + kOne) * p;
    }
    return p;
}

float PlayerPitch(const AudioPlayerEngine& e, const AudioPlayerEngineInputs& in, const PlayerFrame& f, int type) {
    // GetFreqForPlayerEngineSound (0x4F8070)
    float climbing;
    if (f.climb > kZero) {
        const float up = f.climb < gData.climbUp ? f.climb : gData.climbUp;
        climbing = -(up / gData.climbUp * gData.climbPitch);
    } else {
        const float down = f.climb > gData.climbDown ? f.climb : gData.climbDown; // NaN takes the limit
        climbing = down / gData.climbDown * gData.climbPitch;
    }
    if (f.backwards) {
        climbing = -climbing;
    }
    const float firstGear = f.absSpeed / in.gears[1].changeUpVelocity;
    const float geared = static_cast<double>(firstGear) > kOneWide ? kOne : firstGear;
    const float climbTerm = climbing * geared;
    float leanTerm = kZero;
    if (in.soundType == 1) {
        // fsin on the x87 stack, then the multiply rounds to single precision.
        const double sine = std::fabs(std::sin(static_cast<double>(in.bikeLean)));
        float lean = static_cast<float>(sine * static_cast<double>(gData.leanPitch));
        if (in.bikeBoost) {
            lean = lean + gData.boostPitch;
        }
        leanTerm = lean * geared;
    }
    const float spin = f.wheelSpin * kFifth;
    float p;
    switch (type) {
    case kRev:
        p = f.wheelSpin > kFive
                ? (f.wheelSpin - kFive) * kFifth * gData.revPitchSpinSpan + gData.revPitchSpinLow + gData.revPitchBase
                : spin * gData.revSpinPitch + gData.revPitchBase;
        break;
    case kIdle:
        p = IdlePitchShape(f.speedRatio) * gData.playerIdlePitchSpan + gData.playerIdlePitchLow;
        p = p * (climbTerm + kOne);
        p = p * (leanTerm + kOne);
        return PitchUnderwaterAndNitro(in, in.modelId == kCaddy ? kOne : p);
    case kCruise:
        p = spin * gData.spinPitch + gData.cruisePitchStep * e.cruiseCount;
        p = p + (e.singleGear ? gData.singleCruisePitch : gData.cruisePitchLow);
        break;
    case kAccel:
        p = spin * gData.spinPitch;
        p = e.singleGear ? p + gData.singleAccelPitch : p + gData.accelGearPitch[e.accelGear] + gData.accelPitchBase;
        break;
    case kOff:
        p = gData.offPitchSpan * f.speedRatio + gData.offPitchLow;
        break;
    default:
        return PitchUnderwaterAndNitro(in, std::bit_cast<float>(static_cast<std::uint32_t>(type)));
    }
    p = p * (climbTerm + kOne);
    p = p * (leanTerm + kOne);
    return PitchUnderwaterAndNitro(in, p);
}

void CancelPlayerSound(AudioPlayerEngine& e, AudioPlayerEngineSink& sink, int type, std::uint32_t now) {
    // CancelVehicleEngineSound (0x4F55C0). Stopping the acceleration loop remembers where it was,
    // so the next one can resume from there.
    const std::int16_t length = sink.HasEngineSound(type) ? sink.EngineSoundLength(type) : std::int16_t{-1};
    if (type < 0 || type >= kEngineSoundCount) {
        return;
    }
    if (sink.HasEngineSound(type)) {
        sink.StopEngineSound(type);
    }
    if (type != kAccel) {
        return;
    }
    e.stoppedPosition = e.accelPosition;
    e.stoppedTime = now;
    e.accelPosition = -1;
    e.accelPositionBefore = -1;
    if (length <= 0) {
        e.stoppedPercent = 0;
        return;
    }
    float done = static_cast<float>(e.stoppedPosition) / static_cast<float>(length);
    if (!(done < kOne)) {
        done = kOne;
    } else if (done < kZero) {
        done = kZero;
    }
    e.stoppedPercent = static_cast<std::int16_t>(done * kHundred);
}

class PlayerEngineRun {
public:
    PlayerEngineRun(AudioPlayerEngine& e, const AudioPlayerEngineInputs& in, AudioPlayerEngineSink& sink,
                    const PlayerFrame& f)
        : e_(e), in_(in), sink_(sink), f_(f) {}

    void Step();

private:
    float Pitch(int type) const { return PlayerPitch(e_, in_, f_, type); }
    float Volume(int type) const { return PlayerVolume(e_, in_, f_, type); }
    bool Held(int type) const { return sink_.HasEngineSound(type); }
    void Drop(int type) {
        // The inline stop of a held sound: no bookkeeping, unlike Cancel.
        if (Held(type)) {
            sink_.StopEngineSound(type);
        }
    }
    void Cancel(int type) { CancelPlayerSound(e_, sink_, type, in_.timeMs); }
    void CancelAllBut(int keep) {
        for (int type = 0; type < kEngineSoundCount; ++type) {
            if (type != keep) {
                Cancel(type);
            }
        }
    }
    void Update(int type, float pitch, float volume) {
        // UpdateVehicleEngineSound (0x4F56D0)
        if (Held(type)) {
            sink_.SetEngineSound(type, pitch, volume + in_.generalVolume);
        }
    }
    void Update(int type) { Update(type, Pitch(type), Volume(type)); }
    void Request(int type, float pitch, float volume);
    void Request(int type) { Request(type, Pitch(type), Volume(type)); }
    bool Kick() const { return f_.accelerate > gData.kickPedal; }
    bool Inhibited();
    bool TooSlow() const { return !e_.singleGear && f_.speed < gData.lowSpeed; } // 0x4F4FF0
    bool ShiftsUp() const {
        // A gear left, not gaining speed and the nose up: the engine drops into the cruise loop.
        return f_.gear < f_.gearCount && f_.speed < gData.cruiseSpeedMargin + f_.previousSpeed &&
               f_.climb > gData.climbThreshold;
    }
    bool LoopJustEnded();
    void PickAccelGear();
    void Settle(std::uint8_t state) { e_.state = state; }
    void ToRev() { Request(kRev); Settle(kStateSpin); }
    void ToIdle() { Request(kIdle); Settle(kStatePlayerIdle); }
    void ToIdleWithOffNote() { Request(kOff); ToIdle(); }
    void ToIdleSilently() { Request(kIdle, kOne, kAudioVolumeSilence); Settle(kStatePlayerIdle); }
    void ToCruise() { Request(kCruise); Settle(kStateCruise); }
    void ToAccel() { Request(kAccel); Settle(kStateAccel); }
    void GearNote() { sink_.AudioChangingGear(); }

    void FromOff();
    void FromAccel();
    void FromSpin();
    void FromCruise();
    void FromIdle();

    AudioPlayerEngine& e_;
    const AudioPlayerEngineInputs& in_;
    AudioPlayerEngineSink& sink_;
    const PlayerFrame& f_;
};

bool PlayerEngineRun::Inhibited() {
    // IsAccInhibited (0x4F4F70): no player bank yet, braking, the handbrake, the wheels spinning
    // past 5 or no driven wheel on the ground.
    if (!sink_.IsSoundBankLoaded(e_.playerBank, audio_slot::kPlayerEngineP)) {
        return true;
    }
    return f_.brake > 0 || f_.handbrake || f_.wheelSpin > kFive || f_.driveWheels == 0;
}

bool PlayerEngineRun::LoopJustEnded() {
    // JustFinishedAccelerationLoop (0x4F5E50)
    if (e_.framesSinceLoop < gData.loopFrames) {
        ++e_.framesSinceLoop;
        return false;
    }
    if (e_.accelPosition < 0 || e_.accelPositionBefore < 0 || !Held(kAccel)) {
        return false;
    }
    if (!(e_.accelPosition > sink_.EngineSoundLength(kAccel) - gData.loopEndMargin)) {
        return false;
    }
    e_.framesSinceLoop = 0;
    return true;
}

void PlayerEngineRun::PickAccelGear() {
    // The gear the acceleration loop starts in: the car's (at least 1), no higher than the one it
    // played last, no higher than the transmission's top gear less one.
    if (e_.singleGear) {
        e_.accelGear = 1;
        return;
    }
    const std::int32_t car = f_.gear > 1 ? f_.gear : 1;
    const std::int32_t last = e_.accelGear;
    const std::int32_t pick = car < last ? car : last;
    const std::int32_t top = static_cast<std::int32_t>(in_.numberOfGears) - 1;
    e_.accelGear = static_cast<std::uint8_t>(pick < top ? pick : top);
}

void PlayerEngineRun::Request(int type, float pitch, float volume) {
    // RequestNewPlayerCarEngineSound (0x4F7A50)
    if (e_.slot == -1) {
        return;
    }
    if (type == kRev || type == kIdle) {
        if (!sink_.IsSoundBankLoaded(e_.dummyBank, e_.slot)) {
            return;
        }
    } else if (type == kCruise || type == kAccel || type == kOff) {
        if (!sink_.IsSoundBankLoaded(e_.playerBank, audio_slot::kPlayerEngineP)) {
            return;
        }
    }
    const float level = volume + in_.generalVolume;
    if (Held(type) && type != kOff) {
        Cancel(type); // a held engine-off note is left to finish
    }
    AudioPlayParams p;
    p.volume = level;
    p.speed = pitch;
    p.flags = kSoundRequestUpdates;
    switch (type) {
    case kRev:
        p.bankSlot = e_.slot;
        p.soundId = 0;
        p.rollOff = gData.revRollOff;
        break;
    case kIdle:
        p.bankSlot = e_.slot;
        p.soundId = 1;
        p.rollOff = gData.idleRollOff;
        break;
    case kCruise:
        p.bankSlot = audio_slot::kPlayerEngineP;
        p.soundId = 1;
        p.rollOff = gData.cruiseRollOff;
        break;
    case kAccel: {
        p.bankSlot = audio_slot::kPlayerEngineP;
        p.soundId = 0;
        p.rollOff = gData.accelRollOff;
        p.flags = kSoundRequestUpdates | kSoundStartPercentage;
        e_.framesSinceLoop = 0;
        // Stopped within the last second: resume the loop, scaled down by how long ago.
        if (in_.timeMs < gData.resumeWindow + e_.stoppedTime) {
            const float window = static_cast<float>(gData.resumeWindow);
            float ago = static_cast<float>(in_.timeMs - e_.stoppedTime);
            ago = ago < window ? ago : window;
            ago = ago < kZero ? kZero : ago;
            const float left = kOne - ago / window;
            const float cap = static_cast<float>(gData.resumeMaxPercent);
            const float scaled = static_cast<float>(e_.stoppedPercent) * left;
            float percent = scaled < cap ? scaled : cap;
            percent = percent < kZero ? kZero : percent;
            p.playTime = static_cast<std::int16_t>(static_cast<std::int32_t>(percent));
            if (percent > kTen) {
                e_.framesSinceLoop = static_cast<std::int16_t>(gData.loopFramesWide + 1);
            }
        }
        break;
    }
    case kOff:
        p.bankSlot = audio_slot::kPlayerEngineP;
        p.soundId = 2;
        p.rollOff = gData.offRollOff;
        break;
    default:
        return; // the executable requests an uninitialised sound here; nothing calls it so
    }
    sink_.PlayEngineSound(type, p);
}

void PlayerEngineRun::FromOff() {
    if (!in_.engineOn) {
        CancelAllBut(kDamage);
        Settle(kStateOff);
        return;
    }
    sink_.StartEngineEvent();
    const auto spinOrIdle = [&] {
        if (Kick()) {
            Drop(kOff);
            ToRev();
        } else {
            ToIdle();
        }
    };
    if (f_.backwards) {
        spinOrIdle();
    } else if (f_.accelerate <= 0) {
        ToIdleSilently();
    } else if (Inhibited() || TooSlow()) {
        spinOrIdle();
    } else if (!Kick()) {
        // (A second IsAccInhibitedForLowSpeed before this gives the same answer as the first.)
        ToIdleSilently();
    } else if (ShiftsUp()) {
        GearNote();
        ToCruise();
    } else {
        Drop(kOff);
        ToAccel();
    }
}

void PlayerEngineRun::FromAccel() {
    const auto leave = [&](bool spinIfKicked) {
        Cancel(kAccel);
        if (spinIfKicked && Kick()) {
            ToRev();
        } else {
            ToIdleWithOffNote();
        }
    };
    if (f_.backwards) {
        leave(true);
        return;
    }
    if (f_.accelerate <= 0) {
        leave(false);
        return;
    }
    if (Inhibited()) {
        leave(true);
        return;
    }
    if (TooSlow() || !Kick()) {
        leave(false);
        return;
    }
    if (f_.gear < f_.gearCount && f_.speed < gData.cruiseSpeedMargin + f_.previousSpeed &&
        (f_.climb > gData.climbThreshold || sink_.ExtraAirResistance()) &&
        !(e_.accelToCruiseUntil < in_.timeMs)) {
        GearNote();
        Cancel(kAccel);
        Request(kCruise);
        e_.cruiseToAccelUntil = in_.timeMs + 2000;
        Settle(kStateCruise);
        return;
    }
    if (LoopJustEnded()) {
        const bool upAGear = static_cast<std::int32_t>(e_.accelGear) + 2 <= f_.gearCount ||
                             (f_.gear < f_.gearCount && !sink_.ExtraAirResistance());
        e_.accelGear = static_cast<std::uint8_t>(std::min(e_.accelGear + 1, 5));
        if (upAGear) {
            GearNote();
            Update(kAccel);
            Settle(kStateAccel);
        } else {
            if (!e_.singleGear) {
                GearNote();
            }
            Cancel(kAccel);
            ToCruise();
        }
        return;
    }
    const float pitch = Pitch(kAccel);
    const float volume = Volume(kAccel);
    if (Held(kAccel)) {
        Update(kAccel, pitch, volume);
    } else {
        Request(kAccel, pitch, volume);
    }
    Settle(kStateAccel);
}

void PlayerEngineRun::FromSpin() {
    const auto stay = [&] {
        Update(kRev);
        Settle(kStateSpin);
    };
    const auto settleDown = [&] {
        Drop(kRev);
        ToIdleWithOffNote();
    };
    if (f_.backwards) {
        Kick() ? stay() : settleDown();
        return;
    }
    if (f_.accelerate <= 0) {
        settleDown();
        return;
    }
    if (Inhibited() || TooSlow()) {
        Kick() ? stay() : settleDown();
        return;
    }
    if (!Kick()) {
        settleDown();
        return;
    }
    if (ShiftsUp()) {
        GearNote();
        Drop(kRev);
        ToCruise();
        return;
    }
    Drop(kRev);
    PickAccelGear();
    ToAccel();
}

void PlayerEngineRun::FromCruise() {
    const auto leave = [&](bool spinIfKicked) {
        e_.cruiseCount = kZero;
        Drop(kCruise);
        if (spinIfKicked && Kick()) {
            ToRev();
        } else {
            ToIdleWithOffNote();
        }
    };
    if (f_.backwards) {
        leave(true);
        return;
    }
    if (f_.accelerate <= 0) {
        leave(false);
        return;
    }
    if (Inhibited() || TooSlow()) {
        leave(true);
        return;
    }
    if (!Kick()) {
        leave(false);
        return;
    }
    if (gData.accelSpeedMargin + f_.previousSpeed < f_.speed && f_.gear < f_.gearCount &&
        !(e_.cruiseToAccelUntil < in_.timeMs) && !sink_.ExtraAirResistance()) {
        e_.cruiseCount = kZero;
        Drop(kCruise);
        PickAccelGear();
        Request(kAccel);
        e_.accelToCruiseUntil = in_.timeMs + 2000;
        Settle(kStateAccel);
        return;
    }
    // Holding the cruise: the count climbs to its top, or falls back a quarter while slowing.
    float count = e_.cruiseCount;
    if (f_.previousSpeed - gData.cruiseSlowdown < f_.speed) {
        const float top = static_cast<float>(static_cast<std::int32_t>(gData.cruiseCountTop));
        count = count + kOne;
        count = count < top ? count : top;
    } else {
        count = count - kQuarter;
        count = count > kZero ? count : kZero;
    }
    e_.cruiseCount = count;
    Update(kCruise);
    Settle(kStateCruise);
}

void PlayerEngineRun::FromIdle() {
    const auto stay = [&] {
        Update(kIdle);
        Settle(kStatePlayerIdle);
    };
    const auto spin = [&] {
        Drop(kIdle);
        Drop(kOff);
        ToRev();
    };
    if (f_.backwards || f_.accelerate <= 0) {
        if (f_.backwards && Kick()) {
            spin();
        } else {
            stay();
        }
        return;
    }
    if (Inhibited() || TooSlow()) {
        Kick() ? spin() : stay();
        return;
    }
    if (!Kick()) {
        stay();
        return;
    }
    if (ShiftsUp()) {
        GearNote();
        Drop(kOff);
        Drop(kIdle);
        ToCruise();
        return;
    }
    Drop(kOff);
    Drop(kIdle);
    PickAccelGear();
    ToAccel();
}

void PlayerEngineRun::Step() {
    if (e_.state >= kStateAccel && e_.state <= kStatePlayerIdle && !in_.engineOn) {
        CancelAllBut(-1);
        Settle(kStateOff);
        return;
    }
    switch (e_.state) {
    case kStateOff: FromOff(); break;
    case kStateAccel: FromAccel(); break;
    case kStateSpin: FromSpin(); break;
    case kStateCruise: FromCruise(); break;
    case kStatePlayerIdle: FromIdle(); break;
    default: break; // states 1, 2 and above 6 are left as they are
    }
}

}

void AudioProcessPlayerVehicleEngine(AudioPlayerEngine& e, const AudioPlayerEngineInputs& in, AudioPlayerEngineSink& sink) {
    // 0x4FBB10
    if (!sink.IsSoundBankLoaded(e.dummyBank, e.slot)) {
        return;
    }
    PlayerFrame f;
    f.accelerate = in.accelerate;
    f.brake = in.brake;
    f.speed = in.speed;
    f.absSpeed = std::fabs(in.speed);
    const float ratio = f.absSpeed / in.maxVelocity;
    f.speedRatio = kOne < ratio ? kOne : (ratio < kZero ? kZero : ratio); // NaN passes through
    f.gear = in.currentGear;
    f.handbrake = in.handbrake;
    // The transmission holds six gears; the gear byte never goes past them.
    const AudioPlayerEngineInputs::Gear& g = in.gears[std::min<std::size_t>(f.gear, in.gears.size() - 1)];
    const float revs = (f.absSpeed - g.changeDownVelocity) / (g.maxVelocity - g.changeDownVelocity);
    f.revsRatio = static_cast<double>(revs) > kOneWide    ? kOne
                  : static_cast<double>(revs) < kZeroWide ? kZero
                                                          : revs;
    if (f.gear == 0) {
        f.revsRatio = kZero;
    }
    f.backwards = in.speed < kBackwards;
    f.wheelSpin = in.wheelSpin;
    f.gearCount = static_cast<std::int16_t>(in.numberOfGears);
    f.climb = in.speed == kZero ? kZero : in.moveSpeedZ / in.speed;
    if (in.vehicleType != 0 && in.vehicleType != 9) {
        return; // only automobiles and bikes have the fields read here
    }
    f.driveWheels = in.driveWheelsOnGround;
    f.previousSpeed = in.previousSpeed;
    if (e.singleGear) {
        f.gear = f.gear >= 1 ? 1 : 0;
        f.gearCount = 1;
    }
    PlayerEngineRun(e, in, sink, f).Step();
}

void AudioNoteAccelerationPosition(AudioPlayerEngine& e, std::int16_t position) {
    e.accelPositionBefore = e.accelPosition;
    e.accelPosition = position;
}

// --- the horn of a vehicle that is not the player's ------------------------------------------------

bool AudioGetHornState(VehicleHorn& horn, std::uint8_t status, bool soundsStopped,
                       const std::function<std::int32_t(std::int32_t, std::int32_t)>& randomInt) {
    // 0x4F61E0
    constexpr std::uint32_t kSteps = 44;
    constexpr std::uint8_t kWrecked = 5;
    if (soundsStopped) {
        return false;
    }
    const bool alarmSounding = horn.alarmState != 0 && horn.alarmState != -1 && status != kWrecked;
    if (alarmSounding || horn.hornCounter == 0) {
        return false;
    }
    if (status == 0) {
        return true; // the player's vehicle: as long as the counter runs
    }
    horn.hornCounter = std::min(horn.hornCounter, kSteps);
    if (horn.hornCounter == kSteps) {
        horn.hornPattern = static_cast<std::uint8_t>(randomInt(0, 7)); // GetRandomNumberInRange, 0x4D9C10
    }
    // The executable reads byte 0x862B9C + pattern * 44 - counter: row `pattern` of the table at
    // 0x862B70, column 44 - counter. GetRandomNumberInRange(0, 7) keeps the row inside it.
    return gHornPatterns[horn.hornPattern & 7][kSteps - horn.hornCounter] != 0;
}

// --- the shared dummy engine bank slots ------------------------------------------------------------

std::int16_t AudioVehicleShared::RequestBankSlot(std::int16_t bank, const LoadBank& load) {
    // 0x4F4D10: a slot already holding the bank gains a user. Otherwise, when some slot has no
    // user, the search from the round-robin start takes the first such one for the bank.
    constexpr std::int16_t kFirst = 7, kCount = 10;
    bool someFree = false;
    for (std::int16_t i = 0; i < kCount; ++i) {
        Slot& s = dummySlots[static_cast<std::size_t>(i)];
        if (s.bank == bank) {
            s.refs = static_cast<std::int16_t>(s.refs + 1);
            return static_cast<std::int16_t>(i + kFirst);
        }
        if (s.refs < 1) {
            someFree = true;
        }
    }
    if (!someFree) {
        return -1;
    }
    std::int16_t taken = 0;
    for (std::int16_t step = 0; step < kCount; ++step) {
        const auto i = static_cast<std::int16_t>((step + nextDummySlot) % kCount);
        if (dummySlots[static_cast<std::size_t>(i)].refs < 1) {
            nextDummySlot = static_cast<std::int16_t>((i + 1) % kCount);
            taken = i;
            break;
        }
    }
    const auto slot = static_cast<std::int16_t>(taken + kFirst);
    if (load) {
        load(bank, slot);
    }
    dummySlots[static_cast<std::size_t>(taken)] = {bank, 1};
    return slot;
}

std::int16_t AudioVehicleShared::DemandBankSlot(std::int16_t bank, const LoadBank& load) {
    // 0x4F4E60: when every slot is busy, the first slot after slot 0 with fewer users than slot 0
    // (or slot 0 itself) loses its users, and the request is made again.
    const std::int16_t slot = RequestBankSlot(bank, load);
    if (slot != -1) {
        return slot;
    }
    std::size_t victim = 0;
    for (std::size_t i = 1; i < dummySlots.size() && victim == 0; ++i) {
        if (dummySlots[i].refs < dummySlots[0].refs) {
            victim = i;
        }
    }
    dummySlots[victim].refs = 0;
    return RequestBankSlot(bank, load);
}

namespace {
AudioVehicleShared::LoadBank LoaderFor(AudioEngine& engine) {
    // CancelSoundsInBankSlot(slot, true) then CAEAudioHardware::LoadSoundBank.
    return [&engine](std::int16_t bank, std::int16_t slot) {
        engine.Sounds().CancelSoundsInBankSlot(slot, true);
        engine.Hardware().LoadSoundBank(bank, slot);
    };
}
}

std::int16_t AudioVehicleShared::RequestBankSlot(AudioEngine& engine, std::int16_t bank) {
    return RequestBankSlot(bank, LoaderFor(engine));
}

std::int16_t AudioVehicleShared::DemandBankSlot(AudioEngine& engine, std::int16_t bank) {
    return DemandBankSlot(bank, LoaderFor(engine));
}

void AudioVehicleShared::StoppedUsingBankSlot(std::int16_t slot) {
    // 0x4F4DF0
    const auto index = static_cast<std::int16_t>(slot - 7);
    if (index < 0 || index >= 10) {
        return;
    }
    Slot& s = dummySlots[static_cast<std::size_t>(index)];
    s.refs = s.refs > 0 ? static_cast<std::int16_t>(s.refs - 1) : std::int16_t{0};
}

bool AudioVehicleShared::DoesBankSlotContainThisBank(std::int16_t slot, std::int16_t bank) const {
    // 0x4F4E30
    const auto index = static_cast<std::int16_t>(slot - 7);
    return index >= 0 && index < 10 && dummySlots[static_cast<std::size_t>(index)].bank == bank;
}

AudioVehicleSettings GetVehicleAudioSettings(std::int32_t modelId) {
    // GetVehicleAudioSettings (0x4F5C10): the row of the model.
    const std::int32_t row = modelId - 400;
    if (row < 0 || row >= 212) {
        return {};
    }
    return gVehicleSettings[row];
}

// --- CAEVehicleAudioEntity ----------------------------------------------------------------------

namespace {

bool RadioPlaysIn(const AudioVehicleRadioSettings& radio) {
    // TurnOnRadioForVehicle (0x4F5B20) and the stops: RADIO_CIVILIAN, RADIO_UNKNOWN, RADIO_EMERGENCY.
    return radio.radioType == 0 || radio.radioType == 2 || radio.radioType == 3;
}

// The entity's engine sounds as the player's engine code sees them.
class EntityEngineSounds final : public AudioPlayerEngineSink {
public:
    EntityEngineSounds(AudioEngine& engine, AudioEntity& owner, const AudioVehicleState& vehicle,
                       std::array<AudioSound*, 12>& sounds, bool& gearFlag, std::function<void()> startEngine)
        : engine_(engine), owner_(owner), vehicle_(vehicle), sounds_(sounds), gearFlag_(gearFlag),
          startEngine_(std::move(startEngine)) {}
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        return engine_.Hardware().IsSoundBankLoaded(bank, slot);
    }
    void StartEngineEvent() override { startEngine_(); }
    bool ExtraAirResistance() override { return vehicle_.extraAirResistance; }
    bool HasEngineSound(int type) const override { return At(type) != nullptr; }
    std::int16_t EngineSoundLength(int type) const override { return At(type)->length; }
    void SetEngineSound(int type, float speed, float volume) override {
        AudioSound* s = At(type);
        s->volume = volume;
        s->speed = speed;
    }
    void PlayEngineSound(int type, const AudioPlayParams& params) override {
        AudioPlayParams p = params;
        p.entity = &owner_;
        p.position = vehicle_.position;
        At(type) = engine_.Sounds().PlaySound(p);
    }
    void StopEngineSound(int type) override {
        AudioSound*& s = At(type);
        s->SetFlags(kSoundRequestUpdates, false);
        s->StopSound();
        s = nullptr;
    }
    void AudioChangingGear() override { gearFlag_ = true; }

private:
    AudioSound*& At(int type) { return sounds_[static_cast<std::size_t>(type)]; }
    AudioSound* At(int type) const { return sounds_[static_cast<std::size_t>(type)]; }

    AudioEngine& engine_;
    AudioEntity& owner_;
    const AudioVehicleState& vehicle_;
    std::array<AudioSound*, 12>& sounds_;
    bool& gearFlag_;
    std::function<void()> startEngine_;
};

// The same sounds as the traffic engine code sees them.
class EntityTrafficSounds final : public AudioDummyEngineSink {
public:
    EntityTrafficSounds(EntityEngineSounds& sounds, AudioEngine& engine) : sounds_(sounds), engine_(engine) {}
    std::int16_t RequestBankSlot(std::int16_t bank) override { return engine_.VehicleShared().RequestBankSlot(engine_, bank); }
    std::int16_t DummySlotBank(std::int16_t index) const override {
        return engine_.VehicleShared().dummySlots[static_cast<std::size_t>(index)].bank;
    }
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override { return sounds_.IsSoundBankLoaded(bank, slot); }
    void StartEngineEvent() override { sounds_.StartEngineEvent(); }
    bool HasEngineSound(int type) const override { return sounds_.HasEngineSound(type); }
    void SetEngineSound(int type, float speed, float volume) override { sounds_.SetEngineSound(type, speed, volume); }
    bool PlayEngineSound(int type, std::int16_t slot, std::int16_t sfx, float rollOff, float speed, float volume) override {
        AudioPlayParams p;
        p.bankSlot = slot;
        p.soundId = sfx;
        p.volume = volume;
        p.rollOff = rollOff;
        p.speed = speed;
        p.flags = kSoundRequestUpdates;
        sounds_.PlayEngineSound(type, p);
        return sounds_.HasEngineSound(type);
    }
    void StopEngineSound(int type) override { sounds_.StopEngineSound(type); }
    void AudioChangingGear() override { sounds_.AudioChangingGear(); }

private:
    EntityEngineSounds& sounds_;
    AudioEngine& engine_;
};

// The vehicle entity's engine sounds behind AudioPlayBicycleSound.
class EntityBicycleSounds final : public AudioBicycleSink {
public:
    explicit EntityBicycleSounds(EntityEngineSounds& sounds, AudioEngine& engine) : sounds_(sounds), engine_(engine) {}
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override { return sounds_.IsSoundBankLoaded(bank, slot); }
    std::int32_t RandomInt(std::int32_t min, std::int32_t max) override { return AudioRandomInt(engine_.Random(), min, max); }
    bool HasEngineSound(std::int16_t type) override { return sounds_.HasEngineSound(type); }
    void SetEngineSound(std::int16_t type, float volume, float speed) override { sounds_.SetEngineSound(type, speed, volume); }
    void PlayEngineSound(std::int16_t type, const AudioPlayParams& planned) override { sounds_.PlayEngineSound(type, planned); }

private:
    EntityEngineSounds& sounds_;
    AudioEngine& engine_;
};

class EntityBicycleSlots final : public AudioBicycleSlots {
public:
    explicit EntityBicycleSlots(AudioEngine& engine) : engine_(engine) {}
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override { return engine_.Hardware().IsSoundBankLoaded(bank, slot); }
    std::int16_t RequestBankSlot(std::int16_t bank) override { return engine_.VehicleShared().RequestBankSlot(engine_, bank); }
    std::int16_t DummySlotBank(std::int16_t index) override {
        return engine_.VehicleShared().dummySlots[static_cast<std::size_t>(index)].bank;
    }

private:
    AudioEngine& engine_;
};

}

std::int32_t AudioVehicleEntity::AddAudioEvent(std::int32_t event) {
    // 0x4F6420 for the door and ped hit events.
    if (!engine_ || !enabled_) {
        return 0;
    }
    if (event >= audio_event::kPedCrunch && event <= audio_event::kPedBounce) {
        return AudioVehiclePedHitEvent(*engine_, *this, settings_.type, AudioPosition(), event);
    }
    if (event < audio_event::kCarBonnetOpen || event >= audio_event::kCarBonnetClose + 6) {
        return -1;
    }
    AudioEngine& engine = *engine_;
    const AudioEventPlan plan = AudioPlanVehicleDoorEvent(
        event, settings_.doorType, [&](std::int32_t row) { return engine.DefaultVolume(row); },
        [&](std::int16_t bank, std::int16_t slot) { return engine.Hardware().IsSoundBankLoaded(bank, slot); });
    for (AudioPlayParams p : plan.sounds) {
        p.entity = this;
        p.position = AudioPosition();
        engine.Sounds().PlaySound(p);
    }
    return static_cast<std::int32_t>(plan.sounds.size());
}

void AudioVehicleEntity::PlayStartEngine() {
    // AddAudioEvent (0x4F6420), event 0x67: the generic banks must be in place for any event.
    AudioHardware& hw = engine_->Hardware();
    if (!hw.IsSoundBankLoaded(kBankVehicleGen, audio_slot::kVehicleGen) || !hw.IsSoundBankLoaded(0x27, 2) ||
        !hw.IsSoundBankLoaded(0x1B, 3)) {
        return;
    }
    AudioPlayParams p;
    p.bankSlot = audio_slot::kVehicleGen;
    p.soundId = 0x25;
    p.entity = this;
    p.position = vehicle_.position;
    p.volume = engine_->DefaultVolume(kEventStartEngine);
    p.rollOff = 2.0f;
    p.speedVariance = 0.05f;
    p.event = kEventStartEngine;
    engine_->Sounds().PlaySound(p);
}

void AudioVehicleEntity::Initialise(AudioEngine& engine, std::int32_t modelId) {
    // 0x4F7670 for cars, motorcycles and bicycles. Boats, aircraft, trains and trailers keep their
    // banks unrequested: their engines are not ported.
    engine_ = &engine;
    modelId_ = modelId;
    driver_ = passenger_ = leaving_ = soundsStopped_ = false;
    state = EState::CarOff;
    player_ = {};
    engineSounds_.fill(nullptr);
    hornVolume_ = kAudioVolumeSilence;
    skidId_ = -1;
    hornSound_ = sirenSound_ = fastSirenSound_ = nullptr;
    fadeIn_ = kOne;
    fadeOut_ = kZero;
    settings_ = GetVehicleAudioSettings(modelId);
    radio_ = {settings_.radioType, settings_.radioStation, settings_.bassSetting, settings_.bassFactor};
    if (settings_.radioType == 2) {
        radio_.radioStation = radio::kOff; // RADIO_UNKNOWN gets no station
    }
    generalVolume_ = engine.DefaultVolume(kEventGeneralVehicle);
    player_.singleGear = UsesOneGear(modelId);
    const std::int8_t type = settings_.type;
    if (type == 0 || type == 1 || type == 2) {
        player_.playerBank = settings_.playerBank;
        player_.dummyBank = settings_.dummyBank;
        if (type != 2) {
            generalVolume_ = generalVolume_ - gData.groundVolumeCut;
        }
        // A car leaves the temporary bank 129 alone; a motorcycle or a bicycle does not.
        const bool wanted = player_.dummyBank != -1 && (type != 0 || player_.dummyBank != kBankTemporary);
        if (!enabled_ && wanted) {
            player_.slot = engine.VehicleShared().RequestBankSlot(engine, player_.dummyBank);
        }
    }
    enabled_ = true;
}

void AudioVehicleEntity::StopSoundAndClear(AudioSound*& sound) {
    if (sound) {
        sound->SetFlags(kSoundRequestUpdates, false);
        sound->StopSound();
        sound = nullptr;
    }
}

void AudioVehicleEntity::Terminate() {
    // 0x4FB8C0
    if (!enabled_) {
        return;
    }
    for (AudioSound*& s : engineSounds_) {
        StopSoundAndClear(s);
    }
    PlaySkidSound(-1, kOne, kAudioVolumeSilence);
    for (AudioSound** s : {&hornSound_, &sirenSound_, &fastSirenSound_}) {
        if (*s) {
            (*s)->StopSoundAndForget();
            *s = nullptr;
        }
    }
    if (driver_ && RadioPlaysIn(radio_)) {
        engine_->Radio().StopRadio(&radio_, false);
    }
    AudioVehicleShared& shared = engine_->VehicleShared();
    if (player_.slot != -1) {
        if (shared.DoesBankSlotContainThisBank(player_.slot, player_.dummyBank)) {
            shared.StoppedUsingBankSlot(player_.slot);
        }
        player_.slot = -1;
    }
    player_.dummyBank = player_.playerBank = -1;
    state = EState::CarOff;
    if (driver_ || passenger_) {
        if (driver_) {
            shared.playerDriver = false;
        }
        driver_ = passenger_ = false;
        engine_->radioWorld.playerVehicle = nullptr;
    }
    leaving_ = false;
    enabled_ = false;
    // The port's own bookkeeping: the object may be freed after this, so no sound or physical
    // list may keep it.
    engine_->Sounds().CancelSoundsOwnedByAudioEntity(this, true);
    engine_->Sounds().ForgetPhysical(this);
}

void AudioVehicleEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x4FB6C0. The flying-metal (0x5D) and event 99 sounds are not played by the port.
    if (position == -1) {
        AudioSound** slots[] = {&hornSound_, &sirenSound_, &fastSirenSound_};
        bool cleared = false;
        for (AudioSound** s : slots) {
            if (!cleared && *s == &sound) {
                *s = nullptr;
                cleared = true;
            }
        }
        for (AudioSound*& s : engineSounds_) {
            if (!cleared && s == &sound) {
                s = nullptr;
                cleared = true;
            }
        }
    } else {
        sound.SetPosition(vehicle_.position);
    }
    if ((settings_.type == 0 || settings_.type == 1) && &sound == engineSounds_[kAccel]) {
        AudioNoteAccelerationPosition(player_, position);
    }
}

void AudioVehicleEntity::TurnOnRadioForVehicle() {
    // 0x4F5B20
    engine_->radioWorld.playerVehicle = &radio_;
    if (RadioPlaysIn(radio_)) {
        engine_->Radio().StartRadio(radio_);
    }
}

void AudioVehicleEntity::TurnOffRadioForVehicle() {
    // 0x4F5B60
    if (RadioPlaysIn(radio_)) {
        engine_->Radio().StopRadio(&radio_, false);
    }
    engine_->radioWorld.playerVehicle = nullptr;
}

void AudioVehicleEntity::PlayerAboutToExitVehicleAsDriver() {
    // 0x4F5BA0
    leaving_ = true;
    if (driver_) {
        TurnOffRadioForVehicle();
    }
}

void AudioVehicleEntity::JustWreckedVehicle() {
    // 0x4FD0B0. The road noise, flat tyre and reverse gear sounds are not ported.
    if (driver_) {
        TurnOffRadioForVehicle();
    }
    CancelEngineSoundsBut(-1);
    PlaySkidSound(-1, kOne, kAudioVolumeSilence);
    StopSoundAndClear(hornSound_);
    StopSoundAndClear(sirenSound_);
    StopSoundAndClear(fastSirenSound_);
}

bool AudioVehicleEntity::Service(const AudioVehicleState& s) {
    // 0x502280
    if (!enabled_) {
        return false;
    }
    vehicle_ = s;
    gearFlag_ = false;
    if (driver_ && !leaving_ && s.playerArrestedOrDead) {
        PlayerAboutToExitVehicleAsDriver();
    }
    if (s.wrecked && !soundsStopped_) {
        JustWreckedVehicle();
    }
    soundsStopped_ = s.wrecked;
    // FindPlayerVehicle() is this vehicle when the player drives it or sits in it.
    const bool drives = s.playerDriver;
    const bool rides = !drives && s.playerPassenger;
    if (drives) {
        if (!driver_) {
            JustGotInVehicleAsDriver();
        }
        if (!driver_ && !passenger_) {
            TurnOnRadioForVehicle();
        }
    } else {
        if (driver_) {
            JustGotOutOfVehicleAsDriver();
        }
        if (rides) {
            if (!driver_ && !passenger_) {
                TurnOnRadioForVehicle();
            }
        } else if (driver_ || passenger_) {
            TurnOffRadioForVehicle();
        }
    }
    driver_ = drives;
    passenger_ = rides;
    // ProcessVehicle (0x501E10): the forward speed, or the autopilot's for a vehicle on rails.
    const float speed = s.statusSimple
                            ? s.autopilotSpeed * kAutopilotScale
                            : s.moveSpeed.z * s.forward.z + s.moveSpeed.y * s.forward.y + s.moveSpeed.x * s.forward.x;
    ProcessVehicle(speed);
    return gearFlag_;
}

void AudioVehicleEntity::ProcessVehicle(float speed) {
    // 0x501E10 for cars (0), motorcycles (1) and bicycles (2). Not ported here: road noise,
    // reverse gear, flat tyres, rain, nitro, moving parts and the combine.
    const std::int8_t type = settings_.type;
    if ((type != 0 && type != 1 && type != 2) || soundsStopped_) {
        return;
    }
    if (vehicle_.vehicleType == 0 || vehicle_.vehicleType == 9) {
        gasPedalRevs_ = AudioUpdateGasPedalRevs(gasPedalRevs_, vehicle_.gasPedal); // 0x4F5EB0
    }
    if (type == 2 || !vehicle_.statusSimple) {
        ProcessVehicleSkidding(speed);
    }
    ProcessSirenAlarmHorn();
    if (type == 2) {
        ProcessBicycle(speed);
    } else {
        if (driver_) {
            ProcessPlayerEngine(speed);
        } else {
            ProcessDummyEngine(speed);
        }
        if (!vehicle_.statusSimple) {
            ProcessEngineDamage(speed);
        }
    }
    speedBefore_ = speed; // CAutomobile +0x8B0 / CBike +0x7B8
}

void AudioVehicleEntity::ProcessDummyEngine(float speed) {
    // 0x501480 on this entity's sounds.
    AudioDummyEngine e{static_cast<std::uint8_t>(state), fadeIn_, fadeOut_, player_.slot, player_.dummyBank};
    AudioDummyEngineInputs in;
    in.modelId = modelId_;
    in.engineOn = vehicle_.engineOn;
    in.abandoned = vehicle_.abandoned;
    in.drowning = vehicle_.drowning;
    in.towing = vehicle_.towing;
    in.maxVelocity = vehicle_.maxVelocity;
    in.speed = speed;
    in.volumeOffset = settings_.engineVolumeOffset;
    in.generalVolume = generalVolume_;
    EntityEngineSounds sounds(*engine_, *this, vehicle_, engineSounds_, gearFlag_, [this] { PlayStartEngine(); });
    EntityTrafficSounds traffic(sounds, *engine_);
    AudioProcessDummyVehicleEngine(e, in, traffic);
    state = static_cast<EState>(e.state);
    fadeIn_ = e.fadeIn;
    fadeOut_ = e.fadeOut;
    player_.slot = e.slot;
}

void AudioVehicleEntity::ProcessPlayerEngine(float speed) {
    // 0x4FBB10 on this entity's sounds. GetAccelAndBrake (0x4F5080) reads the pad only while a
    // player driver is known, is not leaving and is neither arrested nor dead; the replay's
    // recorded pedals are not ported.
    AudioPlayerEngineInputs in;
    in.modelId = modelId_;
    in.soundType = settings_.type;
    in.vehicleType = vehicle_.vehicleType;
    in.engineOn = vehicle_.engineOn;
    in.handbrake = vehicle_.handbrakeOn;
    in.drowning = vehicle_.drowning;
    in.towing = vehicle_.towing;
    in.speed = speed;
    in.previousSpeed = speedBefore_;
    in.moveSpeedZ = vehicle_.moveSpeed.z;
    in.wheelSpin = vehicle_.wheelSpinForAudio;
    in.driveWheelsOnGround = vehicle_.driveWheelsOnGround;
    in.currentGear = vehicle_.currentGear;
    in.bikeLean = vehicle_.bikeLeanAngle;
    in.bikeBoost = vehicle_.bikePlayerBoost;
    if (engine_->VehicleShared().playerDriver && !leaving_ && !vehicle_.playerArrestedOrDead) {
        in.accelerate = vehicle_.accelerate;
        in.brake = vehicle_.brake;
    }
    in.maxVelocity = vehicle_.maxVelocity;
    in.numberOfGears = vehicle_.numberOfGears;
    in.gears = vehicle_.gears;
    in.volumeOffset = settings_.engineVolumeOffset;
    in.generalVolume = generalVolume_;
    in.timeMs = engine_->Clock().timeMs;
    player_.state = static_cast<std::uint8_t>(state);
    EntityEngineSounds sounds(*engine_, *this, vehicle_, engineSounds_, gearFlag_, [this] { PlayStartEngine(); });
    AudioProcessPlayerVehicleEngine(player_, in, sounds);
    state = static_cast<EState>(player_.state);
}

void AudioVehicleEntity::CancelEngineSound(int type) {
    // CancelVehicleEngineSound (0x4F55C0)
    EntityEngineSounds sounds(*engine_, *this, vehicle_, engineSounds_, gearFlag_, [] {});
    CancelPlayerSound(player_, sounds, type, engine_->Clock().timeMs);
}

void AudioVehicleEntity::CancelEngineSoundsBut(int keep) {
    for (int type = 0; type < kEngineSoundCount; ++type) {
        if (type != keep) {
            CancelEngineSound(type);
        }
    }
}

void AudioVehicleEntity::ProcessSirenAlarmHorn() {
    // ProcessVehicleSirenAlarmHorn (0x5002C0). GetSirenState is the host's (siren, fastSiren).
    // Another vehicle's horn: its alarm, while one is set, beeps on a 750 ms cycle off the horn
    // counter; otherwise GetHornState. The player's horn is the key.
    const bool siren = vehicle_.siren, fast = vehicle_.fastSiren;
    bool horn = false;
    if (!siren) {
        if (VehicleHorn* h = vehicle_.aiHorn) {
            const bool alarm = h->alarmState != 0 && h->alarmState != -1 && vehicle_.status != 5;
            if (alarm) {
                const std::uint32_t now = engine_->Clock().timeMs;
                if (h->hornCounter < now) {
                    h->hornCounter = now + 750;
                }
                horn = h->hornCounter < now + 375;
            } else {
                horn = AudioGetHornState(*h, vehicle_.status, soundsStopped_, [this](std::int32_t lo, std::int32_t hi) {
                    return AudioRandomInt(engine_->Random(), lo, hi);
                });
            }
        } else {
            horn = vehicle_.horn;
        }
    }
    PlayHornOrSiren(horn, siren, fast);
    hornWas_ = horn;
    sirenWas_ = siren;
    fastSirenWas_ = fast;
}

void AudioVehicleEntity::PlayHornOrSiren(bool horn, bool siren, bool fast) {
    // 0x4F99D0. The returns leave the sirens untouched for the frame, as the executable does.
    AudioHardware& hw = engine_->Hardware();
    const auto start = [&](std::int16_t slot, std::int16_t sfx, float volume, float speed, float rollOff, float doppler) {
        AudioPlayParams p;
        p.bankSlot = slot;
        p.soundId = sfx;
        p.entity = this;
        p.position = vehicle_.position;
        p.volume = volume;
        p.speed = speed;
        p.rollOff = rollOff;
        p.doppler = doppler;
        p.flags = kSoundRequestUpdates;
        return engine_->Sounds().PlaySound(p);
    };
    const auto forget = [](AudioSound*& s) {
        if (s) {
            s->StopSoundAndForget();
            s = nullptr;
        }
    };
    const auto hornBanks = [&] {
        return hw.IsSoundBankLoaded(kBankHornsSirens, audio_slot::kHornAndSiren) ||
               hw.IsSoundBankLoaded(kBankVehicleGen, audio_slot::kVehicleGen);
    };
    const std::int8_t hornType = settings_.hornType;
    if (hornType == 0) {
        // The bicycle bell: a press rings it once; otherwise it fades by 1.5 dB a frame and stops
        // at -100 dB.
        if (!horn || hornWas_) {
            const float faded = hornVolume_ - gData.bellFade;
            hornVolume_ = faded <= kAudioVolumeSilence ? kAudioVolumeSilence : faded;
            if (hornSound_) {
                if (hornVolume_ <= kAudioVolumeSilence) {
                    forget(hornSound_);
                } else {
                    hornSound_->volume = hornVolume_;
                }
            }
        } else {
            forget(hornSound_);
            hornVolume_ = engine_->DefaultVolume(kEventBell);
            if (!hornBanks()) {
                return;
            }
            hornSound_ = start(audio_slot::kHornAndSiren, 0, hornVolume_, kOne, 2.5f, gData.hornDoppler);
        }
    } else if (!horn) {
        if (hornWas_) {
            forget(hornSound_);
        }
    } else if (!hornWas_) {
        if (hornType < 1 || hornType > 9) {
            return;
        }
        hornVolume_ = engine_->DefaultVolume(kEventHorn) + settings_.engineVolumeOffset;
        if (!hornBanks() || hornSound_) {
            return;
        }
        hornSound_ = start(audio_slot::kHornAndSiren, hornType, hornVolume_, settings_.hornPitch, 2.5f, gData.hornDoppler);
    }
    const float sirenVolume = engine_->DefaultVolume(kEventSiren);
    const bool longSiren = siren && !fast, longSirenWas = sirenWas_ && !fastSirenWas_;
    if (longSiren) {
        if (!longSirenWas) {
            if (!hw.IsSoundBankLoaded(kBankHornsSirens, audio_slot::kHornAndSiren) || sirenSound_) {
                return;
            }
            if (modelId_ == kMrWhoopee) {
                // The ice cream van's chimes, from its own bank in the player engine slot.
                if (!hw.IsSoundBankLoaded(kBankWhoopee, audio_slot::kPlayerEngineP)) {
                    return;
                }
                sirenSound_ = start(audio_slot::kPlayerEngineP, 3, sirenVolume, kOne, 3.0f, gData.sirenDoppler);
            } else {
                sirenSound_ = start(audio_slot::kHornAndSiren, 10, sirenVolume, kOne, 3.0f, gData.sirenDoppler);
            }
        }
    } else if (longSirenWas) {
        forget(sirenSound_);
    }
    if (!fast) {
        if (fastSirenWas_) {
            forget(fastSirenSound_);
        }
    } else if (!fastSirenWas_ && hw.IsSoundBankLoaded(kBankHornsSirens, audio_slot::kHornAndSiren) && !fastSirenSound_) {
        fastSirenSound_ = start(audio_slot::kHornAndSiren, 11, sirenVolume, kOne, 3.0f, gData.sirenDoppler);
    }
}

void AudioVehicleEntity::ProcessBicycle(float speed) {
    // ProcessDummyBicycle (0x4FFDC0) and ProcessPlayerBicycle (0x500040) through AudioBicycle.
    AudioEngine& engine = *engine_;
    EntityBicycleSlots slots(engine);
    AudioBicycleBanks banks{player_.dummyBank, player_.slot, player_.playerBank};
    auto engineState = static_cast<std::uint8_t>(state);
    const bool ready = AudioBicycleBankReady(banks, engineState, driver_, slots);
    player_.slot = banks.dummySlot;
    state = static_cast<EState>(engineState);
    if (!ready) {
        return;
    }
    AudioBicycleInputs in;
    in.speed = speed;
    in.maxVelocity = vehicle_.maxVelocity;
    in.contactWheels = vehicle_.bikeContactWheels;
    in.leanAngle = vehicle_.bikeLeanAngle;
    in.controlPedaling = vehicle_.bmxControlPedaling;
    in.crankAngle = vehicle_.bmxCrankAngle;
    in.freewheeling = vehicle_.bmxFreewheeling;
    in.generalVolume = generalVolume_;
    EntityEngineSounds sounds(engine, *this, vehicle_, engineSounds_, gearFlag_, [this] { PlayStartEngine(); });
    EntityBicycleSounds bicycle(sounds, engine);
    for (const AudioBicycleSoundCall& call : AudioPlanBicycle(engine.VehicleShared().bicycle, in, driver_, player_.slot)) {
        AudioPlayBicycleSound(banks, bicycle, call);
    }
}

void AudioVehicleEntity::ProcessVehicleSkidding(float speed) {
    // 0x4F8F10 through AudioPlanVehicleSkid.
    AudioSkidInputs in;
    in.soundType = settings_.type;
    in.vehicleType = vehicle_.vehicleType;
    in.contactWheels = vehicle_.contactWheels;
    in.timeStepNonZero = !engine_->Clock().paused; // CTimer::ms_fTimeStep is 0 only while paused
    in.wheelStates = vehicle_.wheelStates;
    in.wheelCounts = vehicle_.wheelCounts;
    in.gasRevs = gasPedalRevs_;
    in.driveType = vehicle_.driveType;
    in.speed = speed;
    in.grass = vehicle_.skidGrass;
    in.longGrass = vehicle_.skidLongGrass;
    in.gravel = vehicle_.skidGravel;
    in.sand = vehicle_.skidSand;
    in.water = vehicle_.skidWater;
    const AudioSkidPlan plan = AudioPlanVehicleSkid(in);
    if (plan.touched) {
        PlaySkidSound(plan.sound, plan.speed, plan.volume);
    }
}

void AudioVehicleEntity::PlaySkidSound(std::int16_t sound, float speed, float volume) {
    // 0x4F8360: the twin loop of the sound and the next one in the vehicle bank (slot 19).
    const float level = volume + generalVolume_;
    if (sound == skidId_) {
        if (skidId_ != -1) {
            skidLoop_.UpdateTwinLoopSound(vehicle_.position, level, speed);
        }
        return;
    }
    if (skidLoop_.IsActive()) {
        skidLoop_.StopSoundAndForget();
    }
    skidId_ = sound;
    if (sound == -1) {
        return;
    }
    skidLoop_.Initialise(engine_->Sounds(), audio_slot::kVehicleGen, sound, static_cast<std::int16_t>(sound + 1), this,
                         200, 1000);
    skidLoop_.PlayTwinLoopSound(vehicle_.position, level, speed, gData.skidRollOff, kOne, 0);
}

void AudioVehicleEntity::UpdateGenericVehicleSound(int type, std::int16_t slot, std::int16_t bank, std::int16_t sfx,
                                                   float speed, float volume, float rollOff) {
    // 0x4FAD40: the held sound follows; a new one once its bank is in the slot.
    const float level = volume + generalVolume_;
    AudioSound*& held = engineSounds_[static_cast<std::size_t>(type)];
    if (held) {
        held->volume = level;
        held->speed = speed;
        return;
    }
    if (!engine_->Hardware().IsSoundBankLoaded(bank, slot)) {
        return;
    }
    AudioPlayParams p;
    p.bankSlot = slot;
    p.soundId = sfx;
    p.entity = this;
    p.position = vehicle_.position;
    p.volume = level;
    p.rollOff = rollOff;
    p.speed = speed;
    p.flags = kSoundRequestUpdates;
    held = engine_->Sounds().PlaySound(p);
}

void AudioVehicleEntity::ProcessEngineDamage(float speed) {
    // 0x4FAE20 through AudioPlanEngineDamage; StopGenericEngineSound (0x4F6320) when silent.
    AudioEngineDamageInputs in;
    in.health = vehicle_.health;
    in.drowning = vehicle_.drowning;
    in.engineOn = vehicle_.engineOn;
    in.soundType = settings_.type;
    in.speed = speed;
    in.maxVelocity = vehicle_.maxVelocity;
    const AudioEngineDamagePlan plan = AudioPlanEngineDamage(in);
    if (plan.engine.play) {
        UpdateGenericVehicleSound(kDamage, audio_slot::kWeaponGen, audio_bank::kWeapons, 0x1C, plan.engine.speed,
                                  plan.engine.volume, gData.damageRollOff);
    } else {
        StopSoundAndClear(engineSounds_[kDamage]);
    }
    if (plan.fire.play) {
        UpdateGenericVehicleSound(kFire, audio_slot::kVehicleGen, kBankVehicleGen, 2, plan.fire.speed, plan.fire.volume,
                                  gData.fireRollOff);
    } else {
        StopSoundAndClear(engineSounds_[kFire]);
    }
}

void AudioVehicleEntity::JustGotInVehicleAsDriver() {
    // 0x4F5700 for cars, motorcycles and bicycles.
    leaving_ = false;
    AudioVehicleShared& shared = engine_->VehicleShared();
    shared.playerDriver = true;
    const std::int8_t type = settings_.type;
    if (type != 0 && type != 1 && type != 2) {
        return;
    }
    AudioSoundManager& sm = engine_->Sounds();
    AudioHardware& hw = engine_->Hardware();
    if (type != 2) {
        player_.accelGear = 0;
        player_.cruiseCount = kZero;
        player_.accelPosition = player_.accelPositionBefore = -1;
    }
    generalVolume_ = engine_->DefaultVolume(kEventGeneralVehicle);
    if (sm.AreSoundsPlayingInBankSlot(audio_slot::kPlayerEngineP) != 0) {
        sm.CancelSoundsInBankSlot(audio_slot::kPlayerEngineP, false);
    }
    if (type == 2) {
        CancelEngineSoundsBut(-1);
    } else if (player_.dummyBank == -1 || player_.playerBank == -1) {
        return;
    }
    if (player_.slot == -1) {
        player_.slot = shared.DemandBankSlot(*engine_, player_.dummyBank);
    }
    if (!hw.IsSoundBankLoaded(player_.playerBank, audio_slot::kPlayerEngineP)) {
        hw.LoadSoundBank(player_.playerBank, audio_slot::kPlayerEngineP);
    }
    if (type == 2) {
        return;
    }
    // A traffic engine idling keeps its idle loop and carries on as the player's idle.
    if (state == EState::DummyId && player_.slot != -1) {
        CancelEngineSoundsBut(kIdle);
        state = EState::PlayerId;
    } else {
        CancelEngineSoundsBut(-1);
        state = EState::CarOff;
    }
}

void AudioVehicleEntity::JustGotOutOfVehicleAsDriver() {
    // 0x4FCF40 for cars and motorcycles; the reverse gear sound it stops is not ported.
    leaving_ = false;
    if (settings_.type == 0 || settings_.type == 1) {
        fadeIn_ = kOne;
        fadeOut_ = kOne;
        generalVolume_ = engine_->DefaultVolume(kEventGeneralVehicle) - gData.groundVolumeCut;
        if (state == EState::PlayerId) {
            CancelEngineSoundsBut(kIdle);
            state = EState::DummyId;
        } else {
            CancelEngineSoundsBut(-1);
            if (state != EState::CarOff) {
                state = EState::NumStates; // handed back to the traffic code
            }
        }
        player_.accelGear = 0;
    }
    engine_->VehicleShared().playerDriver = false;
}

namespace exe_tables {

bool LoadAudioVehicle(ExeReader& reader) {
    AudioVehicleSettings settings[212]{};
    for (std::uint32_t row = 0; row < 212; ++row) {
        const std::uint32_t at = 0x860AF0 + 0x24 * row;
        AudioVehicleSettings& s = settings[row];
        s.type = reader.I8(at);
        s.playerBank = reader.I16(at + 0x2);
        s.dummyBank = reader.I16(at + 0x4);
        s.bassSetting = reader.I8(at + 0x6);
        s.bassFactor = reader.F32(at + 0x8);
        s.enginePitch = reader.F32(at + 0xC);
        s.hornType = reader.I8(at + 0x10);
        s.hornPitch = reader.F32(at + 0x14);
        s.doorType = reader.I8(at + 0x18);
        s.radioStation = reader.I8(at + 0x1A);
        s.radioType = reader.I8(at + 0x1B);
        s.typeForName = reader.I8(at + 0x1C);
        s.engineVolumeOffset = reader.F32(at + 0x20);
    }
    std::uint8_t horns[8][44]{};
    for (std::uint32_t i = 0; i < 8 * 44; ++i) {
        horns[i / 44][i % 44] = reader.U8(0x862B70 + i);
    }

    EngineData d{};
    const std::pair<float*, std::uint32_t> floats[] = {
        {&d.revvingFadeOut, 0x8CBBE0}, {&d.idlingFadeIn, 0x8CBBE4}, {&d.idlingFadeOut, 0x8CBBE8},
        {&d.revvingFadeIn, 0x8CBBEC}, {&d.idleSpeedRatio, 0x8CBBF0}, {&d.revSpeedRatio, 0x8CBBF4},
        {&d.idlePitchLow, 0x8CBBF8}, {&d.idlePitchHigh, 0x8CBBFC}, {&d.idleVolumeLow, 0x8CBC00},
        {&d.revPitchLow, 0x8CBC0C}, {&d.revPitchHigh, 0x8CBC10}, {&d.revVolumeLow, 0x8CBC14},
        {&d.idleRollOff, 0x8CBC2C}, {&d.revRollOff, 0x8CBC30}, {&d.accelRollOff, 0x8CBC34},
        {&d.cruiseRollOff, 0x8CBC38}, {&d.offRollOff, 0x8CBC3C}, {&d.towingBoost, 0x8CBC40},
        {&d.drowningCut, 0x8CBC44}, {&d.drowningPitch, 0x8CBC48}, {&d.nitroVolume, 0x8CBC4C},
        {&d.nitroPitch, 0x8CBC50}, {&d.accelPitchBase, 0x8CBC60}, {&d.accelVolumeLow, 0x8CBC68},
        {&d.singleAccelPitch, 0x8CBC6C}, {&d.playerIdlePitchLow, 0x8CBC70}, {&d.playerIdlePitchHigh, 0x8CBC74},
        {&d.playerIdleVolumeLow, 0x8CBC78}, {&d.playerIdleVolumeHigh, 0x8CBC7C}, {&d.cruisePitchLow, 0x8CBC80},
        {&d.cruisePitchHigh, 0x8CBC84}, {&d.cruiseVolumeHigh, 0x8CBC88}, {&d.cruiseSlowdown, 0x8CBC90},
        {&d.offPitchLow, 0x8CBC94}, {&d.offPitchHigh, 0x8CBC98}, {&d.revPitchBase, 0x8CBCA4},
        {&d.playerRevVolumeLow, 0x8CBCA8}, {&d.revSpinPitch, 0x8CBCAC}, {&d.revPitchSpinLow, 0x8CBCB0},
        {&d.revPitchSpinHigh, 0x8CBCB4}, {&d.spinPitch, 0x8CBCB8}, {&d.lowSpeed, 0x8CBCD0},
        {&d.accelSpeedMargin, 0x8CBD30}, {&d.cruiseSpeedMargin, 0x8CBD34}, {&d.climbThreshold, 0x8CBD38},
        {&d.climbPitch, 0x8CBD3C}, {&d.climbUp, 0x8CBD40}, {&d.climbDown, 0x8CBD44},
        {&d.groundVolumeCut, 0x8CBD50}, {&d.leanPitch, 0x8CBD6C}, {&d.boostPitch, 0x8CBD70},
        {&d.hornDoppler, 0x8CBEC4}, {&d.sirenDoppler, 0x8CBEC8}, {&d.bellFade, 0x8CBECC},
        {&d.skidRollOff, 0x8CBCFC}, {&d.damageRollOff, 0x8CC008}, {&d.fireRollOff, 0x8CC01C},
    };
    for (const auto& [field, at] : floats) {
        *field = reader.F32(at);
    }
    const std::pair<Curve*, std::uint32_t> curves[] = {
        {&d.idleVolumeCurve, 0x8CC0C4}, {&d.idlePitchCurve, 0x8CC0EC}, {&d.revVolumeCurve, 0x8CC114},
        {&d.revPitchCurve, 0x8CC13C}, {&d.playerIdlePitchCurve, 0x8CC164},
    };
    for (const auto& [curve, at] : curves) {
        for (std::uint32_t i = 0; i < 10; ++i) {
            (*curve)[i / 2][i % 2] = reader.F32(at + 4 * i);
        }
    }
    for (std::uint32_t i = 0; i < 256; ++i) {
        d.accelGearPitch[i] = reader.F32(0x8CC1C0 + 4 * i);
    }
    d.kickPedal = reader.I16(0x8CBC54);
    d.cruiseCountTop = reader.I16(0x8CBC8C);
    d.loopEndMargin = reader.I16(0x8CBCBC);
    d.loopFrames = reader.I16(0x8CBCC0);
    d.loopFramesWide = reader.I32(0x8CBCC0);
    d.resumeMaxPercent = reader.I16(0x8CBCC8);
    d.resumeWindow = reader.U32(0x8CBCCC);
    // What the static initialisers 0x84CE30..0x84D062 compute at start-up. The highs at 0xB6B9CC,
    // 0xB6B9D0, 0xB6B9D4, 0xB6B9D8 and 0xB6B9DC are never written: 0.
    constexpr float kNeverWritten = 0.0f;
    d.idlePitchSpan = d.idlePitchHigh - d.idlePitchLow;              // 0x84CE30
    d.idleVolumeSpan = kNeverWritten - d.idleVolumeLow;              // 0x84CE50
    d.revPitchSpan = d.revPitchHigh - d.revPitchLow;                 // 0x84CE70
    d.revVolumeSpan = kNeverWritten - d.revVolumeLow;                // 0x84CE90
    d.accelVolumeSpan = kNeverWritten - d.accelVolumeLow;            // 0x84CED0
    d.accelVolumeStep = d.accelVolumeSpan * kFifth;                  // 0x84CEF0
    d.singleGearVolume = d.accelVolumeLow;                           // 0x84CF10
    d.playerIdlePitchSpan = d.playerIdlePitchHigh - d.playerIdlePitchLow; // 0x84CF20
    d.playerIdleVolumeSpan = d.playerIdleVolumeHigh - d.playerIdleVolumeLow; // 0x84CF40
    d.cruisePitchSpan = d.cruisePitchHigh - d.cruisePitchLow;        // 0x84CF60
    d.cruiseVolumeLow = kNeverWritten;
    d.cruiseVolumeSpan = d.cruiseVolumeHigh - d.cruiseVolumeLow;     // 0x84CF80
    d.cruisePitchStep = d.cruisePitchSpan * reader.F32(0x862D6C);    // 0x84CFA0
    d.cruiseVolumeStep = d.cruiseVolumeSpan / static_cast<float>(static_cast<std::int32_t>(d.cruiseCountTop)); // 0x84CFC0
    d.singleCruisePitch = d.singleAccelPitch;                        // 0x84CFE0
    d.offPitchSpan = d.offPitchHigh - d.offPitchLow;                 // 0x84CFF0
    d.playerRevVolumeSpan = kNeverWritten - d.playerRevVolumeLow;    // 0x84D030
    d.revPitchSpinSpan = d.revPitchSpinHigh - d.revPitchSpinLow;     // 0x84D050
    if (!reader.Ok()) {
        return false;
    }
    std::copy(std::begin(settings), std::end(settings), std::begin(gVehicleSettings));
    std::copy(&horns[0][0], &horns[0][0] + 8 * 44, &gHornPatterns[0][0]);
    gData = d;
    return true;
}

}

}


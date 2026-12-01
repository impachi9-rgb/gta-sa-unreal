#include "AudioWeather.h"

#include "AudioEngine.h"

#include <bit>
#include <cmath>
#include <limits>

namespace sa {

namespace {

// Banks and slots (bank, slot) the weather uses.
constexpr std::int16_t kGameBank = 0x3B, kGameSlot = 0;   // front-end game sounds: city noise, wind
constexpr std::int16_t kRainBank = 0x69, kRainSlot = 6;   // rain loops and drops
constexpr std::int16_t kThunderBank = 0x34, kThunderSlot = 4;

// EventVol.dat rows.
constexpr std::int32_t kThunderVolumeRow = 0x8D, kRainVolumeRow = 0x8F, kCityNoiseVolumeRow = 0x90;

// What a weather sound carries in its event field.
enum WeatherSound : std::int32_t {
    kThunderRumble = 1,
    kThunderCrack = 2,
    kCityNoise = 3,
    kWindLeft = 4,
    kWindRight = 5,
};

// The front-end positions the functions build on their stacks: x = -/+0.906 (0xBF67EF9E,
// 0x3F67EF9E), y = +/-0.423 (0x3ED89375), z = 0.
constexpr float kSideX = std::bit_cast<float>(0x3F67EF9Eu);
constexpr float kDepthY = std::bit_cast<float>(0x3ED89375u);
constexpr Vector3 Ahead(bool right) { return Vector3{right ? kSideX : -kSideX, kDepthY, 0.f}; }
constexpr Vector3 Behind(bool right) { return Vector3{right ? kSideX : -kSideX, -kDepthY, 0.f}; }

// 0x8CC300: the thunder speed variations, cycled.
constexpr float kThunderVariation[3] = {std::bit_cast<float>(0x3F933333u), 1.f, std::bit_cast<float>(0x3F59999Au)};
constexpr float kThunderLeftSpeed = std::bit_cast<float>(0x3EB674D2u); // 0x862E44, 0.35636
constexpr float kThunderRightSpeed = std::bit_cast<float>(0x3ECCCCCDu); // 0x858EE8, 0.4

// 0x8CC2D0 and 0x8CC2E8: wind gust strength by camera height, in still air and in a gale.
constexpr float kGustStill[3][2] = {{0.f, 0.f},
                                    {std::bit_cast<float>(0x3E99999Au), std::bit_cast<float>(0x3ECCCCCDu)},
                                    {std::bit_cast<float>(0x3F800347u), 0.5f}};
constexpr float kGustGale[3][2] = {{0.f, 0.5f},
                                   {std::bit_cast<float>(0x3E99999Au), 1.f},
                                   {std::bit_cast<float>(0x3F800347u), 1.f}};

constexpr float kSilent = -100.f;      // 0x859014
constexpr float kQuietFloor = -50.f;   // 0x859B60
constexpr float kRainThreshold = std::bit_cast<float>(0x3E4CCCCDu); // 0x858CC4, 0.2
constexpr float kRainScale = 1.25f;    // 0x8595F0
constexpr float kRainStep = 0.5f;      // 0x858B8C
constexpr float kDropBelowRain = 15.f; // 0x858B48
constexpr float kDropSpread = 6.f;     // pushed as 0xC0C00000, 0x40C00000
constexpr float kDecibels = 20.f;      // 0x858BA4
constexpr float kCityNoiseStep = std::bit_cast<float>(0x3E99999Au); // 0x858C24, 0.3
constexpr float kWindBase = -33.f;     // 0x8CC2A4
constexpr float kWindRise = std::bit_cast<float>(0x3F19999Au); // 0x8CC2A8, 0.6
constexpr float kWindFall = std::bit_cast<float>(0x3F19999Au); // 0x8CC2AC, 0.6
constexpr float kGustVolume = 21.f;    // 0x8CC2B0
constexpr float kGustSpeed = std::bit_cast<float>(0x3F99999Au); // 0x8CC2B4, 1.2
constexpr float kSpeedRise = std::bit_cast<float>(0x3DCCCCCDu); // 0x8CC2B8, 0.1
constexpr float kSpeedFall = std::bit_cast<float>(0x3DCCCCCDu); // 0x8CC2BC, 0.1
constexpr float kGustChance = std::bit_cast<float>(0x3D8F5C29u); // 0x8CC2CC, 0.07
constexpr float kHeightScale = std::bit_cast<float>(0x3B03126Fu); // 0x858F44, 0.002
constexpr float kThunderPerMs = std::bit_cast<float>(0x3D19999Au); // 0x862E40, 0.0375
constexpr double kThunderBase = 0.25;  // 0x862E38 (double)
constexpr float kHalfSpan = std::bit_cast<float>(0x3D4CCCCDu); // 0x858C28, 0.05
constexpr float kTailRate = std::bit_cast<float>(0x3BA3D70Au); // 0x858B4C, 0.005

// An x87 FADD/FSUB/FMUL of wide operands with the precision control at 24 bits rounds the exact
// result once to single precision. In doubles: the rounded result plus its exact error, then
// round-to-odd on the last double bit, which makes the final rounding to float a single one.
float RoundOnce(double rounded, double error) {
    if (error != 0.0 && (std::bit_cast<std::uint64_t>(rounded) & 1u) == 0) {
        rounded = std::nextafter(rounded, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
    }
    return static_cast<float>(rounded);
}
float ExactSum(double a, double b) {
    const double sum = a + b;
    const double part = sum - a;
    const double error = (a - (sum - part)) + (b - part);
    return std::isfinite(sum) ? RoundOnce(sum, error) : static_cast<float>(sum);
}
float ExactProduct(double a, double b) {
    const double product = a * b;
    return std::isfinite(product) ? RoundOnce(product, std::fma(a, b, -product)) : static_cast<float>(product);
}

// FLDLG2 / FYL2X: the base-10 logarithm, kept wide until the next x87 arithmetic rounds it to
// single precision. log10 of 0 is minus infinity.
double WideLog10(float value) { return std::log10(static_cast<double>(value)); }

// 20 * log10(x) as the x87 rounds the product.
float Decibels(float ratio) { return ExactProduct(WideLog10(ratio), static_cast<double>(kDecibels)); }

// A 32-bit value the code treats as unsigned: FILD loads it as signed, exactly, and when the sign
// bit is set an FADD of 2^32 (0x858C54) follows, which rounds to single precision. Below 2^31 the
// value stays exact until the next operation rounds the result once.
double X87Unsigned(std::uint32_t value) {
    const auto loaded = static_cast<double>(static_cast<std::int32_t>(value));
    if (loaded >= 0.0) {
        return loaded;
    }
    return static_cast<double>(static_cast<float>(loaded + 4294967296.0));
}
float UnsignedToFloat(std::uint32_t value) { return static_cast<float>(X87Unsigned(value)); }
float UnsignedTimes(std::uint32_t value, float factor) {
    return ExactProduct(X87Unsigned(value), static_cast<double>(factor));
}
float SignedOverUnsigned(std::int32_t numerator, std::uint32_t denominator) {
    const auto a = static_cast<double>(numerator);
    const double b = X87Unsigned(denominator);
    const double quotient = a / b;
    // The sign of the remainder says on which side of the double the exact quotient lies.
    return std::isfinite(quotient) ? RoundOnce(quotient, std::fma(-quotient, b, a) / b) : static_cast<float>(quotient);
}

// Moves `current` towards `target` by at most `up` or `down`; the result never passes the target.
float Approach(float current, float target, float up, float down) {
    if (current < target) {
        const float raised = current + up;
        return raised < target ? raised : target;
    }
    if (current > target) {
        const float lowered = current - down;
        return lowered > target ? lowered : target;
    }
    return current;
}

// The loudness of a thunder clap (0x506800 and 0x505A85): 20 log10(duration * 0.0375 + 0.25) plus
// the event's default volume, each x87 step rounded to single precision.
float ThunderVolume(std::uint32_t lightningDuration, float defaultVolume) {
    const float scaled = UnsignedTimes(lightningDuration, kThunderPerMs);
    const float argument = ExactSum(static_cast<double>(scaled), kThunderBase);
    return Decibels(argument) + defaultVolume;
}

AudioPlayParams Sound(std::int16_t slot, std::int16_t id, AudioEntity* owner, const Vector3& at, float volume,
                      float speed, std::uint16_t flags, std::int32_t tag) {
    AudioPlayParams sound;
    sound.bankSlot = slot;
    sound.soundId = id;
    sound.entity = owner;
    sound.position = at;
    sound.volume = volume;
    sound.speed = speed;
    sound.flags = flags;
    sound.event = tag;
    return sound;
}

}

// The services of the running engine: its hardware, sound manager and two real twin loops.
class AudioWeatherEntity::EngineServices final : public AudioWeatherServices {
public:
    explicit EngineServices(AudioEngine& engine) : engine_(engine) {}
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        return engine_.Hardware().IsSoundBankLoaded(bank, slot);
    }
    void LoadSoundBank(std::int16_t bank, std::int16_t slot) override { engine_.Hardware().LoadSoundBank(bank, slot); }
    std::int16_t SoundsOfEventPlaying(std::int32_t event, const AudioEntity* entity) override {
        return engine_.Sounds().AreSoundsOfThisEventPlayingForThisEntity(event, entity);
    }
    void RequestSound(const AudioPlayParams& params) override { engine_.Sounds().PlaySound(params); }
    void StopSound(AudioSound& sound) override { sound.StopSoundAndForget(); }
    float DefaultVolume(std::int32_t event) override { return engine_.DefaultVolume(event); }
    CrtRandom& Random() override { return engine_.Random(); }
    bool LoopActive(int loop) override { return loops_[loop].IsActive(); }
    void LoopInitialise(int loop, std::int16_t bankSlot, std::int16_t soundA, std::int16_t soundB,
                        AudioEntity* parent, std::uint16_t swapMin, std::uint16_t swapMax, std::int16_t startA,
                        std::int16_t startB) override {
        loops_[loop].Initialise(engine_.Sounds(), bankSlot, soundA, soundB, parent, swapMin, swapMax, startA, startB);
    }
    void LoopPlay(int loop, const Vector3& position, float volume, float speed, float rollOff, float doppler,
                  std::uint16_t flags) override {
        loops_[loop].PlayTwinLoopSound(position, volume, speed, rollOff, doppler, flags);
    }
    void LoopUpdate(int loop, const Vector3& position, float volume, float speed) override {
        loops_[loop].UpdateTwinLoopSound(position, volume, speed);
    }
    bool LoopSwitchesThisFrame(int loop) override { return loops_[loop].DoSoundsSwitchThisFrame(); }
    void LoopStop(int loop) override { loops_[loop].StopSoundAndForget(); }

private:
    AudioEngine& engine_;
    std::array<AudioTwinLoopSound, 2> loops_;
};

float AudioPiecewiseLinear(float x, std::int16_t count, const float (*points)[2]) {
    // 0x4D9D90. Past the last abscissa: the last value; at or before the first: the first value
    // (a NaN fails both tests and falls through to the search). The search stops at the first
    // point whose abscissa is not below x; the result interpolates from the point before it.
    const float* last = points[count - 1];
    if (x > last[0]) {
        return last[1];
    }
    if (x < points[0][0] || x == points[0][0]) {
        return points[0][1];
    }
    std::int16_t upper = 0;
    for (; upper < count; ++upper) {
        if (!(points[upper][0] < x)) {
            break;
        }
    }
    const float* hi = points[upper];
    const float* lo = points[upper - 1];
    const float along = (x - lo[0]) / (hi[0] - lo[0]);
    return along * (hi[1] - lo[1]) + lo[1];
}

AudioWeatherEntity::AudioWeatherEntity() = default;
AudioWeatherEntity::~AudioWeatherEntity() = default;

void AudioWeatherEntity::Initialise(AudioEngine& engine) {
    engineServices_ = std::make_unique<EngineServices>(engine);
    Initialise(*engineServices_);
}

void AudioWeatherEntity::Initialise(AudioWeatherServices& services) {
    // 0x5B9A70: the rain bank goes into its slot at start-up.
    services_ = &services;
    services.LoadSoundBank(kRainBank, kRainSlot);
}

void AudioWeatherEntity::Reset() {
    // 0x5052B0: the rain is silent again and both loops are dropped.
    rainVolume_ = kSilent;
    if (services_ == nullptr) {
        return;
    }
    for (int loop = 0; loop < 2; ++loop) {
        if (services_->LoopActive(loop)) {
            services_->LoopStop(loop);
        }
    }
}

AudioWeatherEntity::Statics AudioWeatherEntity::GetStatics() const {
    Statics out;
    out.rainVolume = rainVolume_;
    out.lastRainDrop = lastRainDrop_;
    out.windGust = windGust_;
    out.windSpeed = windSpeed_;
    out.windGustVolume = windGustVolume_;
    out.windGustSpeed = windGustSpeed_;
    out.thunderVariation = thunderVariation_;
    return out;
}

void AudioWeatherEntity::SetStatics(const Statics& statics) {
    rainVolume_ = statics.rainVolume;
    lastRainDrop_ = statics.lastRainDrop;
    windGust_ = statics.windGust;
    windSpeed_ = statics.windSpeed;
    windGustVolume_ = statics.windGustVolume;
    windGustSpeed_ = statics.windGustSpeed;
    thunderVariation_ = statics.thunderVariation;
}

void AudioWeatherEntity::Thunder(const AudioWeatherInputs& in) {
    // 0x506800, event 0x8D. Outdoors and outside no-rain zones only; without the explosions bank
    // in slot 4 the bank is requested and the clap is lost. Four sounds: a quiet rumble pair
    // (sound 4, volume -100, left and right) that UpdateParameters swells, and the crack pair
    // (sound 1, rolled off) at the clap's volume capped at 0.
    in_ = in;
    if (services_ == nullptr || in.currArea != 0 || in.playerNoRain || in.camNoRain) {
        return;
    }
    if (!services_->IsSoundBankLoaded(kThunderBank, kThunderSlot)) {
        services_->LoadSoundBank(kThunderBank, kThunderSlot);
        return;
    }
    const float clap = ThunderVolume(in.lightningDuration, services_->DefaultVolume(kThunderVolumeRow));
    thunderVariation_ = static_cast<std::uint8_t>(static_cast<std::int8_t>(thunderVariation_ + 1) % 3);
    const float variation = kThunderVariation[thunderVariation_];
    const float leftSpeed = variation * kThunderLeftSpeed;
    const float rightSpeed = variation * kThunderRightSpeed;
    constexpr std::uint16_t kRumbleFlags = kSoundFrontEnd | kSoundUncancellable | kSoundRequestUpdates;
    constexpr std::uint16_t kCrackFlags = kRumbleFlags | kSoundRolledOff;
    services_->RequestSound(Sound(kThunderSlot, 4, this, Ahead(false), kSilent, leftSpeed, kRumbleFlags, kThunderRumble));
    services_->RequestSound(Sound(kThunderSlot, 4, this, Ahead(true), kSilent, rightSpeed, kRumbleFlags, kThunderRumble));
    const float crack = clap >= 0.f ? 0.f : clap;
    services_->RequestSound(Sound(kThunderSlot, 1, this, Ahead(false), crack, leftSpeed, kCrackFlags, kThunderCrack));
    services_->RequestSound(Sound(kThunderSlot, 1, this, Ahead(true), crack, rightSpeed, kCrackFlags, kThunderCrack));
}

void AudioWeatherEntity::Service(const AudioWeatherInputs& in) {
    // 0x5052F0.
    in_ = in;
    if (services_ == nullptr) {
        return;
    }
    if (in.currArea == 0) {
        // The outdoor beds, each started once its event has no sound left: city noise as a pair
        // (left from the start, right from halfway), then the left and the right wind.
        constexpr std::uint16_t kBedFlags = kSoundFrontEnd | kSoundRequestUpdates | kSoundForcedFront;
        constexpr std::uint16_t kHalfwayFlags = kBedFlags | kSoundStartPercentage;
        // A left bed starts at its beginning, a right one halfway through (start percentage 50).
        const auto startBed = [this](std::int32_t tag, std::int16_t id, bool left, bool right) {
            if (services_->SoundsOfEventPlaying(tag, this) != 0) {
                return;
            }
            if (!services_->IsSoundBankLoaded(kGameBank, kGameSlot)) {
                services_->LoadSoundBank(kGameBank, kGameSlot);
                return;
            }
            if (left) {
                services_->RequestSound(Sound(kGameSlot, id, this, Ahead(false), kQuietFloor, 1.f, kBedFlags, tag));
            }
            if (right) {
                AudioPlayParams late = Sound(kGameSlot, id, this, Ahead(true), kQuietFloor, 1.f, kHalfwayFlags, tag);
                late.playTime = 50;
                services_->RequestSound(late);
            }
        };
        startBed(kCityNoise, 0, true, true);
        startBed(kWindLeft, 0x1D, true, false);
        startBed(kWindRight, 0x1E, false, true);
    }

    // The rain's target: silent without rain, under cover or indoors; otherwise
    // 20 log10((rain - 0.2, at least 0) * 1.25) plus the default volume, and the current volume is
    // first lifted to -50. Light rain (<= 0.2) gives minus infinity: the loops keep playing while
    // the volume falls by 0.5 a frame without end.
    const bool raining = in.rain > 0.f && !in.playerNoRain && !in.camNoRain && in.currArea == 0;
    float target = kSilent;
    if (raining) {
        if (!(rainVolume_ > kQuietFloor)) {
            rainVolume_ = kQuietFloor;
        }
        float excess = in.rain - kRainThreshold;
        if (!(excess > 0.f)) {
            excess = 0.f;
        }
        target = Decibels(excess * kRainScale) + services_->DefaultVolume(kRainVolumeRow);
    }
    rainVolume_ = Approach(rainVolume_, target, kRainStep, kRainStep);
    if (target == kSilent && !(rainVolume_ > kQuietFloor)) {
        rainVolume_ = kSilent;
        for (int loop = 0; loop < 2; ++loop) {
            if (services_->LoopActive(loop)) {
                services_->LoopStop(loop);
            }
        }
        return;
    }
    // Left loop first. Starting it needs the rain bank; while that is missing the right loop is
    // not looked at this frame (0x50586B).
    if (!services_->LoopActive(0) && !services_->IsSoundBankLoaded(kRainBank, kRainSlot)) {
        services_->LoadSoundBank(kRainBank, kRainSlot);
        return;
    }
    ServiceRainLoop(0);
    if (!services_->LoopActive(1) && !services_->IsSoundBankLoaded(kRainBank, kRainSlot)) {
        services_->LoadSoundBank(kRainBank, kRainSlot);
        return;
    }
    ServiceRainLoop(1);
}

void AudioWeatherEntity::ServiceRainLoop(int loop) {
    // 0x5056F4 (left) and 0x50584B (right). A loop that is not running is set up from the rain
    // bank's sounds 0 and 1 (the left one starting with sound 1, the right one with sound 0 at
    // its halfway point) and played; a running one follows the rain volume and, on the frame its
    // sounds swap, drops one rain drop: sounds 2..11 in turn, at -15 dB +/- 6 under the rain, ahead
    // or behind on the loop's side with even odds.
    const bool right = loop == 1;
    if (!services_->LoopActive(loop)) {
        const std::int16_t first = right ? 0 : 1;
        const std::int16_t start = right ? 50 : 0;
        services_->LoopInitialise(loop, kRainSlot, first, static_cast<std::int16_t>(1 - first), this, 65, 350, start,
                                  start);
        services_->LoopPlay(loop, Ahead(right), rainVolume_, 1.f, 1.f, 1.f,
                            kSoundFrontEnd | kSoundUncancellable | kSoundStartPercentage);
        return;
    }
    services_->LoopUpdate(loop, Ahead(right), rainVolume_, 1.f);
    if (!services_->LoopSwitchesThisFrame(loop)) {
        return;
    }
    std::int16_t drop = static_cast<std::int16_t>(lastRainDrop_ + 1);
    if (drop > 11) {
        drop = 2;
    }
    const float spread = AudioRandomFloat(services_->Random(), -kDropSpread, kDropSpread);
    const float volume = (rainVolume_ - kDropBelowRain) + spread;
    const bool ahead = AudioResolveProbability(services_->Random(), 0.5f);
    const Vector3 where = ahead ? Ahead(right) : Behind(right);
    AudioPlayParams splash = Sound(kRainSlot, drop, this, where, volume, 1.f, kSoundFrontEnd | kSoundUncancellable, -1);
    services_->RequestSound(splash);
    lastRainDrop_ = drop;
}

void AudioWeatherEntity::FadeOutOutside(AudioSound& sound) {
    // 0x5067B0: a bed heard indoors fades by 0.6 a frame to -50 and is then dropped.
    if (sound.volume > kQuietFloor) {
        const float lowered = sound.volume - kWindFall;
        sound.volume = (lowered < kQuietFloor || lowered == kQuietFloor) ? kQuietFloor : lowered;
        return;
    }
    services_->StopSound(sound);
}

void AudioWeatherEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    // 0x505A00, for sounds that have started (position >= 1).
    if (position < 1 || services_ == nullptr) {
        return;
    }
    switch (sound.event) {
    case kThunderRumble: {
        // Rises as 20 log10(position / rise) to the clap's volume over `rise` ms (600 less 500 per
        // whole 20 ms of lightning, unsigned), then for 200 ms falls back towards 0 dB along
        // 20 log10(p + (1 - p) * t * 0.005), p being the clap's linear gain; after that it holds
        // the clap's volume capped at 0. The falling part only runs for a clap above 0 dB.
        const float clap = ThunderVolume(in_.lightningDuration, services_->DefaultVolume(kThunderVolumeRow));
        const std::uint32_t rise = 600u - in_.lightningDuration / 20u * 500u;
        const auto elapsed = static_cast<std::uint32_t>(static_cast<std::int32_t>(position));
        if (elapsed <= rise) {
            const float share = SignedOverUnsigned(position, rise);
            sound.volume = Decibels(share) + clap;
        } else if (elapsed <= rise + 200u && clap > 0.f) {
            // pow (0x822130) works at the caller's precision control: here 24 bits, so the gain
            // it leaves on the stack is a single-precision value (measured by the oracle: the
            // binary64 power differs in 12 of 16 000 steps).
            const auto gain = static_cast<double>(static_cast<float>(std::pow(10.0, static_cast<double>(clap * kHalfSpan))));
            const float headroom = ExactSum(1.0, -gain);
            const float tail = headroom * UnsignedToFloat(elapsed - rise) * kTailRate;
            const float mix = ExactSum(static_cast<double>(tail), gain);
            sound.volume = Decibels(mix);
        } else {
            sound.volume = clap < 0.f ? clap : 0.f;
        }
        return;
    }
    case kCityNoise: {
        if (in_.currArea != 0) {
            FadeOutOutside(sound);
            return;
        }
        // The lift from passing traffic needs a line of sight into the world (CWorld::
        // ProcessLineOfSight at 0x505D36), which the port does not have: every frame takes the
        // executable's no-hit path, toward the default volume by 0.3 at speed 1.
        const float level = services_->DefaultVolume(kCityNoiseVolumeRow);
        sound.volume = Approach(sound.volume, level, kCityNoiseStep, kCityNoiseStep);
        sound.speed = 1.f;
        return;
    }
    case kWindLeft:
    case kWindRight: {
        // Gust strength from the camera's height (0.002 per unit, held to 0..1) between the still
        // and the gale curve by the clipped wind (held to 0..1). Both clamps let a NaN through
        // (0x506527, 0x5065E6), and the NaN then reaches the gust values. With odds 0.07 a frame
        // the gust turns on or off; on, it adds 21 dB times the strength and lifts the speed to
        // 1.2 times the strength.
        float height = in_.cameraZ * kHeightScale;
        if (height > 1.f) {
            height = 1.f;
        } else if (height < 0.f) {
            height = 0.f;
        }
        const float still = AudioPiecewiseLinear(height, 3, kGustStill);
        const float gale = AudioPiecewiseLinear(height, 3, kGustGale);
        float wind = in_.windClipped;
        if (wind > 1.f) {
            wind = 1.f;
        } else if (wind < 0.f) {
            wind = 0.f;
        }
        const float strength = (gale - still) * wind + still;
        if (AudioResolveProbability(services_->Random(), kGustChance)) {
            windGust_ = !windGust_;
        }
        const float gust = windGust_ ? 1.f : 0.f;
        windGustVolume_ = kGustVolume * gust * strength;
        windGustSpeed_ = gust * kGustSpeed * strength;
        if (in_.currArea != 0) {
            FadeOutOutside(sound);
            return;
        }
        sound.volume = Approach(sound.volume, kWindBase + windGustVolume_, kWindRise, kWindFall);
        if (windSpeed_ < windGustSpeed_) {
            windSpeed_ = windSpeed_ + kSpeedRise;
            if (windSpeed_ >= windGustSpeed_) {
                windSpeed_ = windGustSpeed_;
            }
        } else if (windSpeed_ > windGustSpeed_) {
            windSpeed_ = windSpeed_ - kSpeedFall;
            if (!(windSpeed_ > 1.f)) {
                windSpeed_ = 1.f;
            }
        }
        sound.speed = windSpeed_;
        return;
    }
    default:
        return;
    }
}

}

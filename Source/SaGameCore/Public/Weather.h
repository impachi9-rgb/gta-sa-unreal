#pragma once

#include "SaCoreExport.h"
#include "StepRate.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>

namespace sa {

// eWeatherType values used by CWeather.
constexpr std::int16_t kWeatherUndefined = -1;
constexpr std::int16_t kWeatherExtraSunnyLa = 0;
constexpr std::int16_t kWeatherSunnyLa = 1;
constexpr std::int16_t kWeatherCloudyLa = 4;
constexpr std::int16_t kWeatherSunnySf = 5;
constexpr std::int16_t kWeatherExtraSunnySf = 6;
constexpr std::int16_t kWeatherCloudySf = 7;
constexpr std::int16_t kWeatherRainySf = 8;
constexpr std::int16_t kWeatherFoggySf = 9;
constexpr std::int16_t kWeatherSunnyVegas = 10;
constexpr std::int16_t kWeatherExtraSunnyVegas = 11;
constexpr std::int16_t kWeatherCloudyVegas = 12;
constexpr std::int16_t kWeatherExtraSunnyCountryside = 13;
constexpr std::int16_t kWeatherSunnyCountryside = 14;
constexpr std::int16_t kWeatherCloudyCountryside = 15;
constexpr std::int16_t kWeatherRainyCountryside = 16;
constexpr std::int16_t kWeatherExtraSunnyDesert = 17;
constexpr std::int16_t kWeatherSunnyDesert = 18;
constexpr std::int16_t kWeatherSandstormDesert = 19;

constexpr int kWeatherTypesListSize = 64;

enum class WeatherRegion : std::int16_t { Default = 0, La = 1, Sf = 2, Lv = 3, Desert = 4 };

// CWeather::UpdateWeatherRegion (0x72A640).
SA_CORE_API WeatherRegion FindWeatherRegion(float x, float y);

// The 64 weathers CWeather steps through once per game hour in a region (0x8D5EB0..0x8D5FB0).
SA_CORE_API const std::array<std::int8_t, kWeatherTypesListSize>& WeatherTypesList(WeatherRegion region);

// The MSVC CRT rand() the executable calls (0x821B1E): one global LCG, 15-bit results.
class SA_CORE_API CrtRandom {
public:
    explicit CrtRandom(std::uint32_t seed = 1) : state_(seed) {}
    void Seed(std::uint32_t seed) { state_ = seed; }
    std::uint32_t State() const { return state_; }
    int Next() {
        state_ = state_ * 214013u + 2531011u;
        return static_cast<int>((state_ >> 16) & 0x7FFF);
    }

private:
    std::uint32_t state_;
};

// CPostEffects heat haze settings CWeather reads (0x8D50D4..0x8D50E0).
struct HeatHazeSettings {
    std::int32_t hourOfDayStart{10};
    std::int32_t hourOfDayEnd{19};
    float fadeSpeed{0.05f};
    float insideBuildingFadeSpeed{0.5f};
};

// What CWeather::Update reads from other systems in one frame.
struct WeatherInputs {
    // CClock game clock.
    std::uint8_t hours{12};
    std::uint8_t minutes{};
    std::uint16_t seconds{};
    // CTimer.
    std::uint32_t timeInMilliseconds{};
    std::uint32_t frameCounter{};
    float timeStep{1.f};
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md). The
    // host gives frameCounter as the 30 FPS count then.
    StepRate rate{};
    // TheCamera position and forward vector (GTA metres).
    Vector3 cameraPosition{};
    Vector3 cameraForward{0.f, 1.f, 0.f};
    bool replayPlayback{};
    // CCullZones: CamNoRain, PlayerNoRain and camera zone flag 0x2000 (tunnel).
    bool camNoRain{};
    bool playerNoRain{};
    bool cameraTunnelZone{};
    // CGame::currArea and the player ped's area code.
    std::int32_t currArea{};
    std::int32_t playerAreaCode{};
    float underWaterness{};
    // CTimeCycle state from the previous frame (CTimeCycle::Update runs after CWeather::Update).
    float vectorToSunZ{};
    std::uint16_t waterFogAlpha{};
    bool snapShotActive{};
    HeatHazeSettings heatHaze{};
};

// Side effects Update hands back: CAEWeatherAudioEntity::AddAudioEvent(AE_THUNDER) and
// CPad::StartShake(time, frequency) on pad 0.
struct WeatherEvents {
    bool thunder{};
    std::int16_t shakeTime{};
    std::uint8_t shakeFrequency{};
};

// CWeather globals, named as in gta-reversed. Zero-initialised like the executable's .bss,
// except the initialised data values noted.
struct WeatherState {
    std::int16_t oldWeatherType{};
    std::int16_t newWeatherType{};
    std::int16_t forcedWeatherType{};
    std::uint32_t weatherTypeInList{};
    WeatherRegion weatherRegion{};
    float interpolationValue{};
    float rain{};
    float sandstorm{};
    float cloudCoverage{};
    float foggyness{};
    float foggynessSf{};
    float extraSunnyness{};
    float rainbow{};
    float sunGlare{};
    float heatHaze{};
    float heatHazeFxControl{};
    float heatHazeFxFade{};
    std::int32_t heatHazeFxLastMinute{-1}; // 0x8D6078
    float waterFogFxControl{};
    float waterFogFxFade{};
    bool waterFogFxFadingOut{};
    float wind{};
    float windClipped{};
    Vector3 windDir{};
    float wavyness{};
    float wetRoads{};
    float trafficLightsBrightness{};
    float headLightsSpectrum{};
    float inTunnelness{};
    float underWaterness{};
    bool lightningBurst{};
    bool lightningFlash{};
    std::uint32_t lightningStart{};
    std::uint32_t lightningDuration{};
    std::uint32_t lightningFlashLastChange{};
    std::uint32_t whenToPlayLightningSound{};
    bool scriptsForceRain{};
};

// CWeather state machine and the values it derives. Rain particles, rain streaks,
// sandstorm particles and weather audio are presentation and stay outside the core.
class SA_CORE_API Weather {
public:
    void Init();
    void ForceWeather(std::int16_t weatherType);
    void ForceWeatherNow(std::int16_t weatherType);
    void ReleaseWeather();
    bool ForecastWeather(std::int16_t weatherType, std::int32_t numSteps) const;
    void SetWeatherToAppropriateTypeNow(const Vector3& playerPosition);
    void UpdateWeatherRegion(const Vector3& position);
    const std::array<std::int8_t, kWeatherTypesListSize>& FindWeatherTypesList() const;
    WeatherEvents Update(const WeatherInputs& in, CrtRandom& random);
    void UpdateInTunnelness(const WeatherInputs& in);
    void SetScriptsForceRain(bool value) { state_.scriptsForceRain = value; }
    // CCheat::StormCheat (0x439570) writes CWeather::Rain and Wind directly.
    void SetRainAndWind(float rain, float wind) { state_.rain = rain; state_.wind = wind; }
    bool IsRainy() const { return state_.rain >= 0.2f; }
    const WeatherState& State() const { return state_; }
    // For a loaded game (CSimpleVariablesSaveStructure::Extract writes the globals).
    WeatherState& MutableState() { return state_; }

private:
    WeatherState state_;
};

// CCollision::DistToLine (0x417610) as the executable evaluates it.
SA_CORE_API float DistToLine(const Vector3& lineStart, const Vector3& lineEnd, const Vector3& point);

}

#pragma once

#include "AudioEntities.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <memory>

namespace sa {

class AudioEngine;
class CrtRandom;

// The world state the weather sounds read: CWeather (0xC81324 rain, 0xC812EC clipped wind,
// 0xC812C4 lightning duration), the cull zones' no-rain flags, CGame::currArea (0xB72914) and the
// camera's height.
struct AudioWeatherInputs {
    float rain{};
    float windClipped{};
    std::uint32_t lightningDuration{};
    bool playerNoRain{};
    bool camNoRain{};
    std::int32_t currArea{};
    float cameraZ{};
};

// What the weather sounds ask of the rest of the audio: banks, the sound manager, the CRT random
// numbers and the two rain twin loops of the executable (0xB6BB18 left, 0xB6BBC0 right). The
// engine provides the real ones; tests/weather_audio_comparison.cpp records the calls instead.
class SA_CORE_API AudioWeatherServices {
public:
    virtual ~AudioWeatherServices() = default;
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;
    virtual void LoadSoundBank(std::int16_t bank, std::int16_t slot) = 0;
    virtual std::int16_t SoundsOfEventPlaying(std::int32_t event, const AudioEntity* entity) = 0;
    virtual void RequestSound(const AudioPlayParams& params) = 0;
    virtual void StopSound(AudioSound& sound) = 0; // CAESound::StopSoundAndForget (0x4EF850)
    virtual float DefaultVolume(std::int32_t event) = 0;
    virtual CrtRandom& Random() = 0;
    // Rain loop 0 is the left one, 1 the right one.
    virtual bool LoopActive(int loop) = 0;
    virtual void LoopInitialise(int loop, std::int16_t bankSlot, std::int16_t soundA, std::int16_t soundB,
                                AudioEntity* parent, std::uint16_t swapMin, std::uint16_t swapMax,
                                std::int16_t startA, std::int16_t startB) = 0;
    virtual void LoopPlay(int loop, const Vector3& position, float volume, float speed, float rollOff,
                          float doppler, std::uint16_t flags) = 0;
    virtual void LoopUpdate(int loop, const Vector3& position, float volume, float speed) = 0;
    virtual bool LoopSwitchesThisFrame(int loop) = 0;
    virtual void LoopStop(int loop) = 0;
};

// The weather sounds of gta_sa.exe (CAEWeatherAudioEntity, CWeather::m_WeatherAudioEntity at
// 0xC81360): city noise and wind beds, two rain twin loops with drops between them, and thunder.
// CWeather::Update raises the thunder event and calls Service at its end (0x72C890).
class SA_CORE_API AudioWeatherEntity final : public AudioEntity {
public:
    AudioWeatherEntity();
    ~AudioWeatherEntity() override;
    // StaticInitialise (0x5B9A70) requests the rain bank; the engine's services are used.
    void Initialise(AudioEngine& engine);
    // The same with other services (the oracle test).
    void Initialise(AudioWeatherServices& services);
    // StaticReset (0x5052B0).
    void Reset();
    // AddAudioEvent (0x506800) for the thunder event (0x8D).
    void Thunder(const AudioWeatherInputs& in);
    // Service (0x5052F0).
    void Service(const AudioWeatherInputs& in);
    // UpdateParameters (0x505A00): reads the inputs of the last Service or Thunder call.
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;
    void SetInputs(const AudioWeatherInputs& in) { in_ = in; }
    float RainVolume() const { return rainVolume_; }

    // The executable's statics, for the oracle test.
    struct Statics {
        float rainVolume{-100.f};      // 0x8CC30C
        std::int16_t lastRainDrop{2};  // 0x8CC310
        bool windGust{true};           // 0x8CC2C0
        float windSpeed{1.f};          // 0x8CC2C4
        float windGustVolume{};        // 0xB6BAFC
        float windGustSpeed{};         // 0xB6BAF8
        std::uint8_t thunderVariation{}; // entity +0x7C
    };
    Statics GetStatics() const;
    void SetStatics(const Statics& statics);

private:
    class EngineServices;

    void ServiceRainLoop(int loop);
    void FadeOutOutside(AudioSound& sound);

    AudioWeatherServices* services_{};
    std::unique_ptr<EngineServices> engineServices_;
    AudioWeatherInputs in_{};
    std::uint8_t thunderVariation_{};
    float rainVolume_{-100.f};
    std::int16_t lastRainDrop_{2};
    bool windGust_{true};
    float windSpeed_{1.f};
    float windGustVolume_{}, windGustSpeed_{};
};

// CAEAudioUtility::GetPiecewiseLinear (0x4D9D90) over count (x, y) pairs.
SA_CORE_API float AudioPiecewiseLinear(float x, std::int16_t count, const float (*points)[2]);

}

#include "Weather.h"

#include "StdInc.h"

#include <cstdlib>
#include <iostream>
#include <random>

// Compares the port with gta-reversed CWeather where gta-reversed follows the executable.
// Excluded, with the executable behaviour covered by weather_behavior instead:
// rain/sandstorm (0x72BC47 steps without clamping), lightning (0x72B9DB raw rand bits,
// currArea test), wind direction (0x72C43C exact PI), traffic lights (0x72C6A9 *1/60),
// headlight spectrum (follows rain) and tunnel (0x72B7CA *0.01).
namespace {

std::mt19937 random(0x57454154u);

int Int(int low, int high) { return std::uniform_int_distribution<int>(low, high)(random); }
float Real(float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); }

void Fail(const char* what, int operation) {
    std::cerr << "Weather divergence in " << what << " at operation " << operation << '\n';
    std::exit(1);
}

std::int16_t RandomType() {
    // Favour the blends that matter: rainy, foggy, sandstorm, cloudy and sunny types.
    static constexpr std::int16_t kInteresting[] = {0, 1, 2, 3, 4, 7, 8, 9, 11, 15, 16, 17, 18, 19};
    return Int(0, 1) ? kInteresting[Int(0, 13)] : static_cast<std::int16_t>(Int(0, 19));
}

void Compare(const sa::Weather& port, int operation) {
    const auto& s = port.State();
    using W = CWeather;
    if (s.oldWeatherType != W::OldWeatherType || s.newWeatherType != W::NewWeatherType
        || s.forcedWeatherType != W::ForcedWeatherType || s.weatherTypeInList != W::WeatherTypeInList
        || static_cast<std::int16_t>(s.weatherRegion) != W::WeatherRegion
        || s.interpolationValue != W::InterpolationValue) {
        Fail("weather types", operation);
    }
    if (s.wetRoads != W::WetRoads || s.cloudCoverage != W::CloudCoverage || s.foggyness != W::Foggyness
        || s.foggynessSf != W::Foggyness_SF || s.extraSunnyness != W::ExtraSunnyness || s.rainbow != W::Rainbow
        || s.sunGlare != W::SunGlare) {
        Fail("weather blends", operation);
    }
    if (s.heatHaze != W::HeatHaze || s.heatHazeFxControl != W::HeatHazeFXControl
        || s.heatHazeFxFade != W::HeatHazeFXFade || s.heatHazeFxLastMinute != W::HeatHazeFXLastMinute) {
        Fail("heat haze", operation);
    }
    if (s.waterFogFxControl != W::WaterFogFXControl || s.waterFogFxFade != W::WaterFogFXFade
        || s.waterFogFxFadingOut != W::WaterFogFXFadingOut) {
        Fail("water fog", operation);
    }
    if (s.wind != W::Wind || s.windClipped != W::WindClipped || s.wavyness != W::Wavyness) {
        Fail("wind", operation);
    }
}

}

int main() {
    sa::Weather port;
    sa::CrtRandom portRandom;
    port.Init();
    CWeather::Init();
    sa::WeatherInputs in;
    int checks = 0;
    for (int operation = 0; operation < 40000; ++operation) {
        switch (Int(0, 40)) {
        case 0: {
            const auto type = RandomType();
            port.ForceWeather(type);
            CWeather::ForceWeather(static_cast<eWeatherType>(type));
            break;
        }
        case 1: {
            const auto type = RandomType();
            port.ForceWeatherNow(type);
            CWeather::ForceWeatherNow(static_cast<eWeatherType>(type));
            break;
        }
        case 2:
            port.ReleaseWeather();
            CWeather::ReleaseWeather();
            break;
        case 3: {
            const sa::Vector3 position{Real(-3000, 3000), Real(-3000, 3000), Real(0, 100)};
            g_playerCoors = {position.x, position.y, position.z};
            port.SetWeatherToAppropriateTypeNow(position);
            CWeather::SetWeatherToAppropriateTypeNow();
            break;
        }
        case 4: {
            const auto type = RandomType();
            const auto steps = Int(-1, 70);
            if (port.ForecastWeather(type, steps) != CWeather::ForecastWeather(static_cast<eWeatherType>(type), steps)) {
                Fail("forecast", operation);
            }
            break;
        }
        case 5:
            if (Int(0, 20) == 0) {
                port.Init();
                CWeather::Init();
            }
            break;
        default: {
            // Advance the clock so hours roll over and blends sweep through the hour.
            int seconds = in.seconds + Int(0, 1) * Int(0, 59) + Int(0, 3) * 60 * Int(0, 20);
            in.minutes = static_cast<std::uint8_t>((in.minutes + seconds / 60) % 60);
            in.seconds = static_cast<std::uint16_t>(seconds % 60);
            if (Int(0, 30) == 0) {
                in.hours = static_cast<std::uint8_t>(Int(0, 23));
            }
            in.timeInMilliseconds += static_cast<std::uint32_t>(Int(0, 100000));
            in.frameCounter += static_cast<std::uint32_t>(Int(0, 40));
            in.timeStep = Real(0, 3);
            in.cameraPosition = {Real(-3200, 3200), Real(-3200, 3200), Int(0, 15) == 0 ? Real(900, 1100) : Real(0, 200)};
            in.replayPlayback = Int(0, 30) == 0;
            in.camNoRain = Int(0, 15) == 0;
            in.playerNoRain = Int(0, 15) == 0;
            in.currArea = Int(0, 15) == 0 ? Int(1, 18) : 0;
            in.playerAreaCode = Int(0, 15) == 0 ? Int(1, 18) : 0;
            in.underWaterness = Int(0, 10) == 0 ? Real(0, 1) : 0.f;
            in.vectorToSunZ = Real(-1, 1);
            in.waterFogAlpha = static_cast<std::uint16_t>(Int(0, 4) == 0 ? 0 : Int(0, 120));
            in.snapShotActive = Int(0, 20) == 0;
            in.heatHaze.hourOfDayStart = Int(0, 5) == 0 ? Int(0, 23) : 10;
            in.heatHaze.hourOfDayEnd = Int(0, 5) == 0 ? Int(0, 23) : 19;

            CClock::hours = in.hours;
            CClock::minutes = in.minutes;
            CClock::seconds = in.seconds;
            CTimer::time = in.timeInMilliseconds;
            CTimer::frame = in.frameCounter;
            CTimer::step = in.timeStep;
            TheCamera.position = {in.cameraPosition.x, in.cameraPosition.y, in.cameraPosition.z};
            CReplay::Mode = in.replayPlayback ? MODE_PLAYBACK : MODE_RECORD;
            CCullZones::camNoRain = in.camNoRain;
            CCullZones::playerNoRain = in.playerNoRain;
            CGame::currArea = in.currArea;
            g_player.area = in.playerAreaCode;
            CWeather::UnderWaterness = in.underWaterness;
            CTimeCycle::sun = {0, 0, in.vectorToSunZ};
            CTimeCycle::m_CurrentColours.m_nWaterFogAlpha = in.waterFogAlpha;
            CSpecialFX::bSnapShotActive = in.snapShotActive;
            CPostEffects::m_HeatHazeFXHourOfDayStart = in.heatHaze.hourOfDayStart;
            CPostEffects::m_HeatHazeFXHourOfDayEnd = in.heatHaze.hourOfDayEnd;

            // Both implementations draw the same number of rand() values for the compared
            // fields; reseed so lightning decisions cannot shift the sun glare draw.
            const auto seed = static_cast<std::uint32_t>(random());
            portRandom.Seed(seed);
            g_rand.state = seed;
            port.Update(in, portRandom);
            CWeather::Update();
            Compare(port, operation);
            ++checks;
        }
        }
    }
    std::cout << "Weather matched gta-reversed on " << checks << " updates.\n";
}

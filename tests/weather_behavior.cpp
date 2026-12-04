#include "Weather.h"
#include "TimeCycle.h"

#include <cmath>
#include <iostream>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of CWeather.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-6f;
}

sa::WeatherInputs Outside(std::uint8_t hours, std::uint8_t minutes) {
    sa::WeatherInputs in;
    in.hours = hours;
    in.minutes = minutes;
    in.cameraPosition = {2495.f, -1685.f, 13.f}; // Grove Street, weather region LA
    in.frameCounter = 1;
    return in;
}

// First seed whose next rand() satisfies the predicate.
template <typename Predicate>
std::uint32_t SeedWhere(Predicate predicate) {
    for (std::uint32_t seed = 1;; ++seed) {
        sa::CrtRandom probe(seed);
        if (predicate(probe.Next())) {
            return seed;
        }
    }
}

void Regions() {
    using R = sa::WeatherRegion;
    Check(sa::FindWeatherRegion(2495.f, -1685.f) == R::La, "Grove Street is LA");
    Check(sa::FindWeatherRegion(-2000.f, 0.f) == R::Sf, "San Fierro");
    Check(sa::FindWeatherRegion(2000.f, 1500.f) == R::Lv, "Las Venturas");
    Check(sa::FindWeatherRegion(0.f, 2000.f) == R::Desert, "desert");
    Check(sa::FindWeatherRegion(0.f, 0.f) == R::Default, "countryside");
    Check(sa::FindWeatherRegion(1000.f, 1000.f) == R::Default, "region bounds are strict");
    Check(sa::FindWeatherRegion(3000.f, -1000.f) == R::Default && sa::FindWeatherRegion(2999.f, -1000.f) == R::La,
        "LA ends before x 3000");
    Check(sa::FindWeatherRegion(-1430.f, 0.f) == R::Default && sa::FindWeatherRegion(500.f, -850.f) == R::Default,
        "SF and LA edges are exclusive");
    Check(sa::WeatherTypesList(R::La)[46] == sa::kWeatherRainyCountryside, "LA list has one rainy hour");
    Check(sa::WeatherTypesList(R::Desert)[3] == sa::kWeatherSandstormDesert, "desert list starts a sandstorm at 3");
}

void Random() {
    sa::CrtRandom crt;
    Check(crt.Next() == 41 && crt.Next() == 18467 && crt.Next() == 6334, "MSVC rand sequence");
}

void StartWeather() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    weather.SetWeatherToAppropriateTypeNow({2495.f, -1685.f, 13.f});
    Check(weather.State().newWeatherType == 2 && weather.State().oldWeatherType == 2
        && weather.State().forcedWeatherType == sa::kWeatherUndefined, "LA starts EXTRASUNNY_SMOG_LA");
    auto in = Outside(12, 0);
    for (std::uint32_t frame = 0; frame < 400; ++frame) {
        in.frameCounter = frame;
        in.minutes = static_cast<std::uint8_t>(frame / 60);
        in.seconds = static_cast<std::uint16_t>(frame % 60);
        weather.Update(in, random);
    }
    Check(weather.State().newWeatherType == 2 && weather.State().weatherTypeInList == 0, "no change within the hour");
}

// Bug 347: under the MIDNIGHT cheat CClock's 16-bit seconds grow to 65535 at 00:00; CWeather::Update
// reads only their low byte (0x72B873), so the blend stays below 255 / 3600 and wraps every 256
// seconds, stepping the list as an hour change would.
void HeldClockSeconds() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    auto in = Outside(0, 0);
    in.seconds = 255;
    weather.Update(in, random);
    Check(weather.State().interpolationValue == 255.f * sa::kClockOneSixtieth * sa::kClockOneSixtieth,
        "255 seconds blend 255 / 3600");
    const auto listBefore = weather.State().weatherTypeInList;
    in.seconds = 21600; // 0x5460: low byte 0x60
    weather.Update(in, random);
    Check(weather.State().interpolationValue == 96.f * sa::kClockOneSixtieth * sa::kClockOneSixtieth,
        "21600 seconds count as their low byte 96, not as six hours");
    Check(weather.State().weatherTypeInList == listBefore + 1, "the low byte falling back steps the list");
    in.seconds = 65535;
    weather.Update(in, random);
    Check(weather.State().interpolationValue <= 1.f, "the held clock never blends past the new weather");
}

void HourChange() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    auto in = Outside(12, 59);
    in.seconds = 30;
    weather.Update(in, random);
    Check(Near(weather.State().interpolationValue, (30.f / 60.f + 59.f) / 60.f), "interpolation is minutes into the hour");
    in.minutes = 30;
    in.seconds = 0;
    weather.Update(in, random);
    Check(weather.State().weatherTypeInList == 1 && weather.State().newWeatherType == 2
        && weather.State().oldWeatherType == 0, "a new hour steps the LA list");
    Check(weather.State().interpolationValue == 0.5f, "half past the hour blends halfway");

    weather.ForceWeather(sa::kWeatherRainySf);
    in.minutes = 0;
    weather.Update(in, random);
    Check(weather.State().newWeatherType == sa::kWeatherRainySf && weather.State().weatherTypeInList == 1,
        "forced weather replaces the list step");
    weather.ReleaseWeather();
    in.minutes = 30;
    weather.Update(in, random);
    in.minutes = 0;
    in.cameraPosition.z = 960.f;
    weather.Update(in, random);
    Check(weather.State().newWeatherType == sa::kWeatherRainySf && weather.State().weatherTypeInList == 1,
        "above z 950 the list does not advance");
    Check(weather.ForecastWeather(16, 45) && !weather.ForecastWeather(16, 44), "forecast looks ahead inclusively");
}

void Lightning() {
    sa::Weather weather;
    weather.Init();
    weather.ForceWeatherNow(sa::kWeatherRainyCountryside);
    auto in = Outside(3, 0);
    in.timeInMilliseconds = 10000;
    in.frameCounter = 100;
    sa::CrtRandom random(SeedWhere([](int r) { return r < 200; }));
    weather.Update(in, random);
    Check(weather.State().lightningBurst && weather.State().lightningFlash, "rand() < 200 starts a burst");
    Check(weather.State().lightningStart == 100, "the burst remembers its frame");

    in.frameCounter = 107;
    in.timeInMilliseconds = 10500;
    random.Seed(SeedWhere([](int r) { return (r & 0xFF) < 24; }));
    weather.Update(in, random);
    Check(!weather.State().lightningBurst && weather.State().lightningDuration == 7, "rand() & 255 < 24 ends it");
    Check(weather.State().whenToPlayLightningSound == (20 - 7) * 150 + 10500u, "thunder is delayed by distance");

    in.timeInMilliseconds = 12451;
    random.Seed(SeedWhere([](int r) { return r >= 200; }));
    const auto events = weather.Update(in, random);
    Check(events.thunder && events.shakeTime == 380 && events.shakeFrequency == 94, "thunder shakes the pad");
    Check(weather.State().whenToPlayLightningSound == 0, "thunder plays once");

    in.currArea = 1;
    random.Seed(SeedWhere([](int r) { return r < 200; }));
    weather.Update(in, random);
    Check(!weather.State().lightningBurst, "no lightning inside interiors");
}

void Rain() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    weather.ForceWeatherNow(sa::kWeatherRainySf);
    auto in = Outside(3, 0);
    weather.Update(in, random);
    Check(weather.State().rain == 0.005f, "rain steps 0.005 per frame");
    Check(weather.State().wetRoads == 1.f && weather.State().cloudCoverage == 1.f, "rainy weather wets roads");
    for (int i = 0; i < 200; ++i) {
        weather.Update(in, random);
    }
    Check(weather.State().rain == 0.7f, "rain settles at the intensity for this time");
    Check(weather.State().headLightsSpectrum == 0.7f && weather.State().trafficLightsBrightness == 1.f,
        "rain drives headlights and traffic lights");
    in.underWaterness = 0.6f;
    weather.Update(in, random);
    Check(weather.State().rain == 1.f - 0.6f, "underwater clamps rain");
}

void HeatHaze() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    auto in = Outside(12, 0);
    weather.Update(in, random);
    Check(weather.State().heatHaze == 1.f && weather.State().heatHazeFxControl == 0.05f, "haze fades in per minute");
    weather.Update(in, random);
    Check(weather.State().heatHazeFxFade == 0.05f, "same minute does not fade");
    in.hours = 20;
    in.minutes = 1;
    weather.Update(in, random);
    Check(weather.State().heatHazeFxFade == 0.f, "evening fades the haze out");
}

void WaterFog() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    auto in = Outside(12, 0);
    in.waterFogAlpha = 50;
    weather.Update(in, random);
    Check(weather.State().waterFogFxFade == 0.5f && weather.State().waterFogFxControl == 0.5f * 1.4f, "fog fades up");
    in.waterFogAlpha = 96;
    weather.Update(in, random);
    Check(weather.State().waterFogFxFadingOut && weather.State().waterFogFxFade == 0.5f, "dense fog starts fading out");
    in.waterFogAlpha = 0;
    weather.Update(in, random);
    Check(!weather.State().waterFogFxFadingOut && weather.State().waterFogFxControl == 0.f, "no fog resets it");
}

void Wind() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    weather.ForceWeatherNow(sa::kWeatherSandstormDesert);
    auto in = Outside(12, 0);
    in.timeInMilliseconds = 0;
    weather.Update(in, random);
    const auto& s = weather.State();
    Check(s.wind == 1.5f && s.windClipped == 1.f && s.wavyness == 1.f, "sandstorm wind");
    // At time 0 every smooth fraction is 0: base 0.7, slow offset 0.5 * 0.4, gust 0.5 * 0.2.
    Check(Near(s.windDir.x, 1.0f) && Near(s.windDir.y, 0.7f + 0.0f * 0.4f + 0.0f * 0.2f), "wind direction at 0 ms");
    Check(Near(s.windDir.z, 0.3f * 0.2f + 0.3f * 0.2f), "vertical wind at 0 ms");
}

void TrafficLights() {
    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    auto in = Outside(20, 30);
    weather.Update(in, random);
    Check(weather.State().trafficLightsBrightness == 0.5f, "lights fade on at 8PM");
    in.hours = 6;
    in.minutes = 15;
    weather.Update(in, random);
    Check(weather.State().trafficLightsBrightness == 0.75f, "lights fade off at 6AM");
}

void Tunnel() {
    Check(sa::DistToLine({0, 0, 0}, {10, 0, 0}, {5, 3, 0}) == 3.f, "distance to the segment middle");
    Check(sa::DistToLine({0, 0, 0}, {10, 0, 0}, {-3, 4, 0}) == 5.f, "distance before the start");
    Check(sa::DistToLine({0, 0, 0}, {10, 0, 0}, {13, 4, 0}) == 5.f, "distance past the end");

    sa::Weather weather;
    sa::CrtRandom random;
    weather.Init();
    auto in = Outside(12, 0);
    in.cameraTunnelZone = true;
    in.cameraPosition = {500.f, 500.f, 0.f}; // both tunnel points are more than 100 m away
    weather.Update(in, random);
    Check(weather.State().inTunnelness == 0.01f, "tunnelness steps 0.01 per frame");
    in.cameraPosition = {85.f, -1100.f, 0.f}; // 80 m south of tunnel point 1, looking north
    in.cameraForward = {0.f, 1.f, 0.f};
    weather.Update(in, random);
    Check(weather.State().inTunnelness == 0.f, "looking at the tunnel point keeps tunnelness at zero");
}

}

int main() {
    Regions();
    Random();
    StartWeather();
    HeldClockSeconds();
    HourChange();
    Lightning();
    Rain();
    HeatHaze();
    WaterFog();
    Wind();
    TrafficLights();
    Tunnel();
    if (failures) {
        return 1;
    }
    std::cout << "Weather behaviour checks passed.\n";
}

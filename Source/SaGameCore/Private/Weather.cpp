#include "Weather.h"

#include <bit>
#include <cmath>
#include <initializer_list>

// Ported from the gta_sa.exe 1.0 US disassembly; gta-reversed served as the map.
// The game thread runs the x87 unit at single precision (RenderWare forces it in
// _rwD3D9CameraBeginUpdate), so every operation below rounds to float.
namespace sa {
namespace {

using List = std::array<std::int8_t, kWeatherTypesListSize>;

// 0x8D5EB0, 0x8D5EF0, 0x8D5F30, 0x8D5F70, 0x8D5FB0: one byte per entry.
constexpr List kListDefault{13, 13, 13, 13, 13, 13, 13, 13, 14, 15, 9, 9, 15, 14, 13, 14, 14, 13, 13, 13, 13, 14,
    14, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 14, 14, 14, 14, 14, 14, 15, 9, 9, 15, 16, 16, 16, 16, 15, 14,
    14, 14, 14, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13};
constexpr List kListLa{2, 2, 0, 0, 0, 2, 2, 2, 3, 0, 3, 2, 0, 0, 3, 3, 3, 4, 4, 0, 0, 1, 1, 0, 2, 2, 2, 2, 2, 2, 2,
    2, 2, 2, 3, 3, 3, 3, 3, 3, 2, 2, 3, 3, 0, 0, 16, 0, 4, 1, 1, 1, 1, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2};
constexpr List kListSf{5, 5, 5, 5, 5, 7, 7, 9, 9, 7, 5, 5, 5, 5, 5, 7, 7, 7, 8, 8, 7, 7, 5, 5, 5, 5, 6, 6, 5, 7, 9,
    9, 7, 5, 5, 7, 5, 5, 6, 6, 5, 5, 5, 7, 7, 8, 8, 7, 7, 9, 9, 5, 5, 6, 6, 6, 5, 5, 6, 7, 7, 6, 6, 5};
constexpr List kListVegas{11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 10, 10, 10,
    10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 11, 10, 10, 12, 12, 10, 12, 10, 10};
constexpr List kListDesert{17, 17, 17, 19, 19, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 18, 18, 18, 18,
    18, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 19, 19, 19, 17, 17, 17, 17, 17, 17, 17, 17, 17, 17, 18,
    18, 18, 17, 17, 17, 17, 17, 17, 17, 19, 19, 19, 17};

// 0x8D5E50, 0x8D5FF8, 0x8D6038.
constexpr std::array<float, 23> kWindForWeather{0.0f, 0.25f, 0.0f, 0.2f, 0.7f, 0.25f, 0.0f, 0.7f, 1.0f, 0.0f, 0.2f,
    0.0f, 0.4f, 0.0f, 0.3f, 0.7f, 1.0f, 0.0f, 0.3f, 1.5f, 0.0f, 0.0f, 0.0f};
constexpr std::array<float, 16> kWindDirScales{
    1.0f, 0.5f, 1.0f, 0.2f, 0.4f, 1.0f, 1.0f, 1.0f, 1.0f, 0.8f, 0.0f, 1.0f, 1.0f, 0.7f, 1.0f, 1.0f};
constexpr std::array<float, 16> kWindDirOffsets{
    0.5f, -0.3f, 0.8f, 0.0f, -0.4f, -0.8f, 0.3f, -0.1f, -0.9f, -0.5f, 0.7f, 0.7f, 0.3f, 0.7f, 0.0f, -0.5f};

constexpr float kPi = std::bit_cast<float>(0x40490FDBu); // 0x858CB8
constexpr Vector3 kTunnelPoint1{85.0f, -1020.0f, 0.0f};  // 0xC81430
constexpr Vector3 kTunnelPoint2{1683.0f, -1956.0f, 0.0f}; // 0xC81424

bool Contains(std::initializer_list<std::int16_t> set, std::int16_t value) {
    for (const auto item : set) {
        if (item == value) {
            return true;
        }
    }
    return false;
}

bool IsRainyType(std::int16_t t) {
    return t == kWeatherRainyCountryside || t == kWeatherRainySf;
}

bool IsSunnyType(std::int16_t t) {
    return Contains({1, 3, 14, 5, 10, 18}, t);
}

bool IsExtraSunnyType(std::int16_t t) {
    return Contains({0, 2, 13, 6, 11, 17}, t);
}

bool IsCloudyType(std::int16_t t) {
    return Contains({4, 15, 12, 7}, t);
}

bool IsHeatHazyType(std::int16_t t) {
    return Contains({18, 17, 11, 0}, t);
}

// The executable sums (old ? 1 - t : 0) and (new ? t : 0) for every weather blend.
template <typename Predicate>
float Blend(std::int16_t oldType, std::int16_t newType, float t, Predicate predicate) {
    float value = predicate(oldType) ? 1.0f - t : 0.0f;
    if (predicate(newType)) {
        value += t;
    }
    return value;
}

// Rain and sandstorm (0x72BC47): snap when closer than one step, otherwise a full step.
float StepTowards(float value, float target, float step) {
    const float difference = target - value;
    if (std::fabs(difference) < step) {
        return target;
    }
    return difference > 0.0f ? value + step : value - step;
}

// fcos keeps extended precision; the following multiply by 0.5 rounds it to float.
float SmoothFraction(float fraction) {
    const auto cosine = static_cast<float>(std::cos(static_cast<double>(fraction * kPi)));
    return 0.5f - cosine * 0.5f;
}

float WindOffset(std::uint32_t index) {
    return kWindDirOffsets[index & 15];
}

// CVector::Normalise (0x59C910).
Vector3 Normalise(Vector3 v) {
    const float dot = v.x * v.x + v.y * v.y + v.z * v.z;
    if (dot <= 0.0f) {
        v.x = 1.0f;
        return v;
    }
    const float reciprocal = 1.0f / std::sqrt(dot);
    return {reciprocal * v.x, reciprocal * v.y, reciprocal * v.z};
}

}

WeatherRegion FindWeatherRegion(float x, float y) {
    if (x > 1000.0f && y > 910.0f) {
        return WeatherRegion::Lv;
    }
    if (x > -850.0f && x < 1000.0f && y > 1280.0f) {
        return WeatherRegion::Desert;
    }
    if (x < -1430.0f && y > -580.0f && y < 1430.0f) {
        return WeatherRegion::Sf;
    }
    if (x > 250.0f && x < 3000.0f && y > -3000.0f && y < -850.0f) {
        return WeatherRegion::La;
    }
    return WeatherRegion::Default;
}

const List& WeatherTypesList(WeatherRegion region) {
    switch (region) {
    case WeatherRegion::La:
        return kListLa;
    case WeatherRegion::Sf:
        return kListSf;
    case WeatherRegion::Lv:
        return kListVegas;
    case WeatherRegion::Desert:
        return kListDesert;
    default:
        return kListDefault;
    }
}

float DistToLine(const Vector3& lineStart, const Vector3& lineEnd, const Vector3& point) {
    const Vector3 line{lineEnd.x - lineStart.x, lineEnd.y - lineStart.y, lineEnd.z - lineStart.z};
    const Vector3 p{point.x - lineStart.x, point.y - lineStart.y, point.z - lineStart.z};
    const float projection = p.z * line.z + p.x * line.x + p.y * line.y;
    if (projection <= 0.0f) {
        return std::sqrt(p.z * p.z + p.y * p.y + p.x * p.x);
    }
    const float lineSquared = line.z * line.z + line.x * line.x + line.y * line.y;
    if (projection >= lineSquared) {
        const Vector3 d{point.x - lineEnd.x, point.y - lineEnd.y, point.z - lineEnd.z};
        return std::sqrt(d.z * d.z + d.y * d.y + d.x * d.x);
    }
    const float squared = (p.z * p.z + p.y * p.y + p.x * p.x) - projection * projection / lineSquared;
    return squared <= 0.0f ? 0.0f : std::sqrt(squared);
}

// 0x72A480: Init resets only these globals.
void Weather::Init() {
    state_.newWeatherType = kWeatherExtraSunnyLa;
    state_.oldWeatherType = kWeatherExtraSunnyLa;
    state_.weatherRegion = WeatherRegion::Default;
    state_.interpolationValue = 0.0f;
    state_.weatherTypeInList = 0;
    state_.forcedWeatherType = kWeatherUndefined;
    state_.whenToPlayLightningSound = 0;
    state_.scriptsForceRain = false;
    state_.rain = 0.0f;
    state_.sandstorm = 0.0f;
    state_.inTunnelness = 0.0f;
}

void Weather::ForceWeather(std::int16_t weatherType) {
    state_.forcedWeatherType = weatherType;
}

void Weather::ForceWeatherNow(std::int16_t weatherType) {
    state_.forcedWeatherType = weatherType;
    state_.oldWeatherType = weatherType;
    state_.newWeatherType = weatherType;
}

void Weather::ReleaseWeather() {
    state_.forcedWeatherType = kWeatherUndefined;
}

// 0x72A590.
bool Weather::ForecastWeather(std::int16_t weatherType, std::int32_t numSteps) const {
    const auto& list = FindWeatherTypesList();
    for (std::int32_t step = 0; step <= numSteps; step++) {
        if (list[(state_.weatherTypeInList + static_cast<std::uint32_t>(step)) % kWeatherTypesListSize] == weatherType) {
            return true;
        }
    }
    return false;
}

// 0x72A790: the caller passes FindPlayerCoors().
void Weather::SetWeatherToAppropriateTypeNow(const Vector3& playerPosition) {
    UpdateWeatherRegion(playerPosition);
    const auto weatherType = static_cast<std::int16_t>(FindWeatherTypesList()[0]);
    state_.forcedWeatherType = kWeatherUndefined;
    state_.oldWeatherType = weatherType;
    state_.newWeatherType = weatherType;
}

void Weather::UpdateWeatherRegion(const Vector3& position) {
    state_.weatherRegion = FindWeatherRegion(position.x, position.y);
}

const List& Weather::FindWeatherTypesList() const {
    return WeatherTypesList(state_.weatherRegion);
}

// 0x72B850.
WeatherEvents Weather::Update(const WeatherInputs& in, CrtRandom& random) {
    auto& s = state_;
    WeatherEvents events;
    s.underWaterness = in.underWaterness;
    if ((in.frameCounter & 15) == 0) {
        UpdateWeatherRegion(in.cameraPosition);
    }

    if (!in.replayPlayback) {
        // 0x72B873 reads CClock::ms_nGameClockSeconds as a byte (MOVZX byte [0xB70150]): only the
        // low 8 bits of the 16-bit seconds count. While the MIDNIGHT or DUSK cheat holds the clock
        // the seconds grow to 65535, and all 16 bits would take the blend of the two weathers far
        // past 1 (bug 347: yellow clouds, green fog, then a cyan sky); the byte keeps it below
        // (255 / 60 + minutes) / 60.
        const float interpolation =
            (static_cast<float>(static_cast<std::uint8_t>(in.seconds)) * kClockOneSixtieth +
             static_cast<float>(in.minutes)) * kClockOneSixtieth;
        if (interpolation < s.interpolationValue) {
            UpdateWeatherRegion(in.cameraPosition);
            s.oldWeatherType = s.newWeatherType;
            if (s.forcedWeatherType >= 0) {
                s.newWeatherType = s.forcedWeatherType;
            } else if (in.cameraPosition.z < 950.0f) {
                s.weatherTypeInList = (s.weatherTypeInList + 1) % kWeatherTypesListSize;
                s.newWeatherType = FindWeatherTypesList()[s.weatherTypeInList];
            }
        }
        s.interpolationValue = interpolation;
    }
    const auto oldType = s.oldWeatherType;
    const auto newType = s.newWeatherType;
    const float t = s.interpolationValue;

    // 0x72B96E: the chances use raw rand() bits, not CGeneral::RandomBool.
    if (IsRainyType(newType) && IsRainyType(oldType) && !in.camNoRain && !in.playerNoRain
        && !(s.underWaterness > 0.0f) && in.currArea == 0) {
        // The rolls are made once a frame and the burst is measured in frames (sim-rate: on the
        // steps a 30 FPS frame begins, against the 30 FPS frame count).
        if (!in.rate.Tick()) {
        } else if (s.lightningBurst) {
            if ((random.Next() & 0xFF) < 24) {
                s.lightningBurst = false;
                const std::uint32_t frames = in.frameCounter - s.lightningStart;
                s.lightningDuration = frames > 20 ? 20 : frames;
                s.whenToPlayLightningSound = (20 - s.lightningDuration) * 150 + in.timeInMilliseconds;
                s.lightningFlash = false;
            } else if (in.timeInMilliseconds - s.lightningFlashLastChange > 50) {
                const bool wasFlashing = s.lightningFlash;
                s.lightningFlash = (random.Next() & 1) != 0;
                if (s.lightningFlash != wasFlashing) {
                    s.lightningFlashLastChange = in.timeInMilliseconds;
                }
            }
        } else if ((random.Next() & 0xFFFF) < 200) {
            s.lightningStart = in.frameCounter;
            s.lightningFlashLastChange = in.timeInMilliseconds;
            s.lightningBurst = true;
            s.lightningFlash = true;
        } else {
            s.lightningFlash = false;
        }
    } else {
        s.lightningFlash = false;
        s.lightningBurst = false;
    }

    if (s.whenToPlayLightningSound && in.timeInMilliseconds > s.whenToPlayLightningSound) {
        events.thunder = true;
        events.shakeTime = static_cast<std::int16_t>(40 * s.lightningDuration + 100);
        events.shakeFrequency = static_cast<std::uint8_t>((s.lightningDuration + 40) * 2);
        s.whenToPlayLightningSound = 0;
    }

    if (IsRainyType(oldType)) {
        s.wetRoads = IsRainyType(newType) ? 1.0f : 1.0f - t;
    } else {
        s.wetRoads = IsRainyType(newType) ? t : 0.0f;
    }

    // 0x72BC15.
    const float intensity = static_cast<float>((in.timeInMilliseconds >> 13) & 3) * 0.1f + 0.7f;
    const float step = in.timeStep * 0.005f;
    s.rain = StepTowards(s.rain, intensity * Blend(oldType, newType, t, IsRainyType), step);
    s.sandstorm = StepTowards(s.sandstorm,
        intensity * Blend(oldType, newType, t, [](std::int16_t w) { return w == kWeatherSandstormDesert; }), step);

    s.cloudCoverage =
        Blend(oldType, newType, t, [](std::int16_t w) { return !IsSunnyType(w) && !IsExtraSunnyType(w); });
    s.foggyness = Blend(
        oldType, newType, t, [](std::int16_t w) { return w == kWeatherFoggySf || w == kWeatherSandstormDesert; });
    s.foggynessSf = Blend(oldType, newType, t, [](std::int16_t w) { return w == kWeatherFoggySf; });
    s.extraSunnyness = Blend(oldType, newType, t, IsExtraSunnyType);

    if (IsCloudyType(oldType) && IsSunnyType(newType) && t < 0.5f && in.hours > 6 && in.hours < 21) {
        s.rainbow = 1.0f - std::fabs(t - 0.25f) * 4.0f;
    } else {
        s.rainbow = 0.0f;
    }

    // 0x72BF63.
    s.sunGlare = Blend(oldType, newType, t, [](std::int16_t w) { return IsExtraSunnyType(w) || IsSunnyType(w); });
    if (s.sunGlare > 0.0f) {
        float height = in.vectorToSunZ * 7.0f;
        if (1.0f < height) {
            height = 1.0f;
        }
        s.sunGlare = height * s.sunGlare;
        if (0.0f > s.sunGlare) {
            s.sunGlare = 0.0f;
        } else if (1.0f < s.sunGlare) {
            s.sunGlare = 1.0f;
        }
        if (!in.snapShotActive) {
            s.sunGlare = (1.0f - static_cast<float>(random.Next() & 31) * 0.007f) * s.sunGlare;
        }
    }

    // 0x72C0FB.
    s.heatHaze = Blend(oldType, newType, t, IsHeatHazyType);
    if (s.heatHaze > 0.0f) {
        const bool minuteChanged = static_cast<std::int32_t>(in.minutes) != s.heatHazeFxLastMinute;
        s.heatHazeFxControl = 0.0f;
        const std::int32_t hours = in.hours;
        const bool fadeIn = hours >= in.heatHaze.hourOfDayStart && hours < in.heatHaze.hourOfDayEnd;
        const bool fadeOut = hours >= in.heatHaze.hourOfDayEnd;
        const bool outside = in.currArea == 0 && in.playerAreaCode == 0 && !in.camNoRain && !in.playerNoRain;
        const float speed = outside ? in.heatHaze.fadeSpeed : in.heatHaze.insideBuildingFadeSpeed;
        float control = 0.0f;
        bool fading = !outside;
        if (outside) {
            if (fadeIn) {
                if (minuteChanged) {
                    s.heatHazeFxFade += speed;
                }
                if (s.heatHazeFxFade > 1.0f) {
                    s.heatHazeFxFade = 1.0f;
                }
                control = s.heatHazeFxFade;
            } else {
                control = s.heatHazeFxControl;
            }
            fading = fadeOut;
        }
        if (fading) {
            if (minuteChanged) {
                s.heatHazeFxFade -= speed;
            }
            if (s.heatHazeFxFade < 0.0f) {
                s.heatHazeFxFade = 0.0f;
            }
            control = s.heatHazeFxFade;
        }
        s.heatHazeFxControl = control * s.heatHaze;
        s.heatHazeFxLastMinute = in.minutes;
    }

    // 0x72C2C9.
    const float waterFog = static_cast<float>(in.waterFogAlpha) * 0.01f;
    if (in.waterFogAlpha == 0) {
        s.waterFogFxFade = 0.0f;
    } else if (in.waterFogAlpha >= 95) {
        s.waterFogFxFadingOut = true;
    }
    if (s.waterFogFxFadingOut) {
        if (waterFog < s.waterFogFxFade) {
            s.waterFogFxFade = waterFog;
        }
        if (!(s.waterFogFxFade > 0.0f)) {
            s.waterFogFxFadingOut = false;
        }
    } else if (waterFog > s.waterFogFxFade) {
        s.waterFogFxFade = waterFog;
    }
    s.waterFogFxControl = s.waterFogFxFade * 1.4f;
    if (s.waterFogFxControl < 0.0f) {
        s.waterFogFxControl = 0.0f;
    } else if (s.waterFogFxControl > 1.0f) {
        s.waterFogFxControl = 1.0f;
    }

    // 0x72C398.
    s.wind = kWindForWeather[oldType] * (1.0f - t) + kWindForWeather[newType] * t;
    s.windClipped = 1.0f >= s.wind ? s.wind : 1.0f;
    s.windDir.x = s.windClipped * 0.7f;
    s.windDir.y = s.windClipped * 0.7f;

    const std::uint32_t time = in.timeInMilliseconds;
    const std::uint32_t slow = (time >> 10) & 15;
    const float slowT = SmoothFraction(static_cast<float>(time & 0x3FF) * (1.0f / 1024.0f));
    const float slowU = 1.0f - slowT;
    float windX = (slowT * WindOffset(slow + 1) + slowU * WindOffset(slow)) * s.windClipped * 0.4f + s.windDir.x;
    float windY = (slowU * WindOffset(slow + 3) + slowT * WindOffset(slow + 4)) * s.windClipped * 0.4f + s.windDir.y;
    s.windDir.z = (slowU * WindOffset(slow + 6) + slowT * WindOffset(slow + 7)) * s.windClipped * 0.2f;

    const float gust = (s.windClipped - 0.5f) * 0.4f;
    if (gust > 0.0f) {
        const std::uint32_t fast = (time >> 8) & 15;
        const float fastT = static_cast<float>(time & 0xFF) * (1.0f / 256.0f);
        const float fastU = 1.0f - fastT;
        windX += (fastT * WindOffset(fast + 1) + fastU * WindOffset(fast)) * gust;
        windY += (fastU * WindOffset(fast + 3) + fastT * WindOffset(fast + 4)) * gust;
        s.windDir.z += (fastU * WindOffset(fast + 6) + fastT * WindOffset(fast + 7)) * gust;
    }

    const std::uint32_t scaleIndex = (time >> 11) & 15;
    const float scaleT = SmoothFraction(static_cast<float>(time & 0x7FF) * (1.0f / 2048.0f));
    const float scale = (1.0f - scaleT) * kWindDirScales[scaleIndex] + scaleT * kWindDirScales[(scaleIndex + 1) & 15];
    s.windDir.x = scale * windX;
    s.windDir.y = scale * windY;
    s.windDir.z = scale * s.windDir.z;

    // 0x72C63C.
    const float wavyness = s.windClipped + 0.3f;
    s.wavyness = 1.0f >= wavyness ? wavyness : 1.0f;
    const float dry = 1.0f - s.underWaterness;
    if (!(s.rain < dry)) {
        s.rain = dry;
    }

    if (in.hours > 20) {
        s.trafficLightsBrightness = 1.0f;
    } else if (in.hours > 19) {
        s.trafficLightsBrightness = static_cast<float>(in.minutes) * kClockOneSixtieth;
    } else if (in.hours > 6) {
        s.trafficLightsBrightness = 0.0f;
    } else if (in.hours > 5) {
        s.trafficLightsBrightness = 1.0f - static_cast<float>(in.minutes) * kClockOneSixtieth;
    } else {
        s.trafficLightsBrightness = 1.0f;
    }

    // 0x72C6FA.
    const float spectrum = s.foggyness > s.rain ? s.foggyness : s.rain;
    s.headLightsSpectrum = 1.0f >= spectrum ? spectrum : 1.0f;
    for (const float value : {s.wetRoads, s.foggyness, s.rain}) {
        if (!(s.trafficLightsBrightness > value)) {
            s.trafficLightsBrightness = value;
        }
    }

    // AddRain (0x72A9A0) only emits particles and counts StreamAfterRainTimer for the
    // streamer; 0x72C7C5 queries the player's task and discards the result.
    UpdateInTunnelness(in);
    return events;
}

// 0x72B630.
void Weather::UpdateInTunnelness(const WeatherInputs& in) {
    float target = 0.0f;
    if (in.cameraTunnelZone) {
        target = 1.0f;
        float distance = 100.0f;
        const Vector3 from{in.cameraPosition.x, in.cameraPosition.y, 0.0f};
        const auto forward = Normalise({in.cameraForward.x, in.cameraForward.y, 0.0f});
        const Vector3 to{forward.x * 100.0f + from.x, forward.y * 100.0f + from.y, forward.z * 100.0f + from.z};
        const float first = DistToLine(from, to, kTunnelPoint1);
        if (!(100.0f < first)) {
            distance = first;
        }
        const float second = DistToLine(from, to, kTunnelPoint2);
        if (!(distance < second)) {
            distance = second;
        }
        const float scaled = distance * 0.01f;
        if (!(1.0f < scaled)) {
            target = scaled;
        }
    }
    const float difference = target - state_.inTunnelness;
    const float step = in.timeStep * 0.01f;
    if (std::fabs(difference) < step) {
        state_.inTunnelness = target;
    } else {
        state_.inTunnelness = difference >= 0.0f ? state_.inTunnelness + step : state_.inTunnelness - step;
    }
}

}

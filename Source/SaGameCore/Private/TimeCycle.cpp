#include "TimeCycle.h"

#include "MapData.h"
#include "PedShadows.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>

// Written from the gta_sa.exe 1.0 US instructions of CTimeCycle and CColourSet and checked bit for
// bit by tests/timecycle_exe_comparison.cpp (tools/prepare_timecycle_exe_oracle.py). The executable
// computes on the x87 stack with 24-bit precision control, so each add, multiply and divide
// rounds to a float as it does here; integer conversions go through _ftol (0x821B40), which
// truncates towards zero and keeps the low bits (Trunc below). Constants are the stored floats.
namespace sa {
namespace {

constexpr float kOne = 1.0f;
constexpr float kOneTenth10 = 10.0f;                                          // 0x85862C
constexpr float kHalf = 0.5f;                                                 // 0x858B8C
constexpr float kHundred = 100.0f;                                            // 0x858628
constexpr float kHundredth = std::bit_cast<float>(0x3C23D70Au);               // 0x858C58, 0.01
constexpr float kLodScale = 32.0f;                                            // 0x85950C
constexpr float kLodMax = 4.0f;                                               // 0x858B90
constexpr float kLodUnit = 0.03125f;                                          // 0x864E10
constexpr float kThird = std::bit_cast<float>(0x3EAAAAABu);                   // 0x859040
constexpr float kThree = 3.0f;                                                // 0x858B3C
constexpr float kLastHour = std::bit_cast<float>(0x41BFFDF4u);                // 0x864E1C, 23.999
constexpr float kSmogBase = 20.0f;                                            // 0x858BA4
constexpr float kSmogScale = std::bit_cast<float>(0x3BA3D70Au);               // 0x858B4C, 0.005
constexpr float kQuarter = 0.25f;                                             // 0x858C84
constexpr float kFogReductionStep = 10.15625f;                                // 0x864E18
constexpr float kSunPerMinute = std::bit_cast<float>(0x3B8EFA35u);            // 0x864E14, pi / 720
constexpr float kSunX = std::bit_cast<float>(0x3F333333u);                    // 0x858CB0, 0.7
constexpr float kSunY = std::bit_cast<float>(0xBF333333u);                    // 0x560A72, -0.7
constexpr float kSunZ = std::bit_cast<float>(0x3E4CCCCDu);                    // 0x858CC4, 0.2
constexpr float kExtraFadePerStep = std::bit_cast<float>(0x3C088889u);        // 0x864E0C, 1/120
constexpr float kByteToUnit = std::bit_cast<float>(0x3B808081u);              // 0x859A3C, 1/255
constexpr float kLookingDown = std::bit_cast<float>(0xBF666666u);             // 0x858CAC, -0.9
constexpr float kHighCamera = 200.0f;                                         // 0x858A48
constexpr float kTopCamera = 500.0f;                                          // 0x858B58
constexpr float kHighFarClip = 1000.0f;                                       // 0x858C4C
constexpr float kHighCameraScale = std::bit_cast<float>(0x3B5A740Eu);         // 0x864E08, 1/300
constexpr float kNeutralBrightness = 256.0f;                                  // 0x858FB4
constexpr float kDarkBrightnessScale = 0.00390625f;                           // 0x859AA0
constexpr float kDarkBrightnessRange = std::bit_cast<float>(0x3F4CCCCDu);     // 0x858C98, 0.8
constexpr float kDarkBrightnessFloor = std::bit_cast<float>(0x3E4CCCCDu);     // 0x858CC4, 0.2
constexpr float kBrightBrightnessScale = 0.0078125f;                          // 0x858B88
constexpr float kBrightAmbient = std::bit_cast<float>(0x3D75C28Fu);           // 0x859934, 0.06
constexpr float kThousandth = std::bit_cast<float>(0x3A83126Fu);              // 0x858CDC, 0.001
constexpr float kMapEdge = 3000.0f;                                           // 0x859A94 (and -3000)
constexpr float kNightGreen = std::bit_cast<float>(0x3ECCCCCDu);              // 0x560245, 0.4
constexpr std::int32_t kMaxFogReduction = 64;
constexpr std::int32_t kTunnelColour = 9;    // 0x8CDEE0, an extra colour (hour 1 of weather 22)
constexpr std::size_t kFileLine = 512;       // CFileLoader::ms_line, read by fgets

// Sample hours of the eight columns (0x8CDECC) and the grey under the horizon at each (0x8CDED8).
constexpr std::uint8_t kSampleHour[kTimeCycleHours + 1] = {0, 5, 6, 7, 12, 19, 20, 22, 24};
constexpr std::uint8_t kHorizonGrey[kTimeCycleHours] = {30, 30, 30, 50, 60, 60, 50, 35};

// _ftol: truncation of the x87 value to a 64-bit integer; callers keep the low 32 bits or fewer.
// Every value converted here is a rounded float far inside the 64-bit range.
std::int32_t Trunc(float value) {
    return static_cast<std::int32_t>(static_cast<std::int64_t>(value));
}

// Remainder and quotient by 8 as the executable's signed idiv-free sequences give them.
std::int32_t Mod8(std::int32_t value) { return value % kTimeCycleHours; }
std::int32_t Div8(std::int32_t value) { return value / kTimeCycleHours; }

// a * ma + b * mb, each product and the sum rounded to a float.
float Mix(float a, float b, float ma, float mb) { return a * ma + b * mb; }

std::uint16_t MixWord(std::uint16_t a, std::uint16_t b, float ma, float mb) {
    return static_cast<std::uint16_t>(Trunc(Mix(static_cast<float>(a), static_cast<float>(b), ma, mb)));
}

std::int16_t MixShort(std::int16_t a, std::int16_t b, float ma, float mb) {
    return static_cast<std::int16_t>(Trunc(Mix(static_cast<float>(a), static_cast<float>(b), ma, mb)));
}

// CColourSet::CColourSet(hour, weather) (0x55F4B0): one column of the tables as a colour set.
ColourSet Sample(const TimeCycleTables& t, std::int32_t hour, std::int32_t weather) {
    const auto at = [&](const auto& grid) { return grid[hour][weather]; };
    const auto f = [&](const auto& grid) { return static_cast<float>(at(grid)); };
    const auto w = [&](const auto& grid) { return static_cast<std::uint16_t>(at(grid)); };
    ColourSet s;
    s.ambientRed = f(t.ambientRed);
    s.ambientGreen = f(t.ambientGreen);
    s.ambientBlue = f(t.ambientBlue);
    s.ambientRedObj = f(t.ambientRedObj);
    s.ambientGreenObj = f(t.ambientGreenObj);
    s.ambientBlueObj = f(t.ambientBlueObj);
    s.skyTopRed = w(t.skyTopRed);
    s.skyTopGreen = w(t.skyTopGreen);
    s.skyTopBlue = w(t.skyTopBlue);
    s.skyBottomRed = w(t.skyBottomRed);
    s.skyBottomGreen = w(t.skyBottomGreen);
    s.skyBottomBlue = w(t.skyBottomBlue);
    s.sunCoreRed = w(t.sunCoreRed);
    s.sunCoreGreen = w(t.sunCoreGreen);
    s.sunCoreBlue = w(t.sunCoreBlue);
    s.sunCoronaRed = w(t.sunCoronaRed);
    s.sunCoronaGreen = w(t.sunCoronaGreen);
    s.sunCoronaBlue = w(t.sunCoronaBlue);
    s.sunSize = f(t.sunSize);
    s.spriteSize = f(t.spriteSize);
    s.spriteBrightness = f(t.spriteBrightness);
    s.shadowStrength = static_cast<std::int16_t>(at(t.shadowStrength));
    s.lightShadowStrength = static_cast<std::int16_t>(at(t.lightShadowStrength));
    s.poleShadowStrength = static_cast<std::int16_t>(at(t.poleShadowStrength));
    s.farClip = f(t.farClip);
    s.fogStart = f(t.fogStart);
    s.lightsOnGroundBrightness = f(t.lightsOnGroundBrightness);
    s.lowCloudsRed = w(t.lowCloudsRed);
    s.lowCloudsGreen = w(t.lowCloudsGreen);
    s.lowCloudsBlue = w(t.lowCloudsBlue);
    s.fluffyCloudsBottomRed = w(t.fluffyCloudsBottomRed);
    s.fluffyCloudsBottomGreen = w(t.fluffyCloudsBottomGreen);
    s.fluffyCloudsBottomBlue = w(t.fluffyCloudsBottomBlue);
    s.waterRed = f(t.waterRed);
    s.waterGreen = f(t.waterGreen);
    s.waterBlue = f(t.waterBlue);
    s.waterAlpha = f(t.waterAlpha);
    s.postFx1Red = f(t.postFx1Red);
    s.postFx1Green = f(t.postFx1Green);
    s.postFx1Blue = f(t.postFx1Blue);
    s.postFx1Alpha = f(t.postFx1Alpha);
    s.postFx2Red = f(t.postFx2Red);
    s.postFx2Green = f(t.postFx2Green);
    s.postFx2Blue = f(t.postFx2Blue);
    s.postFx2Alpha = f(t.postFx2Alpha);
    s.cloudAlpha = f(t.cloudAlpha);
    s.highLightMinIntensity = at(t.highLightMinIntensity);
    s.waterFogAlpha = w(t.waterFogAlpha);
    s.lodDistMult = kOne;
    s.illumination = f(t.directionalMult) * kHundredth;
    return s;
}

// CColourSet::Interpolate (0x55F870): out = a * ma + b * mb field by field. With keepSky the
// sky, sun and cloud colours and the sun size are left as they are in `out`. The ambient before
// brightness is never touched. `out` may be `a`: every field reads both sides before it is written.
void Blend(ColourSet& out, const ColourSet& a, const ColourSet& b, float ma, float mb, bool keepSky) {
    if (!keepSky) {
        out.skyTopRed = MixWord(a.skyTopRed, b.skyTopRed, ma, mb);
        out.skyTopGreen = MixWord(a.skyTopGreen, b.skyTopGreen, ma, mb);
        out.skyTopBlue = MixWord(a.skyTopBlue, b.skyTopBlue, ma, mb);
        out.skyBottomRed = MixWord(a.skyBottomRed, b.skyBottomRed, ma, mb);
        out.skyBottomGreen = MixWord(a.skyBottomGreen, b.skyBottomGreen, ma, mb);
        out.skyBottomBlue = MixWord(a.skyBottomBlue, b.skyBottomBlue, ma, mb);
        out.sunCoreRed = MixWord(a.sunCoreRed, b.sunCoreRed, ma, mb);
        out.sunCoreGreen = MixWord(a.sunCoreGreen, b.sunCoreGreen, ma, mb);
        out.sunCoreBlue = MixWord(a.sunCoreBlue, b.sunCoreBlue, ma, mb);
        out.sunCoronaRed = MixWord(a.sunCoronaRed, b.sunCoronaRed, ma, mb);
        out.sunCoronaGreen = MixWord(a.sunCoronaGreen, b.sunCoronaGreen, ma, mb);
        out.sunCoronaBlue = MixWord(a.sunCoronaBlue, b.sunCoronaBlue, ma, mb);
        out.sunSize = Mix(a.sunSize, b.sunSize, ma, mb);
        out.lowCloudsRed = MixWord(a.lowCloudsRed, b.lowCloudsRed, ma, mb);
        out.lowCloudsGreen = MixWord(a.lowCloudsGreen, b.lowCloudsGreen, ma, mb);
        out.lowCloudsBlue = MixWord(a.lowCloudsBlue, b.lowCloudsBlue, ma, mb);
        out.fluffyCloudsBottomRed = MixWord(a.fluffyCloudsBottomRed, b.fluffyCloudsBottomRed, ma, mb);
        out.fluffyCloudsBottomGreen = MixWord(a.fluffyCloudsBottomGreen, b.fluffyCloudsBottomGreen, ma, mb);
        out.fluffyCloudsBottomBlue = MixWord(a.fluffyCloudsBottomBlue, b.fluffyCloudsBottomBlue, ma, mb);
    }
    out.ambientRed = Mix(a.ambientRed, b.ambientRed, ma, mb);
    out.ambientGreen = Mix(a.ambientGreen, b.ambientGreen, ma, mb);
    out.ambientBlue = Mix(a.ambientBlue, b.ambientBlue, ma, mb);
    out.ambientRedObj = Mix(a.ambientRedObj, b.ambientRedObj, ma, mb);
    out.ambientGreenObj = Mix(a.ambientGreenObj, b.ambientGreenObj, ma, mb);
    out.ambientBlueObj = Mix(a.ambientBlueObj, b.ambientBlueObj, ma, mb);
    out.spriteSize = Mix(a.spriteSize, b.spriteSize, ma, mb);
    out.spriteBrightness = Mix(a.spriteBrightness, b.spriteBrightness, ma, mb);
    out.shadowStrength = MixShort(a.shadowStrength, b.shadowStrength, ma, mb);
    out.lightShadowStrength = MixShort(a.lightShadowStrength, b.lightShadowStrength, ma, mb);
    out.poleShadowStrength = MixShort(a.poleShadowStrength, b.poleShadowStrength, ma, mb);
    out.farClip = Mix(a.farClip, b.farClip, ma, mb);
    out.fogStart = Mix(a.fogStart, b.fogStart, ma, mb);
    out.postFx1Red = Mix(a.postFx1Red, b.postFx1Red, ma, mb);
    out.postFx1Green = Mix(a.postFx1Green, b.postFx1Green, ma, mb);
    out.postFx1Blue = Mix(a.postFx1Blue, b.postFx1Blue, ma, mb);
    out.postFx1Alpha = Mix(a.postFx1Alpha, b.postFx1Alpha, ma, mb);
    out.postFx2Red = Mix(a.postFx2Red, b.postFx2Red, ma, mb);
    out.postFx2Green = Mix(a.postFx2Green, b.postFx2Green, ma, mb);
    out.postFx2Blue = Mix(a.postFx2Blue, b.postFx2Blue, ma, mb);
    out.postFx2Alpha = Mix(a.postFx2Alpha, b.postFx2Alpha, ma, mb);
    out.lightsOnGroundBrightness = Mix(a.lightsOnGroundBrightness, b.lightsOnGroundBrightness, ma, mb);
    out.cloudAlpha = Mix(a.cloudAlpha, b.cloudAlpha, ma, mb);
    out.highLightMinIntensity = Trunc(Mix(static_cast<float>(a.highLightMinIntensity),
        static_cast<float>(b.highLightMinIntensity), ma, mb));
    out.waterFogAlpha = MixWord(a.waterFogAlpha, b.waterFogAlpha, ma, mb);
    out.illumination = Mix(a.illumination, b.illumination, ma, mb);
    out.lodDistMult = Mix(a.lodDistMult, b.lodDistMult, ma, mb);
    out.waterRed = Mix(a.waterRed, b.waterRed, ma, mb);
    out.waterGreen = Mix(a.waterGreen, b.waterGreen, ma, mb);
    out.waterBlue = Mix(a.waterBlue, b.waterBlue, ma, mb);
    out.waterAlpha = Mix(a.waterAlpha, b.waterAlpha, ma, mb);
}

// The skip test before an extra colour is blended in (0x560FBC, 0x56117B): a column whose sky top
// is black leaves the sky alone.
bool SkyIsBlack(const TimeCycleTables& t, std::int32_t hour, std::int32_t weather) {
    return t.skyTopRed[hour][weather] == 0 && t.skyTopGreen[hour][weather] == 0 && t.skyTopBlue[hour][weather] == 0;
}

// CVector::Normalise (0x59C910): (x*x + y*y) + z*z; a vector of length 0 becomes (1, y, z).
Vector3 Normalise(Vector3 v) {
    const float lengthSquared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(lengthSquared > 0.0f) && !std::isnan(lengthSquared)) {
        v.x = kOne;
        return v;
    }
    const float scale = kOne / std::sqrt(lengthSquared);
    return {scale * v.x, scale * v.y, scale * v.z};
}

// `a > b ? a : b` with the executable's tie: the second operand wins when they are equal.
float Larger(float a, float b) { return a > b ? a : b; }

// The gap from a coordinate to a box side along one axis, 0 inside (0x5600E6..0x56016C).
float Outside(float position, float low, float high) {
    if (position > high) {
        return position - high;
    }
    if (position < low) {
        return low - position;
    }
    return 0.0f;
}

// The fields of one timecyc.dat line as the sscanf of 0x5BBCE2 reads them. They are locals of
// Initialise declared once: a line that ends early keeps the values of the line before.
struct FileFields {
    std::int32_t ambient[3]{}, ambientObj[3]{}, directional[3]{};
    std::int32_t skyTop[3]{}, skyBottom[3]{}, sunCore[3]{}, sunCorona[3]{};
    float sunSize{}, spriteSize{}, spriteBrightness{};
    std::int32_t shadow{}, lightShadow{}, poleShadow{};
    float farClip{}, fogStart{}, lightsOnGround{};
    std::int32_t lowClouds[3]{}, bottomClouds[3]{};
    float water[4]{};
    float postFx1Alpha{}, postFx1[3]{}, postFx2Alpha{}, postFx2[3]{};
    float cloudAlpha{};
    std::int32_t highLightMinIntensity{}, waterFogAlpha{};
    float directionalMult{};
};

// "%d" and "%f" in order until one fails; returns how many were stored. Floats go through double
// first, as the CRT's sscanf converts them.
class FieldReader {
public:
    explicit FieldReader(const std::string& line) : next_(line.c_str()) {}

    void Read(std::int32_t& to) {
        char* end = nullptr;
        const long value = ok_ ? std::strtol(next_, &end, 10) : 0;
        Take(end, [&] { to = static_cast<std::int32_t>(value); });
    }
    void Read(float& to) {
        char* end = nullptr;
        const double value = ok_ ? std::strtod(next_, &end) : 0.0;
        Take(end, [&] { to = static_cast<float>(value); });
    }
    template <std::size_t N>
    void Read(std::int32_t (&to)[N]) {
        for (auto& v : to) {
            Read(v);
        }
    }
    template <std::size_t N>
    void Read(float (&to)[N]) {
        for (auto& v : to) {
            Read(v);
        }
    }
    int Stored() const { return stored_; }

private:
    template <typename Store>
    void Take(const char* end, Store store) {
        if (!ok_ || end == nullptr || end == next_) {
            ok_ = false;
            return;
        }
        store();
        next_ = end;
        ++stored_;
    }

    const char* next_;
    bool ok_ = true;
    int stored_ = 0;
};

// Everything after the ambient colour, in the file's order.
void ReadAfterAmbient(FieldReader& in, FileFields& f) {
    in.Read(f.ambientObj);
    in.Read(f.directional);
    in.Read(f.skyTop);
    in.Read(f.skyBottom);
    in.Read(f.sunCore);
    in.Read(f.sunCorona);
    in.Read(f.sunSize);
    in.Read(f.spriteSize);
    in.Read(f.spriteBrightness);
    in.Read(f.shadow);
    in.Read(f.lightShadow);
    in.Read(f.poleShadow);
    in.Read(f.farClip);
    in.Read(f.fogStart);
    in.Read(f.lightsOnGround);
    in.Read(f.lowClouds);
    in.Read(f.bottomClouds);
    in.Read(f.water);
    in.Read(f.postFx1Alpha);
    in.Read(f.postFx1);
    in.Read(f.postFx2Alpha);
    in.Read(f.postFx2);
    in.Read(f.cloudAlpha);
    in.Read(f.highLightMinIntensity);
    in.Read(f.waterFogAlpha);
    in.Read(f.directionalMult);
}

// Size and brightness fields are stored in tenths, rounded by adding a half (0x5BBCE7).
std::int32_t Tenths(float value) { return Trunc(value * kOneTenth10 + kHalf); }

std::uint8_t Byte(std::int32_t value) { return static_cast<std::uint8_t>(value); }

}  // namespace

bool TimeCycle::Load(std::string_view text, std::string* error, bool silentPatch) {
    // CTimeCycle::Initialise (0x5BBAC0): 23 weathers of 8 hours, one non-comment line each, read
    // with CFileLoader::LoadLine (fgets into a 512-byte buffer, then sa::LoadLine). Lines that are
    // empty or start with '/' are skipped. The stock file has 51 fields per line: the 52nd,
    // dirMult, keeps the uninitialised stack value, which in the game's start-up is a denormal
    // (see docs/notes/point-lights.ru.md), so the stored directional multiplier is 0.
    // silentPatch follows SilentPatch's TimecycDatMissingDataFix instead (the port's default by
    // the user's decision): dirMult is 1 before each line, the ambient goes to zeroed locals, and
    // a line missing three or more fields (RAINY_COUNTRYSIDE 8PM) is read again from its second
    // number with the ambient of the last complete line.
    TimeCycleTables t{};
    FileFields f{};
    std::int32_t lastAmbient[3]{};
    std::size_t cursor = 0;
    std::string line;
    const auto nextLine = [&]() -> bool {
        if (cursor >= text.size()) {
            return false;
        }
        std::size_t length = 0;
        const std::size_t limit = std::min(text.size() - cursor, kFileLine - 1);
        while (length < limit && text[cursor + length] != '\n') {
            ++length;
        }
        if (length < limit) {
            ++length;  // fgets keeps the newline
        }
        std::string_view raw = text.substr(cursor, length);
        cursor += length;
        raw = raw.substr(0, std::min(raw.find('\0'), raw.size()));
        line = LoadLine(raw);
        return true;
    };
    for (std::int32_t weather = 0; weather < kWeatherCount; ++weather) {
        for (std::int32_t hour = 0; hour < kTimeCycleHours; ++hour) {
            bool have = false;
            while (nextLine()) {
                if (!line.empty() && line.front() != '/') {
                    have = true;
                    break;
                }
            }
            if (!have) {
                if (error) {
                    *error = "timecyc.dat ends before weather " + std::to_string(weather) + " hour " +
                        std::to_string(hour);
                }
                return false;
            }
            if (silentPatch) {
                f.directionalMult = kOne;
                std::int32_t ambient[3]{};
                FieldReader in(line);
                in.Read(ambient);
                ReadAfterAmbient(in, f);
                if (in.Stored() <= 52 - 3) {
                    FieldReader again(line);
                    std::int32_t skipped = 0;
                    again.Read(skipped);
                    ReadAfterAmbient(again, f);
                    std::copy(std::begin(lastAmbient), std::end(lastAmbient), std::begin(ambient));
                } else {
                    std::copy(std::begin(ambient), std::end(ambient), std::begin(lastAmbient));
                }
                std::copy(std::begin(ambient), std::end(ambient), std::begin(f.ambient));
            } else {
                FieldReader in(line);
                in.Read(f.ambient);
                ReadAfterAmbient(in, f);
            }
            const auto put = [&](auto& grid, auto value) {
                grid[hour][weather] = static_cast<std::remove_reference_t<decltype(grid[0][0])>>(value);
            };
            put(t.ambientRed, Byte(f.ambient[0]));
            put(t.ambientGreen, Byte(f.ambient[1]));
            put(t.ambientBlue, Byte(f.ambient[2]));
            put(t.ambientRedObj, Byte(f.ambientObj[0]));
            put(t.ambientGreenObj, Byte(f.ambientObj[1]));
            put(t.ambientBlueObj, Byte(f.ambientObj[2]));
            put(t.skyTopRed, Byte(f.skyTop[0]));
            put(t.skyTopGreen, Byte(f.skyTop[1]));
            put(t.skyTopBlue, Byte(f.skyTop[2]));
            put(t.skyBottomRed, Byte(f.skyBottom[0]));
            put(t.skyBottomGreen, Byte(f.skyBottom[1]));
            put(t.skyBottomBlue, Byte(f.skyBottom[2]));
            put(t.sunCoreRed, Byte(f.sunCore[0]));
            put(t.sunCoreGreen, Byte(f.sunCore[1]));
            put(t.sunCoreBlue, Byte(f.sunCore[2]));
            put(t.sunCoronaRed, Byte(f.sunCorona[0]));
            put(t.sunCoronaGreen, Byte(f.sunCorona[1]));
            put(t.sunCoronaBlue, Byte(f.sunCorona[2]));
            put(t.sunSize, Byte(Tenths(f.sunSize)));
            put(t.spriteSize, Byte(Tenths(f.spriteSize)));
            put(t.spriteBrightness, Byte(Tenths(f.spriteBrightness)));
            put(t.shadowStrength, Byte(f.shadow));
            put(t.lightShadowStrength, Byte(f.lightShadow));
            put(t.poleShadowStrength, Byte(f.poleShadow));
            put(t.farClip, static_cast<std::uint16_t>(Trunc(f.farClip)));
            put(t.fogStart, static_cast<std::uint16_t>(Trunc(f.fogStart)));
            put(t.lightsOnGroundBrightness, Byte(Tenths(f.lightsOnGround)));
            put(t.lowCloudsRed, Byte(f.lowClouds[0]));
            put(t.lowCloudsGreen, Byte(f.lowClouds[1]));
            put(t.lowCloudsBlue, Byte(f.lowClouds[2]));
            put(t.fluffyCloudsBottomRed, Byte(f.bottomClouds[0]));
            put(t.fluffyCloudsBottomGreen, Byte(f.bottomClouds[1]));
            put(t.fluffyCloudsBottomBlue, Byte(f.bottomClouds[2]));
            put(t.waterRed, Byte(Trunc(f.water[0])));
            put(t.waterGreen, Byte(Trunc(f.water[1])));
            put(t.waterBlue, Byte(Trunc(f.water[2])));
            put(t.waterAlpha, Byte(Trunc(f.water[3])));
            put(t.postFx1Red, Byte(Trunc(f.postFx1[0])));
            put(t.postFx1Green, Byte(Trunc(f.postFx1[1])));
            put(t.postFx1Blue, Byte(Trunc(f.postFx1[2])));
            put(t.postFx1Alpha, Byte(Trunc(f.postFx1Alpha + f.postFx1Alpha)));
            put(t.postFx2Red, Byte(Trunc(f.postFx2[0])));
            put(t.postFx2Green, Byte(Trunc(f.postFx2[1])));
            put(t.postFx2Blue, Byte(Trunc(f.postFx2[2])));
            put(t.postFx2Alpha, Byte(Trunc(f.postFx2Alpha + f.postFx2Alpha)));
            put(t.cloudAlpha, Byte(Trunc(f.cloudAlpha)));
            put(t.highLightMinIntensity, Byte(f.highLightMinIntensity));
            put(t.waterFogAlpha, Byte(f.waterFogAlpha));
            // 0x5BBFC9: the executable makes a byte of dirMult before multiplying by 100;
            // SilentPatch jumps over that (to 0x5BBFDF) and truncates the product only.
            const float percent = silentPatch ? f.directionalMult * kHundred
                                              : static_cast<float>(Byte(Trunc(f.directionalMult))) * kHundred;
            put(t.directionalMult, Byte(Trunc(percent)));
        }
    }
    tables_ = t;
    fogReduction_ = 0;     // 0x5BC070
    extraColourOn_ = false;  // 0x5BC075
    return true;
}

void TimeCycle::Update(const TimeCycleInputs& inputs) {
    // 0x561760: the colours at the camera become m_CurrentColours.
    CalcColoursForPoint(inputs.cameraPosition, current_, inputs);
}

void TimeCycle::StartExtraColour(std::int32_t colour, bool noExtraColourInterior) {
    // 0x55FEC0: colours 0..7 are the hours of weather 21, 8..15 those of weather 22.
    extraColourWeather_ = Div8(colour) + kWeatherExtraColours1;
    extraColour_ = Mod8(colour);
    extraColourOn_ = true;
    extraColourInter_ = noExtraColourInterior ? 0.0f : kOne;
}

void TimeCycle::StopExtraColour(bool noExtraColourInterior) {
    // 0x55FF20
    extraColourOn_ = false;
    if (!noExtraColourInterior) {
        extraColourInter_ = 0.0f;
    }
}

void TimeCycle::AddBox(Vector3 min, Vector3 max, std::int16_t farClip, std::int32_t extraColour,
    float strength, float falloff, float lodDistMult) {
    // CTimeCycle::AddOne (0x55FF40). The executable has room for 20 zones and writes past them;
    // the port keeps a list.
    TimeCycleBox box;
    box.min = min;
    box.max = max;
    box.farClip = farClip;
    box.extraColour = extraColour;
    box.strength = strength * kHundredth;
    box.falloff = falloff;
    if (!(lodDistMult < kLodMax || lodDistMult == kLodMax)) {
        lodDistMult = kLodMax;
    }
    box.lodDistMult = static_cast<std::uint8_t>(Trunc(lodDistMult * kLodScale));
    boxes_.push_back(box);
}

std::size_t TimeCycle::AddIplModifiers(std::string_view iplText) {
    // CFileLoader::LoadTimeCyclesModifier (0x5B81D0) on each line of the "tcyc" sections.
    std::size_t added = 0;
    bool inSection = false;
    std::size_t start = 0;
    while (start <= iplText.size()) {
        auto end = iplText.find('\n', start);
        if (end == std::string_view::npos) {
            end = iplText.size();
        }
        const std::string line = LoadLine(iplText.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (!inSection) {
            inSection = line.rfind("tcyc", 0) == 0;
            continue;
        }
        if (line.rfind("end", 0) == 0) {
            inSection = false;
            continue;
        }
        float minX{}, minY{}, minZ{}, maxX{}, maxY{}, maxZ{}, strength{};
        int farClip{}, extraColour{};
        float falloff = 100.0f, lodDistMult = 1.0f, lodDistMult2 = 1.0f;
#if defined(_MSC_VER)
        const int count = sscanf_s(line.c_str(), "%f %f %f %f %f %f %d %d %f %f %f %f", &minX, &minY, &minZ, &maxX,
            &maxY, &maxZ, &farClip, &extraColour, &strength, &falloff, &lodDistMult, &lodDistMult2);
#else
        const int count = std::sscanf(line.c_str(), "%f %f %f %f %f %f %d %d %f %f %f %f", &minX, &minY, &minZ, &maxX,
            &maxY, &maxZ, &farClip, &extraColour, &strength, &falloff, &lodDistMult, &lodDistMult2);
#endif
        if (count < 9) {
            continue;
        }
        if (count < 12) {
            lodDistMult2 = lodDistMult;
        }
        // CBox::Set (0x40EDE0; its body is in the protected section) copies the corners as
        // given. Every tcyc line of the game is ordered.
        AddBox({minX, minY, minZ}, {maxX, maxY, maxZ}, static_cast<std::int16_t>(farClip), extraColour, strength,
            falloff, lodDistMult2);
        ++added;
    }
    return added;
}

const TimeCycleBox* TimeCycle::FindBox(Vector3 p, float& interpolation, bool isLod, bool isFarClip,
    const TimeCycleBox* ignored) const {
    // CTimeCycle::FindTimeCycleBox (0x55FFD0): the zone whose falloff reaches furthest towards p;
    // a zone that contains p wins outright and later ones can only replace it by containing p too.
    const TimeCycleBox* found = nullptr;
    interpolation = 0.0f;
    for (const auto& zone : boxes_) {
        if (isLod && static_cast<float>(zone.lodDistMult) == kLodScale) {
            continue;
        }
        if (isFarClip && zone.farClip == 0) {
            continue;
        }
        if (&zone == ignored) {
            continue;
        }
        const float reach = zone.falloff;
        const float reachZ = reach * kThird;
        // Each test fails on NaN, as FCOMP leaves the parity flag set.
        if (!(zone.min.x - reach <= p.x) || !(zone.min.y - reach <= p.y) || !(zone.min.z - reachZ <= p.z)) {
            continue;
        }
        if (!(reach + zone.max.x >= p.x) || !(reach + zone.max.y >= p.y) || !(reachZ + zone.max.z >= p.z)) {
            continue;
        }
        const float dx = Outside(p.x, zone.min.x, zone.max.x);
        const float dy = Outside(p.y, zone.min.y, zone.max.y);
        const float dz = Outside(p.z, zone.min.z, zone.max.z) * kThree;
        const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        if (distance > 0.0f || std::isnan(distance)) {
            const float weight = kOne - distance / reach;
            if (weight > interpolation) {
                found = &zone;
                interpolation = weight;
            }
        } else {
            found = &zone;
            interpolation = kOne;
        }
    }
    return found;
}

void TimeCycle::CalcColoursForPoint(Vector3 point, ColourSet& set, const TimeCycleInputs& in) {
    // CTimeCycle::CalcColoursForPoint (0x5603D0).
    // 0x5603EF..0x5604C3: the zones around the point: one for the LOD multiplier, up to two for
    // the far clip (the wider in x is applied first) and one for an extra colour.
    float lodWeight = 0.0f, farWeight = 0.0f, farWeight2 = 0.0f, colourWeight = 0.0f;
    const TimeCycleBox* lodZone = FindBox(point, lodWeight, true, false, nullptr);
    const TimeCycleBox* farZone = FindBox(point, farWeight, false, true, nullptr);
    const TimeCycleBox* farZone2 = nullptr;
    if (farZone != nullptr) {
        farZone2 = FindBox(point, farWeight2, false, true, farZone);
        if (farZone2 != nullptr && farZone2->max.x - farZone2->min.x > farZone->max.x - farZone->min.x) {
            std::swap(farZone, farZone2);
            std::swap(farWeight, farWeight2);
        }
    }
    const TimeCycleBox* colourZone = FindBox(point, colourWeight, false, false, nullptr);

    // 0x5604C8..0x5605D1: the column before the hour and the weight of the next one.
    float hours = in.hoursToday;
    if (!(hours < kLastHour)) {
        hours = kLastHour;
    }
    std::int32_t column = 0;
    while (!(hours < static_cast<float>(kSampleHour[column + 1]))) {
        ++column;
    }
    const std::int32_t nextColumn = (column + 1) % kTimeCycleHours;
    const float towardsNext = (hours - static_cast<float>(kSampleHour[column])) /
        static_cast<float>(kSampleHour[column + 1] - kSampleHour[column]);
    const float stayCurrent = kOne - towardsNext;
    const float newWeight = in.weatherInterpolation;
    const float oldWeight = kOne - newWeight;

    std::int32_t zoneHour = 0;
    std::int32_t zoneWeather = 0;
    if (colourZone != nullptr) {
        zoneWeather = (colourZone->extraColour >= kTimeCycleHours ? 1 : 0) + kWeatherExtraColours1;
        zoneHour = Mod8(colourZone->extraColour);
    }

    // 0x560613..0x5608C1: both weathers at both columns; the two smog weathers clear towards
    // their sunny variants as the camera climbs from 20 to 220.
    ColourSet oldNow = Sample(tables_, column, in.oldWeather);
    ColourSet oldNext = Sample(tables_, nextColumn, in.oldWeather);
    ColourSet newNow = Sample(tables_, column, in.newWeather);
    ColourSet newNext = Sample(tables_, nextColumn, in.newWeather);
    float clearing = (in.cameraPosition.z - kSmogBase) * kSmogScale;
    if (!(0.0f < clearing || 0.0f == clearing)) {
        clearing = 0.0f;
    } else if (kOne < clearing) {
        clearing = kOne;
    }
    if (clearing > 0.0f) {
        const float smog = kOne - clearing;
        const auto clearSmog = [&](std::int16_t weather, ColourSet& now, ColourSet& next) {
            if (weather != kWeatherExtraSunnySmogLa && weather != kWeatherSunnySmogLa) {
                return;
            }
            const std::int32_t sunny = weather - kWeatherExtraSunnySmogLa;
            Blend(now, now, Sample(tables_, column, sunny), smog, clearing, false);
            Blend(next, next, Sample(tables_, nextColumn, sunny), smog, clearing, false);
        };
        clearSmog(in.oldWeather, oldNow, oldNext);
        clearSmog(in.newWeather, newNow, newNext);
    }
    ColourSet oldAtHour, newAtHour;
    Blend(oldAtHour, oldNow, oldNext, stayCurrent, towardsNext, false);
    Blend(newAtHour, newNow, newNext, stayCurrent, towardsNext, false);
    Blend(set, oldAtHour, newAtHour, oldWeight, newWeight, false);

    // 0x5608C6..0x5609F4: the sky darkens with the lights multiplier; each channel is kept as the
    // low 16 bits of the product and then limited to 255.
    const float skyScale = (kOne / in.lightsMult + kThree) * kQuarter;
    for (auto* channel : {&set.skyTopRed, &set.skyTopGreen, &set.skyTopBlue, &set.skyBottomRed,
             &set.skyBottomGreen, &set.skyBottomBlue}) {
        *channel = static_cast<std::uint16_t>(Trunc(static_cast<float>(*channel) * skyScale));
    }
    for (auto* channel : {&set.skyTopRed, &set.skyTopGreen, &set.skyTopBlue, &set.skyBottomRed,
             &set.skyBottomGreen, &set.skyBottomBlue}) {
        *channel = std::min<std::uint16_t>(*channel, 255);
    }

    // 0x5609F8: rain-free places and looking down push the far clip out.
    if (fogReduction_ != 0) {
        set.farClip = Larger(set.farClip, static_cast<float>(fogReduction_) * kFogReductionStep);
    }

    // 0x560A26..0x560AAE: the next stored sun direction.
    storedValue_ = (storedValue_ + 1) & 15;
    {
        const float angle = in.minutesToday * kSunPerMinute;
        // FSIN and FCOS keep extended precision; the add rounds.
        const float x = static_cast<float>(std::sin(static_cast<double>(angle)) + static_cast<double>(kSunX));
        const float z = static_cast<float>(static_cast<double>(kSunZ) - std::cos(static_cast<double>(angle)));
        vectorToSun_[storedValue_] = Normalise({x, kSunY, z});
    }

    // 0x560AB3..0x560E6D: a zone with an extra colour pulls some channels towards that column.
    // The executable compares the byte channels with -1 after widening them, which never holds,
    // so those blends always happen; only the two 16-bit distances can be skipped (-1).
    if (colourZone != nullptr && colourZone->extraColour >= 0) {
        const auto& t = tables_;
        const std::int32_t h = zoneHour;
        const std::int32_t w = zoneWeather;
        const float toZone = colourWeight * colourZone->strength;
        const float keep = kOne - toZone;
        const auto word = [&](std::uint16_t value, std::uint8_t target) {
            return static_cast<std::uint16_t>(Trunc(static_cast<float>(value) * keep + static_cast<float>(target) * toZone));
        };
        const auto real = [&](float value, std::uint8_t target) {
            return static_cast<float>(target) * toZone + keep * value;
        };
        set.skyTopRed = word(set.skyTopRed, t.skyTopRed[h][w]);
        set.skyTopGreen = word(set.skyTopGreen, t.skyTopGreen[h][w]);
        set.skyTopBlue = word(set.skyTopBlue, t.skyTopBlue[h][w]);
        set.skyBottomRed = word(set.skyBottomRed, t.skyBottomRed[h][w]);
        set.skyBottomGreen = word(set.skyBottomGreen, t.skyBottomGreen[h][w]);
        set.skyBottomBlue = word(set.skyBottomBlue, t.skyBottomBlue[h][w]);
        set.waterRed = real(set.waterRed, t.waterRed[h][w]);
        set.waterGreen = real(set.waterGreen, t.waterGreen[h][w]);
        set.waterBlue = real(set.waterBlue, t.waterBlue[h][w]);
        set.waterAlpha = real(set.waterAlpha, t.waterAlpha[h][w]);
        set.ambientRed = real(set.ambientRed, t.ambientRed[h][w]);
        set.ambientGreen = real(set.ambientGreen, t.ambientGreen[h][w]);
        set.ambientBlue = real(set.ambientBlue, t.ambientBlue[h][w]);
        set.ambientRedObj = real(set.ambientRedObj, t.ambientRedObj[h][w]);
        set.ambientGreenObj = real(set.ambientGreenObj, t.ambientGreenObj[h][w]);
        set.ambientBlueObj = real(set.ambientBlueObj, t.ambientBlueObj[h][w]);
        if (t.farClip[h][w] != -1) {
            // Only nearer: the zone's distance or the current one, whichever is smaller.
            const float zoneFar = static_cast<float>(t.farClip[h][w]);
            const float nearer = zoneFar < set.farClip ? zoneFar : set.farClip;
            set.farClip = keep * set.farClip + nearer * toZone;
        }
        if (t.fogStart[h][w] != -1) {
            set.fogStart = static_cast<float>(t.fogStart[h][w]) * toZone + keep * set.fogStart;
        }
        set.postFx1Red = real(set.postFx1Red, t.postFx1Red[h][w]);
        set.postFx1Green = real(set.postFx1Green, t.postFx1Green[h][w]);
        set.postFx1Blue = real(set.postFx1Blue, t.postFx1Blue[h][w]);
        set.postFx1Alpha = real(set.postFx1Alpha, t.postFx1Alpha[h][w]);
        set.postFx2Red = real(set.postFx2Red, t.postFx2Red[h][w]);
        set.postFx2Green = real(set.postFx2Green, t.postFx2Green[h][w]);
        set.postFx2Blue = real(set.postFx2Blue, t.postFx2Blue[h][w]);
        set.postFx2Alpha = real(set.postFx2Alpha, t.postFx2Alpha[h][w]);
    }

    // 0x560E6F..0x560F18: LOD multiplier and far-clip zones.
    if (lodZone != nullptr) {
        set.lodDistMult = static_cast<float>(lodZone->lodDistMult) * kLodUnit * lodWeight +
            (kOne - lodWeight) * set.lodDistMult;
    }
    for (const auto& [zone, weight] : {std::pair{farZone, farWeight}, std::pair{farZone2, farWeight2}}) {
        if (zone == nullptr) {
            continue;
        }
        const float zoneFar = static_cast<float>(zone->farClip);
        const float nearer = zoneFar < set.farClip ? zoneFar : set.farClip;
        set.farClip = (kOne - weight) * set.farClip + nearer * weight;
    }

    // 0x560F1B..0x561000: the extra colour (cutscenes, interiors) fades in or out by 1/120 per
    // step and replaces the colours by that weight.
    const float fade = in.timeStep * kExtraFadePerStep;
    bool blendExtra = false;
    if (extraColourOn_) {
        const float raised = extraColourInter_ + fade;
        if (kOne < raised) {
            extraColourInter_ = kOne;
            blendExtra = true;
        } else {
            extraColourInter_ = raised;
            blendExtra = extraColourInter_ > 0.0f;
        }
    } else {
        const float lowered = extraColourInter_ - fade;
        if (!(lowered < 0.0f)) {
            extraColourInter_ = lowered;
            blendExtra = extraColourInter_ > 0.0f;
        } else {
            extraColourInter_ = 0.0f;
        }
    }
    if (blendExtra) {
        Blend(set, set, Sample(tables_, extraColour_, extraColourWeather_), kOne - extraColourInter_,
            extraColourInter_, SkyIsBlack(tables_, extraColour_, extraColourWeather_));
    }

    // 0x561003..0x56111F: under water the colours move towards the underwater weather.
    if (in.underwaterness > 0.0f) {
        ColourSet water;
        Blend(water, Sample(tables_, column, kWeatherUnderwater), Sample(tables_, nextColumn, kWeatherUnderwater),
            stayCurrent, towardsNext, false);
        Blend(set, set, water, kOne - in.underwaterness, in.underwaterness, false);
    }

    // 0x561124..0x5611BD: in tunnels towards extra colour 9.
    if (in.inTunnelness > 0.0f) {
        const std::int32_t hour = Mod8(kTunnelColour);
        const std::int32_t weather = Div8(kTunnelColour) + kWeatherExtraColours1;
        Blend(set, set, Sample(tables_, hour, weather), kOne - in.inTunnelness, in.inTunnelness,
            SkyIsBlack(tables_, hour, weather));
    }

    // 0x5611C2..0x561253: the ambient colours become whole 1/255 steps.
    for (float* channel : {&set.ambientRed, &set.ambientGreen, &set.ambientBlue, &set.ambientRedObj,
             &set.ambientGreenObj, &set.ambientBlueObj}) {
        // FILD of the truncated value and FMUL by a float: one rounding of the exact product.
        *channel = static_cast<float>(static_cast<double>(Trunc(*channel)) * static_cast<double>(kByteToUnit));
    }

    // 0x561256..0x5612AA: CShadows::CalcPedShadowValues for this stored sun.
    pedShadow_[storedValue_] = shadows::CalcPedShadowValues(vectorToSun_[storedValue_]);

    // 0x5612AF..0x561311: the fog reduction grows while the camera looks down or no rain can fall.
    const bool clearAir = in.cameraForwardZ < kLookingDown ||
        (!in.scriptsForceRain && (in.noRainZone || in.cutsceneRunning));
    fogReduction_ = clearAir ? std::min(fogReduction_ + 1, kMaxFogReduction) : std::max(fogReduction_ - 1, 0);

    // 0x56131B..0x5613A3: a high camera sees no further than 1000.
    const float cameraZ = in.cameraPosition.z;
    if (!(cameraZ < kHighCamera)) {
        if (cameraZ > kTopCamera) {
            if (!(set.farClip < kHighFarClip)) {
                set.farClip = kHighFarClip;
            }
        } else if (set.farClip > kHighFarClip) {
            const float t = (cameraZ - kHighCamera) * kHighCameraScale;
            set.farClip = (kOne - t) * set.farClip + t * kHighFarClip;
        }
    }

    // 0x5613A6..0x561452: the grey under the horizon, a whole byte between the two columns, then
    // towards the current sky bottom under water. It reads m_CurrentColours, which is `set` itself
    // in Update and the previous frame's colours otherwise.
    {
        const std::uint8_t grey = static_cast<std::uint8_t>(Trunc(
            static_cast<float>(kHorizonGrey[column]) * stayCurrent + static_cast<float>(kHorizonGrey[nextColumn]) * towardsNext));
        const float above = (kOne - in.underwaterness) * static_cast<float>(grey);
        const auto mix = [&](std::uint16_t bottom) {
            return static_cast<std::uint8_t>(Trunc(static_cast<float>(bottom) * in.underwaterness + above));
        };
        belowHorizonGrey_.red = mix(current_.skyBottomRed);
        belowHorizonGrey_.green = mix(current_.skyBottomGreen);
        belowHorizonGrey_.blue = mix(current_.skyBottomBlue);
    }

    set.ambientBeforeBrightnessRed = set.ambientRed;
    set.ambientBeforeBrightnessGreen = set.ambientGreen;
    set.ambientBeforeBrightnessBlue = set.ambientBlue;

    // 0x561468..0x5615CE: the menu brightness. Below 256 the ambient is scaled down; above, the
    // brightest channel's growth is added to all three, and a lift towards 0.06 per step over
    // 256 is kept in m_BrightnessAddedToAmbient.
    const float brightness = static_cast<float>(in.brightness);
    float gain = 0.0f;
    if (brightness < kNeutralBrightness) {
        gain = brightness * kDarkBrightnessScale * kDarkBrightnessRange + kDarkBrightnessFloor;
        set.ambientRed = gain * set.ambientRed;
        set.ambientGreen = gain * set.ambientGreen;
        set.ambientBlue = gain * set.ambientBlue;
    } else {
        gain = (brightness - kNeutralBrightness) * kBrightBrightnessScale + kOne;
        const float top = Larger(Larger(set.ambientRed, set.ambientGreen), set.ambientBlue);
        const float lift = top * gain - top;
        set.ambientRed = lift + set.ambientRed;
        set.ambientGreen = lift + set.ambientGreen;
        set.ambientBlue = lift + set.ambientBlue;
    }
    if (gain > kOne) {
        const float wanted = (gain - kOne) * kBrightAmbient;
        float top = Larger(Larger(set.ambientRed, set.ambientGreen), set.ambientBlue);
        const float red = set.ambientRed;
        const float green = set.ambientGreen;
        const float blue = set.ambientBlue;
        if (top == 0.0f) {
            set.ambientRed = set.ambientGreen = set.ambientBlue = kThousandth;
            top = kThousandth;
        }
        if (wanted > top) {
            const float scale = wanted / top;
            set.ambientRed = scale * set.ambientRed;
            set.ambientGreen = scale * set.ambientGreen;
            set.ambientBlue = scale * set.ambientBlue;
        }
        brightnessAddedRed_ = set.ambientRed - red;
        brightnessAddedGreen_ = set.ambientGreen - green;
        brightnessAddedBlue_ = set.ambientBlue - blue;
    }

    // 0x5615D2..0x5616BC: past 3000 from the centre the LOD distances grow, double at 4000.
    float beyond = 0.0f;
    if (point.x < -kMapEdge) {
        beyond = -kMapEdge - point.x;
    } else if (point.x > kMapEdge) {
        beyond = point.x - kMapEdge;
    }
    if (point.y < -kMapEdge) {
        beyond = beyond - (point.y + kMapEdge);
    } else if (point.y > kMapEdge) {
        beyond = (point.y - kMapEdge) + beyond;
    }
    if (beyond >= kHighFarClip) {
        set.lodDistMult = set.lodDistMult + set.lodDistMult;
    } else if (beyond >= 0.0f) {
        set.lodDistMult = (beyond * kThousandth + kOne) * set.lodDistMult;
    }

    SetConstantParametersForPostFx(in);
}

float TimeCycle::FindFarClipForCoors(Vector3 cameraPosition, const TimeCycleInputs& inputs) {
    // 0x5616E0: the colours at a point without the extra colour; the rest of the state moves on.
    const bool extraOn = extraColourOn_;
    const float extraInter = extraColourInter_;
    extraColourOn_ = false;
    extraColourInter_ = 0.0f;
    ColourSet set;
    CalcColoursForPoint(cameraPosition, set, inputs);
    extraColourOn_ = extraOn;
    extraColourInter_ = extraInter;
    return set.farClip;
}

void TimeCycle::SetConstantParametersForPostFx(const TimeCycleInputs& in) {
    // 0x560210, after CPostEffects::IsVisionFXActive (0x7034F0): night and infrared vision
    // overwrite m_CurrentColours.
    if (in.postEffectsInCutscene || (!in.nightVision && !in.infraredVision)) {
        return;
    }
    auto& c = current_;
    if (in.nightVision) {
        c.shadowStrength = c.lightShadowStrength = c.poleShadowStrength = 0;
        c.ambientRed = c.ambientBlue = 0.0f;
        c.ambientGreen = kNightGreen;
        c.ambientRedObj = c.ambientBlueObj = 0.0f;
        c.ambientGreenObj = kNightGreen;
        c.skyTopRed = c.skyTopBlue = c.skyBottomRed = c.skyBottomBlue = 0;
        c.skyTopGreen = c.skyBottomGreen = 128;
    }
    if (in.infraredVision) {
        c.shadowStrength = c.lightShadowStrength = c.poleShadowStrength = 0;
        c.lightsOnGroundBrightness = 0.0f;
        c.highLightMinIntensity = 0;
        c.waterFogAlpha = 0;
        c.ambientRed = c.ambientGreen = 0.0f;
        c.ambientBlue = kOne;
        c.ambientRedObj = c.ambientGreenObj = 0.0f;
        c.ambientBlueObj = kOne;
        c.skyTopRed = c.skyTopGreen = c.skyBottomRed = c.skyBottomGreen = 0;
        c.skyTopBlue = c.skyBottomBlue = 128;
    }
}

Rgba8 TimeCycle::PostFx1() const {
    // CPostEffects::Render (0x704825): the first filter colour is scaled by gfLaRiotsLightMult with
    // the product left on the x87 stack before _ftol, so 20 * 0.9f is 17.9999995 and gives 17
    // (docs/notes/colour-survey.ru.md).
    const auto scale = [this](float value) {
        const double product = static_cast<double>(static_cast<std::uint8_t>(value)) * static_cast<double>(laRiotsLightMult);
        return static_cast<std::uint8_t>(static_cast<std::int32_t>(product));
    };
    return {scale(current_.postFx1Red), scale(current_.postFx1Green), scale(current_.postFx1Blue),
        static_cast<std::uint8_t>(current_.postFx1Alpha)};
}

Rgba8 TimeCycle::PostFx2() const {
    return {static_cast<std::uint8_t>(current_.postFx2Red), static_cast<std::uint8_t>(current_.postFx2Green),
        static_cast<std::uint8_t>(current_.postFx2Blue), static_cast<std::uint8_t>(current_.postFx2Alpha)};
}

float DayNightBalance(float minutes) {
    // CCustomBuildingRenderer::UpdateDayNightBalanceParam (0x5D7F80): night 1 until 6:00, fading
    // to day by 7:00, day 0 until 20:00, back to night by 21:00; the fades multiply by 1/60.
    constexpr float kDawn = 360.0f, kDay = 420.0f, kDusk = 1200.0f, kNight = 1260.0f;  // 0x859E2C, 0x86BE9C..94
    if (!(minutes < kDawn)) {
        if (minutes < kDay) {
            return (kDay - minutes) * kClockOneSixtieth;
        }
        if (minutes < kDusk) {
            return 0.0f;
        }
        if (minutes < kNight) {
            return kOne - (kNight - minutes) * kClockOneSixtieth;
        }
    }
    return kOne;
}

float ClockMinutesToday(std::uint8_t hours, std::uint8_t minutes, std::uint16_t seconds) {
    // 0x5D7F81 and 0x560A26: whole minutes plus seconds / 60.
    return static_cast<float>(hours * 60 + minutes) + static_cast<float>(seconds) * kClockOneSixtieth;
}

float ClockHoursToday(std::uint8_t hours, std::uint8_t minutes, std::uint16_t seconds) {
    // 0x5604C8: minutes / 60 plus seconds / 3600, then the hours. The seconds are read as a byte
    // (0x5604CF MOVZX byte [0xB70150]): only their low 8 bits count. CClock keeps 16 bits, and
    // they grow past 255 while the MIDNIGHT or DUSK cheat holds the clock (bug 347); the word
    // readers are the minutes of the day above, CClouds::Render and GetDayNightBalance.
    return static_cast<float>(minutes) * kClockOneSixtieth +
        static_cast<float>(static_cast<std::uint8_t>(seconds)) * kClockOne3600th +
        static_cast<float>(hours);
}

Rgba8 SkyBelowHorizon(const TimeCycle& cycle, float cameraZ, float foggyness) {
    // CClouds::RenderSkyPolys (0x7146E0..0x7147B3): the grey under the sea horizon moves to the sky
    // bottom between 25 and 105 above the sea, or by the fogginess when that is larger.
    constexpr float kSeaLevel = 25.0f;                                    // 0x858FE8
    constexpr float kRise = std::bit_cast<float>(0x3C4CCCCDu);            // 0x85A5C4, 1/80
    float blend = (cameraZ - kSeaLevel) * kRise;
    if (kOne < blend) {
        blend = kOne;
    } else if (!(0.0f < blend || 0.0f == blend)) {
        blend = 0.0f;
    }
    if (!(blend > foggyness)) {
        blend = foggyness;
    }
    const float keep = kOne - blend;
    const auto& c = cycle.Current();
    const Rgba8 grey = cycle.BelowHorizonGrey();
    const auto mix = [&](std::uint8_t g, std::uint16_t bottom) {
        return static_cast<std::uint8_t>(Trunc(static_cast<float>(g) * keep + static_cast<float>(bottom) * blend));
    };
    return {mix(grey.red, c.skyBottomRed), mix(grey.green, c.skyBottomGreen), mix(grey.blue, c.skyBottomBlue), grey.alpha};
}

}  // namespace sa

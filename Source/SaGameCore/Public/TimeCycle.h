#pragma once

// The time cycle: timecyc.dat colours by hour and weather, blended for a point and the camera as
// CTimeCycle does in gta_sa.exe 1.0 US (0x55F4B0..0x5616E0, 0x5BBAC0). Written from the
// executable and compared with it bit for bit (tests/timecycle_exe_comparison.cpp).

#include "SaCoreExport.h"

#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

// Timecycle samples per weather: midnight, 5AM, 6AM, 7AM, midday, 7PM, 8PM, 10PM.
constexpr int kTimeCycleHours = 8;
constexpr int kWeatherCount = 23;
constexpr std::int16_t kWeatherExtraSunnySmogLa = 2;
constexpr std::int16_t kWeatherSunnySmogLa = 3;
constexpr std::int16_t kWeatherUnderwater = 20;
constexpr std::int16_t kWeatherExtraColours1 = 21;
constexpr std::int16_t kWeatherExtraColours2 = 22;

// 1/60 and 1/3600 as the executable multiplies by them (0x859044, 0x864E20).
constexpr float kClockOneSixtieth = std::bit_cast<float>(0x3C888889u);
constexpr float kClockOne3600th = std::bit_cast<float>(0x3991A2B4u);

struct Vector3 {
    float x{};
    float y{};
    float z{};
};

// CTimeCycle::m_fShadowFrontX/Y, m_fShadowSideX/Y and m_fShadowDisplacementX/Y (0xB79F90,
// 0xB79F50, 0xB79F10, 0xB79ED0, 0xB79E90, 0xB79E50) of one stored value.
struct PedShadowValues {
    float frontX{}, frontY{}, sideX{}, sideY{}, displacementX{}, displacementY{};
};

template <typename T>
using TimeCycleGrid = std::array<std::array<T, kWeatherCount>, kTimeCycleHours>;

// Values read from timecyc.dat with the original integer widths.
struct TimeCycleTables {
    TimeCycleGrid<std::uint8_t> ambientRed{}, ambientGreen{}, ambientBlue{};
    TimeCycleGrid<std::uint8_t> ambientRedObj{}, ambientGreenObj{}, ambientBlueObj{};
    TimeCycleGrid<std::uint8_t> skyTopRed{}, skyTopGreen{}, skyTopBlue{};
    TimeCycleGrid<std::uint8_t> skyBottomRed{}, skyBottomGreen{}, skyBottomBlue{};
    TimeCycleGrid<std::uint8_t> sunCoreRed{}, sunCoreGreen{}, sunCoreBlue{};
    TimeCycleGrid<std::uint8_t> sunCoronaRed{}, sunCoronaGreen{}, sunCoronaBlue{};
    TimeCycleGrid<std::int8_t> sunSize{}, spriteSize{}, spriteBrightness{};
    TimeCycleGrid<std::uint8_t> shadowStrength{}, lightShadowStrength{}, poleShadowStrength{};
    TimeCycleGrid<std::int16_t> farClip{}, fogStart{};
    TimeCycleGrid<std::uint8_t> lightsOnGroundBrightness{};
    TimeCycleGrid<std::uint8_t> lowCloudsRed{}, lowCloudsGreen{}, lowCloudsBlue{};
    TimeCycleGrid<std::uint8_t> fluffyCloudsBottomRed{}, fluffyCloudsBottomGreen{}, fluffyCloudsBottomBlue{};
    TimeCycleGrid<std::uint8_t> waterRed{}, waterGreen{}, waterBlue{}, waterAlpha{};
    TimeCycleGrid<std::uint8_t> postFx1Red{}, postFx1Green{}, postFx1Blue{}, postFx1Alpha{};
    TimeCycleGrid<std::uint8_t> postFx2Red{}, postFx2Green{}, postFx2Blue{}, postFx2Alpha{};
    TimeCycleGrid<std::uint8_t> cloudAlpha{}, highLightMinIntensity{}, waterFogAlpha{}, directionalMult{};
};

// CColourSet: the fields of the executable's 0xAC-byte set in its order and integer widths.
struct ColourSet {
    float ambientRed{}, ambientGreen{}, ambientBlue{};
    float ambientRedObj{}, ambientGreenObj{}, ambientBlueObj{};
    float ambientBeforeBrightnessRed{}, ambientBeforeBrightnessGreen{}, ambientBeforeBrightnessBlue{};
    std::uint16_t skyTopRed{}, skyTopGreen{}, skyTopBlue{};
    std::uint16_t skyBottomRed{}, skyBottomGreen{}, skyBottomBlue{};
    std::uint16_t sunCoreRed{}, sunCoreGreen{}, sunCoreBlue{};
    std::uint16_t sunCoronaRed{}, sunCoronaGreen{}, sunCoronaBlue{};
    float sunSize{}, spriteSize{}, spriteBrightness{};
    std::int16_t shadowStrength{}, lightShadowStrength{}, poleShadowStrength{};
    float farClip{}, fogStart{};
    float lightsOnGroundBrightness{};
    std::uint16_t lowCloudsRed{}, lowCloudsGreen{}, lowCloudsBlue{};
    std::uint16_t fluffyCloudsBottomRed{}, fluffyCloudsBottomGreen{}, fluffyCloudsBottomBlue{};
    float waterRed{}, waterGreen{}, waterBlue{}, waterAlpha{};
    float postFx1Red{}, postFx1Green{}, postFx1Blue{}, postFx1Alpha{};
    float postFx2Red{}, postFx2Green{}, postFx2Blue{}, postFx2Alpha{};
    float cloudAlpha{};
    std::int32_t highLightMinIntensity{};
    std::uint16_t waterFogAlpha{};
    float illumination{};
    float lodDistMult{};
};

// A zone of an IPL "tcyc" section as CTimeCycle::AddOne (0x55FF40) keeps it: strength in hundredths,
// the LOD multiplier (at most 4) in 32nds.
struct TimeCycleBox {
    Vector3 min{};
    Vector3 max{};
    std::int16_t farClip{};
    std::uint8_t lodDistMult{};
    std::int32_t extraColour{};
    float strength{};
    float falloff{};
};

// Game state that CTimeCycle reads from other systems; callers own it.
struct TimeCycleInputs {
    float hoursToday{12.f};
    float minutesToday{720.f};
    std::int16_t oldWeather{};
    std::int16_t newWeather{};
    float weatherInterpolation{};
    Vector3 cameraPosition{};
    float cameraForwardZ{};
    float lightsMult{1.f};
    float underwaterness{};
    float inTunnelness{};
    float timeStep{1.f};
    bool scriptsForceRain{};
    bool noRainZone{};
    bool cutsceneRunning{};
    std::int32_t brightness{256};
    bool nightVision{};
    bool infraredVision{};
    bool postEffectsInCutscene{}; // CPostEffects::m_bInCutscene
};

struct Rgba8 {
    std::uint8_t red{};
    std::uint8_t green{};
    std::uint8_t blue{};
    std::uint8_t alpha{};
};

class SA_CORE_API TimeCycle {
public:
    // Parses timecyc.dat; false if the file ends before every weather/hour is read.
    // silentPatch reads it as SilentPatch's TimecycDatMissingDataFix does (the port's default, by
    // the user's decision; docs/notes/point-lights.ru.md): dirMult 1 where a line has no 52nd
    // field (the stock file never has one; the executable keeps stack garbage that reads as 0, so
    // it has no directional light on peds, vehicles and objects), dirMult * 100 truncated once,
    // and the broken RAINY_COUNTRYSIDE 8PM line read past its first number with the previous
    // line's ambient. false is the executable.
    bool Load(std::string_view text, std::string* error = nullptr, bool silentPatch = false);
    void Update(const TimeCycleInputs& inputs);
    void CalcColoursForPoint(Vector3 point, ColourSet& set, const TimeCycleInputs& inputs);
    float FindFarClipForCoors(Vector3 cameraPosition, const TimeCycleInputs& inputs);
    void StartExtraColour(std::int32_t colour, bool noExtraColourInterior);
    void StopExtraColour(bool noExtraColourInterior);
    void AddBox(Vector3 min, Vector3 max, std::int16_t farClip, std::int32_t extraColour,
        float strength, float falloff, float lodDistMult);
    // The "tcyc" sections of a text IPL, line by line as CFileLoader::LoadTimeCyclesModifier
    // (0x5B81D0) reads them: "%f %f %f %f %f %f %d %d %f %f %f %f" after CFileLoader::LoadLine
    // (commas are blanks) — box corners, far clip, extra colour, strength, falloff (default 100),
    // two LOD multipliers (default 1; the twelfth is passed to AddOne, and is the eleventh when
    // the line has fewer than 12 values). Lines with fewer than 9 values are skipped (the
    // executable passes its uninitialised locals; no file of the game has one). Returns the
    // number of boxes added.
    std::size_t AddIplModifiers(std::string_view iplText);

    float AmbientRed() const { return laRiotsLightMult * current_.ambientRed; }
    float AmbientGreen() const { return laRiotsLightMult * current_.ambientGreen; }
    float AmbientBlue() const { return laRiotsLightMult * current_.ambientBlue; }
    // CPostEffects::Render colour filter inputs before the player lighting factor.
    Rgba8 PostFx1() const;
    Rgba8 PostFx2() const;

    const ColourSet& Current() const { return current_; }
    const TimeCycleTables& Tables() const { return tables_; }
    const std::vector<TimeCycleBox>& Boxes() const { return boxes_; }
    Rgba8 BelowHorizonGrey() const { return belowHorizonGrey_; }
    Vector3 VectorToSun() const { return vectorToSun_[storedValue_]; }
    // CTimeCycle::m_vecDirnLightToSun (0xB7CB14): where the directional light of peds, vehicles,
    // objects and bright markers comes from (Light::SetLightsWithTimeOfDayColour, 0x735618).
    // Only CTimeCycle::Initialise writes it (0x5BC026..0x5BC066): (cos(-3pi/4) cos(pi/4),
    // sin(-3pi/4) cos(pi/4), sin(pi/4)), normalised; it does not follow the sun (m_VectorToSun)
    // at any hour. SilentPatch's DirectionalFromSun would make it follow; the reference has it off.
    static constexpr Vector3 kDirnLightToSun{-0.5f, -0.5f, std::bit_cast<float>(0x3F3504F3u)};
    static constexpr Vector3 DirnLightToSun() { return kDirnLightToSun; }
    // The ped shadow quad of the current stored value (sa::shadows::CalcPedShadowValues).
    PedShadowValues PedShadow() const { return pedShadow_[storedValue_]; }
    // CTimeCycle::m_BrightnessAddedToAmbientRed/Green/Blue (0xB79E38/34/30) as x, y, z.
    Vector3 BrightnessAddedToAmbient() const { return {brightnessAddedRed_, brightnessAddedGreen_, brightnessAddedBlue_}; }
    std::int32_t FogReduction() const { return fogReduction_; }
    float ExtraColourInter() const { return extraColourInter_; }
    // CTimeCycle::m_ExtraColour (the hour part only) and m_bExtraColourOn, as
    // LoadCutsceneData_preload saves them.
    std::int32_t ExtraColour() const { return extraColour_; }
    bool ExtraColourOn() const { return extraColourOn_; }
    // CTimeCycle::m_ExtraColourWeatherType (21 or 22).
    std::int32_t ExtraColourWeather() const { return extraColourWeather_; }
    float laRiotsLightMult{1.f};

private:
    const TimeCycleBox* FindBox(Vector3 position, float& interpolation, bool isLod, bool isFarClip,
        const TimeCycleBox* ignored) const;
    void SetConstantParametersForPostFx(const TimeCycleInputs& inputs);

    TimeCycleTables tables_{};
    ColourSet current_{};
    std::vector<TimeCycleBox> boxes_{};
    std::array<Vector3, 16> vectorToSun_{};
    std::array<PedShadowValues, 16> pedShadow_{};
    std::uint32_t storedValue_{};
    std::int32_t fogReduction_{};
    std::int32_t extraColour_{};
    std::int32_t extraColourWeather_{};
    bool extraColourOn_{};
    float extraColourInter_{};
    Rgba8 belowHorizonGrey_{};
    float brightnessAddedRed_{}, brightnessAddedGreen_{}, brightnessAddedBlue_{};
};

// CCustomBuildingRenderer::UpdateDayNightBalanceParam (0x5D7F80), checked against the executable.
SA_CORE_API float DayNightBalance(float minutesToday);

// The clock-to-float forms the executable inlines: minutes in DayNightBalance and the
// sun angle (0x5D7F81, 0x560A26), hours in CalcColoursForPoint (0x5604C8).
SA_CORE_API float ClockMinutesToday(std::uint8_t hours, std::uint8_t minutes, std::uint16_t seconds);
SA_CORE_API float ClockHoursToday(std::uint8_t hours, std::uint8_t minutes, std::uint16_t seconds);

// Colour under the sea horizon in CClouds::RenderSkyPolys: the timecycle grey
// moves towards the sky bottom as the camera rises or fog (CWeather::Foggyness) grows.
SA_CORE_API Rgba8 SkyBelowHorizon(const TimeCycle& cycle, float cameraZ, float foggyness);

}

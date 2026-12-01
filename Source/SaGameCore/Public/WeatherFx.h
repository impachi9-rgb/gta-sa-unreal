#pragma once

// The visible weather of gta_sa.exe 1.0 US (docs/notes/weather-fx.ru.md): the rain streaks
// (CWeather::RenderRainStreaks), the rain splashes, rain haze and sandstorm particles
// (CWeather::AddRain, AddSandStormParticles), the rain grain of CPostEffects::Render, the
// heat haze (CPostEffects::HeatHazeFXInit, HeatHazeFX), the moving fog of San Fierro
// (CClouds::MovingFog_*) and the corona reflections on wet roads (CCoronas::RenderReflections).
// Each class keeps the executable's globals of one effect and returns what it drew: line
// vertices, particles, quads or sprites. The host feeds the world and draws them.

#include "SaCoreExport.h"
#include "Coronas.h"
#include "TimeCycle.h"
#include "VehicleFx.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace sa::weatherfx {

// _ftol (0x821B40): truncation towards zero.
inline std::int32_t Ftol(float value) { return static_cast<std::int32_t>(value); }

// CGeneral::GetRandomNumberInRange(int, int) (0x407180):
// ftol(float(rand() & 0xFFFF) * (1 / 32768) * (max - min)) + min.
SA_CORE_API std::int32_t RandomInt(CrtRandom& random, std::int32_t min, std::int32_t max);

// --- CWeather::RenderRainStreaks (0x72AF70) -----------------------------------------------------

struct RainStreakInputs {
    bool codePaused{};             // CTimer::m_CodePause (0xB7CB48)
    float rain{};                  // CWeather::Rain
    std::int32_t fogReduction{};   // CTimeCycle::m_FogReduction (0xB79E48)
    bool camNoRain{}, playerNoRain{};
    float underWaterness{};        // CWeather::UnderWaterness
    std::int32_t currArea{};       // CGame::currArea
    Vector3 cameraPosition{};      // TheCamera's placeable position
    Vector3 cameraForward{};       // TheCamera.m_mCameraMatrix forward (0xB6F9AC)
    float wind{};                  // CWeather::Wind
    Vector3 windDir{};             // CWeather::WindDir
};

// One end of a streak: a line list, two vertices a streak, colour 210, 210, 230 and alpha.
struct LineVertex {
    Vector3 position{};
    std::uint8_t red{}, green{}, blue{}, alpha{};
};

class SA_CORE_API RainStreaks {
public:
    static constexpr int kCount = 32;

    // One call of the executable's per-frame function: the streak strength steps towards the
    // rain, then, when it rains where the camera is, the 32 streaks move and are drawn.
    void Render(const RainStreakInputs& in, CrtRandom& random, std::vector<LineVertex>& out);

    std::uint32_t currentStrength{};   // CWeather::CurrentRainParticleStrength (0xC812B0)
    bool allocated{};                  // the four arrays at 0xC81420.. exist
    std::array<std::int32_t, kCount> x{}, y{}, z{};   // 0xC81420, 0xC8141C, 0xC81418
    std::array<std::uint8_t, kCount> strength{};      // 0xC81414
};

// --- CWeather::AddRain (0x72A9A0), AddSandStormParticles (0x72A820) ----------------------------

struct RainInputs {
    bool camNoRain{}, playerNoRain{};
    float underWaterness{};
    std::int32_t currArea{};
    bool playerExists{true};
    std::int32_t playerAreaCode{};         // FindPlayerPed()->m_nAreaCode (+0x2F)
    Vector3 cameraPosition{};
    Vector3 cameraForward{};               // m_mCameraMatrix forward
    float cameraOrientation{};             // TheCamera.m_fOrientation (0xB6F178)
    bool lookingLRBFirstPerson{};          // CCamera::GetLookingLRBFirstPerson (0x50AE60)
    bool playerVehicleHasRoof{};           // FindPlayerVehicle() && CVehicle::CarHasRoof (0x6D25D0)
    float rain{};
    float wind{};
    Vector3 windDir{};
    // CWorld::ProcessVerticalLine(origin, zEnd, ..., buildings, dummies): true and the hit z.
    std::function<bool(const Vector3& origin, float zEnd, float& hitZ)> verticalLine;
};

class SA_CORE_API Rain {
public:
    // The particles of g_fx.m_Splash and m_Sand2 the executable adds, in its order.
    void Add(const RainInputs& in, CrtRandom& random, std::vector<vehfx::Particle>& out);
    static void AddSandStormParticles(const RainInputs& in, CrtRandom& random, std::vector<vehfx::Particle>& out);

    std::int32_t rainedRecently{};          // 0xC81328
    std::int32_t streamAfterRainTimer{800}; // CWeather::StreamAfterRainTimer (0x8D5EAC)
    float hazeAlpha{};                      // 0xC81410
};

// --- The rain grain of CPostEffects (0x7046A0 Update, 0x704FBB in Render) ----------------------

struct RainGrainInputs {
    float rain{};
    bool camNoRain{}, playerNoRain{};
    float underWaterness{};
    std::int32_t currArea{};
    float cameraZ{};
};

class SA_CORE_API RainGrain {
public:
    // CPostEffects::Update: m_bRainEnable = Rain > 0.
    void Update(float rain) { rainEnable = 0.0f < rain; }
    // CPostEffects::Render's rain block: the counter steps towards Rain * 128 and, where it
    // rains on the camera, CPostEffects::Grain(counter / 4, true) is drawn. -1: no grain.
    std::int32_t Render(const RainGrainInputs& in);

    bool rainEnable{};        // CPostEffects::m_bRainEnable (0xC402D1)
    std::int32_t counter{};   // 0xC40328
};

// --- CPostEffects::HeatHazeFXInit (0x701450) and HeatHazeFX (0x701780) -------------------------

// One quad of the frame copy: where it is drawn (pixels) and where it samples (0..1).
struct HeatHazeQuad {
    float x0{}, y0{}, x1{}, y1{};      // screen rectangle, x1 = x0 + render size
    float u0{}, v0{}, u1{}, v1{};      // texture rectangle of the copied frame
};

struct HeatHazeFrame {
    std::uint8_t alpha{};              // vertex alpha of every quad (colour white)
    std::vector<HeatHazeQuad> quads;   // in drawing order, source alpha over inverse source alpha
};

// Which call CPostEffects::Render makes (0x705080..0x70511E).
struct HeatHazeCall {
    bool call{};
    float intensity{};
    bool alphaMaskMode{};
};

struct HeatHazeRenderInputs {
    bool scriptHeatHaze{};            // CPostEffects::m_bHeatHazeFX (0xC402BA)
    float heatHaze{};                 // CWeather::HeatHaze
    float heatHazeFxControl{};        // CWeather::HeatHazeFXControl
    bool fxHeatHaze{};                // 0xA9AF38: an FX heat haze emitter drew this frame
    float underWaterness{};
    float waterFxStartUnderWaterness{std::bit_cast<float>(0x3F08F5C3u)}; // 0x8D514C: 0.535
};
SA_CORE_API HeatHazeCall SelectHeatHaze(const HeatHazeRenderInputs& in);

class SA_CORE_API HeatHaze {
public:
    static constexpr int kParticles = 180;

    // HeatHazeFX(intensity, alphaMaskMode) for a frame of width x height pixels (the frame copy
    // raster). The alpha mask mode (the FX emitters' heat haze) is not ported: the call clears
    // the flag and draws the normal particles. timeStep: CTimer::ms_fTimeStep.
    void Render(float intensity, std::int32_t width, std::int32_t height, float timeStep, CrtRandom& random,
                HeatHazeFrame& out);
    // HeatHazeFXInit for the current type.
    void Init(std::int32_t width, std::int32_t height, CrtRandom& random);

    std::int32_t type{};                   // m_HeatHazeFXType (0xC402BC)
    std::int32_t typeLast{-1};             // m_HeatHazeFXTypeLast (0x8D50E4)
    std::int32_t intensity{150};           // m_HeatHazeFXIntensity (0x8D50E8)
    std::int32_t randomShift{};            // 0xC402C0
    std::int32_t speedMin{6}, speedMax{10}; // 0x8D50EC, 0x8D50F0
    std::int32_t scanSizeX{}, scanSizeY{}, renderSizeX{}, renderSizeY{}; // 0xC40304..0xC40310
    std::array<std::int32_t, kParticles> hpX{}, hpY{}, hpS{};  // 0xC3FE08, 0xC3FB38, 0xC3F868
};

// --- CClouds::MovingFog (0x713660 .. 0x716C90) ---------------------------------------------------

struct MovingFogInputs {
    float foggynessSf{};               // CWeather::Foggyness_SF (0xC812FC)
    std::int32_t currArea{};
    std::int32_t playerAreaCode{};
    float timeStep{1.0f};
    bool camNoRain{}, playerNoRain{};
    float underWaterness{};
    float waterFxStartUnderWaterness{std::bit_cast<float>(0x3F08F5C3u)};
    Vector3 cameraPosition{};
    Vector3 cameraRight{}, cameraUp{}; // TheCamera's placeable matrix right and up
    std::uint16_t skyBottomRed{}, skyBottomGreen{}, skyBottomBlue{}; // CTimeCycle::m_CurrentColours
};

// A fog quad: corners 0..3 with UVs (0,0), (1,0), (1,1), (0,1), triangles 0-1-2 and 0-2-3,
// texture cloudmasked, colour sky bottom + 132 and alpha.
struct FogQuad {
    std::array<Vector3, 4> corners{};
    std::uint8_t red{}, green{}, blue{}, alpha{};
};

class SA_CORE_API MovingFog {
public:
    static constexpr int kSlots = 350;

    MovingFog() { Init(); }
    void Init();                       // CClouds::MovingFogInit (0x713660)
    // CClouds::MovingFogRender: the quads, then MovingFog_Update (0x716B10) as the executable
    // calls it at the end of the render.
    void Render(const MovingFogInputs& in, CrtRandom& random, std::vector<FogQuad>& out);
    void Update(const MovingFogInputs& in, CrtRandom& random);
    void Create(const Vector3& position, CrtRandom& random);

    float fxIntensity{1.0f};           // CurrentFogIntensity (0x8D5798)
    Vector3 wind{};                    // ms_mf.m_vecWind (0xC6E388)
    std::array<bool, kSlots> used{};   // 0xC6C158
    std::array<Vector3, kSlots> position{}; // 0xC6C2B8
    std::array<float, kSlots> size{};       // 0xC6D320
    std::array<float, kSlots> intensity{};  // 0xC6D898
    std::array<float, kSlots> maxIntensity{}; // 0xC6DE10
    std::array<float, kSlots> speed{};      // 0xC6E394
};

// --- CCoronas::RenderReflections (0x6FB630) ------------------------------------------------------

struct ReflectionInputs {
    float wetRoads{};                  // CWeather::WetRoads
    std::uint32_t frameCounter{};      // CTimer::m_FrameCounter
    Vector3 cameraPosition{};
    float nearClipPlane{};             // RwCamera near plane (+0x80): the sprite's recipZ = 1 / near
    // CWorld::ProcessVerticalLine(point, -1000, buildings, dummies): true and the hit z.
    std::function<bool(const Vector3& origin, float zEnd, float& hitZ)> verticalLine;
    // The corona's world position (attached coronas through their entity's matrix).
    std::function<Vector3(const coronas::Corona&)> worldPosition;
    coronas::CalcScreenCoorsFn calcScreen;
};

// CSprite::RenderBufferedOneXLUSprite (texture coronareflect, additive, no depth test).
struct ReflectionSprite {
    std::int32_t slot{};
    float x{}, y{}, z{};
    float halfWidth{}, halfHeight{};
    std::uint8_t red{}, green{}, blue{};
    std::int16_t intensity{0x80};
    float recipZ{};
};

// Updates hasValidHeightAboveGround and heightAboveGround of the coronas as the executable does.
SA_CORE_API void RenderReflections(std::array<coronas::Corona, 64>& coronas, const ReflectionInputs& in,
                                   std::vector<ReflectionSprite>& out);

}

#pragma once

// The sky of gta_sa.exe 1.0 US beyond the gradient (docs/notes/sky.ru.md): CClouds::Update and
// CClouds::Render (the moon and its phase mask, the night stars, the low clouds, the rainbow and
// the shooting star), CClouds::RenderBottomFromHeight (the bottoms of the fluffy clouds when the
// camera is high), the volumetric clouds (CClouds::VolumetricClouds*) and the birds (CBirds).
// Each class keeps the executable's globals of one part and returns what the executable hands to
// CSprite and RwIm3D: sprites in screen pixels, vertices in the world. The host feeds the world
// and draws them.

#include "SaCoreExport.h"
#include "Coronas.h"
#include "TimeCycle.h"
#include "WaterLevel.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace sa::sky {

// _ftol (0x821B40): truncation towards zero.
inline std::int32_t Ftol(float value) { return static_cast<std::int32_t>(value); }

using coronas::ScreenPoint;

// The textures the sky draws with (CClouds::Init 0x7138D0, gpCoronaTexture 0xC3E000).
enum class SkyTexture : std::uint8_t {
    None,         // no raster (the moon's first pass, the shooting star)
    CoronaStar,   // gpCoronaTexture[0], coronastar
    CoronaMoon,   // gpCoronaTexture[2], coronamoon
    MoonMask,     // gpMoonMask, lunar / lunarm
    Cloud1,       // gpCloudTex, cloud1
    CloudMasked,  // gpCloudMaskTex, cloudmasked
    CloudHigh,    // ms_vc.texture, cloudhigh / cloudhighm
};

// Source and destination blend of a draw (RenderWare's rwBLEND values by name).
enum class SkyBlend : std::uint8_t {
    OneOne,                  // ONE, ONE
    SrcAlphaOne,             // SRCALPHA, ONE
    DestAlphaOne,            // DESTALPHA, ONE (the moon over its mask)
    SrcAlphaInvSrcAlpha,     // SRCALPHA, INVSRCALPHA
};

// One call of CSprite::RenderOneXLUSprite (0x70D000), RenderBufferedOneXLUSprite (0x70E4A0) or
// RenderBufferedOneXLUSprite_Rotate_Dimension (0x70EAB0) with the executable's arguments: the
// screen centre and depth, the half extents in pixels, colour, intensity (the colour is
// colour * intensity >> 8), 1 / z, rotation and alpha.
struct SkySprite {
    enum class Call : std::uint8_t { OneXlu, Buffered, BufferedRotateDimension };
    Call call{};
    SkyTexture texture{};
    SkyBlend blend{};
    float x{}, y{}, z{};
    float halfWidth{}, halfHeight{};
    std::uint8_t red{}, green{}, blue{};
    std::int16_t intensity{};
    float recipZ{};
    float rotation{};
    std::uint8_t alpha{};
    // Not in the executable: how the sprite follows CSprite::CalcScreenCoors, for the host to
    // place it again from another camera. The point given to CalcScreenCoors (world), its half
    // extents as factors of the w and h it returned, and the centre's offset as factors of w
    // (x) and h (y).
    Vector3 point{};
    float widthFactor{}, heightFactor{};
    float offsetXFactor{}, offsetYFactor{};
};

// A vertex handed to RwIm3DTransform: world position, colour and texture coordinates.
struct SkyVertex {
    Vector3 position{};
    std::uint8_t red{}, green{}, blue{}, alpha{};
    float u{}, v{};
};

// One RwIm3D draw: a line list or a triangle list of indexed vertices.
struct SkyMesh {
    enum class Primitive : std::uint8_t { LineList, TriList };
    Primitive primitive{};
    SkyTexture texture{};
    SkyBlend blend{};
    bool zTest{};
    std::vector<SkyVertex> vertices;
    std::vector<std::uint16_t> indices;
};

// The camera as TheCamera's matrix gives it (m_matrix: right, forward, up, position).
struct SkyCamera {
    Vector3 position{};
    Vector3 right{1.f, 0.f, 0.f};
    Vector3 forward{0.f, 1.f, 0.f};
    Vector3 up{0.f, 0.f, 1.f};
    bool hasMatrix{true};   // TheCamera.m_matrix is set (always in game)
};

// TheCamera.GetRoll as CClouds::Render computes it (0x7140E2): atan2(right.z, |right.xy|), the
// length negated when up.z < 0; 0 without a matrix.
SA_CORE_API float CameraRoll(const SkyCamera& camera);

// --- CClouds::Update (0x712FF0) and CClouds::Render (0x713950) ----------------------------------

struct CloudsInputs {
    SkyCamera camera{};
    bool canSeeOutside{true};         // CGame::CanSeeOutSideFromCurrArea (0x53C4A0)
    // CClock.
    std::uint8_t hours{12};           // ms_nGameClockHours (0xB70153)
    std::uint8_t minutes{};           // ms_nGameClockMinutes (0xB70152)
    std::uint16_t seconds{};          // ms_nGameClockSeconds (0xB70150)
    std::uint8_t days{1};             // ms_nGameClockDays (0xB70154)
    std::uint32_t timeInMilliseconds{}; // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    // CWeather.
    float cloudCoverage{};            // 0xC81304
    float foggyness{};                // 0xC81300
    float extraSunnyness{};           // 0xC812F8
    float rainbow{};                  // 0xC812E4
    std::int16_t oldWeatherType{};    // 0xC81320
    std::int16_t newWeatherType{};    // 0xC8131C
    // CTimeCycle::m_CurrentColours.
    std::uint16_t lowCloudsRed{}, lowCloudsGreen{}, lowCloudsBlue{};
    std::int32_t moonSize{3};         // CCoronas::MoonSize (0x8D4B60)
    float farClipZ{800.f};            // CDraw::ms_fFarClipZ (0xC3EF9C)
};

class SA_CORE_API Clouds {
public:
    // CClouds::Update: cameraOrientation is TheCamera.m_fOrientation, wind CWeather::Wind,
    // timeStep CTimer::ms_fTimeStep.
    void Update(float cameraOrientation, float wind, float timeStep);
    // CClouds::Render. calcScreen is CSprite::CalcScreenCoors(point, out, w, h, false, true).
    // Returns the sprites in the executable's order and the shooting star's line list.
    // random: the game's rand (the stars' twinkle).
    void Render(const CloudsInputs& in, const coronas::CalcScreenCoorsFn& calcScreen, CrtRandom& random,
                std::vector<SkySprite>& sprites, std::vector<SkyMesh>& meshes);

    float cloudRotation{};              // CClouds::CloudRotation (0xC6AA70)
    std::int32_t individualRotation{};  // CClouds::IndividualRotation (0xC6AA6C)
    float cameraRoll{};                 // CClouds::ms_cameraRoll (0xC6AA64)
    bool sunBlockedByClouds{};          // CCoronas::SunBlockedByClouds (0xC3E030): Render clears it
};

// --- CClouds::RenderBottomFromHeight (0x7154B0) ---------------------------------------------------

struct BottomInputs {
    Vector3 cameraPosition{};
    float timeStep{1.f};
    float wind{};                     // CWeather::Wind
    std::uint16_t fluffyBottomRed{}, fluffyBottomGreen{}, fluffyBottomBlue{}; // m_CurrentColours
    float cloudAlpha{};               // m_CurrentColours.m_fCloudAlpha (0xB7C538)
};

class SA_CORE_API CloudBottoms {
public:
    // The cloud layer above the camera as one indexed triangle list (cloudmasked) and the
    // cloud puffs as buffered sprites.
    void Render(const BottomInputs& in, const coronas::CalcScreenCoorsFn& calcScreen, std::vector<SkySprite>& sprites,
                std::vector<SkyMesh>& meshes);

    float windShift{};                  // 0xC6E954
};

// --- The volumetric clouds (0x7131C0 .. 0x716B01) --------------------------------------------------

struct VolumetricInputs {
    bool canSeeOutsideArea{true};      // CGame::currArea == 0 (0xB72914)
    bool playerInArea0{true};          // FindPlayerPed()->m_nAreaCode == 0
    std::int32_t fxQuality{2};         // Fx_c::GetFxQuality: 0 low, 1 medium, 2 high, 3 very high
    float farClipPlane{800.f};         // Scene.m_pRwCamera's far plane
    Vector3 cameraPosition{};
    Vector3 cameraForward{0.f, 1.f, 0.f}; // TheCamera.m_mCameraMatrix forward (0xB6F9AC)
    float timeStep{1.f};
    Vector3 windDir{};                 // CWeather::WindDir
    Vector3 playerCoors{};             // FindPlayerCoors
    bool playerInVehicle{};            // FindPlayerVehicle
    Vector3 vehiclePosition{}, vehicleForward{};
    // m_CurrentColours sky top and bottom.
    std::uint16_t skyTopRed{}, skyTopGreen{}, skyTopBlue{};
    std::uint16_t skyBottomRed{}, skyBottomGreen{}, skyBottomBlue{};
};

class SA_CORE_API VolumetricClouds {
public:
    static constexpr int kMax = 180;

    VolumetricClouds() { Init(); }
    void Init();                       // CClouds::VolumetricCloudsInit (0x7131C0)
    // CClouds::VolumetricCloudsRender (0x716380), with VolumetricClouds_Create (0x715F40).
    void Render(const VolumetricInputs& in, CrtRandom& random, std::vector<SkyMesh>& meshes);
    // VolumetricClouds_Create(posn); with no position (the executable's nullptr) the whole
    // pool around the camera.
    void Create(const Vector3* position, const Vector3& cameraPosition, CrtRandom& random);

    float density{1.f};                // m_fVolumetricCloudDensity (0x8D5388)
    bool heightSwitch{true};           // m_bVolumetricCloudHeightSwitch (0x8D538C)
    float windMoveFactor{0.1f};        // m_fVolumetricCloudWindMoveFactor (0x8D5390)
    float maxDistance{};               // m_fVolumetricCloudMaxDistance (0xC6AA58)
    std::int32_t usedNum{};            // m_VolumetricCloudsUsedNum (0xC6AA5C)
    float fader{};                     // gfVolumetricCloudFader (0xC6E970)
    Vector3 cameraCoors{}, playerCoors{}; // gVecCameraCoors (0xC6E964), gVecPlayerCoors (0xC6E958)
    std::array<bool, kMax> used{};     // ms_vc.bUsed (0xC6AAB0)
    std::array<bool, kMax> justCreated{}; // 0xC6AB64
    std::array<Vector3, kMax> position{}; // 0xC6AC18
    std::array<Vector3, kMax> size{};  // 0xC6B488
    std::array<std::int32_t, kMax> alpha{}; // 0xC6BCF8
    std::array<Vector3, 3> quadNormal{}; // 0xC6BFCC
    std::array<float, 18> modelX{}, modelY{}, modelZ{}, modelU{}, modelV{}; // 0xC6BFF0 ..
};

// --- CWaterLevel::FindNearestWaterAndItsFlow (0x6E9D70) ---------------------------------------------

// TheCamera.m_fDistanceToWater (0xB6F10C) and the level beside it (0xB6F110): the 2D distance from
// (x, y) to the nearest water quad with waves at one of its corners, and that quad's first corner
// height. Outside -3000 .. 3000 both are 0. CWaterLevel::PreRenderWater calls it on the frames
// with (m_FrameCounter & 31) == 29. The flow the function also sets (m_CurrentDesiredFlow) is not
// ported (docs/notes/water.ru.md).
struct NearestWater {
    float distance{};
    float level{};
};
SA_CORE_API NearestWater FindNearestWater(const WaterLevel& water, float x, float y);

// --- CBirds (0x711EC0 .. 0x712E40) -------------------------------------------------------------------

struct Bird {
    Vector3 position{};
    Vector3 currentVelocity{};
    Vector3 targetVelocity{};
    float angle{};
    std::uint32_t updateAfterMs{};
    std::uint32_t wingStillness{};
    float size{};
    float maxBirdDistance{};
    std::uint8_t mode{};               // 1: drawn and moved, 2: drawn only
    std::uint8_t bodyRed{}, bodyGreen{}, bodyBlue{};
    std::uint8_t wingsRed{}, wingsGreen{}, wingsBlue{};
    bool created{};
    bool mustDoCurves{};
};

struct BirdsInputs {
    Vector3 cameraPosition{};
    Vector3 cameraForward{0.f, 1.f, 0.f}; // TheCamera.m_mCameraMatrix forward (0xB6F9AC)
    std::int32_t currArea{};
    std::uint8_t hours{12};
    std::uint32_t frameCounter{};      // CTimer::m_FrameCounter
    std::uint32_t timeInMilliseconds{};
    float timeStep{1.f};
    float distanceToWater{};           // TheCamera.m_fDistanceToWater (0xB6F10C)
    WeatherRegion weatherRegion{};     // CWeather::WeatherRegion (0xC81314)
    // CWaterLevel::GetWaterLevelNoWaves(x, y, z, &level, nullptr, nullptr).
    std::function<bool(float x, float y, float z, float& level)> waterLevel;
    // CWorld::GetIsLineOfSightClear(from, to, buildings only).
    std::function<bool(const Vector3& from, const Vector3& to)> lineOfSightClear;
};

class SA_CORE_API Birds {
public:
    static constexpr int kMax = 6;

    void Init();                       // CBirds::Init (0x711EC0)
    void Update(const BirdsInputs& in, CrtRandom& random);  // CBirds::Update (0x712330)
    // CBirds::CreateNumberOfBirds (0x711EF0): biome 0 water, 1 desert, 2 normal.
    void CreateNumberOfBirds(Vector3 start, Vector3 target, std::int32_t count, std::int32_t biome, bool checkObstacles,
                             const BirdsInputs& in, CrtRandom& random);
    // CBirds::Render (0x712810): one triangle list (cloudmasked). birdOf: the bird each vertex
    // belongs to, for the host's interpolation.
    void Render(const BirdsInputs& in, const coronas::CalcScreenCoorsFn& calcScreen, std::vector<SkyMesh>& meshes,
                std::vector<std::int32_t>* birdOf = nullptr) const;
    // CBirds::HandleGunShot (0x712E40).
    void HandleGunShot(const Vector3& a, const Vector3& b);

    std::array<Bird, kMax> birds{};    // aBirds (0xC6A8B0)
    std::uint32_t numberOfBirds{};     // uiNumberOfBirds (0xC6A8A4)
    bool hasBirdBeenShot{};            // bHasBirdBeenShot (0xC6A8A0)
    Vector3 birdShotAt{};              // vecBirdShotAt (0xC6AA48)
};

}

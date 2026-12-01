#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// CCoronas and CRegisteredCorona of gta_sa.exe 1.0 US (docs/notes/lights.ru.md): the light
// sprites of the sun, the street lamps and the vehicle lights. The executable keeps a pointer
// to an RwTexture and to the entity a corona is attached to; the port keeps a texture index
// (CoronaTexture or a host-defined index for a 2dfx light's own texture, -1 for none) and an
// entity handle (-1 for none) that the host resolves.
namespace sa::coronas {

constexpr std::int32_t kMaxCoronas = 64; // MAX_NUM_CORONAS

// gpCoronaTexture (0xC3E000), read from particle.txd by CCoronas::Init (0x6FAA70) with the
// names at 0x8D4950; the slots without a name stay null.
enum CoronaTexture : std::int32_t {
    kTextureNone = -1,
    kShinyStar = 0,     // coronastar
    kHeadlight = 1,     // coronastar
    kMoon = 2,          // coronamoon
    kReflection = 3,    // coronareflect (with the mask coronareflectm)
    kHeadlightLine = 4, // coronaheadlightline
    kRing = 9,          // coronaringb
};

enum FlareType : std::uint8_t { kFlareNone = 0, kFlareSun = 1, kFlareHeadlights = 2 };

// CRegisteredCorona (0x3C bytes at 0xC3E058).
struct Corona {
    Vector3 position{};               // +0x00; model space of the attached entity
    std::uint32_t id{};               // +0x0C; 0 = free
    std::int32_t texture{kTextureNone}; // +0x10
    float size{};                     // +0x14
    float angle{};                    // +0x18
    float farClip{};                  // +0x1C
    float nearClip{};                 // +0x20 (the pull towards the camera)
    float heightAboveGround{};        // +0x24
    float fadeSpeed{};                // +0x28
    std::uint8_t red{}, green{}, blue{}, intensity{}; // +0x2C
    std::uint8_t fadedIntensity{};    // +0x30
    bool registeredThisFrame{};       // +0x31
    std::uint8_t flareType{};         // +0x32
    std::uint8_t reflectionType{};    // +0x33
    bool checkObstacles{};            // +0x34 bit 0
    bool offScreen{};                 // +0x34 bit 1
    bool justCreated{};               // +0x35
    bool flashWhileFading{};          // +0x36 bit 0 (RegisterCorona's neonFade)
    bool onlyFromBelow{};             // +0x36 bit 1
    bool hasValidHeightAboveGround{}; // +0x36 bit 2
    bool drawWithWhiteCore{};         // +0x36 bit 3
    bool attached{};                  // +0x36 bit 4
    std::int32_t attachedTo{-1};      // +0x38 CEntity*, cleared when the entity goes
};

// The arguments of CCoronas::RegisterCorona (0x6FC180; 0x6FC580 takes a CoronaTexture).
struct CoronaRequest {
    std::uint32_t id{};
    std::int32_t attachTo{-1};
    std::uint8_t red{}, green{}, blue{}, intensity{};
    Vector3 position{};
    float size{};
    float range{};
    std::int32_t texture{kTextureNone};
    std::uint8_t flareType{};
    std::uint8_t reflectionType{};
    bool checkLos{};
    bool usesTrails{}; // stored nowhere
    float normalAngle{};
    bool neonFade{};
    float pullTowardsCamera{};
    bool fullBrightAtStart{};
    float fadeSpeed{};
    bool onlyFromBelow{};
    bool whiteCore{};
};

// Where the light code sends its corona calls: a Coronas (CoronasSink below) in the game, a
// recorder in the oracle comparison.
class CoronaSink {
public:
    virtual ~CoronaSink() = default;
    virtual void RegisterCorona(const CoronaRequest& request) = 0;
    virtual void UpdateCoronaCoors(std::uint32_t id, const Vector3& position, float range, float normalAngle) = 0;
};

// CCoronas::Update (0x6FADF0) inputs besides the camera position.
struct UpdateInputs {
    float timeStep{1.0f};       // CTimer::ms_fTimeStep
    Vector3 cameraPosition{};
    // The active CCam's m_bLookingLeft/Right/Behind and !CCamera::GetLookDirection.
    bool lookingLeft{}, lookingRight{}, lookingBehind{}, lookDirectionZero{};
};

// One corona drawn by CCoronas::Render (0x6FAEC0) through
// CSprite::RenderOneXLUSprite_Rotate_Aspect (0x70D490): screen centre in pixels, the half
// extents in pixels, the depth of the pulled point and the final vertex colour.
struct CoronaSprite {
    std::int32_t slot{};
    std::int32_t texture{};
    Vector3 point{};      // the pulled world point the sprite is centred on
    float x{}, y{}, z{};  // its screen coordinates (CSprite::CalcScreenCoors)
    float halfWidth{}, halfHeight{};
    float recipZ{};
    std::uint8_t red{}, green{}, blue{}, alpha{};
    bool zTest{true};
};

// A lens flare sprite of CSprite::RenderBufferedOneXLUSprite2D (0x70F440), screen pixels.
struct FlareSprite {
    std::int32_t slot{};
    float x{}, y{};
    float halfSize{};
    std::uint8_t red{}, green{}, blue{};
    std::int16_t intensity{};
};

// CSprite::CalcScreenCoors (0x70CE30) with both clip tests: false when the point is not
// between the near clip + 1 and the far clip.
struct ScreenPoint {
    bool ok{};
    float x{}, y{}, z{};
    float w{}, h{};
};
using CalcScreenCoorsFn = std::function<ScreenPoint(const Vector3&)>;

struct RenderInputs {
    Vector3 cameraPosition{};
    float rasterWidth{640.0f}, rasterHeight{448.0f};
    float foggyness{};            // CWeather::Foggyness (0xC81300)
    float farClipPlane{};         // the RwCamera far plane (+0x84)
    // SilentPatch's "PS2 sun" (nop at 0x6FB17C): a corona that checks obstacles is drawn
    // without the depth test. false is the executable (depth test on every sprite).
    bool silentPatchCoronaZTest{};
};

// CCoronas state: aCoronas, NumCoronas, LightsMult, bChangeBrightnessImmediately, the
// camera look of the last Update (0xC3EF58), SunBlockedByClouds and SunScreenX/Y.
class SA_CORE_API Coronas {
public:
    // CCoronas::RegisterCorona (0x6FC180). attachedMatrix is the entity's matrix when
    // attachTo is set (the range test uses the world point).
    void RegisterCorona(const CoronaRequest& request, const Vector3& cameraPosition, const Matrix* attachedMatrix);
    // CCoronas::UpdateCoronaCoors (0x6FC4D0).
    void UpdateCoronaCoors(std::uint32_t id, const Vector3& position, float range, float normalAngle,
        const Vector3& cameraPosition);
    // CCoronas::Update (0x6FADF0) with CRegisteredCorona::Update (0x6FABF0) for each corona.
    // entityExists answers whether an attached corona's entity still exists (the reference
    // the executable clears); lineOfSightClear is CWorld::GetIsLineOfSightClear from the
    // corona to the camera with buildings only.
    void Update(const UpdateInputs& inputs, const std::function<bool(std::int32_t)>& entityExists,
        const std::function<bool(const Vector3&, const Vector3&)>& lineOfSightClear);
    // CCoronas::Render (0x6FAEC0) as far as it computes: the sprites and the lens flares it
    // would draw. It writes the offScreen flags. worldPosition gives the drawn position of a
    // corona (CRegisteredCorona::GetPosition: the attached entity's matrix applied); rand is
    // the C library rand the flare colour variation draws; flareBlocked is
    // CWorld::ProcessLineOfSight from the corona to the camera against vehicles and peds.
    void Render(const RenderInputs& inputs, const CalcScreenCoorsFn& calcScreenCoors,
        const std::function<Vector3(const Corona&)>& worldPosition, const std::function<std::int32_t()>& rand,
        const std::function<bool(const Vector3&, const Vector3&)>& flareBlocked, std::vector<CoronaSprite>& sprites,
        std::vector<FlareSprite>& flares);

    std::array<Corona, kMaxCoronas> coronas{};
    std::uint32_t numCoronas{};              // 0xC3E038
    float lightsMult{1.0f};                  // 0x8D4B5C
    std::int32_t changeBrightnessImmediately{}; // 0xC3E034
    std::uint32_t lastCameraLook{};          // 0xC3EF58
    bool sunBlockedByClouds{};               // 0xC3E030
    float sunScreenX{}, sunScreenY{};        // 0xC3E028, 0xC3E02C
};

// A CoronaSink that registers into a Coronas, with the camera position and the matrices of the
// entities coronas attach to.
class SA_CORE_API CoronasSink final : public CoronaSink {
public:
    CoronasSink(Coronas& coronas, const Vector3& camera, std::function<const Matrix*(std::int32_t)> matrixOf)
        : coronas_(coronas), camera_(camera), matrixOf_(std::move(matrixOf)) {}
    void RegisterCorona(const CoronaRequest& request) override;
    void UpdateCoronaCoors(std::uint32_t id, const Vector3& position, float range, float normalAngle) override;

private:
    Coronas& coronas_;
    Vector3 camera_;
    std::function<const Matrix*(std::int32_t)> matrixOf_;
};

// The sun of CCoronas::DoSunAndMoon (0x6FC5A0), computed from the inputs it reads.
struct SunInputs {
    bool canSeeOutside{true};     // CGame::CanSeeOutSideFromCurrArea
    std::int32_t currArea{};      // CGame::currArea (0xB72914)
    Vector3 vectorToSun{};        // CTimeCycle::m_VectorToSun[m_CurrentStoredValue]
    float farClip{};              // CDraw::ms_fFarClipZ (0xC3EF9C)
    Vector3 cameraPosition{};
    std::uint16_t sunCoreRed{}, sunCoreGreen{}, sunCoreBlue{};       // m_CurrentColours +0x30
    std::uint16_t sunCoronaRed{}, sunCoronaGreen{}, sunCoronaBlue{}; // +0x36
    float sunSize{};              // +0x3C
    // SilentPatch 1.1.33.1's SunSizeHack: the sun at min(farClip, 1500) × 0.665 instead of
    // farClip × 0.95. false is the executable.
    bool silentPatchSunSize{};
};
// Registers corona 1 (the sun's core) and 2 (its corona, with the sun flare and a line of
// sight test) and sets SunScreenX/Y.
SA_CORE_API void DoSunAndMoon(Coronas& coronas, const SunInputs& inputs, const CalcScreenCoorsFn& calcScreenCoors);
SA_CORE_API SunInputs SunInputsFromTimeCycle(const TimeCycle& cycle);

// CSprite::CalcScreenCoors (0x70CE30) for a camera given by its world axes: RenderWare's
// view matrix maps the view window (viewWindowX = tan(FOV / 2), viewWindowY = viewWindowX /
// CDraw::ms_fAspectRatio) to the raster; w and h are the raster size over the depth scaled by
// 70 / CDraw::ms_fFOV. The host uses it; the oracle replaces it.
struct SpriteCamera {
    Vector3 position{};
    Vector3 right{1, 0, 0};
    Vector3 up{0, 0, 1};
    Vector3 forward{0, 1, 0};
    float viewWindowX{1.0f}, viewWindowY{0.75f};
    float fovDegrees{70.0f};   // CDraw::ms_fFOV (0x8D5038)
    float nearClip{0.1f};      // CDraw::ms_fNearClipZ (0xC3EFA0)
    float farClip{800.0f};     // CDraw::ms_fFarClipZ (0xC3EF9C)
    float rasterWidth{640.0f}, rasterHeight{448.0f};
};
SA_CORE_API ScreenPoint CalcScreenCoors(const SpriteCamera& camera, const Vector3& point);

}

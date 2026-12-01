#pragma once

#include "Blood.h"
#include "Collision.h"
#include "Coronas.h"
#include "EntityLights.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

// What a traffic light shows in gta_sa.exe 1.0 US (docs/notes/traffic-lights.ru.md):
// CTrafficLights::DisplayActualLight (0x49DAB0) called by CEntity::PreRender (0x535FA0) for the
// traffic light models, and the two effects it registers that are drawn after the world,
// CBrightLights (the lit lamp: 0x724770, 0x7241C0) and CShinyTexts (the pedestrian sign:
// 0x724B60, 0x724890). The phase of the car lights is LightForCars1/2 (CarAI.h), the
// pedestrians' LightForPeds (PedWander.h).
namespace sa::trafficlights {

// eTrafficLightsState.
enum LightState : std::uint8_t { kGreen = 0, kYellow = 1, kRed = 2, kOff = 3 };

// The ModelIndices DisplayActualLight and PreRender compare against (0x8CD4F4..0x8CD514), by
// the names CModelInfo's index table gives them.
enum class Model : std::uint8_t {
    None,
    TrafficLights,   // MI_TRAFFICLIGHTS "trafficlight1"
    Vertical,        // MI_TRAFFICLIGHTS_VERTICAL "MTraffic4"
    Miami,           // MI_TRAFFICLIGHTS_MIAMI "MTraffic1"
    Vegas,           // MI_TRAFFICLIGHTS_VEGAS "vgsstriptlights1"
    TwoVertical,     // MI_TRAFFICLIGHTS_TWOVERTICAL "MTraffic2"
    Lights3,         // MI_TRAFFICLIGHTS_3 "CJ_TRAFFIC_LIGHT3"
    Lights4,         // MI_TRAFFICLIGHTS_4 "CJ_TRAFFIC_LIGHT4"
    Lights5,         // MI_TRAFFICLIGHTS_5 "CJ_TRAFFIC_LIGHT5"
    Gay,             // MI_TRAFFICLIGHTS_GAY "GAY_TRAFFIC_LIGHT"
};

// The model a name stands for (case-insensitive), None for any other.
SA_CORE_API Model ModelFromName(std::string_view name);

// CTrafficLights::LightForCars1_Visual (0x49D350) and LightForCars2_Visual (0x49D3A0): during the
// Los Santos riots amber blinking with kOff every 1024 ms, otherwise LightForCars1/2.
SA_CORE_API std::uint8_t LightForCars1Visual(std::uint32_t timeInMs, bool laRiotsActiveHere, bool greenLights);
SA_CORE_API std::uint8_t LightForCars2Visual(std::uint32_t timeInMs, bool laRiotsActiveHere, bool greenLights);

// CTrafficLights::FindOrientationForTrafficLightType (0x49D520): the heading of the matrix's
// forward axis in degrees (GetATanOfXY times 57.295776, 0x859878).
SA_CORE_API float FindOrientationForTrafficLightType(const Matrix& matrix);
// CTrafficLights::FindTrafficLightTypeFromOrientation (0x49D4D0): 1 (LightForCars1) for headings
// in (60, 150) or (240, 330), otherwise 2.
SA_CORE_API std::int32_t FindTrafficLightTypeFromOrientation(float orientation);

// eBrightLightColor.
enum BrightLightColor : std::uint8_t {
    kBrightNone = 0,
    kBrightGreenBig = 1,
    kBrightYellowBig = 2,
    kBrightRedBig = 3,
    kBrightGreenSmall = 13,
    kBrightYellowSmall = 14,
    kBrightRedSmall = 15,
};

// A vertex handed to RwIm3DTransform (RxObjSpace3DVertex): the position, the prelit colour and
// the texture coordinates.
struct Im3dVertex {
    Vector3 position{};
    std::uint8_t red{}, green{}, blue{}, alpha{};
    float u{}, v{};
};

// The triangle lists one Render hands to RwIm3DRenderIndexedPrimitive, the indices into vertices.
struct Im3dList {
    std::vector<Im3dVertex> vertices;
    std::vector<std::uint16_t> indices;
};

// tBrightLight (0x38 bytes at 0xC7CB58).
struct BrightLight {
    Vector3 position{};
    Vector3 right{};   // +0x0C: RegisterOne's second vector (DisplayActualLight's entity up)
    Vector3 top{};     // +0x18: its third (the entity's right)
    Vector3 at{};
    float distanceToCamera{};
    std::uint8_t color{};
};

// CBrightLights: registered during PreRender, drawn by Render (in RenderEffects) and cleared.
// Render state: vertex alpha, depth write, SRCALPHA / INVSRCALPHA, no texture, no culling.
class SA_CORE_API BrightLights {
public:
    static constexpr std::size_t kMax = 32; // MAX_NUM_BRIGHTLIGHTS

    // CBrightLights::RegisterOne (0x724770): dropped for kBrightNone, when 32 are stored, or
    // farther than 60 m from the camera after dividing by CCamera::m_fLODDistMultiplier.
    void RegisterOne(const Vector3& position, const Vector3& right, const Vector3& top, const Vector3& at,
        std::uint8_t color, const Vector3& cameraPosition, float lodDistMultiplier);
    // CBrightLights::Render (0x7241C0): one rand() a light (the colour's flicker), the big lights
    // as a hexagon of six vertices, the small ones as an octagon; then the list is cleared.
    void Render(const std::function<std::int32_t()>& rand, Im3dList& out);

    std::vector<BrightLight> lights;
};

// CRegisteredShinyText (0x58 bytes at 0xC7D258).
struct ShinyText {
    Vector3 corners[4]{}; // AA, AB, BA, BB
    float u[4]{}, v[4]{};
    float distanceToCamera{};
    bool alwaysTrue{};
    std::uint8_t red{}, green{}, blue{};
};

// CShinyTexts: the pedestrian signs, drawn with gpHandManTex ("handman", particle.txd),
// ONE / ONE, no depth write, no culling.
class SA_CORE_API ShinyTexts {
public:
    static constexpr std::size_t kMax = 32;

    // CShinyTexts::RegisterOne (0x724B60): dropped when 32 are stored or the first corner is
    // farther than maxDistance; beyond half of it the colour fades to black.
    void RegisterOne(const Vector3& aa, const Vector3& ab, const Vector3& ba, const Vector3& bb, float u1, float v1,
        float u2, float v2, float u3, float v3, float u4, float v4, bool alwaysTrue, std::uint8_t red,
        std::uint8_t green, std::uint8_t blue, float maxDistance, const Vector3& cameraPosition);
    // CShinyTexts::Render (0x724890): a quad (0 1 2, 2 1 3) for each text with alwaysTrue == 1,
    // the colour opaque; then the list is cleared.
    void Render(Im3dList& out);

    std::vector<ShinyText> texts;
};

// gpShadowExplosionTex (0xC403F4, "shad_exp"): the texture of the light pool under the lights.
constexpr std::int32_t kShadowExplosionTexture = 2;

// One C2dEffect of the model: its position, its type (0 a light) and the light's colour.
struct Effect {
    Vector3 position{};
    std::uint8_t type{};
    std::uint8_t red{}, green{};
};

// The entity fields DisplayActualLight reads.
struct LightEntity {
    Matrix matrix{};
    bool renderDamaged{}; // CEntity::m_bRenderDamaged (+0x1C bit 9)
    Model model{Model::None};
};

// The globals DisplayActualLight reads.
struct DisplayInputs {
    std::uint32_t timeInMs{};          // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    bool laRiotsActiveHere{};          // CGameLogic::LaRiotsActiveHere (0x441C10)
    bool greenLights{};                // the green traffic lights cheat (0x96914E)
    Vector3 cameraPosition{};          // TheCamera's position
    Vector3 cameraForward{};           // TheCamera.m_mCameraMatrix forward (0xB6F9AC)
    float lodDistMultiplier{1.0f};     // CCamera::m_fLODDistMultiplier (0xB6F118)
    float spriteSize{};                // CTimeCycle::m_CurrentColours.m_fSpriteSize (0xB7C4E0)
    float spriteBrightness{};          // m_fSpriteBrightness (0xB7C4E4)
    float lightsOnGroundBrightness{};  // m_fLightsOnGroundBrightness (0xB7C4F8)
    float trafficLightsBrightness{};   // CWeather::TrafficLightsBrightness (0xC812A8)
};

// CTrafficLights::DisplayActualLight (0x49DAB0). effects are the model's 2dfx effects in their
// order (the centre is divided by all of them, lights or not). Corona ids are idBase + the
// effect's index, as the executable adds it to the entity's address; the light pool's id is
// shadowId (the entity's address). pointLights and shadows receive CPointLights::AddLight and
// CShadows::StoreStaticShadow calls; the coronas go to the sink and the lit lamps and
// pedestrian signs to brightLights and shinyTexts.
SA_CORE_API void DisplayActualLight(coronas::CoronaSink& coronas, const LightEntity& entity,
    std::span<const Effect> effects, const DisplayInputs& inputs, std::uint32_t idBase, std::uint64_t shadowId,
    BrightLights& brightLights, ShinyTexts& shinyTexts, std::vector<coronas::PointLightRequest>* pointLights,
    std::vector<StaticShadowStore>* shadows);

}

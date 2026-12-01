#pragma once

#include "Radar.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// C3dMarkers and C3dMarker of gta_sa.exe 1.0 US (docs/notes/markers.ru.md): the 3D markers the
// scripts, the radar and the entry exits place every frame (red cylinders of a locate, cones over
// blipped cars and peds, the contact point cylinders). The executable keeps an RpAtomic cloned
// from one of three models and attaches the marker's CMatrix to the clone's frame; the port keeps
// which model is drawn (MarkerModel) and the matrix itself, and the host draws the model.
namespace sa::markers3d {

constexpr std::int32_t kMaxMarkers = 32; // C3dMarkers::m_aMarkerArray (0xC7DD58, 0xA0 bytes each)

// e3dMarkerType.
enum MarkerType : std::uint16_t {
    kArrow = 0,
    kCylinder = 1,
    kTube = 2,
    kArrow2 = 3,
    kTorus = 4,
    kCone = 5,
    kConeNoCollision = 6,
    kNone = 0x101,
};

// The clump C3dMarker::AddMarker (0x722230) clones: m_pRpClumpArray (0xC7C6DC) as C3dMarkers::Init
// (0x724E40) fills it from particle.txd's models.
enum class MarkerModel : std::uint8_t { None, Diamond, Cylinder, Hoop };
SA_CORE_API MarkerModel ModelOfType(std::uint16_t type);
SA_CORE_API const char* ModelName(MarkerModel model); // "diamond_3", "cylinder", "hoop"

struct Matrix {
    Vector3 right{1.0f, 0.0f, 0.0f};
    Vector3 forward{0.0f, 1.0f, 0.0f};
    Vector3 up{0.0f, 0.0f, 1.0f};
    Vector3 pos{};
};

// C3dMarker (0xA0 bytes). Defaults are C3dMarkers::Init's.
struct Marker {
    Matrix matrix{{}, {}, {}, {}};       // +0x00 m_mat (zero until a clone is attached)
    MarkerModel model{MarkerModel::None}; // +0x48 m_pAtomic: which clone, None for null
    std::uint16_t type{kNone};           // +0x50
    bool isUsed{};                       // +0x52
    bool mustBeRenderedThisFrame{};      // +0x53
    std::uint32_t identifier{};          // +0x54
    std::uint8_t r{0xFF}, g{0xFF}, b{0xFF}, a{0xFF}; // +0x58
    std::uint16_t pulsePeriod{0x400};    // +0x5C
    std::int16_t rotateRate{5};          // +0x5E
    std::uint32_t startTime{};           // +0x60
    float pulseFraction{0.25f};          // +0x64
    float stdSize{1.0f};                 // +0x68
    float size{1.0f};                    // +0x6C
    float brightness{1.0f};              // +0x70
    float cameraRange{};                 // +0x74
    Vector3 normal{0.0f, 0.0f, 1.0f};    // +0x78
    std::int16_t lastMapReadX{30000};    // +0x84
    std::int16_t lastMapReadY{};         // +0x86
    float lastMapReadResultZ{};          // +0x88
    float roofHeight{65535.0f};          // +0x8C
    Vector3 lastPosition{};              // +0x90
    std::uint32_t onScreenTestTime{};    // +0x9C
};

// What the markers ask of the world. Each answers as the named function of the executable.
struct MarkerWorld {
    Vector3 playerCentre{};             // CWorld::FindPlayerCentreOfWorld(0)
    Vector3 cameraPosition{};           // TheCamera.GetPosition() (PlaceMarkerCone)
    std::uint32_t timeInMilliseconds{}; // CTimer::m_snTimeInMilliseconds
    float timeStep{1.0f};               // CTimer::ms_fTimeStep
    // The bounding sphere radius of each model's atomic (RpAtomic::boundingSphere.radius).
    std::function<float(MarkerModel)> modelRadius;
    // CWaterLevel::GetWaterLevelNoWaves (0x6E8580) with no wave outputs.
    std::function<bool(float x, float y, float z, float& level)> waterLevelNoWaves;
    // CColStore::HasCollisionLoaded(pos, area 0) (0x410CE0).
    std::function<bool(const Vector3& position)> collisionLoaded;
    // CWorld::FindGroundZFor3DCoord (0x5696C0): ground below (x, y, z); `found` its flag.
    std::function<float(float x, float y, float z, bool& found)> groundZFor3DCoord;
    // CWorld::ProcessLineOfSight (0x56BA00) over buildings only: the hit point's z.
    std::function<bool(const Vector3& from, const Vector3& to, float& hitZ)> lineOfSightBuildings;
};

struct Markers3d {
    std::array<Marker, kMaxMarkers> markers{};
    float pulseAngle{};          // 0xC7C700, advanced by Update (5 * time step)
    bool forceRender{};          // 0xC7C704 (C3dMarkers::ForceRender)
    std::uint32_t renderedCount{}; // 0xC7C6D8 m_NumActiveMarkers
    std::uint8_t lastRenderedAlpha{}; // 0x8D5E44, C3dMarker::Render's previous alpha
};

// One marker C3dMarkers::Render (0x725040) draws: C3dMarker::Render's scaled matrix and the
// material colour it sets. The host lights it as Light::SetBrightMarkerColours does: ambient 0.6,
// directional 1.0, and draws type 1 without back-face culling.
struct MarkerDraw {
    std::int32_t index{};
    std::uint16_t type{};
    MarkerModel model{};
    Matrix matrix; // rotation scaled by size (type 2 also by 1, 1, 20), translation
    std::uint8_t r{}, g{}, b{}, a{};
    bool cullNone{}; // rwRENDERSTATECULLMODE rwCULLMODECULLNONE
};

SA_CORE_API void Init(Markers3d& state); // C3dMarkers::Init (0x724E40), without the models

// C3dMarkers::PlaceMarker (0x725120). Returns the index used, or -1.
SA_CORE_API std::int32_t PlaceMarker(Markers3d& state, const MarkerWorld& world, std::uint32_t id,
                                     std::uint16_t type, Vector3& position, float size, std::uint8_t r,
                                     std::uint8_t g, std::uint8_t b, std::uint8_t a, std::uint16_t pulsePeriod,
                                     float pulseFraction, std::int16_t rotateRate, Vector3 normal, bool zCheck);
// C3dMarkers::PlaceMarkerSet (0x725BA0): one marker, alpha a / 3, rotating at 1, no normal.
SA_CORE_API void PlaceMarkerSet(Markers3d& state, const MarkerWorld& world, std::uint32_t id, std::uint16_t type,
                                Vector3& position, float size, std::uint8_t r, std::uint8_t g, std::uint8_t b,
                                std::uint8_t a, std::uint16_t pulsePeriod, float pulseFraction, std::int16_t rotateRate);
// C3dMarkers::PlaceMarkerCone (0x726D40).
SA_CORE_API void PlaceMarkerCone(Markers3d& state, const MarkerWorld& world, std::uint32_t id, Vector3& position,
                                 float size, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a,
                                 std::uint16_t pulsePeriod, float pulseFraction, std::int16_t rotateRate, bool trueCone);
// C3dMarkers::Update (0x7227B0).
SA_CORE_API void Update(Markers3d& state, float timeStep);
// C3dMarkers::Render (0x725040) without the user markers and direction arrows: frees the markers
// not placed since the last Update and lists the ones it draws. `sphereVisible` stands for
// TheCamera.IsSphereVisible(pos, 2.0).
SA_CORE_API std::vector<MarkerDraw> Render(Markers3d& state, const std::function<bool(const Vector3&)>& sphereVisible);
// Not in the executable (presentation of the fixed step, bugs 277 and 307): a marker's matrix as a
// frame between two steps draws it, `alpha` of the way from the previous step's draw to this
// one's. C3dMarkers::Update advances the cones' bob (pulseAngle) and PlaceMarker the cylinders'
// spin once per step; drawn as the step left them they move by steps at any frame rate above the
// step rate. The rows and translation are interpolated linearly; a matrix whose rows turned by
// more than 30 degrees or moved by more than 5 m since the previous step is a new marker and is
// drawn as this step left it.
SA_CORE_API Matrix MatrixBetweenSteps(const Matrix& previous, const Matrix& current, float alpha);

// CShadows::RenderIndicatorShadow (0x70CCB0) as CTheScripts::HighlightImportantArea (0x485E00)
// calls it for a locate: three red cylinders.
SA_CORE_API void RenderIndicatorShadow(Markers3d& state, const MarkerWorld& world, std::uint32_t id,
                                       const Vector3& position, float frontX, float sideY);
// CTheScripts::HighlightImportantArea (0x485E00). `groundZ` is CWorld::FindGroundZForCoord.
SA_CORE_API void HighlightImportantArea(Markers3d& state, const MarkerWorld& world, std::uint32_t id, float x1,
                                        float y1, float x2, float y2, float z,
                                        const std::function<float(float, float)>& groundZ);

// The entities CRadar::Draw3dMarkers (0x585BF0) reads for a blip.
struct BlipEntity {
    bool exists{};
    Vector3 position{};
    float colModelMaxZ{};      // the model's collision bounding box max.z (cars and objects)
    std::int32_t modelIndex{}; // cars: 0x229 uses 0.6 of the height
};
struct BlipMarkerWorld {
    bool playerOnMission{};    // CTheScripts::IsPlayerOnAMission (0x464D50)
    bool playerExists{};
    std::uint8_t playerAreaCode{}; // FindPlayerPed()->m_nAreaCode
    std::int32_t currentArea{};    // CGame::currArea (0xB72914)
    std::function<BlipEntity(std::uint8_t type, std::int32_t handle)> entity; // a char in a car answers the car
};
// CRadar::Draw3dMarkers (0x585BF0).
SA_CORE_API void Draw3dMarkers(Markers3d& state, const MarkerWorld& world,
                               const std::array<ui::RadarTrace, ui::kMaxRadarTraces>& traces, const BlipMarkerWorld& blips);

} // namespace sa::markers3d

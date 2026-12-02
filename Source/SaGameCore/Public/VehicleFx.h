// The vehicles' particles and skidmarks: CSkidmarks, CVehicle::AddSingleWheelParticles with
// AddWheelDirtAndWater and the Fx_c wheel and spark emitters, AddExhaustParticles,
// AddDamagedVehicleParticles and the part of CAutomobile::PreRender that calls them
// (docs/notes/vehicle-fx.ru.md). gta_sa.exe 1.0 US is the reference; gta-reversed (pinned
// afbc26d7) only names things.
#pragma once

#include "Collision.h"
#include "Fx.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace sa {

struct VehiclePhysicsState;
class SurfaceInfos;

namespace vehfx {

// CSkidmark (0x158 bytes): one strip of up to 15 parts after its start point.
struct Skidmark {
    std::array<Vector3, 16> position{};       // +0x000
    std::array<float, 16> partDirX{};         // +0x0C0: half the strip's width across, x
    std::array<float, 16> partDirY{};         // +0x100
    std::uint32_t id{};                       // +0x140: the vehicle's pointer plus the wheel
    std::uint32_t lastUpdate{};               // +0x144
    std::uint32_t fadeBegin{};                // +0x148
    std::uint32_t disappearAt{};              // +0x14C
    std::uint32_t type{};                     // +0x150: 0 default, 1 sandy, 2 muddy, 3 bloody
    std::int16_t numParts{};                  // +0x154
    std::uint8_t state{};                     // +0x156: 0 inactive, 1 just updated, 2 disappearing
    bool active{};                            // +0x157: registered this frame
};

// One vertex of CSkidmarks::Render's RwIm3D strip (RxObjSpace3DVertex: position, prelit
// colour, u, v).
struct SkidmarkVertex {
    Vector3 position{};
    std::array<std::uint8_t, 4> rgba{};
    float u{}, v{};
};

// CSkidmarks (m_aSkidmarks 0xC79AA8, 32 marks).
class SA_CORE_API Skidmarks {
public:
    static constexpr int kCount = 32;
    static constexpr int kParts = 16;

    void Clear();                             // 0x720590
    void Update(std::uint32_t timeInMilliseconds); // 0x7205C0, from CGame::Process
    // CSkidmarks::RegisterOne (0x720930): a new part for the mark of this id registered this
    // frame, or a new mark (a free one, else the oldest one not registered this frame whose
    // bounding sphere TheCamera.IsSphereVisible (0x420D40) does not see). bloodState is the
    // wheel's bloody flag: it is cleared when the mark ends or cannot start.
    void RegisterOne(std::uint32_t id, const Vector3& position, float dirX, float dirY, std::uint32_t type,
                     bool& bloodState, float length, std::uint32_t timeInMilliseconds,
                     const std::function<bool(const Vector3& centre, float radius)>& sphereVisible);
    // CSkidmarks::Render (0x720640) for one mark: 2 * (numParts + 1) vertices, the indices of
    // CSkidmarks::Init (0, 2, 1, 1, 2, 3 per part). dnBalance is
    // CCustomBuildingDNPipeline::m_fDNBalanceParam. False when the mark is not drawn.
    bool Strip(int index, std::uint32_t timeInMilliseconds, float dnBalance, std::vector<SkidmarkVertex>& out) const;

    std::array<Skidmark, kCount> marks{};
};

// The static systems of Fx_c (0xA9AE00), by their field: Fx_c::InitStaticSystems (0x49E660).
enum class StaticSystem : std::uint8_t {
    Blood, BoatSplash, Bubble, CarDebris, CollisionSmoke, GunShell, Sand, Sand2, SmokeHuge,
    SmokeII3Expand, Spark, Spark2, Splash, Wake, WaterSplash, WheelDirt, Glass,
};
// The effects.fxp name of a static system ("prt_smokeII_3_expand", ...).
SA_CORE_API std::string_view StaticSystemName(StaticSystem system);

// FxSystem_c::AddParticle (0x4AA440) of a static system: what the host hands to
// fx::Manager::AddParticle, which takes its own rand first.
struct Particle {
    StaticSystem system{};
    Vector3 position{}, velocity{};
    float timeSince{};
    fx::ParticleMult mult{};
    float rotZ{-1.0f};
    float brightness{1.0f};
    float lightMult{};
    bool local{};
};

// What the functions ask of the game, and the globals they read.
struct World {
    const SurfaceInfos* surfaces{};           // g_surfaceInfos
    Vector3 camera{};                         // TheCamera's position
    std::uint32_t timeInMilliseconds{};       // CTimer::m_snTimeInMilliseconds
    std::uint32_t frameCounter{};             // CTimer::m_FrameCounter
    float timeStep{1.0f};                     // CTimer::ms_fTimeStep
    float wetRoads{};                         // CWeather::WetRoads (0xC81308)
    float rain{};                             // CWeather::Rain (0xC81324)
    std::int32_t fxQuality{2};                // Fx_c::m_fxQuality
    bool playerVehicle{};                     // FindPlayerVehicle(-1, false) is not null
    bool camNoRain{}, playerNoRain{};         // CCullZones::CamNoRain / PlayerNoRain
    std::int32_t area{};                      // CGame::currArea (0xB72914)
    std::function<std::int32_t()> rand;       // CRT rand (0x821B1E), 0..0x7FFF
    std::function<void(const Particle&)> addParticle;
    // CWaterLevel::GetWaterLevel(x, y, z, &level, true, nullptr) (0x6EB690).
    std::function<bool(const Vector3& point, float& level)> waterLevel;
    // TheCamera.IsSphereVisible for CSkidmarks::RegisterOne's reuse.
    std::function<bool(const Vector3& centre, float radius)> sphereVisible;
    // m_pOverheatParticle: g_fxMan.CreateFxSystem(name, point, the clump's matrix, false)
    // (0x4A9BE0, the system follows the vehicle's matrix), Play, Kill, SetConstTime, SetVelAdd.
    std::function<std::int32_t(std::string_view name, const Vector3& point)> createSystem;
    std::function<void(std::int32_t)> play;
    std::function<void(std::int32_t)> kill;
    std::function<void(std::int32_t, bool, float)> setConstTime;
    std::function<void(std::int32_t, const Vector3&)> setVelAdd;
    Skidmarks* skidmarks{};
    // AddExhaustParticles' function static (0xC1CDB4, guard bit 0xC1CDB8): the backward speed
    // of the smoke of a car that does not drive forward, drawn once per process.
    bool exhaustFactorSet{};
    float exhaustFactor{};
    // Parts of the executable not ported (bit per kind, see Unported); the host logs them once.
    std::uint32_t unported{};
};

// Unported bits.
namespace Unported {
constexpr std::uint32_t kSparksAudio = 0x1;   // AudioEngine.ReportCollision of a burst wheel's sparks
constexpr std::uint32_t kMakeDirty = 0x2;     // CVehicle::MakeDirty (0x6D2BF0): the dirt level
constexpr std::uint32_t kSimpleWheels = 0x4;  // STATUS_SIMPLE wheel points from the wheel frames
}

// The model's data the functions read (CVehicleModelInfo and its m_pVehicleStruc).
struct Model {
    std::int32_t subClass{};                  // CVehicle::m_nVehicleSubClass (+0x594): 0 car, 2 quad, 4 plane, 9 bike, 10 BMX
    Vector3 exhaust{};                        // DUMMY_EXHAUST (struc +0x48)
    Vector3 exhaustSecondary{};               // DUMMY_EXHAUST_SECONDARY (struc +0x84)
    Vector3 engine{};                         // DUMMY_ENGINE (struc +0x54)
    float wheelSizeFront{1.0f}, wheelSizeRear{1.0f}; // +0x40, +0x44
    bool middleWheels{};                      // m_aCarNodes[CAR_WHEEL_RM] exists (six wheels)
};

// Per-vehicle fields only these functions use.
struct VehicleState {
    std::uint32_t id{};                       // the vehicle's identity for skidmarks (the exe's `this`)
    std::int32_t overheatSystem{-1};          // m_pOverheatParticle (+0x578)
    std::array<bool, 4> wheelBloody{};        // m_wheelSkidmarkBloodState (+0x820)
    std::uint8_t extra0{};                    // m_anExtras[0] (+0x438)
    bool driverIsPlayer{};                    // m_pDriver is FindPlayerPed(0) or (1)
    bool offscreen{};                         // CEntity bOffscreen (+0x1C & 0x20000)
    bool hasClump{true};                      // the RwObject whose frame matrix parents the smoke
};

// The vehicle as these functions see it: the physics state and the model.
struct Vehicle {
    VehiclePhysicsState& physics;
    const Model& model;
    VehicleState& state;
    Matrix matrix;                            // m_matrix, or a bike's m_mLeanMatrix for the exhaust
};

// CAutomobile::FindWheelWidth (0x6A6090).
SA_CORE_API float FindWheelWidth(const Vehicle& vehicle, bool rear);

// CVehicle::AddSingleWheelParticles (0x6DE880): sparks of a burst wheel, the wheel's dirt,
// dust, sand, grass, mud and water, tyre smoke while it spins or skids, and its skidmark.
// flags: 1 bloody, 2 muddy, 4 no skid smoke (WHEEL_PARTICLE_*).
SA_CORE_API void AddSingleWheelParticles(Vehicle& vehicle, std::uint32_t wheelState, std::uint32_t wheelStatus,
                                         float suspensionRatio, float speed, const ColPoint& colPoint,
                                         const Vector3& position, std::int32_t wheelIndex, std::uint32_t skidmarkType,
                                         bool& bloodState, std::uint32_t flags, World& world);
// CVehicle::AddWheelDirtAndWater (0x6D2D50): true when the caller may add its own smoke.
SA_CORE_API bool AddWheelDirtAndWater(Vehicle& vehicle, const ColPoint& colPoint, bool produceDrops, bool spinning,
                                      bool inWater, World& world);
// Fx_c::AddSparks (0x49F040).
SA_CORE_API void AddSparks(const Vector3& origin, const Vector3& direction, float force, std::int32_t amount,
                           const Vector3& across, std::uint8_t type, float spread, float life, World& world);
// CVehicle::AddExhaustParticles (0x6DE240).
SA_CORE_API void AddExhaustParticles(Vehicle& vehicle, World& world);
// CVehicle::AddDamagedVehicleParticles (0x6D2A80): the engine smoke between 250 and 650 health.
SA_CORE_API void AddDamagedVehicleParticles(Vehicle& vehicle, World& world);
// CAutomobile::PreRender (0x6AAB50) from the wheels' particles (0x6AB06E) to
// AddDamagedVehicleParticles (0x6AB34B), after the wheel positions of PreRender.
SA_CORE_API void AutomobilePreRenderParticles(Vehicle& vehicle, World& world);
// CVehicle::AddWaterSplashParticles (0x6DDF60): rain drops on the collision triangles of a car
// within 10 m of the camera (prt_splash).
SA_CORE_API void AddWaterSplashParticles(Vehicle& vehicle, World& world);
// CBike::PreRender's wheel loop (0x6BD1E2..0x6BD39B): AddSingleWheelParticles of the front and
// the rear wheel.
SA_CORE_API void BikeWheelParticles(Vehicle& vehicle, World& world);
// CBmx::PreRender's wheel loop (0x6C0962..0x6C0B10), its only particles and the BMX's skidmarks:
// the same loop as CBike's but with CBmx's "no skid smoke" flag (front wheel always, rear wheel
// while the rear wheel is fixed). CBmx::PreRender adds no exhaust and no damage smoke.
SA_CORE_API void BmxWheelParticles(Vehicle& vehicle, World& world);
// CBike::PreRender's particles: the two wheels' AddSingleWheelParticles (0x6BD1E2..0x6BD39B), then
// the exhaust while the engine runs below 130 km/h forwards (0x6BD3AD..0x6BD40A, no
// bDisableParticles test here) and AddDamagedVehicleParticles.
SA_CORE_API void BikePreRenderParticles(Vehicle& vehicle, World& world);

} // namespace vehfx
} // namespace sa

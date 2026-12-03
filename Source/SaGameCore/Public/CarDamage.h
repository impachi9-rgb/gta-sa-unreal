#pragma once

#include "ColModel.h"
#include "Collision.h"
#include "PedPhysics.h"
#include "SaCoreExport.h"
#include "StepRate.h"
#include "VehiclePhysics.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// Collision damage of an automobile as gta_sa.exe 1.0 US does it: CDamageManager (0x6C2040..),
// CDoor (0x6F4040..), CAutomobile::VehicleDamage (0x6A7650), SetBumperDamage / SetPanelDamage /
// SetDoorDamage (0x6B1350, 0x6B1480, 0x6B1600), ProcessSwingingDoor (0x6A9D70),
// RemoveBonnetInPedCollision (0x6AA200), ProcessCarOnFireAndExplode (0x6A7090),
// CVehicle::ProcessDelayedExplosion (0x6D1340) and CAutomobile::BlowUpCar (0x6B3780).
// What the exe hands to other systems (particles, flying components, audio, events, explosions)
// is listed in order in CarDamageEvents. docs/notes/car-damage.ru.md has the details.
namespace sa {

// eCarNodes: the frames of CAutomobile::m_aCarNodes (+0x648).
namespace CarNode {
inline constexpr std::int32_t kWheelLF = 5, kDoorRF = 8, kDoorRR = 9, kDoorLF = 10, kDoorLR = 11, kBumpFront = 12,
    kBumpRear = 13, kWingRF = 14, kWingLF = 15, kBonnet = 16, kBoot = 17, kWindscreen = 18, kCount = 25;
}

// tComponent: what CDamageManager::ApplyDamage is told was hit.
namespace CarComponent {
inline constexpr std::int32_t kWheelLF = 1, kWheelRF = 2, kWheelLR = 3, kWheelRR = 4, kBonnet = 5, kBoot = 6,
    kDoorLF = 7, kDoorRF = 8, kDoorLR = 9, kDoorRR = 10, kWingLF = 11, kWingRF = 12, kWingLR = 13, kWingRR = 14,
    kWindscreen = 15, kBumpFront = 16, kBumpRear = 17;
}

// eDoors and the door states of CDamageManager (0 intact, 1 swinging free, 2 bashed, 3 bashed
// and swinging free, 4 missing). Panels use 0 intact, 1 and 2 damaged, 3 missing.
namespace CarDoorId {
inline constexpr std::int32_t kBonnet = 0, kBoot = 1, kLeftFront = 2, kRightFront = 3, kLeftRear = 4, kRightRear = 5;
}
namespace CarPanelId {
inline constexpr std::int32_t kFrontLeft = 0, kFrontRight = 1, kRearLeft = 2, kRearRight = 3, kWindscreen = 4,
    kFrontBumper = 5, kRearBumper = 6;
}

// CDamageManager (0x18 bytes at CAutomobile +0x5A0).
struct SA_CORE_API DamageManager {
    float wheelDamageEffect{0.5f};             // +0x0
    std::uint8_t engineStatus{};               // +0x4: 0..250
    std::array<std::uint8_t, 4> wheelStatus{}; // +0x5: 0 intact, 1 burst, 2 missing
    std::array<std::uint8_t, 6> doorStatus{};  // +0x9
    std::uint32_t lights{};                    // +0x10: two bits a light
    std::uint32_t panels{};                    // +0x14: four bits a panel

    void ResetDamageStatus();                                  // 0x6C20E0
    std::uint32_t GetEngineStatus() const { return engineStatus; } // 0x6C22C0
    void SetEngineStatus(std::uint32_t status);                // 0x6C22A0
    std::uint32_t GetDoorStatus(std::int32_t door) const;      // 0x6C2230: 4 for a door out of range
    void SetDoorStatus(std::int32_t door, std::uint32_t status); // 0x6C21C0
    std::uint32_t GetPanelStatus(std::int32_t panel) const;    // 0x6C2180
    void SetPanelStatus(std::int32_t panel, std::uint32_t status); // 0x6C2150
    std::uint32_t GetLightStatus(std::int32_t light) const;    // 0x6C2130
    void SetLightStatus(std::int32_t light, std::uint32_t status); // 0x6C2100
    bool ProgressWheelDamage(std::int32_t wheel);              // 0x6C2440
    bool ProgressPanelDamage(std::int32_t panel, const std::function<std::int32_t()>& rand); // 0x6C23C0
    void ProgressEngineDamage() {}                             // 0x6C23B0: empty in the exe
    // CDamageManager::FuckCarCompletely (0x6C25D0).
    void WreckCompletely(bool keepWheels, const std::function<std::int32_t()>& rand);
    // GetComponentGroup (0x6C2040): the group (0 panel, 1 wheel, 2 door, 3 bonnet, 4 boot,
    // 5 light, 6 none) and the index inside it; false below component 0.
    static bool GetComponentGroup(std::int32_t component, std::int32_t& group, std::uint8_t& index);
    static std::int32_t GetCarNodeIndexFromPanel(std::int32_t panel); // 0x6C26A0: -1 for none
    static std::int32_t GetCarNodeIndexFromDoor(std::int32_t door);   // 0x6C26F0: -1 for none
};

// CDoor (0x18 bytes, CAutomobile::m_doors at +0x5B8).
struct SA_CORE_API CarDoor {
    float openAngle{};                         // +0x0
    float closedAngle{};                       // +0x4
    // +0x8: the low nibble is the axis the door hangs along (0 x, 1 y, 2 z, 3 -x, 4 -y, 5 -z),
    // 0x10 slams shut, 0x20 low gravity (bonnet), 0x40 chassis, 0x80 fixed state, 0x100 fire truck.
    std::uint16_t dirn{};
    std::uint8_t axis{};                       // +0xA: the axis it turns about (0 x, 2 z)
    std::uint8_t state{};                      // +0xB: 0 nothing, 1 hit the open end, 2 hit the closed end, 4 slammed shut
    float angle{};                             // +0xC
    float prevAngle{};                         // +0x10
    float angVel{};                            // +0x14

    void Open(float ratio);                    // 0x6F4790
    float GetAngleOpenRatio() const;           // 0x6F47E0
    bool IsClosed() const;                     // 0x6F4800
    bool IsFullyOpen() const;                  // 0x6F4820
};

// CBouncingPanel (0x20 bytes, CAutomobile +0x6AC, three of them): a dented bumper or panel that
// shakes on its frame. SetPanel (0x6F4920) picks it, ProcessPanel (0x6F49A0) moves it.
struct CarBouncingPanel {
    std::int16_t frameId{-1};                  // +0x0: the m_aCarNodes index, -1 free
    std::int16_t axis{};                       // +0x2: 0 the frame's right, 1 forward, 2 up swings
    float angleLimit{};                        // +0x4
    Vector3 rotation{};                        // +0x8: written into two entries of the frame's matrix
    Vector3 position{};                        // +0x14: m_vecPos, the rotation's rate
};

// CBouncingPanel::ResetPanel (0x6F4910): only frameId becomes -1; other fields survive.
SA_CORE_API void ResetBouncingPanel(CarBouncingPanel& panel);

// One frame of m_aCarNodes: whether the model has it, whether it has a damaged atomic
// (CVehicleStructure::IsComponentDamageable, the mask at +0x310) and the frame's own matrix
// (RwFrame modelling matrix as CMatrix: right, up -> forward, at -> up, pos).
struct CarDamageNode {
    bool present{};
    bool damageable{};
    Matrix frame;
};

// The CAutomobile / CVehicle fields of the damage code that VehiclePhysicsState does not hold.
struct CarDamageState {
    DamageManager manager;                     // +0x5A0
    std::array<CarDoor, 6> doors{};            // +0x5B8
    std::array<CarBouncingPanel, 3> panels{};  // +0x6AC
    std::array<CarDamageNode, CarNode::kCount> nodes{};
    Vector3 oldMoveSpeed{}, oldTurnSpeed{};    // m_moveForce, m_turnForce (+0x8B4, +0x8C0): last PreRender's speeds
    float burnTimer{};                         // +0x8E4
    bool fireParticle{};                       // m_pFireParticle (+0x57C) is set
    std::uint16_t bombTimer{};                 // +0x4DE
    std::int32_t whoDetonatedMe{-1};           // +0x4E0
    std::int32_t explosionVictim{-1};          // +0x928: the entity blamed for the fire
    std::int32_t lastDamageEntity{-1};         // +0x50C
    std::int32_t lastWeaponDamageType{-1};     // +0x508 (signed byte)
    std::uint32_t timeWhenBlownUp{};           // +0x4D8
    std::uint32_t doorLock{1};                 // +0x4F8: 0, 1 and 7 let doors be damaged (CanDoorsBeDamaged 0x6D1E60)
    std::uint8_t bombAndLights{};              // +0x4A8: bits 0..2 the bomb on board, 3..4 the lights override
    std::uint8_t tempAction{};                 // m_autoPilot.m_nTempAction (+0x3BB)
    std::uint32_t tempActionTime{};            // +0x3BC
    std::uint8_t createdBy{1};                 // +0x4A4: 2 is a mission vehicle
    bool hasDriver{};                          // m_pDriver (+0x460)
    std::uint8_t passengers{};                 // bit i: m_apPassengers[i] (+0x464 + 4 i) is set
    std::uint8_t carMission{};                 // m_autoPilot.m_nCarMission (+0x3BA): 57 plane, 58 heli crash and burn
    std::uint8_t fireParticleCounter{};        // CAutomobile +0x981: 1 burning on the ground, 2 in the air
    bool smokeEjector{};                       // CPlane::m_bSmokeEjectorEnabled (+0xA00)
    bool planeSmoke{};                         // CPlane::m_pSmokeParticle (+0x9F8) is set ("fire_med")
    std::uint32_t planeSmokeTimer{};           // CPlane::m_nSmokeTimer (+0x9FC)
    std::int32_t vehicleType{};                // +0x590: 0 automobile, 5 boat
    std::int32_t subType{};                    // +0x594: 0 automobile, 2 quad, 3 heli, 4 plane
    std::int32_t id{-3};                       // what other entities and the world name this vehicle by
};

// An entity VehicleDamage looks at: the damager of the call or the vehicle's m_pDamageEntity.
struct CarDamager {
    std::int32_t id{-1};                       // -1: null
    std::uint8_t type{};                       // CEntity::m_nType: 1 building, 2 vehicle, 3 ped, 4 object
    std::uint8_t status{};                     // m_nStatus (+0x36 >> 3)
    std::int32_t modelId{-1};
    // A vehicle.
    bool hasDriver{};
    std::uint8_t createdBy{1};
    Vector3 moveSpeed{};
    // A ped.
    bool standing{};                           // bIsStanding (+0x46C bit 0)
    Vector3 forward{};                         // its matrix's forward
    float animMovingShiftY{};                  // m_vecAnimMovingShiftLocal.y (+0x4DC)
    float mass{};
};

struct FlyingComponent;

struct CarDamageWorld {
    float timeStep{1.0f};                      // CTimer::ms_fTimeStep
    StepRate rate{};                           // not in the exe: docs/notes/sim-rate.ru.md
    std::uint32_t timeInMilliseconds{};        // CTimer::m_snTimeInMilliseconds
    std::function<std::int32_t()> rand;        // rand()
    std::function<CarDamager(std::int32_t)> entity; // by id; null for no entities
    std::int32_t playerPed{-1};                // FindPlayerPed(-1)
    std::int32_t playerVehicle{-1};            // FindPlayerVehicle(-1, false)
    float percentageProgress{};                // CStats::GetPercentageProgress
    std::int32_t currArea{};                   // CGame::currArea (0xB72914)
    bool smashNBoom{};                         // CCheat SMASH_N_BOOM (0x969164)
    bool hasPassenger{};                       // CVehicle::PickRandomPassenger (0x6D2A10) finds one
    std::int32_t audioVehicleType{};           // CAEVehicleAudioEntity::GetVehicleTypeForAudio (0x4F4F00)
    bool wideScreen{};                         // TheCamera.m_bWideScreenOn (0xB6F065)
    std::uint32_t frameCounter{};              // CTimer::m_FrameCounter (0xB7CB4C)
    // CAutomobile::SpawnFlyingComponent (0x6A8580). tempObjects is CObject::nNoTempObjects
    // (0xBB4A70): null makes no objects (as a full pool). componentFrame is RwFrameGetLTM of
    // m_aCarNodes[node] when GetCurrentAtomicObjectCB finds an atomic on it; false: none (no
    // object). overlapsVehicle is CCollision::ProcessColModels(object, vehicle) > 0, which makes the
    // object ignore the vehicle; null: no overlap. The camera position and CEntity::IsVisible are
    // read for a wrecked vehicle only.
    std::uint16_t* tempObjects{};
    std::function<bool(std::int32_t node, Matrix& ltm)> componentFrame;
    std::function<bool(const FlyingComponent&)> overlapsVehicle;
    Vector3 cameraPosition{};
    bool vehicleVisible{true};
    // CVehicle::CanVehicleBeDamaged (0x6D1280) for the weapon call of VehicleDamage; null: yes.
    std::function<bool(std::int32_t damager, std::int32_t weapon)> canBeDamaged;
    // CPlayerInfo of the player in focus.
    std::uint32_t* havocCaused{};              // m_nHavocCaused (+0x140)
    float* currentChaseValue{};                // m_fCurrentChaseValue (+0x148)
    std::uint32_t* vehicleTimeCounter{};       // +0xD0
};

struct CarDamageEvent {
    enum class Kind : std::uint8_t {
        KnockOffRider,       // CBike::DamageKnockOffRider for a quad (0x6B5A10): not ported
        WantedLevel,         // FindPlayerPed()->SetWantedLevelNoDrop(a)
        PadShake,            // CPad::StartShake(a time, b frequency, 2000)
        CollidingParticles,  // dmgDrawCarCollidingParticles(v, f, a weapon) (0x6A6DC0)
        ComponentVisibility, // SetComponentVisibility(node a, b: 0 none, 2 the damaged atomic) (0x6D2700)
        FlyingComponent,     // SpawnFlyingComponent(node a, type b) (0x6A8580); v the speed, w the turn force's point for a blown bonnet
        Audio,               // m_vehicleAudio.AddAudioEvent(a, 0) (0x4F6420)
        AudioEntity,         // m_vehicleAudio.AddAudioEvent(a, the flying component) (0x4F7580)
        FrameDontCull,       // RwFrameForAllObjects(node a, SetAtomicFlagCB, 0x400)
        WindscreenShatter,   // CGlass::CarWindscreenShatters (0x71C2B0)
        CollisionEvent,      // CEventVehicleDamageCollision to a driver, a: 1 this vehicle's driver, 0 the other's; then ReactToVehicleDamage
        DriverSay,           // m_pDriver->Say(a, 0, f = 0.66)
        PassengerSay,        // PickRandomPassenger()->Say(a, b)
        InterestingEvent,    // g_InterestingEvents.Add(a, this)
        PlayerHavoc,         // CStats::IncrementStat(0x7D, f)
        NewsHeliOff,         // CWanted::bUseNewsHeliInAdditionToPolice = false
        ClumpNoExtraPasses,  // CVisibilityPlugins::SetClumpForAllAtomicsFlag(clump, 0x4000)
        WheelHidden,         // the wheel_lf atomic's flags are cleared
        CamShake,            // TheCamera.CamShake(f, v)
        KillPedsInVehicle,
        KillPedsGettingIn,
        AmbulanceOffDuty,    // --CCarCtrl::NumAmbulancesOnDuty
        FireTruckOffDuty,
        LawEnforcerState,    // ChangeLawEnforcerState(0)
        StartFire,           // gFireManager.StartFire(this, a culprit, 0.8, 1, 7000, 0)
        DarkelRegister,      // CDarkel::RegisterCarBlownUpByPlayer
        Explosion,           // CExplosion::AddExplosion(this, a culprit, b type, v, 0, 1, -1, hide)
        FireFxCreate,        // "fire_car" at the engine dummy, played, and CEventVehicleOnFire
        FireFxVelocity,      // m_pFireParticle->SetVelAdd(v)
        FireFxKill,
        // RpClumpForAllAtomics(clump, CVehicleModelInfo::HideAllComponentsAtomicCB, 2) (0x4C7790):
        // every atomic with the damaged flag hidden, every other one shown (CAutomobile::Fix).
        AllComponentsIntact,
        // Helicopters and planes (Heli.cpp 0x6C6D30, Plane.cpp 0x6CCCF0, the aircraft branch of
        // ProcessCarOnFireAndExplode 0x6A71CD).
        OccupantHidden,      // the occupant's bDontRender (ped +0x474 bit 1): a 0 the driver, 1..8 a passenger
        FireParticle,        // g_fxMan.m_fxSysFire AddParticle(v position, w velocity, mult alpha f, -1, 1.2, 0.6)
        // CPlane::VehicleDamage (0x6CC4B0): the plane's smoke "fire_med" at the hit node's frame
        // position v (in the plane's axes), its velocity v, and its kill.
        SmokeFxCreate,
        SmokeFxVelocity,
        SmokeFxKill,
    };
    Kind kind{};
    std::int32_t a{}, b{};
    float f{};
    Vector3 v{}, w{};
    std::int32_t object{-1};                   // FlyingComponent: its index in CarDamageEvents::flying, -1 none
};

// The CObject SpawnFlyingComponent creates (OBJECT_TEMPORARY): the part's atomic cloned onto a new
// frame at the component's LTM, one of the temporary collision models 374..379, mass 10, turn
// mass 25, air resistance 0.97, elasticity 0.1, the vehicle's speed and twice its turn. The host
// adds it to the world (CWorld::Add) and draws the atomic.
struct FlyingComponent {
    std::int32_t node{-1};                     // the m_aCarNodes index whose atomic it carries
    std::uint32_t type{};                      // 0 bumper, 1 wheel, 2 door, 3 bonnet, 4 boot, else panel
    PedPhysicsObject object;
    Matrix matrix;
    std::uint32_t removalTime{};               // CObject::m_dwRemovalTime (+0x150)
    bool drawLast{};                           // entity flag 0x4000 (the door type)
    bool ignoresVehicle{};                     // m_pEntityIgnoredCollision (+0x128) is the vehicle
};

struct CarDamageEvents {
    std::vector<CarDamageEvent> list;
    std::vector<FlyingComponent> flying;
    // Branches the exe has and this port leaves out (quads).
    std::uint32_t unportedPaths{};
};

// The CVehicle / CAutomobile constructors for the damage fields (0x6D5F10, 0x6B0A90): the
// doors' angles and axes from the handling's model flags, bCanBeDamaged, bCanBeVisiblyDamaged.
SA_CORE_API void InitCarDamage(VehiclePhysicsState& car, CarDamageState& damage);

// CDamageManager::ApplyDamage (0x6C24B0) and ProgressDoorDamage (0x6C2320).
SA_CORE_API bool ApplyComponentDamage(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t component,
                                      float intensity, const CarDamageWorld& world, CarDamageEvents& events);
SA_CORE_API bool ProgressDoorDamage(CarDamageState& damage, std::int32_t door, const CarDamageWorld& world);
SA_CORE_API void SetBumperDamage(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t panel,
                                 bool withoutEffect, const CarDamageWorld& world, CarDamageEvents& events);
SA_CORE_API void SetPanelDamage(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t panel,
                                bool createWindowGlass, const CarDamageWorld& world, CarDamageEvents& events);
SA_CORE_API void SetDoorDamage(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t door,
                               bool withoutEffect, const CarDamageWorld& world, CarDamageEvents& events);

// CDoor::Process (0x6F4040) and ProcessImpact (0x6F4540) for a door of this vehicle at offset
// (the door frame's position in the vehicle's axes).
SA_CORE_API bool ProcessDoor(CarDoor& door, const VehiclePhysicsState& car, const CarDamageState& damage,
                             const Vector3& oldMoveSpeed, const Vector3& oldTurnSpeed, const Vector3& offset,
                             const CarDamageWorld& world);
SA_CORE_API bool ProcessDoorImpact(const CarDoor& door, const VehiclePhysicsState& car, const Vector3& oldMoveSpeed,
                                   const Vector3& oldTurnSpeed, const Vector3& offset, const CarDamageWorld& world);

// CAutomobile::VehicleDamage. intensity 0 is the call of CAutomobile::ProcessControl, which
// takes the vehicle's own collision record; otherwise a weapon's call with its arguments.
SA_CORE_API void VehicleCollisionDamage(VehiclePhysicsState& car, CarDamageState& damage, float intensity,
                                        std::int32_t component, std::int32_t damager, const Vector3& coords,
                                        const Vector3& direction, std::int32_t weapon, const CarDamageWorld& world,
                                        CarDamageEvents& events);
// The call of CAutomobile::ProcessControl (0x6B1F3D).
inline void VehicleCollisionDamage(VehiclePhysicsState& car, CarDamageState& damage, const CarDamageWorld& world,
                                   CarDamageEvents& events) {
    VehicleCollisionDamage(car, damage, 0.0f, 0, -1, {}, {}, 49, world, events);
}

// CPlane::VehicleDamage (0x6CC4B0), the arguments as VehicleCollisionDamage's; the Vortex (539)
// takes CAutomobile::VehicleDamage. Health falls by intensity times the handling's damage
// multiplier and the player's or damager's share; above mass / 10000 * 5000 or at health <= 1 the
// plane blows up (its own culprit). Above max(mass / 10000, 1) * 500, or any rocket, flame or
// explosion (weapons 19, 20, 21, 51), the frame of nodes 12..24 nearest the hit is damaged a step
// (two bits a node in the panel status) and the smoke starts there for 2..4 seconds. The panel
// bits are CDamageManager::ProgressAeroplaneDamage (0x6C2460) and GetAeroplaneCompStatus (0x6C2300).
SA_CORE_API void PlaneVehicleDamage(VehiclePhysicsState& car, CarDamageState& damage, float intensity,
                                    std::int32_t component, std::int32_t damager, const Vector3& coords,
                                    const Vector3& direction, std::int32_t weapon, const CarDamageWorld& world,
                                    CarDamageEvents& events);
// The call of CAutomobile::ProcessControl, as for VehicleCollisionDamage.
inline void PlaneVehicleDamage(VehiclePhysicsState& car, CarDamageState& damage, const CarDamageWorld& world,
                               CarDamageEvents& events) {
    PlaneVehicleDamage(car, damage, 0.0f, 0, -1, {}, {}, 49, world, events);
}
SA_CORE_API bool ProgressAeroplaneDamage(DamageManager& manager, std::int32_t node);
SA_CORE_API std::uint32_t GetAeroplaneCompStatus(const DamageManager& manager, std::int32_t node);

// CAutomobile::ProcessCarOnFireAndExplode with CVehicle::ProcessDelayedExplosion.
SA_CORE_API void ProcessCarOnFireAndExplode(VehiclePhysicsState& car, CarDamageState& damage,
                                            const CarDamageWorld& world, CarDamageEvents& events);
// CHeli::BlowUpCar (0x6C6D30) and CPlane::BlowUpCar (0x6CCCF0). A helicopter or plane that is
// not the player's (status 0) first only gets the crash-and-burn mission (58 / 57) and health 0;
// the next call (its mission already set) blows it up. hideExplosion is ignored, as in the exe.
SA_CORE_API void BlowUpHeli(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t culprit,
                            const CarDamageWorld& world, CarDamageEvents& events);
SA_CORE_API void BlowUpPlane(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t culprit,
                             const CarDamageWorld& world, CarDamageEvents& events);
// The virtual BlowUpCar (vtable +0xA4) by m_nVehicleSubType: 3 CHeli, 4 CPlane, else CAutomobile.
SA_CORE_API void BlowUpVehicle(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t culprit,
                               bool hideExplosion, const CarDamageWorld& world, CarDamageEvents& events);
// CAutomobile::IsInAir (0x6A6140).
SA_CORE_API bool IsAutomobileInAir(const VehiclePhysicsState& car);
// CHeli::Fix (0x6C4530) and CPlane::Fix (0x6CABB0): the damage manager reset (a plane with model
// flag 0x100 loses doors 2..5) and bIsDamaged cleared; no atomics, frames or wheels are touched.
SA_CORE_API void FixHeli(VehiclePhysicsState& car, CarDamageState& damage);
SA_CORE_API void FixPlane(VehiclePhysicsState& car, CarDamageState& damage);

// CAutomobile::BlowUpCar(culprit, hideExplosion).
SA_CORE_API void BlowUpCar(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t culprit, bool hideExplosion,
                           const CarDamageWorld& world, CarDamageEvents& events);

// CAutomobile::SpawnFlyingComponent(node, type): the object, appended to events.flying; its index,
// or -1 when the exe returns null (150 temporary objects, no frame, no atomic).
SA_CORE_API std::int32_t SpawnFlyingComponent(const VehiclePhysicsState& car, const CarDamageState& damage,
                                              std::int32_t node, std::uint32_t type, const CarDamageWorld& world,
                                              CarDamageEvents& events);
// CPhysical::ApplyTurnForce (0x542A50) on a flying component, as CPed::KillPedWithCar turns the
// bonnet RemoveBonnetInPedCollision threw off.
SA_CORE_API void ApplyFlyingComponentTurnForce(FlyingComponent& part, const Vector3& force, const Vector3& point);
// CTempColModels (0x5BA8E0, ms_colModelDoor1 .. ms_colModelWheel1) for the models
// MODEL_TEMPCOL_DOOR1 (374) .. MODEL_TEMPCOL_WHEEL1 (379); an empty model for any other.
SA_CORE_API ColModel TempColModel(std::int32_t modelId);
// CPopulation::ManageObject (0x615DC0) for an OBJECT_TEMPORARY object of a model outside its
// special lists (CObject::CanBeDeleted true): removed beyond 54.5 m of the centre of the world,
// beyond 25 m off screen, or once m_dwRemovalTime is below the time.
SA_CORE_API bool TemporaryObjectExpired(const Vector3& position, const Vector3& centre, bool onScreen,
                                        std::uint32_t removalTime, std::uint32_t timeInMilliseconds);

// CBouncingPanel::ProcessPanel(vehicle, frame, moveForce, turnForce, returnMultiplier,
// dampMultiplier): the panel's rate follows the frame's speed relative to the given speeds (the
// vehicle's m_moveForce and m_turnForce), springs back and is damped; the rotation is written
// into the frame's matrix. Multipliers of -1 or below take the defaults (0.1 and 0.95, or 0.02
// and 0.98 for axis 2).
SA_CORE_API void ProcessBouncingPanel(CarBouncingPanel& panel, const VehiclePhysicsState& car, Matrix& frame,
                                      const Vector3& moveForce, const Vector3& turnForce, float returnMultiplier,
                                      float dampMultiplier, const CarDamageWorld& world);

// CAutomobile::ProcessSwingingDoor for one door and its frame.
SA_CORE_API void ProcessSwingingDoor(VehiclePhysicsState& car, CarDamageState& damage, std::int32_t node,
                                     std::int32_t door, const CarDamageWorld& world, CarDamageEvents& events);
// The doors' part of CAutomobile::PreRender (0x6AC025..0x6AC2A0): the six swinging doors in
// the exe's order, the three bouncing panels (0x6AC073), then m_moveForce and m_turnForce take
// this frame's speeds.
SA_CORE_API void PreRenderCarDamage(VehiclePhysicsState& car, CarDamageState& damage, const CarDamageWorld& world,
                                    CarDamageEvents& events);
// CAutomobile::RemoveBonnetInPedCollision: -2 when the bonnet stays; once the open bonnet came
// off, the index of its flying component in events.flying, or -1 when none was made.
SA_CORE_API std::int32_t RemoveBonnetInPedCollision(const VehiclePhysicsState& car, CarDamageState& damage,
                                                    const CarDamageWorld& world, CarDamageEvents& events);

// CAutomobile::Fix (0x6A3440), what HESOYAM (CCheat::HealthCheat 0x438D60) calls for the
// player's automobile after m_fBurnTimer = 0: the damage manager reset (doors missing for a
// model with the 0x100 model flag), bIsDamaged cleared, AllComponentsIntact, the rotation of
// nodes 8..24 reset keeping the position, all wheels intact, the bouncing panels reset. The CDoor
// angles, bRenderScorched, the health and the engine fire are not touched by the exe.
SA_CORE_API void FixCar(VehiclePhysicsState& car, CarDamageState& damage, CarDamageEvents& events);
// CBike::Fix (0x6B7050): bIsDamaged and bEngineOnFire (bike flag 0x40) cleared, both wheels
// intact (m_nWheelStatus, VehiclePhysicsState::wheelStatus[0..1]).
SA_CORE_API void FixBike(VehiclePhysicsState& bike);

// CPlayerInfo::Process (0x56F8D0), the upside-down part 0x570C10..0x570F19: once every 32
// frames (CTimer::m_FrameCounter & 0x1F == 0) the player's vehicle counts how long it lies on its
// roof. An automobile (m_nVehicleType 0, also the monster truck) or a boat with up.z < 0, a speed
// under 0.05 and not submerged adds 2 (up.z < -0.5) or 1; anything else resets the count. Above
// 6 a damageable vehicle takes health min(health, 249), and an automobile engine status 225 with
// m_pExplosionVictim (+0x928) cleared: CAutomobile::ProcessCarOnFireAndExplode then sets it on
// fire. CAutomobile::VehicleDamage's own upside-down drain skips FindPlayerVehicle, so this is
// the only way the player's car catches fire on its roof.
struct PlayerUpsideDownState {
    std::uint32_t timesUpsideDownInARow{};     // CPlayerInfo +0xF0
};
// vehicle and damage null: the player is on foot (or the ped's vehicle pointer is null).
SA_CORE_API void ProcessPlayerUpsideDown(PlayerUpsideDownState& player, std::uint32_t frameCounter,
                                         VehiclePhysicsState* vehicle, CarDamageState* damage);

// CMatrix::SetRotate (0x59B120) keeping the position, as the door code writes a frame.
SA_CORE_API void SetFrameRotation(Matrix& frame, float x, float y, float z);

}

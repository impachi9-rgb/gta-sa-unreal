#pragma once

#include "Collision.h"
#include "WeaponInfo.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>

// The area-effect weapons of gta_sa.exe 1.0 US (flamethrower, spray can, fire extinguisher),
// ported from the disassembly with gta-reversed as the map of names: CShotInfo::Initialise
// (0x739B60), AddShot (0x739C30) and Update (0x739E60), the shots a weapon leaves in the air,
// and CWeapon::FireAreaEffect (0x73E800), which aims one and starts the flamethrower's creeping
// fire. docs/notes/area-effect.ru.md lists what is ported and what is not.
namespace sa {

// CShotInfo (0x2C bytes, 100 at 0xC89690).
struct ShotInfo {
    std::int32_t weaponType{22};    // +0x00
    Vector3 startPosition{};        // +0x04, moves every Update
    Vector3 areaAffected{};         // +0x10, the velocity per time step
    float radius{1.0f};             // +0x1C
    std::int32_t creator{-1};       // +0x20, an entity id (-1: none)
    float destroyTime{};            // +0x24, a millisecond time as float
    bool exist{};                   // +0x28
    bool executed{};                // +0x29, the spray can or extinguisher has done its work
};

// A ped near the shot's creator (its CPedIntelligence's nearby peds, +0x134 .. +0x170).
struct ShotPed {
    Vector3 position{};
    bool inVehicle{};               // m_nPedFlags bit 8 (bInVehicle)
    std::uint32_t physicalFlags{};  // +0x40: 0x80000 fire proof
    bool inControl{true};           // CPed::IsPedInControl (0x5E3960)
};

// The game CShotInfo::Update and FireAreaEffect read and call. Ids are the host's entity ids.
class SA_CORE_API AreaShotWorld {
public:
    virtual ~AreaShotWorld() = default;
    std::uint32_t timeInMilliseconds{};  // CTimer::m_snTimeInMilliseconds
    float timeStep{1.0f};                // CTimer::ms_fTimeStep
    std::uint32_t frameCounter{};        // CTimer::m_FrameCounter
    std::int32_t playerPed{-1};          // FindPlayerPed(-1)

    virtual std::int32_t Rand() = 0;     // the CRT rand (0..0x7FFF)
    // The creator is a ped (m_nType 3); IsPointerValid of a ped creator (false clears it).
    virtual bool IsPed(std::int32_t entity) = 0;
    virtual bool IsValidPed(std::int32_t entity) = 0;
    // m_pIntelligence->m_nearbyPeds of a ped creator, slot 0 .. 15 (-1: empty).
    virtual std::array<std::int32_t, 16> NearbyPeds(std::int32_t creator) = 0;
    // False when the ped is not a valid pointer (CPed::IsPointerValid).
    virtual bool ReadPed(std::int32_t ped, ShotPed& out) = 0;
    // The entity's position (its matrix, or m_placement without one).
    virtual Vector3 Position(std::int32_t entity) = 0;
    // CPed::GetLocalDirection (0x5DEF60) of ped for the 2D direction (x, y).
    virtual std::int32_t LocalDirection(std::int32_t ped, float x, float y) = 0;
    // CWeapon::GenerateDamageEvent(victim, creator, weapon, damage, PED_PIECE_TORSO, direction).
    virtual void GenerateDamageEvent(std::int32_t victim, std::int32_t creator, std::int32_t weapon,
                                     std::int32_t damage, std::int32_t piece, std::int32_t direction) = 0;
    // gFireManager.StartFire(ped, creator, 0.8, true, 7000, 100).
    virtual void StartFireOnPed(std::int32_t ped, std::int32_t creator) = 0;
    // CWorld::SprayPaintWorld(position, &normal, radius, true) (0x565B70): 0 nothing, 1 a tag
    // painted, 2 a tag finished. Not ported: the default paints nothing.
    virtual std::int32_t SprayPaintWorld(const Vector3& position, Vector3& normal, float radius);
    // gFireManager.ExtinguishPointWithWater(position, radius, strength) (0x5394C0).
    virtual bool ExtinguishPointWithWater(const Vector3& position, float radius, float strength) = 0;
    // CWorld::SetCarsOnFire (0x5659F0) and SetWorldOnFire (0x56B910).
    virtual void SetCarsOnFire(const Vector3& position, float radius, std::int32_t creator) = 0;
    virtual void SetWorldOnFire(const Vector3& position, float radius, std::int32_t creator) = 0;
    // AudioEngine.ReportFrontendAudioEvent(event, 0, 1).
    virtual void FrontendAudio(std::int32_t event);
    // CCreepingFire::TryToStartFireAtCoors(position, 0, true, false, 2.3) (0x53A450) for the
    // flamethrower; true when a fire started (FireManager::TryToStartFireAtCoors).
    virtual bool TryToStartCreepingFire(const Vector3& position);
};

// CShotInfo's pool and its random spread table (0xC89628, 20 floats).
class SA_CORE_API ShotInfos {
public:
    std::array<ShotInfo, 100> shots{};
    std::array<float, 20> spread{};

    ShotInfos() { Initialise(); }
    void Initialise();                                                         // 0x739B60
    // AddShot(creator, weapon, start, end): false when all hundred are in use. info is
    // GetWeaponInfo(weapon, std).
    bool AddShot(std::int32_t creator, std::int32_t weapon, const WeaponInfo& info, const Vector3& start,
                 const Vector3& end, AreaShotWorld& world);
    // Update (0x739E60): moves every shot and lets it act on peds, vehicles, fires and tags.
    void Update(const WeaponInfoTable& weapons, AreaShotWorld& world);
    // GetFlameThrowerShotPosn (0x739DE0): the start position of shot index when it exists and
    // is a flamethrower's (type 37), else false and a zero position.
    bool GetFlameThrowerShotPosn(std::uint8_t index, Vector3& position) const;
};

// What FireAreaEffect reads of the firing entity and its target arguments.
struct AreaEffectFirer {
    std::int32_t id{-1};
    bool isPed{true};                    // m_nType == 3
    bool hasMatrix{true};
    Vector3 position{};                  // matrix position (or m_placement)
    Vector3 forward{0, 1, 0};            // matrix forward
    float placementHeading{};            // m_placement.m_fHeading without a matrix
    bool hasPlayerData{};                // CPed::m_pPlayerData != nullptr
    float lookPitch{};                   // CPlayerPedData::m_fLookPitch (+0x54)
    bool isPlayerPed{};                  // == FindPlayerPed(-1)
    bool using3rdPersonMouseCam{};       // CCam::Using3rdPersonMouseCam of the active camera
    // TheCamera.Find3rdPersonCamTargetVector(std weapon range, muzzle, &source, &target)
    // (0x514970, WeaponFire.h), read only for the player with the mouse camera.
    Vector3 cameraSource{}, cameraTarget{};
    // targetEntity: its position, or for a ped GetBonePosition(BONE_SPINE1 = 3, false).
    bool hasTargetEntity{};
    Vector3 targetEntityPoint{};
    // targetPosn.
    bool hasTargetPosition{};
    Vector3 targetPosition{};
};

struct AreaEffectResult {
    Vector3 start{}, end{};              // the AddShot line
    Vector3 direction{};                 // DoWeaponEffect's direction
    bool shotAdded{};
    // DoWeaponEffect (0x73E690): the weapon's FX system "flamethrower", "spraycan" or
    // "extinguisher" at start along direction (created when the weapon has none, else moved).
    const char* effect{};
    bool creepingFireTried{};
    Vector3 creepingFirePosition{};
    bool creepingFireStarted{};          // and CStats::IncrementStat(0xD8, 1)
    // CCrime::ReportCrime(CRIME_FIRE_WEAPON = 1, nullptr, firer).
};

// CWeapon::FireAreaEffect (0x73E800) for weapon.
SA_CORE_API AreaEffectResult FireAreaEffect(std::int32_t weapon, const WeaponInfoTable& weapons,
                                            const AreaEffectFirer& firer, const Vector3& effectPosition,
                                            ShotInfos& shots, AreaShotWorld& world);

// The direction part of FireAreaEffect alone (what the oracle compares): start, end and
// direction of the shot, before AddShot.
SA_CORE_API void AreaEffectLine(const WeaponInfo& stdInfo, const AreaEffectFirer& firer, const Vector3& effectPosition,
                                Vector3& end, Vector3& direction);
// The flamethrower's creeping fire after DoWeaponEffect (0x73EB52): one try in four, 3.5 to 6 m
// along the direction and half a metre up. Fills the creepingFire fields of result.
SA_CORE_API void AreaEffectCreepingFire(std::int32_t weapon, const Vector3& effectPosition, AreaEffectResult& result,
                                        AreaShotWorld& world);

} // namespace sa

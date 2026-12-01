#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "StepRate.h"

#include <array>
#include <cstdint>
#include <vector>

// Fires as gta_sa.exe 1.0 US runs them, ported from its disassembly (gta-reversed afbc26d7 served
// as the map of names): CFire::Initialise (0x538B30), CreateFxSysForStrength (0x539360),
// Extinguish (0x5393F0) and ProcessFire (0x53A570); CFireManager::StartFire for a point
// (0x539F00) and for an entity (0x53A050), GetNumFiresInRange (0x5397F0) and the loop of Update
// (0x53AF00); CCreepingFire::Update (0x539CE0) and TryToStartFireAtCoors (0x53A450);
// CWorld::SetPedsOnFire (0x565610), SetCarsOnFire (0x5659F0) and SetWorldOnFire (0x56B910); the
// burning ped's damage, CTaskComplexOnFire::ComputeFireDamage (0x6333D0), and the timer of
// CTaskSimplePlayerOnFire::ProcessPed (0x6335C0). docs/notes/explosions-fire.ru.md has the details.
namespace sa {

// CFire::m_nFlags (+0).
namespace fire_flag {
inline constexpr std::uint8_t Active = 1, CreatedByScript = 2, MakesNoise = 4, BeingExtinguished = 8, FirstGeneration = 0x10;
}

// The particle system of a fire by its strength: "fire", "fire_med", "fire_large".
namespace fire_fx {
inline constexpr std::int32_t Fire = 0, Medium = 1, Large = 2;
}

// CFire (0x28 bytes, sixty in gFireManager at 0xB71F80).
struct Fire {
    std::uint8_t flags{fire_flag::MakesNoise | fire_flag::FirstGeneration};
    std::int16_t scriptReferenceIndex{1};    // +0x02
    Vector3 position{};                      // +0x04
    std::int32_t entityOnFire{-1};           // +0x10
    std::int32_t entityStartedFire{-1};      // +0x14
    std::uint32_t timeToBurn{};              // +0x18: the time the fire burns down at
    float strength{1.0f};                    // +0x1C: 1..3
    std::int8_t numGenerationsAllowed{100};  // +0x20
    std::uint8_t removalDistance{60};        // +0x21
    bool fx{};                               // +0x24: m_pFxSystem is set

    bool Active() const { return (flags & fire_flag::Active) != 0; }
};

// What the fire code reads of an entity: the one on fire, the player, the vehicles and objects
// near a fire, the peds and vehicles a molotov sets alight.
struct FireEntity {
    std::uint8_t type{};                     // CEntity::m_nType: 2 vehicle, 3 ped, 4 object
    Matrix matrix;
    std::uint32_t physicalFlags{};           // +0x40: 0x80000 fire proof, 0x400000 invulnerable
    Vector3 moveSpeed{};
    std::int32_t fire{-1};                   // m_pFire: the fire's slot (ped +0x730, vehicle +0x490, object +0x164)
    // A ped.
    std::int32_t pedState{};                 // +0x530: 0x36 dying, 0x37 dead
    std::int32_t pedType{};                  // +0x598: 0 and 1 are players, 6 a cop
    bool inVehicle{};                        // pedFlags bit 8
    std::int32_t vehicle{-1};                // m_pVehicle (+0x58C)
    bool inControl{true};                    // CPed::IsPedInControl (0x5E3960)
    bool attached{};                         // m_pAttachedTo
    // A vehicle.
    std::uint8_t status{};                   // 5 wrecked
    std::int32_t modelId{-1};                // 407 is the fire truck
    std::int32_t vehicleType{};              // +0x590: 0 an automobile
    std::int32_t subType{};                  // +0x594: 10 a bmx
    std::uint32_t engineStatus{};            // CDamageManager::GetEngineStatus (0x6C22C0)
    Vector3 firstDummy{};                    // the model's m_avDummyPos[0]
};

// The game around the fires. Queries return what the exe's functions return; the other members
// are the calls the fire code makes, in its order.
class SA_CORE_API FireWorld {
public:
    virtual ~FireWorld() = default;

    std::uint32_t timeInMilliseconds{};      // CTimer::m_snTimeInMilliseconds
    float timeStep{1.0f};                    // CTimer::ms_fTimeStep
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md).
    StepRate rate{};
    std::int32_t playerPed{-1};              // FindPlayerPed(-1)
    std::int32_t playerVehicle{-1};          // FindPlayerVehicle(-1, false)
    Vector3 cameraPosition{};                // TheCamera's position

    virtual std::int32_t Rand() = 0;
    // False for an entity that no longer exists (the exe's reference is cleared then).
    virtual bool Read(std::int32_t id, FireEntity& entity) = 0;
    // The entity's m_pFire.
    virtual void SetEntityFire(std::int32_t id, std::int32_t fire) = 0;
    // The pools from their last slot down, as the exe walks them.
    virtual void Vehicles(std::vector<std::int32_t>& ids);
    virtual void Objects(std::vector<std::int32_t>& ids);
    virtual void Peds(std::vector<std::int32_t>& ids);
    // CWaterLevel::GetWaterLevelNoWaves (0x6E8580).
    virtual bool WaterLevel(float x, float y, float z, float& level);
    // CWorld::ProcessVerticalLine(origin, zEnd, .., buildings only) (0x5674E0): the hit's z.
    virtual bool VerticalLine(const Vector3& origin, float zEnd, float& z);
    // CWorld::TestSphereAgainstWorld(position, radius, nullptr, buildings and objects) (0x569E20).
    virtual bool TestSphereAgainstWorld(const Vector3& position, float radius);

    // g_fxMan.CreateFxSystem(name, position, nullptr, true) and Play; false without a system.
    virtual bool CreateFx(std::int32_t fire, std::int32_t fx, const Vector3& position);
    virtual void KillFx(std::int32_t fire);                                      // FxSystem_c::Kill
    virtual void FxOffset(std::int32_t fire, const Vector3& position);           // SetOffsetPos (0x4AA660)
    virtual void FxConstTime(std::int32_t fire, float time);                     // SetConstTime(true, time) (0x4AA6C0)
    // CCrime::ReportCrime(crime, victim, creator): 0xD a ped set on fire, 0xE a cop, 0xF a vehicle.
    virtual void ReportCrime(std::int32_t crime, std::int32_t victim, std::int32_t creator);
    // CVehicle::InflictDamage(startedBy, WEAPON_FLAMETHROWER, amount, {}) on the burning vehicle.
    virtual void VehicleFireDamage(std::int32_t vehicle, std::int32_t startedBy, float amount);
    // A burning ped's automobile (not a fire truck): m_fHealth = 75.
    virtual void SetVehicleHealth(std::int32_t vehicle, float health);
    // A burning ped that is dead and not a player: bRenderScorched (physicalFlags 0x20000000).
    virtual void SetScorched(std::int32_t ped);
    // CPlayerPed::DoStuffToGoOnFire (0x60A020).
    virtual void PlayerGoesOnFire();
    // A bmx near the fire: BurstTyre(FindTyreNearestPoint(x, y) + 13, false).
    virtual void BurstTyre(std::int32_t vehicle, const Vector3& position);
    // CObject::ObjectFireDamage(amount, startedBy) (0x5A1580).
    virtual void ObjectFireDamage(std::int32_t object, float amount, std::int32_t startedBy);
    // CPointLights::AddLight(0, position, {}, 8, colour, colour, 0, 0, false, nullptr).
    virtual void PointLight(const Vector3& position, float radius, float colour);
    // CDamageManager::SetEngineStatus (0x6C22A0) of an automobile (StartScriptFire on a burning engine).
    virtual void SetEngineStatus(std::int32_t vehicle, std::uint32_t status);
};

// CFireManager with CCreepingFire's status grid.
class SA_CORE_API FireManager {
public:
    std::array<Fire, 60> fires{};
    std::int32_t maxGenerationsAllowed{999999};         // m_nMaxFireGenerationsAllowed (0xB728E0)
    std::array<std::uint8_t, 32 * 32> creepingStatus{}; // CCreepingFire::m_aFireStatus (0xB71B68)

    void Init();                                                                  // 0x538BC0
    // StartFire(position, size, unused, creator, time, generations, makeNoise): the slot, -1 for
    // none (under water, or no free fire). The exe reads neither size nor makeNoise.
    std::int32_t StartFire(const Vector3& position, float size, bool unused, std::int32_t creator, std::uint32_t time,
                           std::int8_t generations, bool makeNoise, FireWorld& world);
    // StartFire(target, creator, size, unused, time, generations).
    std::int32_t StartFire(std::int32_t target, std::int32_t creator, float size, bool unused, std::uint32_t time,
                           std::int8_t generations, FireWorld& world);
    void Extinguish(std::int32_t fire, FireWorld& world);                         // CFire::Extinguish
    void ProcessFire(std::int32_t fire, FireWorld& world);                        // CFire::ProcessFire
    // The loop of CFireManager::Update over the active fires.
    void Update(FireWorld& world);
    std::uint32_t GetNumFiresInRange(const Vector3& position, float range) const;
    std::uint32_t GetNumOfFires() const;

    void UpdateCreepingFire(std::uint32_t frameCounter);                          // CCreepingFire::Update
    bool TryToStartFireAtCoors(const Vector3& position, std::int8_t generations, bool unused, bool scriptFire,
                               float zDistance, FireWorld& world);
    void SetPedsOnFire(float x, float y, float z, float radius, std::int32_t creator, FireWorld& world);
    void SetCarsOnFire(const Vector3& position, float radius, std::int32_t creator, FireWorld& world);
    void SetWorldOnFire(const Vector3& position, float radius, std::int32_t creator, FireWorld& world);
    // ExtinguishPointWithWater (0x5394C0), in ShotInfo.cpp: true when a fire was in reach.
    // steam receives the point of each fire's two steam particles (FxSystem_c::AddParticle).
    bool ExtinguishPointWithWater(const Vector3& point, float radius, float strength, FireWorld& world,
                                  std::vector<Vector3>* steam = nullptr);

    // Script fires (the odd jobs' firefighter, docs/notes/odd-jobs.ru.md).
    // CFireManager::GetNextFreeFire (0x539E50): the first fire neither active nor created by a
    // script; with `steal`, else the first that is not a first-generation script fire, put out
    // (its script flag cleared first). -1 for none.
    std::int32_t GetNextFreeFire(bool steal, FireWorld& world);
    // CFireManager::StartScriptFire (0x53A270): a fire at `position` or on `target` (-1 for none),
    // the slot or -1. The float and the byte the executable takes between them are unused.
    std::int32_t StartScriptFire(const Vector3& position, std::int32_t target, std::int8_t generations,
                                 std::int32_t strength, FireWorld& world);
    // CTheScripts::GetNewUniqueScriptThingIndex (0x483720) and GetActualScriptThingIndex (0x4839A0)
    // for type 5: the id is CFire +0x02 (1..0xFFFE), the handle (id << 16) | slot; a handle whose id
    // does not match or whose fire lost its script flag is -1.
    std::int32_t NewScriptHandle(std::int32_t fire);
    std::int32_t IndexOfScriptHandle(std::int32_t handle) const;
    bool IsScriptFireExtinguished(std::int32_t fire) const;      // 0x5396E0: not active
    void RemoveScriptFire(std::int32_t fire, FireWorld& world);  // 0x539700
    void RemoveAllScriptFires(FireWorld& world);                 // 0x539720
    void ClearAllScriptFireFlags();                              // 0x5397A0
    Vector3 GetScriptFireCoords(std::int32_t fire) const;        // 0x5397E0

private:
    void CreateFxForStrength(std::int32_t fire, FireWorld& world);
    // CFire::CreateFxSysForStrength(position, nullptr) (0x539360) at a given point.
    void CreateFxForStrengthAt(std::int32_t fire, const Vector3& position, FireWorld& world);
};

// CTaskComplexOnFire::ComputeFireDamage: the damage a burning ped takes this frame, handed to
// CPedDamageResponseCalculator(the fire's starter, damage, WEAPON_FLAMETHROWER, PED_PIECE_TORSO,
// false) and ComputeDamageResponse(ped, response, false). A fireproof ped (physicalFlags 0x80000)
// takes none. multiplier is CPed +0x734.
SA_CORE_API float FireDamage(float timeStep, float multiplier);

// CTaskSimplePlayerOnFire: its timer (+0x08) and the flag that the death event was added (+0x14).
struct PlayerOnFireTask {
    std::uint32_t timerStart{};
    std::uint32_t timerInterval{};
    bool timerStarted{};
    bool timerStopped{};
    bool addedDamageEvent{};
};

enum class PlayerOnFireStep : std::uint8_t {
    Finished,    // the ped has no fire: the task ends
    Extinguish,  // five seconds are up or the ped swims: ped->m_pFire->Extinguish(), the task ends
    FireProof,   // the player in focus with CPlayerInfo::m_bFireProof: nothing this frame
    Burn,        // ComputeFireDamage this frame (PlayerOnFireBurnt takes the response)
};

// ProcessPed up to the damage.
SA_CORE_API PlayerOnFireStep PlayerOnFire(PlayerOnFireTask& task, bool hasFire, bool swimming, bool focusPlayer,
                                          bool playerFireProof, std::uint32_t timeInMilliseconds);

// ProcessPed after ComputeFireDamage. say: the pain speech (context 0x15A) where the localisation
// lets peds burn. addDamageEvent: CEventDamage(nullptr, now, WEAPON_FLAMETHROWER, 3, 0, false,
// in a vehicle) with the response goes to the ped's events (once). True when the task ends.
SA_CORE_API bool PlayerOnFireBurnt(PlayerOnFireTask& task, bool healthZero, bool& say, bool& addDamageEvent);

}

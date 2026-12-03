#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "StepRate.h"

#include <array>
#include <cstdint>
#include <vector>

// Explosions as gta_sa.exe 1.0 US runs them, ported from its disassembly (gta-reversed afbc26d7
// served as the map of names): CExplosion::ClearAllExplosions (0x736840), AddExplosion
// (0x736A50) and Update (0x737620), CWorld::TriggerExplosion (0x56B790) with
// TriggerExplosionSectorList (0x567750), and CBike::BlowUpCar (0x6BEA10). What the code hands to
// other systems (particles, audio, fires, damage, crimes, the camera) goes through the two world
// interfaces in the exe's order. docs/notes/explosions-fire.ru.md has the details.
namespace sa {

// eExplosionType.
namespace explosion_type {
inline constexpr std::int32_t Grenade = 0, Molotov = 1, Rocket = 2, WeakRocket = 3, Car = 4, QuickCar = 5, Boat = 6,
    Aircraft = 7, Mine = 8, Object = 9, TankFire = 10, Small = 11, RcVehicle = 12;
}

// The particle systems the code creates, by name.
namespace explosion_fx {
inline constexpr std::int32_t Small = 0, Molotov = 1, Medium = 2, Large = 3, Tiny = 4, FuelCar = 5;
SA_CORE_API const char* Name(std::int32_t fx);
}

// CExplosion (0x7C bytes, sixteen at 0xC88950).
struct Explosion {
    std::int32_t type{};                     // +0x00
    Vector3 position{};                      // +0x04
    float radius{1.0f};                      // +0x10
    float propagationRate{};                 // +0x14
    std::int32_t creator{-1};                // +0x18
    std::int32_t victim{-1};                 // +0x1C
    float expireTime{};                      // +0x20: milliseconds as a float
    float damagePercentage{};                // +0x24
    std::uint8_t activeCounter{};            // +0x28: 0 free, else frames alive (wraps at 256)
    std::uint8_t triggered{};                // +0x29: sound-trigger counter, set to 1 by AddExplosion
    bool makeSound{true};                    // +0x2A
    float createdTime{};                     // +0x2C
    std::uint32_t particlesExpireTime{};     // +0x30: the delayed blast's time, 0 for none
    float visibleDistance{};                 // +0x34: the force of the blast
    float groundZ{};                         // +0x38
    std::int32_t fuelTimer{};                // +0x3C
    std::array<Vector3, 3> fuelDirection{};  // +0x40
    std::array<float, 3> fuelOffsetDistance{}; // +0x64
    std::array<float, 3> fuelSpeed{};        // +0x70
};

// What AddExplosion and Update read of the creator and the victim.
struct ExplosionEntity {
    std::uint8_t type{};                     // CEntity::m_nType: 2 vehicle, 3 ped, 4 object
    bool hasRwObject{true};                  // m_pRwObject with a frame: without one no particles
    Vector3 position{};
    std::int32_t pedType{};                  // a ped's m_nPedType (0 the player)
    Vector3 engineDummy{};                   // a vehicle's model: m_avDummyPos[7]
};

// The game around CExplosion. Queries return what the exe's functions return; the other
// members are the calls AddExplosion and Update make, in their order.
class SA_CORE_API ExplosionWorld {
public:
    virtual ~ExplosionWorld() = default;

    std::uint32_t timeInMilliseconds{};      // CTimer::m_snTimeInMilliseconds
    float timeStep{1.0f};                    // CTimer::ms_fTimeStep
    std::uint32_t frameCounter{};            // CTimer::m_FrameCounter
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md).
    StepRate rate{};
    std::int32_t playerPed{-1};              // FindPlayerPed(-1)
    bool coopGame{};                         // CGameLogic::IsCoopGameGoingOn

    virtual std::int32_t Rand() = 0;
    virtual ExplosionEntity Entity(std::int32_t id);
    // CWorld::FindGroundZFor3DCoord(x, y, z, &hit, nullptr) (0x5696C0).
    virtual bool FindGroundZ(float x, float y, float z, float& ground);
    // CWaterLevel::GetWaterLevelNoWaves(x, y, z, &level, nullptr, nullptr) (0x6E8580).
    virtual bool WaterLevel(float x, float y, float z, float& level);
    // CWorld::ProcessVerticalLine(origin, zEnd, .., buildings and dummies) (0x5674E0): the hit's z.
    virtual bool VerticalLine(const Vector3& origin, float zEnd, float& z);

    // CPlayerInfo of the player in focus: m_nHavocCaused += 5, m_fCurrentChaseValue += 7.
    virtual void PlayerHavoc();
    // g_fxMan.CreateFxSystem(name, position, the victim's matrix or none) with PlayAndKill; false
    // when no system came back (then the explosion makes no sound). relative: position is in the
    // victim's axes (the offset from it, or the engine dummy for a car).
    virtual bool CreateFx(std::int32_t fx, const Vector3& position, std::int32_t victim, bool relative);
    // m_ExplosionAudioEntity.AddAudioEvent(AE_EXPLOSION, position, volume) (0x4DCBE0).
    virtual void Audio(const Vector3& position, float volume);
    // CCrime::ReportCrime(CRIME_EXPLOSION 0x11, victim, nullptr).
    virtual void ReportCrime(std::int32_t victim);
    // g_InterestingEvents.Add(0x1B, victim).
    virtual void InterestingEvent(std::int32_t victim);
    // gFireManager.StartFire(position, 0.8, unused, creator, time, 3 generations, noise) (0x539F00).
    virtual void StartFire(const Vector3& position, float size, bool unused, std::int32_t creator,
                           std::uint32_t time, std::int8_t generations, bool makeNoise);
    // CStats::IncrementStat(STAT_FIRES_STARTED 0xD8, 1).
    virtual void FiresStartedStat();
    // CShadows::AddPermanentShadow(1, gpShadowHeliTex, position, 8, 0, 0, -8, 200, 0, 0, 0, 10, 30000, 1).
    virtual void PermanentShadow(const Vector3& position);
    // CWorld::TriggerExplosion (0x56B790).
    virtual void TriggerExplosion(const Vector3& point, float radius, float visibleDistance, std::int32_t victim,
                                  std::int32_t creator, bool processVehicleBombTimer, float damage);
    // TheCamera.CamShake(strength, position) (0x50A9F0).
    virtual void CamShake(float strength, const Vector3& position);
    // CPad::GetPad(pad)->StartShake_Distance(300, 128, position) (0x53F9A0).
    virtual void PadShake(std::int32_t pad, const Vector3& position);
    // CPointLights::AddLight(0, position, {}, radius, r, g, b, 0, true, nullptr) (0x7000E0).
    virtual void PointLight(const Vector3& position, float radius, float red, float green, float blue);
    // CCreepingFire::TryToStartFireAtCoors(position, 0, true, false, 10) (0x53A450).
    virtual void CreepingFire(const Vector3& position);
    // CWorld::SetPedsOnFire (0x565610), SetCarsOnFire (0x5659F0) and SetWorldOnFire (0x56B910).
    virtual void SetPedsOnFire(const Vector3& position, float radius, std::int32_t creator);
    virtual void SetCarsOnFire(const Vector3& position, float radius, std::int32_t creator);
    virtual void SetWorldOnFire(const Vector3& position, float radius, std::int32_t creator);
};

// CExplosion's static part: the sixteen explosions.
class SA_CORE_API Explosions {
public:
    std::array<Explosion, 16> slots{};

    Explosions() { Clear(); }
    void Clear();                                                               // 0x736840
    void Initialise(); // 0x736A40
    static void Shutdown(); // 0x7368F0, PC no-op
    // Query indices are native uint8 values in the supported range 0..15.
    std::uint8_t GetExplosionActiveCounter(std::uint8_t index) const; // sound trigger byte, not lifetime
    void ResetExplosionActiveCounter(std::uint8_t index);
    bool DoesExplosionMakeSound(std::uint8_t index) const;
    std::int32_t GetExplosionType(std::uint8_t index) const;
    Vector3& GetExplosionPosition(std::uint8_t index);
    bool TestForExplosionInArea(std::int32_t type, const Vector3& minimum, const Vector3& maximum) const;
    void RemoveAllExplosionsInArea(const Vector3& centre, float radius);
    // AddExplosion(victim, creator, type, position, lifetime, sound, shake, invisible): false
    // without a free slot, and for a molotov that lands under water.
    bool Add(std::int32_t victim, std::int32_t creator, std::int32_t type, Vector3 position, std::uint32_t lifetime,
             bool makeSound, float cameraShake, bool invisible, ExplosionWorld& world);
    void Update(ExplosionWorld& world);                                         // 0x737620
};

// A CPhysical of the sector lists TriggerExplosion walks: a vehicle, a ped or an object.
struct ExplosionTarget {
    std::int32_t id{-1};
    std::uint8_t type{};                     // 2 vehicle, 3 ped, 4 object
    std::uint8_t status{};                   // m_nStatus (+0x36 >> 3): 2 simple
    Matrix matrix;
    std::uint32_t entityFlags{};             // +0x1C: 1 uses collision, 4 static, 0x40000 static waiting for collision
    std::uint32_t physicalFlags{};           // +0x40: 4 no collision force, 0x10..0x80 as CPhysical, 0x800000 explosion proof
    Vector3 moveSpeed{}, turnSpeed{}, frictionMoveSpeed{}, frictionTurnSpeed{};
    float mass{1.0f}, turnMass{1.0f};
    Vector3 centreOfMass{};
    // A vehicle.
    std::int32_t subType{};                  // +0x594: 4 plane, 10 bmx
    bool hasDriver{};                        // m_pDriver
    std::uint16_t bombTimer{};               // +0x4DE
    Vector3 boxMin{}, boxMax{};              // GetColModel()->m_boundBox
    // A ped.
    std::uint32_t pedFlags{};                // +0x46C: 1 standing, 0x100 in a vehicle
    std::int32_t pedType{};                  // +0x598 (6 a cop)
    bool attached{};                         // m_pAttachedTo (+0xFC)
    bool attachedToWreck{};                  // ... is a vehicle with STATUS_WRECKED
    // An object.
    std::uint32_t objectFlags{};             // +0x140: 0x40 exploded
    float uprootLimit{};                     // m_pObjectInfo->m_fUprootLimit
    bool causesExplosion{};                  // m_pObjectInfo->m_bCausesExplosion
    bool glass{};                            // CGlass::IsObjectGlass (0x46A760)
    bool fence{};                            // the model is one of 0x8CD600 / 0x8CD604
    bool fireHydrant{};                      // the model is MI_FIRE_HYDRANT (0x8CD594)
    float boundRadius{};                     // the model's collision sphere radius
};

// The world TriggerExplosion acts on. The vehicle, ped and object lists of a repeat sector, the
// live entities, and the calls of TriggerExplosionSectorList in its order. A call that takes the
// target by reference acts on the live entity and leaves the target equal to it.
class SA_CORE_API ExplosionTargets {
public:
    virtual ~ExplosionTargets() = default;

    float timeStep{1.0f};                    // CTimer::ms_fTimeStep
    std::int32_t playerPed{-1};

    // The entities of CWorld::GetRepeatSector(x, y)'s list (0 vehicles, 1 peds, 2 objects). An
    // entity is in every sector its bounding rectangle overlaps, and the exe handles it once per
    // list it is in: the scan code is advanced but never tested.
    virtual void SectorList(std::int32_t x, std::int32_t y, std::int32_t list, std::vector<std::int32_t>& ids) = 0;
    virtual bool Read(std::int32_t id, ExplosionTarget& target) = 0;
    virtual void Write(const ExplosionTarget& target) = 0;
    virtual bool IsPed(std::int32_t id);     // the creator's m_nType == 3

    // CObject::Explode (0x5A1340), from TryToExplode (0x59F2D0).
    virtual void ObjectExplode(ExplosionTarget& object);
    // SetIsStatic(false) and AddToMovingList (0x542800). The default clears the static bit.
    virtual void SetNotStatic(ExplosionTarget& target);
    // CGlass::WindowRespondsToExplosion(object, point) (0x71C1A0).
    virtual void WindowRespondsToExplosion(ExplosionTarget& object, const Vector3& point);
    // g_fx.TriggerWaterHydrant(position) (0x4A0D70).
    virtual void WaterHydrant(ExplosionTarget& object);
    // CObject::ObjectDamage(amount, nullptr, nullptr, creator, WEAPON_EXPLOSION) (0x5A0D90).
    virtual void ObjectDamage(ExplosionTarget& object, float amount, std::int32_t creator);
    // A BMX with a rider: CEventKnockOffBike(vehicle, its speed, direction, 0, 0, 0x33, ..) to the
    // rider, then CWeapon::GenerateDamageEvent(rider, vehicle, WEAPON_EXPLOSION, damage, 3,
    // the rider's GetLocalDirection(direction)).
    virtual void KnockRiderOff(ExplosionTarget& vehicle, const Vector3& direction, std::int32_t damage);
    // CCarCtrl::SwitchVehicleToRealPhysics (0x423FC0).
    virtual void SwitchToRealPhysics(ExplosionTarget& vehicle);
    // CVehicle::InflictDamage(creator, WEAPON_EXPLOSION, amount, {}) (0x6D7C90). It may blow the
    // vehicle up, which starts another explosion.
    virtual void InflictDamage(ExplosionTarget& vehicle, std::int32_t creator, float amount);
    // A plane's virtual VehicleDamage(1000, 0, creator, &point, &direction, WEAPON_EXPLOSION).
    virtual void PlaneDamage(ExplosionTarget& vehicle, std::int32_t creator, const Vector3& point,
                             const Vector3& direction);
    // CPed::GetLocalDirection(CVector2D(x, y)) (0x5DEF60).
    virtual std::int32_t LocalDirection(const ExplosionTarget& ped, float x, float y);
    // CPedDamageResponseCalculator(creator, damage, WEAPON_EXPLOSION, PED_PIECE_TORSO, false) and
    // CEventDamage(creator, now, WEAPON_EXPLOSION, 3, direction, false, the ped's bInVehicle):
    // AffectsPed, ComputeDamageResponse(ped, response, true), the event to the ped's group.
    virtual void PedDamage(ExplosionTarget& ped, std::int32_t creator, float damage, std::int32_t direction);
    // CCrime::ReportCrime(crime, ped, creator): 5 for a cop, else 4.
    virtual void ReportCrime(std::int32_t crime, ExplosionTarget& ped, std::int32_t creator);
};

// TriggerExplosionSectorList for one entity of a list. The target's speeds, flags and bomb timer
// are changed as the exe changes them.
SA_CORE_API void ExplodeTarget(ExplosionTarget& target, const Vector3& point, float radius, float visibleDistance,
                               std::int32_t victim, std::int32_t creator, bool processVehicleBombTimer, float damage,
                               ExplosionTargets& world);

// CWorld::TriggerExplosion: the sectors from floor((x - radius) / 50 + 60) to
// floor((x + radius) / 50 + 60) (and y), rows of y outside, each sector's vehicles, peds, objects.
SA_CORE_API void TriggerExplosion(const Vector3& point, float radius, float visibleDistance, std::int32_t victim,
                                  std::int32_t creator, bool processVehicleBombTimer, float damage,
                                  ExplosionTargets& world);

// The sector index of a coordinate as TriggerExplosion computes it: floor(v * 0.02f + 60).
SA_CORE_API std::int32_t ExplosionSector(float coordinate);

// CBike::BlowUpCar(culprit, hideExplosion): the fields it writes; the calls are the caller's
// (KillPedsInVehicle, ChangeLawEnforcerState(false), the clump flag, CamShake(0.4, position),
// AddExplosion(this, culprit, EXPLOSION_CAR, position, 0, true, -1, hide), CDarkel). False when
// the bike cannot be damaged (vehicleFlags +0x42A bit 5 clear): nothing happens then.
struct BikeBlowUp {
    Vector3 moveSpeed{};
    std::uint8_t status{};
    std::uint32_t physicalFlags{};           // +0x40: gains bRenderScorched (0x20000000)
    std::uint32_t vehicleFlags{};            // +0x428: loses the engine (0x10) and lights (0x40) bits
    std::uint8_t bombAndLights{};            // +0x4A8: loses the lights override (bits 3, 4)
    float health{};
    std::uint16_t bombTimer{};
};
SA_CORE_API bool BlowUpBike(BikeBlowUp& bike);

// The camera's shake: CCamera::m_fCamShakeForce (+0x12C) and m_nCamShakeStart (+0x5C).
struct CameraShake {
    float force{};
    std::uint32_t start{};
};
// CCamera::CamShake(strength, from) (0x50A9F0): the strength falls off to nothing 100 m from the
// active camera's source and replaces a weaker shake still running.
SA_CORE_API void CamShake(CameraShake& shake, float strength, const Vector3& from, const Vector3& cameraSource,
                          std::uint32_t timeInMilliseconds);
// The shake of CCamera::Process (0x52C7D7): what one rand() adds to the camera's position this
// frame. The force decays by 0.28 a second.
SA_CORE_API Vector3 CameraShakeOffset(const CameraShake& shake, std::uint32_t timeInMilliseconds, std::int32_t rand);

}

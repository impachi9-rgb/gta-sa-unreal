#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <vector>

// The sniper rifle's shot as gta_sa.exe 1.0 US fires it: CWeapon::FireSniper (0x73AAC0) puts a
// bullet into CBulletInfo's pool (AddBullet 0x736010), and CBulletInfo::Update (0x7360D0) moves
// each bullet every frame and tests the line it covered against the world. What a hit does to
// other systems (damage events, crimes, effects, InflictDamage, ObjectDamage, forces, audio) is
// reported in order; the host carries it out. docs/notes/sniper-shot.ru.md has the details.
namespace sa {

// CBulletInfo (0x2C bytes, 8 at 0xC88740). The creator is the host's entity id (-1: none).
struct BulletInfo {
    std::int32_t weaponType{};       // +0x00
    std::int32_t creator{-1};        // +0x04 m_pCreator (the host's ids may be negative; -1 is none)
    float destroyTime{};             // +0x08 m_nDestroyTime: (float)(int)(now + 1000)
    bool active{};                   // +0x0C m_bExists
    Vector3 position{};              // +0x10
    Vector3 velocity{};              // +0x1C metres per 2 time steps (Update moves 0.5 * step)
    std::int16_t damage{};           // +0x28 GetWeaponInfo(type, 1)->m_nDamage
};

// What Update reads from the entity a bullet hits.
struct BulletEntity {
    std::uint8_t type{};             // CEntity::m_nType: 1 building, 2 vehicle, 3 ped, 4 object, 5 dummy
    Vector3 position{};              // CPlaceable::GetPosition
    std::int16_t modelId{};          // +0x22
    // A ped.
    std::int32_t pedState{};         // m_nPedState (+0x530): 0x36 die, 0x37 dead
    std::int32_t pedType{};          // +0x598: 6 cop (CRIME_DAMAGE_COP)
    float contactSurfaceBrightness{}; // +0x12C
    bool hasAssociation800{};        // RpAnimBlendClumpGetFirstAssociation(clump, 0x800) != nullptr
    // An object.
    std::uint8_t colDamageEffect{};  // +0x144
    std::uint32_t physicalFlags{};   // +0x40 (bit 2: infinite mass)
    std::int32_t gunBreakMode{};     // CObjectInfo +0x48
    float smashMultiplier{};         // CObjectInfo +0x34
    float colDamageMultiplier{};     // CObjectInfo +0x18
    float uprootLimit{};             // CObjectInfo +0x14
    bool isStatic{};                 // CEntity::IsStatic (0x4633E0)
};

// What Update reads from a bullet's creator.
struct BulletCreator {
    bool isPed{};                    // m_nType == ENTITY_TYPE_PED
    bool valid{true};                // CPed::IsPointerValid (only asked of a ped)
    std::int32_t attachedTo{-1};     // CPhysical::m_pAttachedTo (+0xFC) of a ped creator
    bool hasPlayerData{};            // CPed::m_pPlayerData (+0x480) of a ped creator
};

enum class BulletCall : std::uint8_t {
    DamageEvent,       // entity, a: damage, b: piece, f: local direction; GenerateDamageEvent(entity, creator, type, ...)
    Crime,             // entity, a: crime type (4, 5 at a cop); CCrime::ReportCrime(a, entity, creator)
    Blood,             // entity, f: brightness; g_fx.AddBlood(point, normal, 8, f)
    DeadPedAnim,       // entity, a: anim id (0x24, or 0x27 with an 0x800 association); BlendAnimation(.., 8.0)
    BurstTyre,         // entity, a: piece; the vehicle's BurstTyre(piece, true)
    TyreBurstFx,       // g_fx.AddTyreBurst(point, normal)
    InflictDamage,     // entity, f: damage; CVehicle::InflictDamage(creator, type, f, point)
    StartFire,         // entity; CFireManager::StartFire(entity, creator, 0.8, 1, 7000, 100)
    ImpactFx,          // a: surface, b: count, f: lighting; g_fx.AddBulletImpact(point, normal, ..)
    ObjectDamage,      // entity, f: amount; CObject::ObjectDamage(f, point, normal, creator, type)
    SetNotStatic,      // entity; SetIsStatic(false), AddToMovingList
    ApplyMoveForce,    // entity, u: force; CPhysical::ApplyMoveForce(u)
    LastBuildingShot,  // a: model; the creator's CPlayerPedData +0x9C
    BulletHitAudio,    // entity, a: surface, f: angle in degrees; AudioEngine.ReportBulletHit
    Glass,             // entity; CGlass::WasGlassHitByBullet(entity, point)
    HeliSniper,        // u: start, v: end; CHeli::TestSniperCollision
};

struct BulletCallRecord {
    BulletCall call{};
    std::int32_t bullet{};           // the pool slot
    std::int32_t entity{-1};
    std::int32_t a{}, b{};
    float f{};
    Vector3 u{}, v{};
    ColPoint point{};                // the hit the call is about
};

// The world Update tests and asks.
class BulletWorld {
public:
    virtual ~BulletWorld() = default;
    virtual BulletCreator Creator(std::int32_t id) = 0;
    // CWorld::ProcessLineOfSight(start, end, point, entity, buildings, vehicles, peds, objects,
    // dummies, no see-through, no camera ignore, shoot-through) with pIgnoreEntity = ignore and
    // bIncludeDeadPeds, bIncludeBikers and bIncludeCarTyres set. entity: the host's id.
    virtual bool ProcessLineOfSight(const Vector3& start, const Vector3& end, ColPoint& point, std::int32_t& entity,
                                    std::int32_t ignore) = 0;
    // CWeapon::CheckForShootingVehicleOccupant (0x73F480): may change the entity and the point.
    virtual void CheckForShootingVehicleOccupant(std::int32_t& entity, ColPoint& point, std::int32_t weaponType,
                                                 const Vector3& start, const Vector3& end) {
        (void)entity, (void)point, (void)weaponType, (void)start, (void)end;
    }
    virtual BulletEntity Entity(std::int32_t id) = 0;
    // CPed::GetLocalDirection (0x5DEF60) of a ped for the 2D vector (x, y).
    virtual std::int32_t LocalDirection(std::int32_t ped, float x, float y) = 0;
    virtual bool Blood() { return true; }                                      // CLocalisation::Blood
    virtual bool SphereVisible(const Vector3& centre, float radius) { (void)centre, (void)radius; return true; }
    virtual float CurrentLighting(std::uint8_t lighting) { (void)lighting; return 0.5f; } // GetCurrentLighting(x, 0.5)
    // Each call as Update makes it: the exe's calls take effect at once, so a later bullet of the
    // same Update sees an object SetNotStatic made moving (the record is also in calls).
    virtual void OnCall(const BulletCallRecord& call) { (void)call; }
};

class SA_CORE_API BulletInfos {
public:
    static constexpr std::int32_t kCount = 8;
    std::array<BulletInfo, kCount> bullets{};

    // CBulletInfo::Initialise (0x735FD0): every slot empty. Shutdown (0x736000) is a bare RET.
    void Initialise();
    // AddBullet (0x736010): the first empty slot; false when all eight fly.
    bool AddBullet(std::int32_t creator, std::int32_t weaponType, std::int16_t damage, const Vector3& position,
                   const Vector3& velocity, std::uint32_t timeInMilliseconds);
    // Update (0x7360D0) with CTimer::m_snTimeInMilliseconds and ms_fTimeStep.
    void Update(std::uint32_t timeInMilliseconds, float timeStep, BulletWorld& world, std::vector<BulletCallRecord>& calls);
};

// CWeapon::FireSniper's inputs: the firer, TheCamera's active camera and the player.
struct SniperFireInputs {
    std::int32_t firer{-1};
    bool firerIsFocusPlayer{};       // firer == FindPlayerPed()
    std::uint8_t firerType{3};       // m_nType: 3 ped, 2 vehicle
    std::int32_t firerPedType{};     // +0x598
    std::int32_t vehicleDriver{-1};  // a vehicle firer's m_pDriver
    std::int32_t weaponType{34};
    std::int16_t damage{};           // GetWeaponInfo(type, 1)->m_nDamage
    std::int16_t activeCameraMode{7};
    Vector3 cameraFront{0.f, 1.f, 0.f};  // Cams[ActiveCam].m_vecFront
    Vector3 cameraSource{};              // Cams[ActiveCam].m_vecSource
    Vector3 playerPosition{};            // FindPlayerPed()'s position (the pad shake)
    std::uint32_t timeInMilliseconds{};
};

struct SniperFireResult {
    bool fired{};
    bool moonShot{};                 // the counter at 0x8D4B60 stepped (the moon grows)
    bool bulletAdded{};
    bool shake{};                    // CPad::GetPad(pedType)->StartShake_Distance(240, 128, player position)
    std::int32_t shakePad{};
    Vector3 shakePosition{};         // and CCamera::CamShakeNoPos(0.2)
    bool crime{};                    // CCrime::ReportCrime(1, firer, crimeCulprit)
    std::int32_t crimeCulprit{-1};
    bool silenced{};                 // the events' "no sound" (silenced pistol or teargas)
    // CEventGunShot(firer, start, start + velocity * 40) and CEventGunShotWhizzedBy(firer,
    // start, start + direction * 40), both into the global event group, then
    // CInterestingEvents::Add(22, firer).
    Vector3 shotStart{}, shotEnd{};
    Vector3 whizzStart{}, whizzEnd{};
};

// CWeapon::FireSniper (0x73AAC0). moonCounter is the global at 0x8D4B60 (0..7).
SA_CORE_API SniperFireResult FireSniper(BulletInfos& bullets, const SniperFireInputs& in, std::int32_t& moonCounter);

}

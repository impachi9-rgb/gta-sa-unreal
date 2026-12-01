#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "WeaponInfo.h"

#include <cstdint>
#include <vector>

// The instant-hit shot of a ped as gta_sa.exe 1.0 US fires it: CWeapon::FireInstantHit
// (0x73FB10, not reversed in gta-reversed) with CCamera::Find3rdPersonCamTargetVector
// (0x514970), CWeapon::TargetWeaponRangeMultiplier (0x73B380) and CGeneral::
// GetRandomNumberInRange (0x41BD90). The world line test, the bone positions and the camera
// come from the host through the structures below; the effects the exe triggers are reported.
// Vehicles as shooters, the two-player camera and the shotgun pellets (SetUpPelletCol) are not
// ported yet. docs/notes/weapons.ru.md has the details.
namespace sa {

// CEntity::m_nType of what the shot meets.
enum class ShotEntityKind : std::uint8_t { None = 0, Building = 1, Vehicle = 2, Ped = 3, Object = 4, Dummy = 5 };

// What the code reads from an entity the shot targets or hits.
struct ShotEntity {
    std::int32_t id{-1};                 // the host's entity id; -1 for none
    ShotEntityKind kind{ShotEntityKind::None};
    Vector3 position{};                  // CPlaceable::GetPosition
    bool isBike{};                       // a vehicle: CVehicle::IsBike
    // A ped: CPed::m_pVehicle != nullptr and that vehicle is not a bike; attached to a
    // vehicle that is not a bike; a player ped (CPed::IsPlayer); its m_vecMoveSpeed.
    bool pedInCarNotBike{};
    bool pedAttachedToCarNotBike{};
    bool isPlayerPed{};
    Vector3 moveSpeed{};
    // A ped target: the aim point. With player data on the shooter, CPed::GetTransformedBonePosition
    // of CPlayerPedData::m_nTargetBone (+0x70) with m_vecTargetBoneOffset (+0x74); else
    // CPed::GetBonePosition(BONE_SPINE1 = 3).
    Vector3 aimPoint{};
};

// The camera state the shot reads (TheCamera at 0xB6F028).
struct ShotCamera {
    std::int16_t activeMode{};           // Cams[ActiveCam].m_nMode
    Vector3 activeFront{0, 1, 0}, activeUp{0, 0, 1}, activeSource{};
    float activeFov{70.0f};              // degrees
    std::int16_t cam0Mode{};             // Cams[0].m_nMode (0xB6F1A8), read for the sway axes
    Vector3 cam0Front{0, 1, 0}, cam0Up{0, 0, 1}; // Cams[0].m_vecFront / m_vecUp (0xB6F32C / 0xB6F350)
    float aspectRatio{4.0f / 3.0f};      // CDraw::ms_fAspectRatio (0xC3EFA4)
    float crosshairMultX{0.53f}, crosshairMultY{0.4f}; // m_f3rdPersonCHairMultX / Y (0xB6EC14 / 0xB6EC10)
};

// The firing ped (FireInstantHit's firingEntity).
struct ShotShooter {
    std::int32_t id{-1};
    Vector3 forward{0, 1, 0};            // matrix forward (+0x10 of the CMatrix)
    std::uint8_t weaponAccuracy{100};    // CPed::m_nWeaponAccuracy (+0x71A)
    std::int32_t pedType{};              // 0/1: CPed::IsPlayer
    bool hasPlayerData{};                // CPed::m_pPlayerData
    bool ducking{};                      // bIsDucking
    bool doomAim{};                      // bDoomAim (m_nSecondPedFlags bit 25)
    bool inVehicle{};                    // bInVehicle
    std::int32_t vehicle{-1};            // CPed::m_pVehicle
    bool vehicleNoIgnore{};              // its byte +0x42D bit 2
    std::int32_t attachedTo{-1};         // CPhysical::m_pAttachedTo
    bool attachedIsVehicle{};
    bool attachedNoIgnore{};             // its byte +0x42D bit 2
    bool gunPointedSuccessfully{};       // CPedIK flags (+0x528) bit 0
    // CTaskSimpleUseGun with m_SkipAim (+0xE): the shot follows ped node 6's bone matrix.
    bool useGunSkipAim{};
    Matrix skipAimBone{};                // that bone's RwMatrix (right, up, at, pos)
    bool IsPlayer() const { return pedType == 0 || pedType == 1; }
};

// The world the shot is tested against.
class ShotWorld {
public:
    virtual ~ShotWorld() = default;
    // CWorld::ProcessLineOfSight(start, end, point, entity, buildings, vehicles, peds,
    // objects, dummies, see-through off, camera ignore off, shoot-through on) with
    // CWorld::pIgnoreEntity set to ignore and bIncludeDeadPeds (and, for the player, bIncludeBikers
    // and bIncludeCarTyres) as given.
    virtual bool ProcessLineOfSight(const Vector3& start, const Vector3& end, ColPoint& point, ShotEntity& entity,
                                    std::int32_t ignore, bool includeBikers, bool includeCarTyres) = 0;
    virtual std::int32_t Rand() = 0;     // rand() (0..32767)
    // CWeapon::DoDoomAiming (0x73CDC0) for AI peds with bDoomAim; may change end.z.
    virtual void DoDoomAiming(const Vector3& start, Vector3& end) { (void)start, (void)end; }
};

// Find3rdPersonCamTargetVector (0x514970): the line from the camera through the crosshair,
// moved onto the muzzle's projection, range long.
SA_CORE_API void Find3rdPersonCamTargetVector(const ShotCamera& camera, float range, const Vector3& muzzle,
                                              Vector3& source, Vector3& target);

// TargetWeaponRangeMultiplier (0x73B380). camMode is TheCamera's active camera mode.
SA_CORE_API float TargetWeaponRangeMultiplier(const ShotEntity* target, bool ownerIsPed, bool ownerIsPlayer,
                                              std::int16_t camMode);

// CPlayerPed::GetWeaponRadiusOnScreen (0x609CD0): the free-aim crosshair's size for the
// weapon info of the player's skill, CPlayerPedData +0x2C (recoil) and bIsDucking.
SA_CORE_API float WeaponRadiusOnScreen(const WeaponInfo& info, std::int32_t weaponType, float recoil, bool ducking);

// What FireInstantHit did.
struct InstantHitResult {
    bool lineTested{};
    Vector3 lineStart{}, lineEnd{};      // the ProcessLineOfSight call
    std::int32_t ignoreEntity{-2};       // pIgnoreEntity written (-2: left as it was)
    bool includeBikers{}, includeCarTyres{};
    ShotEntity hit{};                    // the entity hit after the range cut (id -1: none)
    ColPoint point{};
    bool occupantCheck{};                // CheckForShootingVehicleOccupant was called
    Vector3 shotStart{}, shotEnd{};      // origin and end of the CEventGunShot events
    bool silenced{};
    // DoBulletImpact(firer, hit, muzzle, end, point, 0).
    Vector3 impactStart{}, impactEnd{};
    bool shotgunSpreadSet{};
    float shotgunSpread{};               // the global at 0xB7CD64
    bool recoilChanged{};
    float recoil{};                      // CPlayerPedData +0x2C after the shot
};

// FireInstantHit(ped, origin, muzzle, targetEntity, target, nullptr, gunPointedArg, ...) for a
// ped shooter. recoil is CPlayerPedData +0x2C (the counter Fire's grenades also read).
SA_CORE_API InstantHitResult FireInstantHit(const WeaponInfo& info, std::int32_t weaponType, const ShotShooter& shooter,
                                            float recoil, const Vector3& origin, const Vector3& muzzle,
                                            const ShotEntity* targetEntity, const Vector3* target, bool gunPointedArg,
                                            const ShotCamera& camera, std::uint32_t timeInMilliseconds, ShotWorld& world);

}

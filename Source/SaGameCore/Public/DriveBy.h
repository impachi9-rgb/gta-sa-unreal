#pragma once

#include "Collision.h"
#include "PlayerControl.h"
#include "SaCoreExport.h"
#include "Weapon.h"
#include "WeaponFire.h"
#include "WeaponInfo.h"

#include <cstdint>
#include <span>

// The driver's drive-by as gta_sa.exe 1.0 US runs it: CVehicle::DoDriveByShootings (0x741FD0,
// called by CAutomobile / CBike / CBmx / CQuadBike::ProcessAI and CBoat::ProcessControl),
// CWeapon::FireFromCar (0x73FA20), the shot line of CWeapon::FireInstantHitFromCar (0x73EC40)
// and CWeapon::DoDriveByAutoAiming (0x73D720). FireInstantHitFromCar2 (0x73CBA0: the line test,
// the gun-shot event and DoBulletImpact) is the host's. CTaskSimpleGangDriveBy, which the exe runs
// for passengers, AI drivers and the driver with the Driveby cheat, is below as far as it is
// ported. docs/notes/drive-by.ru.md has the details.
namespace sa {

namespace drive_by_anim {
// ANIM_GROUP_DEFAULT's DRIVEBY_L / R and the low car's DRIVEBYL_L / R; a bike's ride group's
// BIKE_DRIVEBYLHS / RHS / FT; ANIM_ID_NO_ANIMATION_SET.
inline constexpr std::int32_t CarLeft = 0x4A, CarRight = 0x4B, LowCarLeft = 0x4C, LowCarRight = 0x4D;
inline constexpr std::int32_t BikeLeft = 0xCA, BikeRight = 0xCB, BikeFront = 0xCC, None = 0xBF;
}

// What DoDriveByShootings reads of the vehicle, its driver, the pad and the camera.
struct DriveByShootingInputs {
    bool playerDriver{};          // m_pDriver with CPlayerInfo (GetPlayerInfoForThisPlayerPed)
    bool canDoDriveBy{true};      // CPlayerInfo::m_bCanDoDriveBy (+0x153)
    bool pad{true};               // GetPadFromPlayer != nullptr
    std::int16_t carGunFired{};   // CPad::GetCarGunFired
    bool bmx{};                   // the vehicle's +0x594 (m_nVehicleSubType) == 10, VEHICLE_BMX
    bool rideAnimData{};          // the vehicle's GetRideAnimData (vtable +0xBC) is not null: bikes
    std::int32_t rideAnimGroup{}; // its first field, the ride group
    bool lowVehicle{};            // bLowVehicle
    std::int16_t cameraMode{};    // TheCamera.Cams[ActiveCam].m_nMode
    bool obbeCinematicCarCam{};   // TheCamera.m_bObbeCinematicCarCamOn (0xB6F057)
    bool padLookLeft{}, padLookRight{};       // CPad::GetLookLeft / GetLookRight
    bool camLookingLeft{}, camLookingRight{}; // Cams[ActiveCam].m_bLookingLeft / m_bLookingRight
    std::uint32_t timeInMilliseconds{};       // CTimer::m_snTimeInMilliseconds
};

// The calls DoDriveByShootings makes on the driver's weapon.
class DriveByShootingHooks {
public:
    virtual ~DriveByShootingHooks() = default;
    // CWeapon::Update(weapon, nullptr): the state machine with no owner.
    virtual void UpdateWeapon(Weapon& weapon) = 0;
    // CWeapon::FireFromCar(weapon, vehicle, left, right) (FireFromCar below).
    virtual void FireFromCar(Weapon& weapon, bool left, bool right) = 0;
    // CPed::DoGunFlash(driver, 250, false).
    virtual void GunFlash(std::int32_t time) = 0;
};

// What DoDriveByShootings did besides the anims and the hooks.
struct DriveByShootingResult {
    bool ran{};          // past the early returns (driver, CPlayerInfo, m_bCanDoDriveBy, pad, slot 4)
    bool fired{};        // FireFromCar was called
    bool left{}, right{};
    bool stopped{};      // the drive-by anims were faded out (blend delta -8)
};

// DoDriveByShootings (0x741FD0) for the driver's active weapon. anims is the driver's clump.
SA_CORE_API DriveByShootingResult DoDriveByShootings(const DriveByShootingInputs& in, Weapon& weapon,
                                                     const WeaponInfoTable& table, PlayerMoveAnims& anims,
                                                     DriveByShootingHooks& hooks);

// What FireFromCar reads besides the weapon.
struct FireFromCarInputs {
    bool driver{};                // vehicle->m_pDriver != nullptr (the fire sound on its weapon audio)
    bool infiniteAmmoCheat{};     // CCheat CHEAT_INFINITE_AMMO (0x969178)
    bool vehicleStatusNotPlayer{};// (vehicle +0x36 & 0xF8) != 0: m_nStatus != STATUS_PLAYER
    float statsProgress{};        // CStats::GetPercentageProgress()
    std::uint32_t timeInMilliseconds{};
};

// FireFromCar (0x73FA20). instantHit runs FireInstantHitFromCar and returns its result (the exe's
// always returns true). Returns what the exe returns.
template <typename InstantHit>
bool FireFromCar(Weapon& weapon, const WeaponInfoTable& table, const FireFromCarInputs& in, InstantHit&& instantHit,
                 WeaponEvents& events);

// The shot line of FireInstantHitFromCar (0x73EC40) up to DoDriveByAutoAiming.
struct DriveByLineInputs {
    bool bike{};                  // m_nVehicleSubClass == VEHICLE_BIKE (9)
    bool driver{true};            // m_pDriver != nullptr
    Matrix vehicle{};             // the vehicle's CMatrix (right, forward, up, position)
    Vector3 moveSpeed{};          // m_vecMoveSpeed
    float timeStep{};             // CTimer::ms_fTimeStep
    // The driver's right hand (m_apBones[PED_NODE_RIGHT_HAND]'s node) RwMatrix in the anim
    // hierarchy: right, up, at, pos as right, forward, up, position.
    Matrix rightHand{};
};

struct DriveByLine {
    bool ported{true};            // false: the no-driver branch (the col model's random point)
    Vector3 start{}, end{};       // before DoDriveByAutoAiming
};

// The muzzle and the end of FireInstantHitFromCar's line with its three rand() calls. info is
// GetWeaponInfo(type, 1).
SA_CORE_API DriveByLine DriveByShotLine(const WeaponInfo& info, const DriveByLineInputs& in, bool left, bool right,
                                        ShotWorld& world);

// An entity CWorld::FindObjectsInRange(start, |end - start|, 2D, 16, peds) returned.
struct DriveByAimCandidate {
    Vector3 position{};
    bool player{};                // the auto-aiming player (FindPlayerPed) itself
    bool ped{true};               // m_nType == ENTITY_TYPE_PED
    bool dyingOrDead{};           // m_nPedState PEDSTATE_DIE (0x36) / PEDSTATE_DEAD (0x37)
    bool attachedToVehicle{};     // m_pAttachedTo == the shooting vehicle
};

// The radius DoDriveByAutoAiming gives CWorld::FindObjectsInRange (2D, at most 16 peds): |end - start|.
SA_CORE_API float DriveByAimRadius(const Vector3& start, const Vector3& end);

// CVehicle::GetPlaneGunsAutoAimAngle (0x6D3E00) in degrees, 0 for other models.
SA_CORE_API float PlaneGunsAutoAimAngle(std::int32_t modelIndex);

// DoDriveByAutoAiming(player, vehicle, &start, &end, false) (0x73D720): end moves onto the
// candidate nearest to the line (plus 0.15 of its distance to the player). planeOrHeli is the
// vehicle's m_nVehicleClass 3 / 4.
SA_CORE_API void DoDriveByAutoAiming(bool player, const Vector3& playerPosition, std::int32_t vehicleModel,
                                     bool planeOrHeli, const Vector3& vehiclePosition,
                                     std::span<const DriveByAimCandidate> candidates, const Vector3& start,
                                     Vector3& end);

template <typename InstantHit>
bool FireFromCar(Weapon& weapon, const WeaponInfoTable& table, const FireFromCarInputs& in, InstantHit&& instantHit,
                 WeaponEvents& events) {
    if ((weapon.state != WeaponState::Ready && weapon.state != WeaponState::Firing) ||
        static_cast<std::int32_t>(weapon.ammoInClip) < 1) {
        return false;
    }
    if (!instantHit()) {
        return true;
    }
    if (in.driver) {
        events.audio.push_back(weapon_audio::Fire);
    }
    if (!in.infiniteAmmoCheat) {
        if (static_cast<std::int32_t>(weapon.ammoInClip) > 0) {
            --weapon.ammoInClip;
        }
        const auto total = static_cast<std::int32_t>(weapon.totalAmmo);
        if (total < 25000 && total > 0 && (in.vehicleStatusNotPlayer || in.statsProgress < 100.0f)) {
            --weapon.totalAmmo;
        }
    }
    weapon.state = WeaponState::Firing;
    if (weapon.ammoInClip == 0) {
        if (weapon.totalAmmo != 0) {
            weapon.state = WeaponState::Reloading;
            const WeaponInfo* info = table.Get(weapon.type, 1);
            weapon.timeForNextShot = (info ? table.ReloadTime(*info) : 0u) + in.timeInMilliseconds;
        }
    } else {
        weapon.timeForNextShot = in.timeInMilliseconds + 1000;
    }
    return true;
}

}

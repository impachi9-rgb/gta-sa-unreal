#pragma once

#include "Collision.h"
#include "PlayerControl.h"
#include "SaCoreExport.h"
#include "Weapon.h"
#include "WeaponFire.h"
#include "WeaponInfo.h"

#include <cstdint>

// CTaskSimpleGangDriveBy (0x6217D0..0x62D3B0, vtable 0x86D944) as gta_sa.exe 1.0 US runs it:
// passengers, AI drivers (CCarCtrl gang cars, CGangWars, CTaskComplexKillCriminal, the threat
// response), script peds (TASK_DRIVE_BY 0x0713) and the player driver with the Driveby cheat
// (CTaskSimpleCarDrive::ProcessPed, 0x6446B6). gta-reversed has none of it reversed; everything
// here is read from the executable. The ped, its vehicle, the animation clump, the camera and
// the weapon's shot are the host's (GangDriveByHooks). docs/notes/drive-by.ru.md.
namespace sa {

// eDrivebyStyle.
enum class DriveByStyle : std::int8_t {
    FixedLhs = 0, FixedRhs = 1, StartFromLhs = 2, StartFromRhs = 3, AiSide = 4, FixedFwd = 5, FixedBak = 6,
    AiFwdBak = 7, AiAllDirn = 8,
};

namespace gang_drive_by {
// The animation groups ProcessPed picks (ANIM_GROUP_DRIVEBYS / BIKE_DBZ / COP_DBZ / QUAD_DBZ).
inline constexpr std::int32_t GroupDriveBys = 0x48, GroupBike = 0x49, GroupCopBike = 0x4A, GroupQuad = 0x4B;
// The group's anims: the left-hand-seat ones (shooting left, over the roof to the right, forward,
// backward) and the right-hand-seat ones (right, over the roof to the left, forward, backward).
inline constexpr std::int32_t Lhs = 0xE7, TopLhs = 0xE8, LhsFwd = 0xE9, LhsBwd = 0xEA;
inline constexpr std::int32_t Rhs = 0xEB, TopRhs = 0xEC, RhsFwd = 0xED, RhsBwd = 0xEE;
inline constexpr std::int32_t NoAnim = 0xBF; // ANIM_ID_NO_ANIMATION_SET
// The commands of m_nNextCommand / m_nLastCommand: 0 none, 1 aim, 2 fire (the player's button),
// 3 a burst (AI), 6 abort asked (MakeAbortable, not urgent), 7 put the gun away.
inline constexpr std::int8_t CmdNone = 0, CmdAim = 1, CmdFire = 2, CmdBurst = 3, CmdAbort = 6, CmdStop = 7;
// CAnimBlendAssociation flag ANIMATION_STARTED (playing).
inline constexpr std::uint16_t AnimPlaying = 1;
// The seat SetWindowOpenFlag is called for (CVehicle +0x464, +0x468, +0x46C; the driver none).
enum class Seat : std::uint8_t { Driver, FrontPassenger, RearLeft, RearRight, Other };
}

// The task's fields (0x44 bytes in the exe). The association is kept by its anim id: the host's
// FindAssociation returns null once the association has been deleted, which is what the delete
// callback 0x621BE0 (m_pAnimAssoc = nullptr) records in the exe.
struct GangDriveByTask {
    bool isFinished{};            // +0x08
    bool animsReferenced{};       // +0x09 AddAnimBlockRef done
    bool seatRhs{};               // +0x0A
    bool inRangeToShoot{};        // +0x0B
    bool inWeaponRange{};         // +0x0C
    bool reachedAbortRange{};     // +0x0D
    bool fromScriptCommand{};     // +0x0E
    std::int8_t nextCommand{1};   // +0x0F
    std::int8_t lastCommand{};    // +0x10
    std::int8_t burstShots{-1};   // +0x11
    DriveByStyle style{};         // +0x12
    std::int8_t frequency{};      // +0x13 percentage
    std::int8_t fakeShootDirn{-1};// +0x14
    std::int16_t attackTimer{-1}; // +0x16
    std::uint32_t losCheckTime{}; // +0x18
    bool losBlocked{true};        // +0x1C
    float abortRange{};           // +0x20
    std::int32_t requiredAnimId{gang_drive_by::NoAnim}; // +0x24
    std::int32_t requiredAnimGroup{};                  // +0x28 (0: not chosen yet)
    std::int32_t assocAnimId{-1}; // +0x2C m_pAnimAssoc, by its anim id; -1 none
    bool weaponInfoSet{};         // +0x30 m_pWeaponInfo cached on the first step:
    std::int32_t weaponInfoType{}, weaponInfoSkill{}; //   GetWeaponInfo(type, skill) of then
    std::int32_t target{-1};      // +0x34 m_pTargetEntity (the host's id), -1 none
    Vector3 coords{};             // +0x38 the target point (an offset in the target's frame with a target)
};

// CTaskSimpleGangDriveBy::CTaskSimpleGangDriveBy (0x6217D0). targetPos null: (0, 0, 0).
SA_CORE_API GangDriveByTask MakeGangDriveBy(std::int32_t target, const Vector3* targetPos, float abortRange,
                                            std::int8_t frequency, DriveByStyle style, bool seatRhs);

// What the task reads of its target entity.
struct GangDriveByTarget {
    bool present{};
    ShotEntityKind kind{};        // m_nType: ped 3, vehicle 2 (their health is checked)
    float health{1.f};            // CPed +0x540 / CVehicle +0x4C0
    Matrix matrix{};              // GetMatrix (TransformPoint of coords)
};

// What the task reads of its ped, the ped's vehicle, the camera and the pad in one step.
struct GangDriveByPed {
    bool player{};                // CPed::IsPlayer
    std::int32_t weaponType{};    // the active slot's type
    std::int32_t weaponSkill{1};  // CPed::GetWeaponSkill
    WeaponState weaponState{};    // the active slot's state (2: reloading)
    bool hasWeaponObject{};       // CPed::m_pWeaponObject (+0x4F4) != nullptr
    bool inVehicle{};             // bInVehicle (+0x46C bit 8)
    bool hasVehicle{};            // m_pVehicle != nullptr
    float health{100.f};          // m_fHealth
    Vector3 position{};
    bool canPedLeanOut{true};     // CVehicle::CanPedLeanOut(ped) (0x6D5CF0, CanPedLeanOut below)
    // The vehicle: m_nVehicleType (+0x590), m_nVehicleSubType (+0x594), a bike's
    // m_RideAnimData.AnimGroup (+0x640) and LeanAngle (+0x648), the seat, the matrix (or the
    // placement heading without one), m_vecMoveSpeed and the col model's bounding box.
    std::int32_t vehicleType{};
    std::int32_t vehicleSubType{};
    std::int32_t bikeRideGroup{};
    float bikeLeanAngle{};
    gang_drive_by::Seat seat{gang_drive_by::Seat::Driver};
    bool vehicleHasMatrix{true};
    Matrix vehicleMatrix{};
    float vehicleHeading{};       // CPlaceable +0x10 without a matrix
    Vector3 vehicleMoveSpeed{};
    Vector3 boundMin{}, boundMax{};
    // The time: CTimer::m_snTimeInMilliseconds and GetTimeStepInMilliseconds truncated
    // (_ftol(ms_fTimeStep * 0.02 * 1000), GangDriveByStepMs).
    std::uint32_t timeInMilliseconds{};
    std::int32_t timeStepMs{33};
    // The player: TheCamera's active camera (mode, front, source; Find3rdPersonCamTargetVector),
    // CGameLogic::IsCoopGameGoingOn (0x441390) and CPad::GetWeapon.
    ShotCamera camera{};
    bool coopGame{};
    bool padWeapon{};
    GangDriveByTarget target{};
};

// The executable's calls the task makes.
class GangDriveByHooks {
public:
    virtual ~GangDriveByHooks() = default;
    // The animation block of a group: CAnimBlock::bLoaded, CStreaming::RequestModel(IFP block,
    // 8), CAnimManager::AddAnimBlockRef / RemoveAnimBlockRef.
    virtual bool AnimBlockLoaded(std::int32_t group) = 0;
    virtual void RequestAnimBlock(std::int32_t group) = 0;
    virtual void AddAnimBlockRef(std::int32_t group) = 0;
    virtual void RemoveAnimBlockRef(std::int32_t group) = 0;
    // The task's association while it lives (null once deleted).
    virtual AnimAssociationState* FindAssociation(std::int32_t animId) = 0;
    // CAnimManager::BlendAnimation(clump, group, animId, delta) (0x4D4610).
    virtual AnimAssociationState* BlendAnimation(std::int32_t group, std::int32_t animId, float delta) = 0;
    virtual void SetCurrentTime(AnimAssociationState& association, float time) = 0; // 0x4CEA80
    virtual std::int32_t Rand() = 0;                         // rand()
    // CWorld::GetIsLineOfSightClear(from, to, buildings, no vehicles, peds, objects or dummies,
    // see-through, no camera ignore) with CWorld::pIgnoreEntity = the target.
    virtual bool LineOfSightClear(const Vector3& from, const Vector3& to) = 0;
    virtual void SetWindowOpenFlag(std::int32_t door) = 0;   // CVehicle::SetWindowOpenFlag (0x6D3080)
    virtual void AddWeaponModel(std::int32_t modelId) = 0;   // CPed::AddWeaponModel (0x5E5ED0)
    // TheCamera.SetNewPlayerWeaponMode(MODE_AIMWEAPON_FROMCAR = 55, 0, 0) (0x50BFB0).
    virtual void SetPlayerWeaponCameraMode() = 0;
    virtual void SetFreeAiming() = 0;                        // CPlayerPedData +0x34 bit 3 (m_bFreeAiming)
    virtual void SetCanDoDriveBy(bool value) = 0;            // CPlayerInfo::m_bCanDoDriveBy (+0x153)
    virtual void SetTestForShotInVehicle() = 0;              // +0x478 |= 0x100000 (bTestForShotInVehicle)
    virtual void SetBikeFixLeftHand() = 0;                   // CBike +0x7B4 (m_nFixLeftHand) = 1
    virtual void UpdateWeapon() = 0;                         // CWeapon::Update(active slot, ped)
    virtual void Say(std::int16_t context) = 0;              // CPed::Say(context, 0, 1.0, 0, 0, 0)
    // CPedIK: m_nFlags &= ~clear, |= set (bit 0 GUN_POINTED_SUCCESSFULLY, bit 2 the arm IK);
    // PointGunInDirection(heading, pitch, flag, blend) (0x5FDC00).
    virtual void PedIkFlags(std::uint32_t clear, std::uint32_t set) = 0;
    virtual void PointGunInDirection(float heading, float pitch, bool flag, float blend) = 0;
    // CPed::GetBonePosition(bone, false) (0x5E4280) of the ped and of a target ped.
    virtual Vector3 BonePosition(std::int32_t bone) = 0;
    virtual Vector3 TargetBonePosition(std::int32_t bone) = 0;
    // The weapon's fire offset through the right hand's node (m_apBones[6]) matrix of the
    // anim hierarchy (RwV3dTransformPoints).
    virtual Vector3 RightHandPoint(const Vector3& offset) = 0;
    // CPlayerPedData::m_fAttackButtonCounter = 0.
    virtual void ResetAttackButtonCounter() = 0;
    // CWeapon::Fire(active slot, ped, &muzzle, &muzzle, target, targetPos, &origin) (0x742300)
    // then CPed::DoGunFlash(ped, 250, false). targetPos null without a target point.
    virtual void Fire(const Vector3& muzzle, const Vector3& origin, std::int32_t target, const Vector3* targetPos) = 0;
    virtual void GunFlash(std::int32_t time) = 0;
};

// CVehicle::CanPedLeanOut (0x6D5CF0): handlingAnimGroup is tHandlingData +0xDE (the vehicle anim
// group less 0x58: 13 lets only the driver and the front passenger lean out, 14..18 nobody);
// helis, planes, boats and trains (sub type 3, 4, 5, 6) never.
SA_CORE_API bool CanPedLeanOut(std::int32_t handlingAnimGroup, std::int32_t vehicleSubType,
                               bool driverOrFrontPassenger);

// GetTimeStepInMilliseconds truncated (_ftol(ms_fTimeStep * 0.02 * 1000) with the 24-bit precision control).
SA_CORE_API std::int32_t GangDriveByStepMs(float timeStep);

// SetupStaticAnimForPlayer (0x621960): the anim from the camera's look relative to the vehicle,
// camera mode 55 and m_bCanDoDriveBy = false.
SA_CORE_API void SetupStaticAnimForPlayer(GangDriveByTask& task, const GangDriveByPed& ped, GangDriveByHooks& hooks);
// CheckIfThereNoObstaclesForFiring (0x621B10): a line of sight at most every 1750 ms.
SA_CORE_API bool CheckIfThereNoObstaclesForFiring(GangDriveByTask& task, const GangDriveByPed& ped,
                                                  const Vector3& point, GangDriveByHooks& hooks);
// SetupStaticAnimForNPC (0x627600): range, abort range, line of sight and the side from the style.
SA_CORE_API void SetupStaticAnimForNPC(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                                       GangDriveByHooks& hooks);
// BlendAnimation (0x627B20): streams the group, blends the required anim; true when it is in.
SA_CORE_API bool GangDriveByBlendAnimation(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                                           GangDriveByHooks& hooks);

// What FireGun computed.
struct GangDriveByShot {
    bool fired{};
    Vector3 muzzle{}, direction{}, origin{};
    bool hasTargetPos{};
    Vector3 targetPos{};
};
// FireGun (0x627CC0): the muzzle, the aim direction, the point where the line leaves the
// vehicle's bounding box (CWeapon::Fire's originForDriveBy), then the shot.
SA_CORE_API GangDriveByShot GangDriveByFireGun(const GangDriveByTask& task, const GangDriveByPed& ped,
                                               const WeaponInfo& info, GangDriveByHooks& hooks);

// What ProcessAiming computed.
struct GangDriveByAim {
    bool ran{};
    Vector3 target{};
    float heading{}, pitch{};
    bool flag{};
};
// ProcessAiming (0x628350): the gun's heading and pitch towards the target.
SA_CORE_API GangDriveByAim GangDriveByProcessAiming(const GangDriveByTask& task, const GangDriveByPed& ped,
                                                    GangDriveByHooks& hooks);

// MakeAbortable (0x62D290). priority 0 non-urgent, 1 urgent, 2 immediate. eventIsDamageNotAllowed
// is an event of type 9 whose +0x40 or +0xC is false (that abort is refused).
SA_CORE_API bool GangDriveByMakeAbortable(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                                          std::int32_t priority, bool eventIsDamageNotAllowed,
                                          GangDriveByHooks& hooks);

// ProcessPed (0x62D3B0). Returns true when the task is over (the exe's return value).
SA_CORE_API bool GangDriveByProcessPed(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfoTable& table,
                                       GangDriveByHooks& hooks);

// The destructor (0x6218C0): the anim block's reference.
SA_CORE_API void GangDriveByDestroy(GangDriveByTask& task, GangDriveByHooks& hooks);

}

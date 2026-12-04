#pragma once

#include "AnimManager.h"
#include "PedPhysics.h"
#include "PedWeapons.h"
#include "PlayerControl.h"
#include "WeaponFire.h"
#include "WeaponInfo.h"
#include "SaCoreExport.h"
#include "StepRate.h"

#include <array>
#include <cstdint>
#include <memory>

// The gun task of gta_sa.exe 1.0 US: CTaskSimpleUseGun (vtable 0x86D724, 0x3C bytes) with the
// part of CPedIK it drives for a weapon held in both hands (PointGunInDirection, MoveLimb,
// RtQuatRotate) and the part of CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x6859A0) that
// starts and commands it for the player's guns. Ported from the disassembly; gta-reversed is
// the map of names (its ProcessPed is not reversed, and FireGun, AimGun and StartAnim differ
// from the exe). Addresses, divergences and what is not ported are in docs/notes/weapons.ru.md.
namespace sa {

// eGunCommand (m_NextCmd +0xF, m_LastCmd +0x10).
namespace gun_command {
inline constexpr std::int8_t Unknown = -1, None = 0, Aim = 1, Fire = 2, FireBurst = 3, Reload = 4, PistolWhip = 5,
    EndLeisure = 6, EndNow = 7;
}

// AnimationId values the task plays or looks up.
namespace gun_anim {
inline constexpr std::int32_t Walk = 0, Idle = 3, GunStand = 0x31, GunMoveFwd = 0x32, GunMoveL = 0x33,
    GunMoveBwd = 0x34, GunMoveR = 0x35, Gun2Idle = 0x36, GangGunStand = 0xBE, Fight1 = 0xD6, Fight2 = 0xD7,
    Fire = 0xE0, CrouchFire = 0xE1, Reload = 0xE2, CrouchReload = 0xE3;
}

// CPedIK::m_nFlags (CPed +0x528).
namespace ped_ik_flag {
inline constexpr std::uint32_t GunReachedTarget = 0x1, TorsoUsed = 0x2, UseArm = 0x4, SlopePitch = 0x8,
    EverythingUsed = 0x10;
}

// CPed::m_nThirdPedFlags (+0x474) bits the task reads and writes.
namespace gun_ped_flag {
inline constexpr std::uint32_t CalledPreRender = 0x400, TestForBlockedPositions = 0x8000, RightArmBlocked = 0x10000,
    LeftArmBlocked = 0x20000, DuckRightArmBlocked = 0x40000;
inline constexpr std::uint32_t Ducking = 0x4000000;              // m_nPedFlags (+0x46C) bit 26
inline constexpr std::uint32_t UpdateMatricesRequired = 0x4000;  // m_nSecondPedFlags (+0x470) bit 14
}

// The part of CPedIK (CPed +0x50C) the gun uses: m_TorsoOrient (+4 yaw, +8 pitch) and the flags.
struct PedIk {
    float torsoYaw{}, torsoPitch{};
    std::uint32_t flags{};
};

// LimbMovementInfo (0x18 bytes); CPedIK::ms_torsoInfo is at 0x8D22E4.
struct LimbMovementInfo {
    float maxYaw, minYaw, yawD, maxPitch, minPitch, pitchD;
};
SA_CORE_API const LimbMovementInfo& TorsoLimbInfo();

// CPedIK::MoveLimb (0x5FDA60, and 0x5FDB60 with the blend): 0 cannot reach, 1 not there yet,
// 2 reached.
SA_CORE_API std::int32_t MoveLimb(float& yaw, float& pitch, float targetYaw, float targetPitch,
                                  const LimbMovementInfo& info);
SA_CORE_API std::int32_t MoveLimbBlended(float& yaw, float& pitch, float targetYaw, float targetPitch,
                                         const LimbMovementInfo& info, float blend);
// RtQuatRotate(q, axis, degrees, rwCOMBINEPOSTCONCAT) (0x7EB7C0, case 2), with RwV3dNormalize.
SA_CORE_API void RtQuatRotatePostConcat(Quaternion& q, const Vector3& axis, float degrees);

// CPedIK::PointGunInDirection (0x5FDC00): turns m_TorsoOrient towards the heading and pitch and
// rotates the key frame of ped node 1 (BONE_SPINE1). headingRotation is the ped's
// m_fCurrentRotation; matrix2At is the at row of the hierarchy's third matrix
// (RpHAnimHierarchyGetMatrixArray(hier)[2], world space, as the last matrix update left it).
// Returns false when the limb cannot reach.
SA_CORE_API bool PointGunInDirection(PedIk& ik, Quaternion& upperTorso, float currentRotation, const Vector3& matrix2At,
                                     float heading, float pitch, bool flag, float blend);

// CPedIK::RotateTorsoForArm (0x5FDF90): when the target is more than 45 degrees to the left or 60
// to the right of the ped's heading, the neck (ped node 17) and the upper torso (node 1) turn
// about their x axis, half the excess each, at most 45 and 20 degrees in all.
SA_CORE_API void RotateTorsoForArm(Quaternion& neck, Quaternion& upperTorso, float currentRotation,
                                   const Vector3& pedPosition, const Vector3& target);

// What the task reads from an entity it targets (m_TargetEntity, +0x1C).
struct UseGunEntity {
    std::int32_t id{-1};
    bool isPed{};          // CEntity::m_nType == 3
    float health{100.0f};  // CPed::m_fHealth (+0x540)
    Vector3 position{};    // CPlaceable::GetPosition
};

// The entity argument of the IK calls: the target, nothing, or the ped itself.
enum class UseGunIkEntity : std::uint8_t { None, Target, Self };

// The systems the task calls into. The IK chain manager (g_ikChainMan, 0xC15448) is the host's:
// it runs the arm calls with IkPointArmTask and IkChain (IkChain.h); the look-at chain is not ported.
class SA_CORE_API UseGunHost {
public:
    virtual ~UseGunHost() = default;
    virtual bool IkIsLooking() { return false; }                       // 0x6181A0
    virtual bool IkIsArmPointing(std::int32_t /*arm*/) { return false; } // 0x6182B0 (0 right, 1 left)
    virtual bool IkIsFacingTarget(std::int32_t /*arm*/) { return true; } // 0x618330 (1 right, 2 left)
    // IKChainManager_c::LookAt("TaskUseGun", ped, entity, 9999999, bone, position, true, 0.25, 250, 3, false).
    virtual void IkLookAt(UseGunIkEntity /*entity*/, std::int32_t /*bone*/, const Vector3* /*position*/) {}
    // IKChainManager_c::PointArm("CTaskSimpleUseGun", arm, ped, entity, bone, position, speed, blendMs, 100).
    virtual void IkPointArm(std::int32_t /*arm*/, UseGunIkEntity /*entity*/, std::int32_t /*bone*/,
                            const Vector3* /*position*/, float /*speed*/, std::int32_t /*blendMs*/) {}
    virtual void IkAbortPointArm(std::int32_t /*arm*/, std::int32_t /*blendMs*/) {} // 0x6182F0
    virtual void IkAbortLookAt(std::int32_t /*blendMs*/) {}                         // 0x618280
    virtual void RotateTorsoForArm(const Vector3& /*target*/) {}                    // CPedIK 0x5FDF90
    virtual void PointGunAtPosition(const Vector3& /*target*/, float /*blend*/) {}  // CPedIK 0x5FDE20
    // CPedIK::PointGunInDirection: the host applies sa::PointGunInDirection to its clump.
    virtual void PointGunInDirection(float heading, float pitch, bool flag, float blend) = 0;
    virtual void Say(std::int32_t /*context*/) {}                                   // CPed::Say (0xDC)
    // The target entity's bones: CPed::GetBonePosition (0x5E4280) and
    // GetTransformedBonePosition (0x5E01C0).
    virtual Vector3 TargetBonePosition(std::int32_t /*bone*/) { return {}; }
    virtual Vector3 TargetTransformedBonePosition(const Vector3& offset, std::int32_t /*bone*/) { return offset; }
    // The ped's own bones, after the frame's matrix update.
    virtual Vector3 BonePosition(std::int32_t bone) = 0;
    virtual Vector3 TransformedBonePosition(const Vector3& offset, std::int32_t bone) = 0;
    // CWeapon::Fire(ped, &origin, &barrel, m_TargetEntity, targetPosition, nullptr) of the active
    // weapon; targetPosition is m_TargetPos or nullptr. Returns nothing: the task reads the
    // weapon's state afterwards.
    virtual void FireWeapon(const Vector3& origin, const Vector3& barrel, const Vector3* targetPosition) = 0;
    virtual void GunFlash(std::int32_t /*milliseconds*/, bool /*leftHand*/) {}      // CPed::DoGunFlash 0x5DF340
    // CTaskSimpleDuck of a ducking ped (GetTaskDuck(true), 0x6010A0) and its queries.
    virtual bool HasDuckTask() { return false; }
    virtual bool DuckInUseByOtherTasks() { return false; } // 0x61C3D0
    virtual bool DuckStopFireGun() { return false; }       // 0x61C420
    virtual void DuckForceStopMove() {}                    // 0x6924B0
    // The pistol whip's hit (CTaskSimpleFight's hit test at 0x6240B0): melee is not ported.
    virtual void PistolWhipHit(bool /*ducking*/) {}
};

// The ped the task runs on.
struct UseGunPed {
    PedPhysicsState& physics;        // flags, matrix, ped type, rotations, move state
    PedWeapons& weapons;             // the slots, the active one and CPlayerPedData's weapon fields
    PedIk& ik;
    AnimBlendClump& clump;
    std::int32_t animGroup{};        // CPed::m_nAnimGroup (+0x4D4)
    std::int32_t weaponSkill{1};     // CPed::GetWeaponSkill() of the active weapon
    std::int32_t swimmingMoveState{1}; // CPed +0x538, written with the move state
    float lookDirection{};           // CPed +0x73C: a ped without player data aims its gun there
    // CPlayerPedData (when weapons.hasPlayerData): m_fMoveBlendRatio (+0x14), m_fLookPitch
    // (+0x54), m_nTargetBone (+0x70), m_vecTargetBoneOffset (+0x74).
    float moveBlendRatio{};
    float lookPitch{};
    std::int32_t targetBone{};
    Vector3 targetBoneOffset{};

    bool Ducking() const { return (physics.pedFlags[0] & gun_ped_flag::Ducking) != 0; }
    bool IsPlayer() const { return physics.pedType == 0 || physics.pedType == 1; }
};

// What the task reads from the game during one call.
struct UseGunInputs {
    float timeStep{1.0f};                    // CTimer::ms_fTimeStep
    StepRate rate{};                         // not in the exe: docs/notes/sim-rate.ru.md
    // Not in the exe: the weapon tick rate (WeaponTickRate.h). False on the sub-steps that do not
    // close a frame of the aim walk: ProcessPed leaves SetMoveAnim out. moveTimeStep is the time
    // step SetMoveAnim fades the stance with; below zero, timeStep. The defaults are the exe.
    bool moveTick{true};
    float moveTimeStep{-1.0f};
    const AnimManager* anims{};
    const WeaponInfoTable* weaponInfo{};
    ShotCamera camera{};                     // cam0Mode is Cams[0].m_nMode (0xB6F1A8)
    // CPlayerPed::GetPadFromPlayer and its GetPedWalkUpDown / GetPedWalkLeftRight.
    bool hasPad{};
    std::int16_t padWalkUpDown{}, padWalkLeftRight{};
    // CTaskSimpleFight's tables for the pistol whip: the hit time by ducking (0xC17738) and the
    // weapon combo's anim group (0xC17730).
    std::array<float, 2> pistolWhipTime{100.0f, 100.0f};
    std::int32_t pistolWhipAnimGroup{};
};

class SA_CORE_API UseGunTask {
public:
    // 0x61DE60.
    UseGunTask(const UseGunEntity* target, const Vector3& targetPosition, std::int8_t command, std::uint16_t burstLength,
               bool aimImmediate);
    ~UseGunTask();
    UseGunTask(const UseGunTask&) = delete;
    UseGunTask& operator=(const UseGunTask&) = delete;

    bool ProcessPed(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host);                 // 0x62A380
    // 0x624ED0: the frame's shots, after the matrices are updated.
    void SetPedPosition(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host);
    // 0x624E30. priority: 0 leisure, 1 urgent, 2 immediate.
    bool MakeAbortable(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host, std::int32_t priority);
    bool ControlGun(UseGunPed& ped, UseGunHost& host, const UseGunEntity* target, std::int8_t command); // 0x61E040
    bool ControlGunMove(float x, float y, float timeStep);                                      // 0x61E0C0
    // ControlGunMove with the per-axis step given: the executable's is timeStep * 0.07. Only for
    // replaying traces recorded with a plugin that replaces that step (docs/notes/trace-parity.ru.md).
    bool ControlGunMoveStep(float x, float y, float limit);
    bool PlayerPassiveControlGun();                                                             // 0x61E0A0
    void StartCountDown(std::uint8_t frames, bool keepSmaller);                                 // 0x61E160
    void AbortIk(UseGunPed& ped, UseGunHost& host);                                             // 0x61DFA0
    void ClearAnim(UseGunPed& ped, UseGunHost& host);                                           // 0x61E190
    void FinishGunAnim(AnimBlendAssociation& association);                                      // 0x61F3A0

    bool finished{};               // +0x08
    bool inControl{true};          // +0x09
    bool hasMoveControl{};         // +0x0A
    bool hasFiredGun{};            // +0x0B
    bool losBlocked{};             // +0x0C
    std::uint8_t firing{};         // +0x0D bit 0 right hand, bit 1 left hand, this frame
    bool skipAim{};                // +0x0E
    std::int8_t nextCommand{};     // +0x0F
    std::int8_t lastCommand{gun_command::Unknown}; // +0x10
    float moveX{}, moveY{};        // +0x14 m_MoveCmd
    bool hasTarget{};              // +0x1C m_TargetEntity != nullptr
    UseGunEntity target{};
    Vector3 targetPosition{};      // +0x20
    AnimBlendAssociation* anim{};  // +0x2C
    const WeaponInfo* weaponInfo{}; // +0x30
    std::uint16_t burstLength{};   // +0x34
    std::int16_t burstShots{};     // +0x36 (compared signed)
    std::uint8_t countDown{0xFF};  // +0x38
    bool armIk{};                  // +0x39
    bool lookIk{};                 // +0x3A
    bool aimImmediate{};           // +0x3B

private:
    void StartAnim(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host);                   // 0x624F30
    void SetMoveAnim(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host);                 // 0x61E3F0
    void RemoveStanceAnims(UseGunPed& ped, const UseGunInputs& in);                             // 0x61E8E0
    void AimGun(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host);                      // 0x61ED10
    void FireGun(UseGunPed& ped, UseGunHost& host, bool leftHand);                              // 0x61EB10
    void SetTarget(const UseGunEntity* entity);
    void DropAnim();
    void End(UseGunPed& ped, UseGunHost& host);
};

// True when the association's callback is the task's FinishGunAnimCB (0x61F3A0).
SA_CORE_API bool IsUseGunCallback(const AnimBlendAssociation& association);

// The part of CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x6859A0) that runs the gun task for
// the player's instant-hit, area-effect and camera weapons with the PC's mouse aiming
// (CCamera::m_bUseMouse3rdPerson): no lock-on target, no mouse target entity. Other weapons and
// the branches left out are listed in docs/notes/weapons.ru.md.
struct PlayerGunInputs {
    bool padWeapon{};                // CPad::GetWeapon(ped) (0x540180): the fire button
    bool padWeaponNoPed{};           // CPad::GetWeapon(nullptr)
    bool padTarget{};                // CPad::GetTarget (0x540670)
    std::int16_t padWalkUpDown{}, padWalkLeftRight{};
    bool using1stPersonWeaponMode{}; // CCamera::Using1stPersonWeaponMode (0x50BFF0)
    bool attached{};                 // CPed::m_pAttachedTo
    bool onFire{};                   // CPed::m_pFire (a burning ped's first-person weapon works as any)
    bool requirePistolWhip{};        // CTaskSimpleUseGun::RequirePistolWhip (0x61E200): no peds, false
    std::int16_t activeCameraMode{}; // Cams[ActiveCam].m_nMode
    Vector3 activeCameraFront{0, 1, 0};
    // The secondary attack slot holds a task that is not the gun task.
    bool otherAttackTask{};
    std::uint32_t timeInMilliseconds{}; // CTimer::m_snTimeInMilliseconds (the camera's next shot)
};

struct PlayerGunOutputs {
    bool createTask{};               // new CTaskSimpleUseGun(target, (0,0,0), createCommand, 1, false)
    std::int8_t createCommand{};
    bool abortOtherAttackTask{};     // MakeAbortable(ped, URGENT) on the other secondary task
    bool setAimWeaponMode{};         // TheCamera.SetNewPlayerWeaponMode(MODE_AIMWEAPON, 0, 0)
    Vector3 aimingCoors{};           // ... and UpdateAimingCoors
    bool lookPitchSet{};             // m_fLookPitch written (fire without the target button)
    float lookPitch{};
    bool mouseTargetCleared{};       // ClearWeaponTarget / Clear3rdPersonMouseTarget ran
    bool clear3rdPersonMouseTarget{}; // Clear3rdPersonMouseTarget (0x6870ED): no target button
    bool computeMouseTarget{};       // Compute3rdPersonMouseTarget(fire != melee) (MouseTarget.h)
    std::uint8_t weaponAccuracy{};   // CPed::m_nWeaponAccuracy: 95 with CANAIM, else 100
    // 0x6866F4: the camera's fire button in MODE_CAMERA after its next-shot time: CWeapon::Fire
    // (0x742300) of the active weapon from cameraFireOrigin, the ped's matrix * (0, 0, 0.6),
    // with no target and no barrel. No gun task fires the camera.
    bool cameraFire{};
    Vector3 cameraFireOrigin{};
};

// task is the ped's CTaskSimpleUseGun in the secondary attack slot (empty: none); the function
// creates it as the exe's SetTaskSecondary does. Its first ProcessPed runs the same frame.
SA_CORE_API PlayerGunOutputs ProcessPlayerGun(UseGunPed& ped, std::unique_ptr<UseGunTask>& task,
                                              const PlayerGunInputs& pad, const UseGunInputs& in, UseGunHost& host);

// CTaskSimplePlayerOnFoot::PlayerControlZeldaWeapon (0x687C20): the walk stick of a ped whose
// gun task holds a weapon that does not aim with the arm (CTaskSimplePlayerOnFoot::ProcessPed
// 0x688810 picks it) steers the task's move animations. A first-person weapon (rocket launchers,
// sniper rifle, camera) reads the stick only in its first-person camera, through the ped
// overloads of the walk queries; out of it the ped stands. The vector is cut to length 1.
struct ZeldaWeaponInputs {
    bool attached{};                  // CPhysical::m_pAttachedTo (+0xFC): the function does nothing
    // CGameLogic::IsPlayerUse2PlayerControls (0x442020): the two-player branch (heading from the
    // stick, IsPlayerAllowedToGoInThisDirection, the lock-on target's heading) is not ported;
    // with it set the function does nothing and says so (twoPlayerNotPorted).
    bool use2PlayerControls{};
    bool using1stPersonWeaponMode{};  // CCamera::Using1stPersonWeaponMode (0x50BFF0)
    bool mouseOrB73403{true};         // CCamera::m_bUseMouse3rdPerson (0xB6EC2E) || byte_B73403
    bool canDuck{};                   // CTaskSimpleDuck::CanPedDuck (0x692610), asked after DuckJustDown
};

struct ZeldaWeaponOutputs {
    bool ran{};                       // a gun task, not attached: ControlGunMove was called
    float moveX{}, moveY{};           // the vector ControlGunMove got
    bool duckRequested{};             // CPedIntelligence::SetTaskDuckSecondary(0)
    bool twoPlayerNotPorted{};
};

// Computes the vector and the duck request; the caller hands the vector to
// task->ControlGunMove (0x61E0C0) with its time step.
SA_CORE_API ZeldaWeaponOutputs PlayerControlZeldaWeapon(const UseGunTask* task, const PadInput& pad,
                                                        const ZeldaWeaponInputs& in);

}

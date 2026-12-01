#pragma once

#include "SaCoreExport.h"

#include <cstdint>

// On-foot player control ported from the gta_sa.exe 1.0 US disassembly: the CPad queries
// the player uses, CTaskSimplePlayerOnFoot::PlayerControlZelda, CPlayerPed::SetRealMoveAnim,
// the sprint button and energy, and the heading turn of CPed::CalculateNewVelocity.
// Names follow gta-reversed; addresses and divergences are listed in
// docs/notes/player-control.ru.md.
namespace sa {

// CControllerState (0x30 bytes), the state CPad holds after CPad::Update. The host maps its
// keyboard, mouse and gamepad into it (keyboard directions give +-128 on the left stick).
struct ControllerState {
    std::int16_t leftStickX{}, leftStickY{}, rightStickX{}, rightStickY{};
    std::int16_t leftShoulder1{}, leftShoulder2{}, rightShoulder1{}, rightShoulder2{};
    std::int16_t dPadUp{}, dPadDown{}, dPadLeft{}, dPadRight{};
    std::int16_t start{}, select{};
    std::int16_t buttonSquare{}, buttonTriangle{}, buttonCross{}, buttonCircle{};
    std::int16_t shockButtonL{}, shockButtonR{};
    std::int16_t chatIndicated{}, pedWalk{}, vehicleMouseLook{}, radioTrackSkip{};
};

// CRunningScript::GetPadState (0x485B10): button 0..19 is the word of CPad::NewState in this
// order (the sticks, shoulders, d-pad, start, select, the four face buttons and the two
// shocks); any other button is 0.
SA_CORE_API std::int16_t ScriptPadState(const ControllerState& state, int button);

// The CPad fields and queries the on-foot player reads. Update() is the host's copy of
// NewState into OldState that CPad::Update does before it reads the devices.
struct SA_CORE_API PadInput {
    ControllerState newState, oldState;
    std::int16_t mode{};                  // CPad::Mode, +0x10A (0: PC default layout)
    std::int16_t disablePlayerControls{}; // +0x10E
    bool disablePlayerDuck{};             // +0x11A
    bool disableStatsDisplay{};           // +0x117: CStats' help-message gate
    bool disablePlayerExitCar{};          // +0x119
    bool disablePlayerJump{};             // +0x11E (gta-reversed calls it the duck flag)
    bool disablePlayerFireWeapon{};       // +0x11B: no fire at all (GetWeapon, WeaponJustDown)

    void Update(const ControllerState& current) { oldState = newState; newState = current; }

    std::int16_t GetPedWalkLeftRight() const; // 0x53FC90
    std::int16_t GetPedWalkUpDown() const;    // 0x53FD30
    // CPad::GetPedWalkLeftRight(ped) (0x540DC0) and GetPedWalkUpDown(ped) (0x540E20): the walk
    // stick of a first-person weapon camera. 0 with DisablePlayerControls, unless byte_B73403 or
    // CCamera::m_bUseMouse3rdPerson (mouseOrB73403); 0 for an attached ped; otherwise the left
    // stick, because byte_8CD782 is 1 in the image and nothing writes it (the right stick branch
    // is dead). No Mode check, unlike the overloads without a ped.
    std::int16_t GetPedWalkLeftRight(bool pedAttached, bool mouseOrB73403) const;
    std::int16_t GetPedWalkUpDown(bool pedAttached, bool mouseOrB73403) const;
    bool GetSprint() const;                  // 0x5407A0
    bool SprintJustDown() const;              // 0x5407F0
    bool DuckJustDown() const;                // 0x540720
    bool GetDuck() const;                    // 0x540700
    bool ExitVehicleJustDown() const;        // 0x540120
    bool JumpJustDown() const;                // 0x540770
    bool NextStationJustUp() const;           // 0x5405B0: DPadUp released
    bool LastStationJustUp() const;           // 0x5405E0: DPadDown released
    // The ped argument of CPad::GetWeapon / WeaponJustDown: with a ped that has a
    // TASK_SIMPLE_USE_GUN (GetTaskUseGun), whose simplest active task is
    // TASK_SIMPLE_GANG_DRIVEBY (0x3FE), or that is attached (CPhysical +0xFC), left shoulder 1
    // fires too in layouts 0 and 1 (PED_ANSWER_PHONE, Tab on the PC keyboard), unless
    // bDisablePlayerFireWeaponWithL1.
    struct WeaponPed {
        bool present{};                   // a ped is passed (GetWeapon(nullptr) otherwise)
        bool useGunTask{};
        bool gangDrivebyTask{};
        bool attached{};
    };
    // CPad::GetWeapon(ped) (0x540180): circle (+ left shoulder 1) in layouts 0 and 1, cross in
    // 2, right shoulder 1 in 3; 0 with DisablePlayerControls or bDisablePlayerFireWeapon.
    std::int32_t GetWeapon(const WeaponPed& ped) const;
    // CPad::WeaponJustDown(ped) (0x540250): the same buttons' edges.
    bool WeaponJustDown(const WeaponPed& ped) const;
    // WeaponJustDown(nullptr).
    bool WeaponJustDown() const;
    bool GetTarget() const;                   // 0x540670
    bool GetForceCameraBehindPlayer() const;  // 0x540AE0
    std::int16_t AimWeaponLeftRight() const;  // 0x541040 with ped == nullptr

    // The queries below are in PadQueries.cpp (docs/notes/controls.ru.md).
    bool disablePlayerFireWeaponWithL1{};     // +0x11C
    bool disablePlayerCycleWeapon{};          // +0x11D
    bool disablePlayerDisplayVitalStats{};    // +0x11F

    bool CycleWeaponLeftJustDown() const;     // 0x540610
    bool CycleWeaponRightJustDown() const;    // 0x540640
    bool GetExitVehicle() const;              // 0x5400D0
    std::int8_t GetMeleeAttack(bool checkAllButtons) const;      // 0x540340
    std::int8_t MeleeAttackJustDown(bool checkAllButtons) const; // 0x540390
    bool GetEnterTargeting() const;           // 0x5406B0
    bool ShiftTargetLeftJustDown() const;     // 0x540850
    bool ShiftTargetRightJustDown() const;    // 0x540880
    // 0x5408B0; pedAiming: the ped has a use-gun task or its simplest task is type 0x3FE.
    bool GetDisplayVitalStats(bool pedAiming) const;
    bool SniperZoomIn() const;                // 0x540B30
    bool SniperZoomOut() const;               // 0x540B80
    bool GetGroupControlForward() const;      // 0x541190
    bool GetGroupControlBack() const;         // 0x5411B0
    bool ConversationYesJustDown() const;     // 0x5411D0
    bool ConversationNoJustDown() const;      // 0x541200
    bool GroupControlForwardJustDown() const; // 0x541230
    bool GroupControlBackJustDown() const;    // 0x541260
    // 0x540530 (unnamed in gta-reversed): the change-camera button's edge, which CamControl
    // reads only for the frontend click (0x52B6BC). It does not test DisablePlayerControls.
    bool CycleCameraModeJustDown() const;
    // CPad::CycleCameraModeUpJustDown (0x5404A0) and CycleCameraModeDownJustDown (0x5404F0):
    // what CamControl steps the zoom with. Up is select in layouts 0, 2 and 3 and d-pad up in
    // layout 1; down exists only in layout 1 (d-pad down). Neither tests DisablePlayerControls.
    bool CycleCameraModeUpJustDown() const;
    bool CycleCameraModeDownJustDown() const;
    bool HornJustDown() const;                // 0x53FF30
    bool GetHydraulicJump() const;            // 0x53FF70
    std::int16_t GetCarGunUpDown() const;     // 0x53FC10
    std::int16_t GetCarGunLeftRight() const;  // 0x53FC50
    std::int16_t GetCarGunFired() const;      // 0x53FF90: 1 fire, 2 the alternative fire
    std::int16_t CarGunJustDown() const;      // 0x53FFE0
};

enum class PedMoveState : std::int32_t { None, Still, TurnL, TurnR, Walk, Jog, Run, Sprint };

// Animation ids and groups SetRealMoveAnim uses (AnimationId / AssocGroupId).
namespace move_anim {
inline constexpr std::int32_t Walk = 0, Run = 1, Sprint = 2, Idle = 3, WalkStart = 5, RunStop = 6,
    RunStopR = 7, IdleTired = 10, IdleArmed = 11, IdleChat = 12, TurnL = 137, TurnR = 138;
inline constexpr std::int32_t GroupDefault = 0, GroupFatTired = 0x4C, MotionGroupFat = 0x37;
}

// CAnimBlendAssociation flags (m_Flags) the move code reads or writes.
namespace anim_flag {
inline constexpr std::uint16_t Playing = 1, Looped = 2, BlendAutoRemove = 4;
}

// The CAnimBlendAssociation fields the move code reads and writes. totalTime is the
// hierarchy's m_fTotalTime and is read only.
struct AnimAssociationState {
    float blendAmount{}, blendDelta{}, currentTime{}, speed{1.f}, timeStep{};
    std::uint16_t flags{};
    float totalTime{};
};

// The ped's animation clump, implemented by the host's animation system. Pointers stay valid
// until DeleteAssociation or the host's own animation update removes the association.
class PlayerMoveAnims {
public:
    virtual ~PlayerMoveAnims() = default;
    virtual AnimAssociationState* GetAssociation(std::int32_t animId) = 0;                  // 0x4D68B0
    virtual AnimAssociationState* AddAnimation(std::int32_t group, std::int32_t animId) = 0; // 0x4D3AA0
    virtual AnimAssociationState* BlendAnimation(std::int32_t group, std::int32_t animId,
        float delta) = 0;                                                                    // 0x4D4610
    virtual void SetCurrentTime(AnimAssociationState& association, float time) = 0;        // 0x4CEA80
    // SetDeleteCallback(CPed::RestoreHeadingRateCB, ped) (0x4CEBC0, 0x5DFD70): when the
    // association is deleted, the host calls PlayerControl::RestoreHeadingRate.
    virtual void SetRestoreHeadingRateOnDelete(AnimAssociationState& association) = 0;
    // The association's scalar deleting destructor, including its delete callback.
    virtual void DeleteAssociation(AnimAssociationState& association) = 0;
};

// CPed and CPlayerPedData fields the control code owns.
struct PlayerPedState {
    PedMoveState moveState{PedMoveState::Still}; // CPed::m_nMoveState
    float currentRotation{};                     // CPed::m_fCurrentRotation (heading, radians)
    float aimingRotation{};                      // CPed::m_fAimingRotation (desired heading)
    float headingChangeRate{15.f};               // CPed::m_fHeadingChangeRate (degrees per step)
    bool resetWalkAnims{};                       // CPed::bResetWalkAnims
    float moveBlendRatio{};                      // CPlayerPedData::m_fMoveBlendRatio
    float timeCanRun{};                          // CPlayerPedData::m_fTimeCanRun (energy)
    float moveSpeed{};                           // CPlayerPedData::m_fMoveSpeed (sprint button counter)
    bool adrenaline{};                           // CPlayerPedData::m_bAdrenaline
    std::uint32_t adrenalineEndTime{};           // CPlayerPedData::m_nAdrenalineEndTime
    bool sprintDisabled{};                       // CPlayerPedData::m_bPlayerSprintDisabled
    float fightMoveX{}, fightMoveY{};            // CPlayerPedData +0x0C / +0x10: the fight stance's step
    std::int32_t onFootTimer{};                  // CTaskSimplePlayerOnFoot +0x10: idle time in a fight, ms
};

// What CTaskSimplePlayerOnFoot::PlayerControlFighter (0x687530) reads besides the pad.
struct FighterInputs {
    float timeStep{1.f};          // CTimer::ms_fTimeStep
    float cameraOrientation{};    // TheCamera.m_fOrientation (0xB6F178)
    bool mouse3rdPerson{true};    // CCamera::m_bUseMouse3rdPerson (0xB6EC2E)
    bool use2PlayerControls{};    // CGameLogic::IsPlayerUse2PlayerControls (0x442020): not ported
    bool weaponFires{};           // the active weapon's CWeaponInfo::m_nWeaponFire != 0 (melee is 0)
    bool canDuck{true};           // CTaskSimpleDuck::CanPedDuck
    std::int8_t lastCommand{};    // CTaskSimpleFight +0x27, compared signed
    bool hasTarget{};             // CPed::m_pTargetedObject (+0x71C) is set
    float targetX{}, targetY{}, targetZ{};    // its position
    float positionX{}, positionY{}, positionZ{}; // the ped's position
    float rightX{1.f}, rightY{}, rightZ{};    // the ped's matrix right (+0x00) ...
    float forwardX{}, forwardY{1.f}, forwardZ{}; // ... and forward (+0x10) rows
};

struct FighterOutputs {
    std::int8_t command{-1};      // CTaskSimpleFight::ControlFight's command, -1 when not called
    bool duckRequested{};         // CPedIntelligence::SetTaskDuckSecondary(0)
    bool canDuckAsked{};          // CTaskSimpleDuck::CanPedDuck was asked (C pressed on the way out)
    bool twoPlayerNotPorted{};    // the second player's branch was asked for and skipped
};

// What the original reads from other systems during one player update.
struct PlayerControlInputs {
    float timeStep{1.f};                 // CTimer::ms_fTimeStep
    std::uint32_t timeInMilliseconds{};  // CTimer::m_snTimeInMilliseconds
    float cameraOrientation{};           // TheCamera.m_fOrientation = atan2(front.x, front.y), GTA axes
    std::int16_t cameraMode{4};          // TheCamera.Cams[ActiveCam].Mode (4: MODE_FOLLOWPED)
    float statsHeadingChangeRate{15.f};  // m_pStats->m_fHeadingChangeRate
    float timeCanRunMax{150.f};          // CStats::GetFatAndMuscleModifier(STAT_MOD_TIME_CAN_RUN)
    std::int32_t animGroup{};            // CPed::m_nAnimGroup
    std::int32_t defaultPlayerMotionGroup{0x36}; // CPedClothesDesc::GetDefaultPlayerMotionGroup
    std::int32_t pedState{1};            // CPed::m_nPedState (0x36 DIE, 0x37 DEAD skip the turn)
    std::int32_t activeTaskType{-1};     // primary active task type, -1 when there is none
    bool attached{};                     // CPed::m_pAttachedTo != nullptr
    bool heavyWeapon{};                  // active weapon's CWeaponInfo flag bHeavy
    bool standingOnUntouchedStatic{};    // contact entity is static and has not been touched
    bool holdingEntityWithAnim{};        // TaskHold with an animation association
    bool surfaceCantSprint{};            // g_surfaceInfos.CantSprintOn(m_nContactSurface)
    bool runAnimIsSprintAnim{};          // anim group RUN and SPRINT share one hierarchy
    bool inTheAir{}, landing{};          // CPed::bIsInTheAir, bIsLanding
    bool canDuck{true};                  // CTaskSimpleDuck::CanPedDuck
    bool taskFighting{}, taskUseGun{}, taskDuck{}, taskThrow{}, taskJetPack{};
    bool buildingWithinHalfMetre{};      // CWorld::TestSphereAgainstWorld(pos, 0.5, buildings)
    bool doesNotGetTired{};              // CPlayerInfo::m_bDoesNotGetTired
    bool adrenalineCheat{};              // CCheat::m_aCheatsActive[CHEAT_ADRENALINE_MODE]
    bool avoidJumpingAndDucking{};       // PlayerControlZelda argument
};

struct PlayerControlOutputs {
    bool duckRequested{};      // CPedIntelligence::SetTaskDuckSecondary(0)
    bool clearWeaponTarget{};  // CPlayerPed::ClearWeaponTarget before a jump
    bool jumpRequested{};      // SetTask(new CTaskComplexJump, TASK_PRIMARY_PRIMARY)
    bool statsSprinting{};     // CStats::UpdateStatsWhenSprinting
    bool statsRunning{};       // CStats::UpdateStatsWhenRunning
    bool timeScaleSet{};       // adrenaline wrote CTimer::ms_fTimeScale
    float timeScale{1.f};
};

enum class SprintType : std::int32_t { Ground, Bmx, Water, Underwater };

class SA_CORE_API PlayerControl {
public:
    PlayerPedState& State() { return state_; }
    const PlayerPedState& State() const { return state_; }

    // One player frame of CTaskSimplePlayerOnFoot::ProcessPed in its default branch
    // (not ducked, not fighting, no non-arm aiming gun), then the heading turn of
    // CPed::ProcessControl and the energy step of CPlayerPed::ProcessControl.
    PlayerControlOutputs ProcessFrame(const PadInput& pad, const PlayerControlInputs& in,
        PlayerMoveAnims& anims);

    // The parts, in the order ProcessFrame calls them.
    void PlayerControlZelda(const PadInput& pad, const PlayerControlInputs& in, PlayerMoveAnims& anims,
        PlayerControlOutputs& out);                                        // 0x6883D0
    void SetRealMoveAnim(const PadInput& pad, const PlayerControlInputs& in, PlayerMoveAnims& anims,
        PlayerControlOutputs& out);                                        // 0x60A9C0
    float ControlButtonSprint(const PadInput& pad, const PlayerControlInputs& in, SprintType type); // 0x60A610
    float GetButtonSprintResults(SprintType type) const;                  // 0x60A820
    bool HandleSprintEnergy(bool sprint, float rate, const PlayerControlInputs& in); // 0x60A550
    void CalculateNewHeading(const PlayerControlInputs& in);              // 0x5E4C50 .. 0x5E4F3D (player)
    void UpdateSprintEnergy(const PlayerControlInputs& in);               // 0x60F17C .. 0x60F1F5
    void RestoreHeadingRate(float statsHeadingChangeRate) { state_.headingChangeRate = statsHeadingChangeRate; } // 0x5DFD60
    // CTaskSimplePlayerOnFoot::ProcessPed runs this instead of PlayerControlZelda while the ped
    // has a fight task (and its previous move state is below run): the walk stick steps the
    // stance (fightMoveX/Y, commands 3..6) or ends the fight (15, 16, 17), C ducks (18).
    FighterOutputs PlayerControlFighter(const PadInput& pad, const FighterInputs& in); // 0x687530

private:
    PlayerPedState state_;
};

SA_CORE_API float LimitRadianAngle(float angle);                                     // 0x53CB50
SA_CORE_API float GetRadianAngleBetweenPoints(float x1, float y1, float x2, float y2); // 0x53CBE0
SA_CORE_API float TimeCanRunModifier(float staminaStat);                              // 0x559AF0 case 7

}

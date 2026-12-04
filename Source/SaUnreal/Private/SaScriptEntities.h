#pragma once

// The entities the mission scripts create (docs/notes/script-entities.ru.md): the peds and cars
// behind CPool-style script handles, shared by FSaScriptWorld (SaScriptWorld.cpp) and the peds'
// host (SaScriptPeds.cpp).
#include "CoreMinimal.h"

#include "BikeRiderAnims.h"
#include "CarAI.h"
#include "CarDriveTasks.h"
#include "GangDriveBy.h"
#include "PedWeapons.h"
#include "UseGun.h"
#include "PlayerGoToPoint.h"
#include "ScriptPedTasks.h"
#include "TimeCycle.h"
#include "VehicleRecording.h"

#include <memory>
#include <string_view>

namespace sa
{
struct AnimBlendHierarchy;
class AnimBlendClump;
}

class ASaBootstrapGameMode;
class ASaVehicle;
class USkeletalMesh;
class FSaScriptTaskRecords;
namespace sa {
struct Train;
}

struct FScriptEntities
{
    struct FPed
    {
        std::int32_t Model{};
        std::int32_t PedType{};
        sa::Vector3 Position{}; // the ped's centre, as CPed::GetPosition
        float Heading{};        // degrees
        float Health{100.f};
        std::int32_t Car{-1};
        std::int32_t Seat{-1};  // -1 the driver, else the passenger seat
        bool Alive{true};
        // The drawn ped (FSaScriptPedHost): the ambient ped id of its clump and actor, the model
        // whose mesh and animation group it draws with.
        int32 DrawId{};
        int32 DrawModel{-1};
        bool Spawned{};
        bool SpawnLogged{};
        sa::ScriptPedTaskState Tasks;
        bool TaskStarted{};
        int32 MoveAnim{-1};
        const void* NamedAnim{}; // the hierarchy of the running TASK_PLAY_ANIM
        bool NamedAnimHoldsLast{}; // its lockFinal: ~CTaskSimpleAnim keeps the last frame
        // CBike::ProcessRiderAnims' outputs for the ped driving a bike (bug 260).
        sa::BikeRiderAnimsState RiderAnims;
        int32 RouteIndex{};
        // The running TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION once the ped sits in the car
        // (SaBootstrapCarMission.cpp): its CTaskComplexCarDrive state.
        sa::CarDriveTask CarTask;
        bool HasCarTask{};
        // SET_CHAR_CANT_BE_DRAGGED_OUT (0x039E): CPed::bDontDragMeOutCar (+0x46C bit 29);
        // SET_CHAR_STAY_IN_CAR_WHEN_JACKED (0x0526): CPed::bStayInCarOnJack (+0x470 bit 23).
        bool DontDragMeOutCar{};
        bool StayInCarOnJack{};
        bool ScriptDecisionMaker{}; // SET_CHAR_DECISION_MAKER (0x060B) was used on it
        // The player's car entry pulls the ped out or makes it get out (SaBootstrapCarJack.cpp):
        // that code moves and draws it, FSaScriptPedHost::Step leaves it alone.
        bool HeldByCarJack{};
        // CPed::m_aWeapons as GIVE_WEAPON_TO_CHAR and SET_CURRENT_CHAR_WEAPON leave them (the
        // weapon model is not drawn on script peds), m_nWeaponAccuracy (+0x71A, 60 from
        // CPed::CPed, SET_CHAR_ACCURACY) and m_nWeaponSkill (+0x72C, 1, SET_CHAR_WEAPON_SKILL).
        sa::PedWeapons Weapons;
        std::uint8_t WeaponAccuracy{60};
        std::uint8_t WeaponSkill{1};
        // TASK_DRIVE_BY (SaScriptPedDriveBy.cpp): the running CTaskSimpleGangDriveBy, the ped's
        // CPedIK flags and torso, and the aim ProcessAiming asked for this step, which is put on
        // the clump after its animation update.
        sa::GangDriveByTask DriveBy;
        bool HasDriveBy{};
        sa::PedIk Ik;
        bool AimPending{};
        float AimHeading{}, AimPitch{}, AimBlend{};
        bool AimFlag{};
        int32 GunflashSteps{};
    };
    struct FCar
    {
        std::int32_t Model{};
        FString Name;
        FString Type;           // vehicles.ide type: car, bike, bmx, ...
        ASaVehicle* Actor{};
        sa::Vector3 Position{};
        float Heading{}; // degrees
        bool Alive{true};
        float Health{1000.f};   // CVehicle::m_fHealth: 1000 when CREATE_CAR makes it
        sa::Train* Train{};     // CREATE_MISSION_TRAIN: the engine
        // Its CAutoPilot and whether its driver's task drives it (SaBootstrapCarMission.cpp).
        sa::AutoPilot Pilot;
        bool AiDriven{};
        bool AiLogged{};
        std::uint8_t UnportedMission{};
        // CTheScripts::CleanUpThisVehicle made it a random vehicle (bug 270): CCarCtrl may
        // remove it; its handle stays valid while the car exists.
        bool Released{};
    };
    TMap<std::int32_t, FPed> Peds;
    TMap<std::int32_t, FCar> Cars;
    // Each car's CVehicleRecording view (its physics); on the heap, the playbacks point at them.
    TMap<std::int32_t, TUniquePtr<sa::VehicleRecordingCar>> RecordingCars;
    std::int32_t NextPed{2};
    std::int32_t NextCar{1};
    // vehicles.ide: model id -> (name, type).
    TMap<std::int32_t, TPair<FString, FString>> VehicleModels;

    std::int32_t AddPed(const FPed& Ped)
    {
        const std::int32_t Handle = (NextPed++ << 8) | 1;
        FPed& Added = Peds.Add(Handle, Ped);
        Added.DrawId = -300000 - (Handle >> 8);
        return Handle;
    }
};

// Draws and moves the peds a script creates with the ambient peds' clump, mesh and animation
// code, and carries out their scripted tasks (sa::ScriptPedTaskState).
class FSaScriptPedHost
{
public:
    FSaScriptPedHost(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities);
    ~FSaScriptPedHost();

    // LOAD_SPECIAL_CHARACTER: the slot's model (SPECIAL01 + slot - 1) draws as the named model.
    void LoadSpecialCharacter(int Slot, std::string_view Name);
    bool HasSpecialCharacterLoaded(int Slot);
    // REQUEST_MODEL / HAS_MODEL_LOADED for ped models: the cooked mesh is read in the background;
    // other models (and peds without a cooked mesh) count as loaded at once.
    void RequestModel(int Model);
    bool HasModelLoaded(int Model);
    // REQUEST_ANIMATION: content/anims/<block>.glb read into CAnimManager's blocks.
    void RequestAnimation(std::string_view Block);
    bool HasAnimationLoaded(std::string_view Block);

    void Created(std::int32_t Handle);
    void Removed(std::int32_t Handle);
    // The ped was moved by a command (coordinates, a car): drawn there at once.
    void Placed(std::int32_t Handle);
    // CRunningScript::GivePedScriptedTask: a ped handle of -1 adds the task to the open sequence.
    void Give(std::int32_t Handle, const sa::ScriptPedTask& Task);
    void ClearTasks(std::int32_t Handle);
    // CPedScriptedTaskRecord (SaScriptTaskRecords.cpp): a task or sequence the host gave a ped
    // outside Give (PERFORM_SEQUENCE_TASK) gets its record here; GET_SCRIPT_TASK_STATUS.
    void RecordGiven(std::int32_t Handle, std::int32_t Command);
    std::int32_t TaskStatus(std::int32_t Handle, std::int32_t Command) const;
    bool IsRespondingToEvent(std::int32_t Handle, std::int32_t Event);
    bool IsPlayingAnim(std::int32_t Handle, std::string_view Anim);
    float AnimCurrentTime(std::int32_t Handle, std::string_view Anim);
    // One 30 Hz step of every script ped: its task, animation and drawn pose.
    void Step();
    // The car jack put the ped out of its car (CTaskSimpleCarSetPedSlowDraggedOut /
    // CTaskSimpleCarSetPedOut): on foot at the point, drawn again at once without a car.
    void PutOutOfCar(std::int32_t Handle, const sa::Vector3& Centre, float HeadingDegrees);

    sa::ScriptTaskSequences Sequences;

    // CTaskComplexCarDrive's destructor when the ped's driving task goes (it ends, another task
    // replaces it, the tasks are cleared, the ped is removed): the car's CAutoPilot as it was
    // before the task (SaBootstrapCarMission.cpp).
    void EndCarDriveTask(FScriptEntities::FPed& Ped);

    // TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION given to the player while he drives the task's
    // car (SaBootstrapCarMission.cpp): CTaskComplexCarDrive in his primary slot. The car's AI
    // steers it (FSaScriptWorld::PlayerCarAIControls); the task's record is kept here, as for a
    // script ped. -1 when he has none.
    std::int32_t PlayerDriveCar() const { return bPlayerDriving ? PlayerDriver.Car : -1; }
    void StepPlayerDrive();
    void EndPlayerDrive();

    // The player's scripted tasks and sequences (SaScriptPlayerTasks.cpp): the vending machines'
    // TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM, TASK_PICK_UP_OBJECT and TASK_PLAY_ANIM_SECONDARY in
    // a PERFORM_SEQUENCE_TASK (bug 305). PlayerTaskControlsPed: a task holds the primary slot, so
    // CTaskSimplePlayerOnFoot does not run. PlayerTaskWalk: the walk of
    // CTaskComplexGoToPointAndStandStill in the place of the player's on-foot control (true while
    // it walks). PlayerTaskStep: the task's ProcessPed in CPedIntelligence::Process, before
    // CPed::CalculateNewVelocity reads the animation shift.
    bool PlayerTaskControlsPed() const;
    bool PlayerTaskWalk(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out);
    void PlayerTaskStep();
    bool GivePlayerTask(const sa::ScriptPedTask& Task);
    void PlayerPerformSequence(const sa::ScriptTaskSequences::Sequence& Sequence);
    void PlayerClearTasks();

    // The centre of a ped put at a point: a z of -100 or less is the ground under x, y.
    static sa::Vector3 PedCentre(ASaBootstrapGameMode& Mode, const sa::Vector3& At);

private:
    int32 DrawModelFor(int Model) const;
    USkeletalMesh* Mesh(int32 DrawModel);
    void Spawn(std::int32_t Handle, FScriptEntities::FPed& Ped);
    void Despawn(FScriptEntities::FPed& Ped);
    void RunTask(std::int32_t Handle, FScriptEntities::FPed& Ped, bool& bMoving, sa::Vector3& Target);
    // TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION for a ped (SaBootstrapCarMission.cpp): true when
    // the task is over.
    bool RunCarDriveTask(FScriptEntities::FPed& Ped, const sa::ScriptPedTask& Task);
    void EndNamedAnim(FScriptEntities::FPed& Ped);
    // CVehicle::ProcessDrivingAnims of a script ped driving a bike (bugs 259, 260).
    void StepBikeDriverAnims(FScriptEntities::FPed& Ped, sa::AnimBlendClump& Clump);
    // TASK_DRIVE_BY of a script ped (SaScriptPedDriveBy.cpp, bug 257): CTaskSimpleGangDriveBy's
    // ProcessPed for one step, true when the task is over; its MakeAbortable and destructor when
    // it ends or goes; the aim on the clump after the animation update; and CCivilianPed's
    // CWeapon::Update of the active weapon after the tasks.
    bool RunDriveByTask(std::int32_t Handle, FScriptEntities::FPed& Ped, const sa::ScriptPedTask& Task);
    void EndDriveByTask(FScriptEntities::FPed& Ped);
    void ApplyDriveByAim(FScriptEntities::FPed& Ped, sa::AnimBlendClump& Clump);
    void UpdatePedWeapon(FScriptEntities::FPed& Ped);
    void LogOnce(const FString& What);
    // The player's TASK_PLAY_ANIM (SaScriptPlayerAnim.cpp): the named clip on CJ's clump, as the
    // shop scripts play the changing-room, chair and pose clips.
    void PlayerPlayAnim(const sa::ScriptPedTask& Task);
    void PlayerClearAnim();
    void PlayerClearAnimTask(bool bImmediately);
    float PlayerAnimCurrentTime(std::string_view Anim);
    // The clip of the player's current CTaskSimpleRunNamedAnim and whether the task holds its
    // last frame; nullptr without one.
    FScriptEntities::FPed PlayerDriver; // the player's driving task, as a script ped's record
    sa::ScriptPedTask PlayerDriveTask;
    bool bPlayerDriving{};
    // The player's scripted task (CPedScriptedTaskRecord) and the state of its running task:
    // the phase (0 the walk of 0x0804's CTaskComplexGoToPointAndStandStill, 1 the slide with its
    // clip), CTaskSimpleSlideToCoord's flags (+0x78: 1 first frame, 2 has a clip) and end time
    // (+0x7C), and the finish of the task's clip.
    void StartPlayerTask();
    void EndPlayerTaskClip();
    const sa::AnimBlendHierarchy* PlayerTaskClip(const sa::ScriptPedTask& Task);
    sa::ScriptPedTaskState PlayerTasks;
    bool bPlayerTaskStarted{};
    int32 PlayerTaskPhase{};
    uint8 PlayerSlideFlags{};
    std::uint32_t PlayerSlideEnd{0xFFFFFFFFu};
    sa::GoToPointTask PlayerWalk;
    const sa::AnimBlendHierarchy* PlayerTaskAnim{};
    bool bPlayerTaskAnimHoldsLast{};
    bool bPlayerTaskAnimDone{};
    uint32 PlayerTaskToken{};
    const sa::AnimBlendHierarchy* PlayerNamedAnim{};
    bool bPlayerAnimHoldsLastFrame{};

    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
    TUniquePtr<FSaScriptTaskRecords> TaskRecords; // on the heap: the records stay where they are
    TMap<int32, FString> SpecialNames;   // slot -> model name
    TMap<FString, int32> SpecialModels;  // model name -> the draw model id it is registered as
    int32 NextSpecialModel{40000};
    TSet<FString> Logged;
};

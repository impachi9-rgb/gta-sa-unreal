#pragma once

#include "TimeCycle.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// The tasks the TASK_* commands give the peds a script created, as the script sees them: the
// command each records (CPedScriptedTaskRecord, 0xC0B1E8), the task sequences
// (CTaskSequences, 64 CTaskComplexSequence of 8 tasks) and the parameters each command's case
// builds its task from in gta_sa.exe 1.0 US. The host carries the tasks out on the ped it draws
// (docs/notes/script-entities.ru.md lists which ones and how far).
namespace sa {

enum class ScriptTaskKind : std::uint8_t {
    StandStill,          // 0x05BA CTaskSimpleStandStill
    GoToPoint,           // 0x05D3 CTaskComplexGoToPointAndStandStill(Timed), 0x0603 ...AnyMeans
    FollowRoute,         // 0x05D8 CTaskComplexFollowPointRoute
    GotoCharOffset,      // 0x06A8 CTaskComplexGoToPointAndStandStillTimed at an offset of a ped
    TurnToFaceChar,      // 0x0639 CTaskComplexTurnToFaceEntityOrCoord
    PlayAnim,            // 0x0605, 0x0812 CTaskSimpleRunNamedAnim
    EnterCarAsDriver,    // 0x05CB CTaskComplexEnterCarAsDriverTimed
    EnterCarAsPassenger, // 0x05CA CTaskComplexEnterCarAsPassengerTimed
    WarpIntoCarAsDriver, // 0x072A CTaskSimpleCarSetPedInAsDriver
    LeaveCar,            // 0x05CD, 0x0633 CTaskComplexLeaveCar
    LeaveCarImmediately, // 0x0622 CTaskComplexLeaveCar with no door
    Wander,              // 0x05DE CTaskComplexWanderStandard
    CarDriveToCoord,     // 0x05D1 CTaskComplexDriveToPoint (CarDriveTasks.h)
    CarMission,          // 0x06E1 CTaskComplexCarDriveMission (CarDriveTasks.h)
    DriveBy,             // 0x0713 CTaskSimpleGangDriveBy from the script (GangDriveBy.h)
    SlideToCoordAndPlayAnim, // 0x0804 CTaskSimpleSlideToCoord with its named clip (vending machines)
    PickUpObject,        // 0x070A CTaskSimplePickUpEntity (its clip; holding the object is not ported)
    PlayAnimSecondary,   // 0x0A1A CTaskSimpleRunNamedAnim for the secondary slot
    NotCarriedOut,       // a command whose task the host does not carry out (driving, combat):
                         // the record exists for its time, then the task ends
};

struct ScriptPedTask {
    std::int32_t command{};          // the TASK_* opcode GET_SCRIPT_TASK_STATUS asks about
    ScriptTaskKind kind{ScriptTaskKind::StandStill};
    Vector3 point{};
    std::int32_t moveState{4};       // eMoveState: 4 walk, 6 run, 7 sprint
    std::int32_t milliseconds{-1};   // the task's time; -1 none
    std::int32_t target{-1};         // a ped or a car handle
    std::int32_t seat{-1};
    float radius{0.5f};              // the go-to tasks' target radius
    float angle{};
    std::string anim, block;
    float blendDelta{4.0f};
    bool loop{}, lockX{}, lockY{}, lockFinal{};
    std::vector<Vector3> route;
    // The driving tasks: the car is `target` (-1: the ped's own), the mission's target vehicle
    // `secondTarget`.
    std::int32_t secondTarget{-1};
    float speed{};
    std::int32_t mode{};
    std::int32_t drivingStyle{};
    std::int32_t carMission{};
    // TASK_DRIVE_BY: the target ped is `target`, the target car `secondTarget`, the point
    // `point`, the abort range `radius`.
    // TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM: the heading (radians) is `angle`, the slide speed
    // `speed`. TASK_PICK_UP_OBJECT: the object is `target`, its offset `point`, the bone `mode`;
    // `animFlags` the association flags CTaskSimpleHoldEntity::StartAnim uses (-1: the
    // TASK_PLAY_ANIM flags of PlayAnimScriptFlags).
    std::int32_t animFlags{-1};
    std::int32_t driveByStyle{};
    std::int32_t fireRate{};
    bool rightSideOnly{};
};

// TASK_GO_STRAIGHT_TO_COORD's case (0x4907CE): ms -2 is untimed
// (CTaskComplexGoToPointAndStandStill, radius 0.5 at 0x86FC84), -1 is timed with 20000 ms
// (0x86FC8C), anything else timed with that time.
SA_CORE_API ScriptPedTask GoStraightToCoordTask(const Vector3& point, std::int32_t moveState, std::int32_t milliseconds);

// CTaskSequences::ms_taskSequence: OPEN_SEQUENCE_TASK takes a free slot; tasks given with a ped
// handle of -1 go to the open one; CLOSE_SEQUENCE_TASK ends it.
class SA_CORE_API ScriptTaskSequences {
public:
    static constexpr int kSequences = 64;
    static constexpr int kTasks = 8; // CTaskComplexSequence::m_aTasks
    struct Sequence {
        bool used{};
        std::vector<ScriptPedTask> tasks;
        bool repeat{};
    };
    // GetAvailableSlot: the first unused slot, -1 when all 64 are used.
    std::int32_t Open();
    // The task goes to the open sequence; false when none is open or it holds 8 already.
    bool Add(const ScriptPedTask& task);
    void Close(std::int32_t slot);
    void Clear(std::int32_t slot);
    void SetRepeat(std::int32_t slot, bool repeat);
    const Sequence* Find(std::int32_t slot) const;
    bool IsOpen() const { return open_ >= 0; }

private:
    std::array<Sequence, kSequences> slots_{};
    std::int32_t open_{-1};
};

// A script ped's scripted task (CPedScriptedTaskRecord) and the task or sequence it runs.
class SA_CORE_API ScriptPedTaskState {
public:
    // CRunningScript::GivePedScriptedTask: the task replaces whatever the ped did.
    void Give(const ScriptPedTask& task, std::uint32_t timeMs);
    // PERFORM_SEQUENCE_TASK (0x0618): the sequence's tasks one after another (from the start
    // again when it repeats).
    void GiveSequence(const ScriptTaskSequences::Sequence& sequence, std::uint32_t timeMs);
    // CLEAR_CHAR_TASKS / ..._IMMEDIATELY: no task and no record.
    void Clear();
    // GET_SCRIPT_TASK_STATUS: 7 when the ped has no record of this command (GetStatus 0x608710
    // finds none), else the record's status. The port has no event queue: 0 (EVENT_ASSOCIATED)
    // the step it was given, then 1 (TASK_ASSOCIATED) while it runs; a sequence answers for
    // 0x0618. The executable's PRIMARY/GROUP/BRAIN states are not modelled. The game host answers
    // from CPedScriptedTaskRecord instead (ScriptedTaskRecords.h, SaScriptTaskRecords.cpp).
    std::int32_t Status(std::int32_t command, std::uint32_t timeMs) const;
    // GET_SEQUENCE_PROGRESS: the index of the sequence's running task, -1 without a sequence.
    std::int32_t SequenceProgress() const;
    // The running task, nullptr when idle.
    const ScriptPedTask* Current() const;
    std::uint32_t CurrentStart() const { return start_; }
    // The running task is done: the next of the sequence starts, or the record goes.
    void Finish(std::uint32_t timeMs);
    // A timed task whose time is over (milliseconds >= 0).
    bool TimedOut(std::uint32_t timeMs) const;

private:
    std::vector<ScriptPedTask> tasks_;
    bool sequence_{}, repeat_{};
    std::int32_t index_{-1};
    std::int32_t command_{-1};
    std::uint32_t given_{}, start_{};
};

// The host's arrival test for the go-to tasks: within the task's radius of the point in x and
// y. CTaskSimpleGoToPoint's own test (and its slow-down distance, 2.0 at 0x86FC88) is not ported.
SA_CORE_API bool ScriptGoToPointReached(const Vector3& position, const Vector3& point, float radius);

}

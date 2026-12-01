#pragma once

#include "PedJumpInternal.h"

// CTaskSimpleClimb and its ledge search, as subtasks of the jump tree (PedJumpInternal.h).
namespace sa::jumptask {

// ScanToGrab's (CEntity*)1: a sphere near the ped's body touched something, no ledge.
inline constexpr std::int32_t kClimbBlocked = -2;

// CTaskSimpleClimb::TestForClimb (0x6803A0): the entity to climb (a CollisionWorld index) or
// -1. task is the task that searches (its tree holds the sphere models).
std::int32_t TestForClimb(Context& c, Task& task, Vector3& pos, float& angle, std::uint8_t& surface, bool launch);

// CTaskSimpleClimb (0x30 bytes).
struct Climb : Simple {
    Climb(std::int32_t entity, const Vector3& pos, float heading, std::uint8_t surface, std::int8_t height,
          bool force) // 0x67A110
        : forceClimb(force), heightForAnim(height), surface(surface), handholdHeading(heading), handholdPos(pos),
          entity(entity) {}
    ~Climb() override;                                          // 0x67A1D0
    std::int32_t Type() const override { return task_type::SimpleClimb; }
    bool ProcessPed(Context& c) override;                       // 0x680DC0
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x67A280
    void StartAnim(Context& c);                                 // 0x67DBE0
    bool TestForStandUp(Context& c, const Vector3& point, float angle); // 0x680570
    bool TestForVault(Context& c, const Vector3& point, float angle);   // 0x6804D0
    // GetHandholdPosAndAngleForEntity: the handhold in the world (objects keep it local).
    void Handhold(Context& c, Vector3& pos, float& angle) const;
    void CameraTargetPos(PedPhysicsWorld& physics, Vector3& target) const;  // 0x67A390
    void CameraStickModifier(PedPhysicsWorld& physics, const PedPhysicsState& ped, float& alpha, float& beta,
                             float& stickAlpha, float& stickBeta);           // 0x67A5D0

    bool finished{}, changeAnimation{}, changePosition{}, forceClimb{}, invalidClimb{};
    std::int8_t heightForAnim{}, heightForPos{};
    std::uint8_t surface{};
    std::int8_t fallAfterVault{-1};
    float handholdHeading{};
    Vector3 handholdPos{};
    std::int32_t entity{-1};
    std::uint16_t getToPosCounter{};
    AnimBlendAssociation* anim{};
};

// CTaskComplexJump::CreateSubTask(TASK_SIMPLE_CLIMB) (0x67DA84): the climb of what the jump
// found, or a CTaskComplexInAirAndLand when the subtask is not the jump.
std::unique_ptr<Task> MakeJumpClimb(Context& c, const Task* sub, std::int32_t forceClimb);

struct ClimbDeleteCallback {
    Climb* task;
    void operator()(AnimBlendAssociation&) const;               // 0x67A380
};

}

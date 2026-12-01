#pragma once

#include "PedDamage.h"
#include "PedJump.h"

#include <memory>

// The jump's and the fall's task classes: a CTask hierarchy as small as they need. Virtual calls
// stand for the exe's vtable slots (GetTaskType +0x10, IsSimple +0xC, MakeAbortable +0x18,
// ProcessPed / SetSubTask +0x1C, CreateNextSubTask +0x20, CreateFirstSubTask +0x24).
namespace sa::jumptask {

using Context = PedJumpContext;

// eAbortPriority.
inline constexpr int kAbortLeisure = 0, kAbortUrgent = 1, kAbortImmediate = 2;

// The event a task is asked to abort for (CEvent::GetEventType / GetEventPriority). CEventInAir
// (0x21, priority 61) and CEventDamage (9, priority 65, damage set) reach the tasks in the port.
struct Event {
    std::int32_t type{};
    std::int32_t priority{};
    const PedDamageEvent* damage{};  // CEventDamage's weapon, start time and response
};
inline constexpr Event kInAirEvent{0x21, 61};
inline constexpr std::int32_t kEventDamage = 9, kEventDamagePriority = 65; // 0x4AD940 / 0x4AD950
inline constexpr std::int32_t kEventInWater = 0x42, kEventInWaterPriority = 62;

struct Complex;

// CTaskSimpleClimb's sphere models (CreateColModel 0x67A890), made on the first ledge search and
// kept by the root of the tree.
struct ClimbColModels {
    ColModel climb, standUp, vault, findEdge;
};

struct Task {
    virtual ~Task() = default;
    virtual std::int32_t Type() const = 0;
    virtual bool IsSimple() const = 0;
    virtual bool MakeAbortable(Context& c, int priority, const Event* event) = 0;
    Complex* parent{};
};

struct Simple : Task {
    bool IsSimple() const override { return true; }
    virtual bool ProcessPed(Context& c) = 0;
};

struct Complex : Task {
    bool IsSimple() const override { return false; }
    virtual std::unique_ptr<Task> CreateNextSubTask(Context& c) = 0;
    virtual std::unique_ptr<Task> CreateFirstSubTask(Context& c) = 0;
    // ControlSubTask (+0x28): a new subtask to put in place of the current one, or nullptr to
    // keep it (both the jump's complex tasks return their subtask unless a climb starts).
    virtual std::unique_ptr<Task> ControlSubTask(Context&) { return nullptr; }
    // CTaskComplex::MakeAbortable (0x4211B0): the subtask's answer.
    bool MakeAbortable(Context& c, int priority, const Event* event) override {
        return sub->MakeAbortable(c, priority, event);
    }
    // CTaskComplex::SetSubTask (0x61A430): the old subtask is deleted first.
    void SetSubTask(std::unique_ptr<Task> next) {
        if (sub.get() == next.get()) {
            return;
        }
        sub.reset();
        sub = std::move(next);
        if (sub) {
            sub->parent = this;
        }
    }
    std::unique_ptr<Task> sub;
    // ControlSubTask returned no task at all (the exe's nullptr): ParentsControlChildren drops
    // the subtask and the tree ends here (CTaskComplexReactToGunAimedAt::ControlSubTask).
    bool dropSubTask{};
    std::unique_ptr<ClimbColModels> climbModels; // used at the root only
};

// CTaskSimpleJump (0x2C bytes).
struct SimpleJump : Simple {
    explicit SimpleJump(bool canClimb) : canClimb(canClimb) {} // 0x679AA0
    ~SimpleJump() override;                                     // 0x679AF0
    std::int32_t Type() const override { return task_type::SimpleJump; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x679B60
    bool ProcessPed(Context& c) override;                       // 0x680C60
    bool CheckIfJumpBlocked(Context& c);                        // 0x67D590
    void Launch(Context& c);                                    // 0x679B80
    bool StartLaunchAnim(Context& c);                           // 0x67D7A0

    // What CTaskSimpleClimb::TestForClimb found (+0x8 position, +0x14 angle, +0x18 surface,
    // +0x1C m_pClimbEntity as a CollisionWorld index, -1 for none).
    Vector3 climbPos{};
    float climbAngle{};
    std::uint8_t climbSurface{};
    std::int32_t climbEntity{-1};
    bool finished{}, blocked{}, climbJump{}, launchAnimStarted{}, canClimb{}, highJump{};
    AnimBlendAssociation* anim{};
};

// CTaskSimpleHitHead (0x10 bytes).
struct HitHead : Simple {
    ~HitHead() override;                                        // 0x653090
    std::int32_t Type() const override { return task_type::HitHead; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x6530F0
    bool ProcessPed(Context& c) override;                       // 0x657A10
    bool finished{};
    AnimBlendAssociation* anim{};
};

// CTaskSimpleInAir (0x3C bytes).
struct InAir : Simple {
    InAir(bool jumpGlide, bool fallGlide, bool climbJump, std::uint32_t now); // 0x678CD0
    ~InAir() override;                                          // 0x678D50
    std::int32_t Type() const override { return task_type::SimpleInAir; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x678DC0
    bool ProcessPed(Context& c) override;                       // 0x680600
    bool JumpGlide() const { return (flags & 1) != 0; }
    bool FallGlide() const { return (flags & 2) != 0; }
    bool ClimbTest(Context& c);                                 // 0x680A7A, returns false

    // TestForClimb's results (+0x8, +0x14, +0x18, +0x38); the exe leaves the first three as the
    // task pool found them.
    Vector3 climbPos{};
    float climbAngle{};
    std::uint8_t climbSurface{};
    std::int32_t climbEntity{-1};

    std::uint8_t flags{};
    AnimBlendAssociation* anim{};
    float minZSpeed{};
    std::int32_t processCounter{};
    std::uint32_t timerStart{}, timerInterval{};
    bool timerStarted{}, timerStopped{};
};

// CTaskSimpleLand (0x14 bytes).
struct Land : Simple {
    explicit Land(std::int32_t animId) : animId(animId), noAnimation(animId == -1) {} // 0x678E90
    ~Land() override;                                           // 0x678EE0
    std::int32_t Type() const override { return task_type::SimpleLand; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x678F40
    bool ProcessPed(Context& c) override;                       // 0x67D380
    std::int32_t animId{};
    bool finished{}, noAnimation{}, pedNotUpdated{true};
    AnimBlendAssociation* anim{};
};

// CTaskSimpleFall (0x20 bytes).
struct Fall : Simple {
    Fall(std::int32_t animId, std::int32_t animGroup, std::int32_t downTime) // 0x6782C0
        : animId(animId), animGroup(animGroup), totalDownTime(downTime),
          currentDownTime(static_cast<std::uint32_t>(downTime)) {}
    ~Fall() override;                                           // 0x678310
    std::int32_t Type() const override { return task_type::SimpleFall; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x678370
    bool ProcessPed(Context& c) override;                       // 0x67FAF0
    bool StartAnim(Context& c);                                 // 0x67CA40
    void ProcessFall(Context& c);                               // 0x6784C0
    bool finished{};
    std::int32_t animId{}, animGroup{};
    AnimBlendAssociation* anim{};
    std::int32_t totalDownTime{};
    std::uint32_t currentDownTime{};
};

// CTaskSimpleGetUp (0x10 bytes).
struct GetUp : Simple {
    ~GetUp() override;                                          // 0x677F80
    std::int32_t Type() const override { return task_type::SimpleGetUp; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x677FE0
    bool ProcessPed(Context& c) override;                       // 0x67FA80
    bool StartAnim(Context& c);                                 // 0x67C770
    bool gotUp{}, finished{};
    AnimBlendAssociation* anim{};
};

// CTaskComplexFallAndGetUp (0x18 bytes): CTaskSimpleFall, then CTaskSimpleGetUp.
struct FallAndGetUp : Complex {
    FallAndGetUp(std::int32_t animId, std::int32_t animGroup, std::int32_t downTime) // 0x6786C0
        : animId(animId), animGroup(animGroup), downTime(downTime) {}
    std::int32_t Type() const override { return task_type::FallAndGetUp; } // 0x6786F0
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x6787F0
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x67CB70
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x678870
    std::int32_t animId{}, animGroup{}, downTime{};
};

// CTaskComplexInAirAndLand (0x10 bytes).
struct InAirAndLand : Complex {
    InAirAndLand(bool jumpGlide, bool fallGlide) : usingJumpGlide(jumpGlide), usingFallGlide(fallGlide) {} // 0x678C80
    std::int32_t Type() const override { return task_type::InAirAndLand; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x67CCB0
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x67CC30
    std::unique_ptr<Task> ControlSubTask(Context& c) override;      // 0x67D230
    bool usingJumpGlide{}, usingFallGlide{}, invalidClimb{};
};

// CTaskSimpleDie (0x28 bytes): the dying animation, then CEventDeath.
struct SimpleDie : Simple {
    SimpleDie(std::int32_t group, std::int32_t animId, float blendDelta, float speed) // 0x62FA00
        : animGroup(group), animId(animId), blendDelta(blendDelta), speed(speed) {}
    ~SimpleDie() override;                                      // 0x62FB40
    std::int32_t Type() const override { return task_type::SimpleDie; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x62FBA0
    bool ProcessPed(Context& c) override;                       // 0x6397E0
    void StartAnim(Context& c);                                 // 0x637520
    std::int32_t animGroup{}, animId{};
    float blendDelta{}, speed{};
    AnimBlendAssociation* anim{};
    bool animFinished{}, alreadyDead{};
    bool drown{}, drownStart{}; // CTaskSimpleDrown (0x2C bytes): m_bShouldExecute
};

// CTaskComplexDie (0x2C bytes) without the vehicle, drowning-in-car and fall-to-death branches.
struct ComplexDie : Complex {
    ComplexDie(std::int32_t weapon, std::int32_t group, std::int32_t animId, float blendDelta, float speed) // 0x630040
        : weapon(weapon), animGroup(group), animId(animId), blendDelta(blendDelta), speed(speed) {}
    std::int32_t Type() const override { return task_type::ComplexDie; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x6300D0
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x6301E0
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x6302D0
    void SayDeathSample(Context& c) const;                          // 0x630100
    std::int32_t weapon{}, animGroup{}, animId{};
    float blendDelta{}, speed{};
};

// CTaskSimpleSwim (0x5C bytes) of a player (PedSwim.cpp).
struct SimpleSwim : Simple {
    ~SimpleSwim() override;                                     // 0x688A00
    std::int32_t Type() const override { return task_type::SimpleSwim; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x68B100
    bool ProcessPed(Context& c) override;                       // 0x68B1C0
    void ProcessControlInput(Context& c);                       // 0x688A90
    void ProcessSwimAnims(Context& c);                          // 0x6899F0
    void ProcessSwimmingResistance(Context& c);                 // 0x68A1D0
    bool finishedBlending{}, animBlockRef{};
    std::int16_t state{swim_state::Tread};                      // +0xA m_nSwimState
    std::int32_t animId{jump_anim::NoAnimationSet};
    float rotationX{}, turningRotationY{}, upperTorsoRotationX{}, aimingRotation{}, stateChanger{};
    // TestForClimb of the jump out (+0x40.., m_pEntity +0x50).
    Vector3 climbPos{};
    float climbAngle{};
    std::uint8_t climbSurface{};
    std::int32_t climbEntity{-1};
};

// CTaskComplexInWater (0xC bytes): CTaskSimpleSwim, then a climb out (0x635110 / 0x635200).
struct ComplexInWater : Complex {
    std::int32_t Type() const override { return task_type::ComplexInWater; }
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override;
};

// CPlayerPed::HandlePlayerBreath (0x60A8D0): the breath, and drowning damage once it is gone.
void HandlePlayerBreath(Context& c, bool decrease, float multiplier);

struct DieFinishCallback {
    SimpleDie* task;
    void operator()(AnimBlendAssociation&) const;               // 0x62FC10
};

// CTaskComplexJump (0x14 bytes).
struct ComplexJump : Complex {
    ComplexJump(std::int32_t forceClimb, bool usePlayerLaunchForce)
        : forceClimb(forceClimb), usePlayerLaunchForce(usePlayerLaunchForce) {} // 0x67A030
    std::int32_t Type() const override { return task_type::ComplexJump; }
    bool MakeAbortable(Context& c, int priority, const Event* event) override; // 0x67A070
    std::unique_ptr<Task> CreateNextSubTask(Context& c) override;  // 0x67FC00
    std::unique_ptr<Task> CreateFirstSubTask(Context& c) override; // 0x67FD10
    std::unique_ptr<Task> CreateSubTask(std::int32_t type, Context& c); // 0x67D980
    std::int32_t forceClimb{};
    bool usePlayerLaunchForce{};
};

// The callbacks, as named types so IdentifyJumpCallback can tell them apart.
struct JumpFinishCallback {
    SimpleJump* task;
    void operator()(AnimBlendAssociation&) const;               // 0x67A020
};
struct InAirDeleteCallback {
    InAir* task;
    void operator()(AnimBlendAssociation& association) const;   // 0x678E60
};
struct LandFinishCallback {
    Land* task;
    void operator()(AnimBlendAssociation& association) const;   // 0x678FA0
};
struct HitHeadFinishCallback {
    HitHead* task;
    void operator()(AnimBlendAssociation&) const;               // 0x653150
};
struct FallFinishCallback {
    Fall* task;
    void operator()(AnimBlendAssociation&) const;               // 0x6786B0
};
struct GetUpFinishCallback {
    GetUp* task;
    void operator()(AnimBlendAssociation&) const;               // 0x678110
};

// CPhysical::ApplyMoveForce (0x5429F0).
void ApplyMoveForce(PedPhysicsState& ped, float x, float y, float z);
inline bool IsPlayer(const PedPhysicsState& ped) { return ped.pedType == 0 || ped.pedType == 1; }
// RpAnimBlendClumpGetFirstAssociation(clump, flags) (0x4D6A70): the first association, newest
// first, with any of the flags.
AnimBlendAssociation* GetFirstAssociation(AnimBlendClump& clump, std::uint16_t flags);
// CTimer::GetTimeStepInMS truncated by _ftol (0x821B40): ms_fTimeStep * 0.02 * 1000 at x87 PC 24.
std::uint32_t TimeStepInMs(float timeStep);

// The tree helpers of CTaskManager.
Task* LastOf(Task* task);
void AddSubTasks(Task* task, Context& c);          // 0x681A30
void SetNextSubTask(Complex* task, Context& c);    // 0x681920

}

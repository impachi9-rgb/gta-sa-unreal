#pragma once

// What a ped made at a seat, step or shelter attractor does there, as gta_sa.exe 1.0 US does it
// for a ped with bUseAttractorInstantly (CPopulation::AddPedAtAttractor, 0x614210):
// CPedAttractor::RegisterPed (0x5EEE30) computes its slot, place and heading,
// CTaskComplexGoToAttractor::CreateFirstSubTask (0x670420) puts it there at once, and
// CTaskComplexUseAttractor::CreateFirstSubTask (0x6385D0) gives it
// CTaskComplexSitDownThenIdleThenStandUp (seat, step) or CTaskComplexWaitForDryWeather (shelter).
// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), src/Game/Task/TaskBasic.cpp, TaskGoTo.cpp and
// src/Game/Peds/PedAttractor.cpp. docs/notes/ped-attractor-use.ru.md.

#include "PedAttractors.h"
#include "PedAvoidOtherPed.h"
#include "PedSitDown.h"
#include "PedStandUp.h"
#include "PedWaitingTasks.h"
#include "SaCoreExport.h"
#include "ShelterAttractor.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace sa {

namespace attractor_use {
// gtasa-pc-matching TaskBasic.h (names unknown in the original).
inline constexpr std::int32_t kSitDownWaitTime = 100;        // SIT_DOWN_WAIT_TIME
inline constexpr std::int32_t kSitForeverPercent = 40;       // ATTRACTOR_SIT_FOREVER_PERCENT
inline constexpr std::int32_t kSitForeverTime = 9999999;     // ATTRACTOR_SIT_FOREVER_TIME
inline constexpr std::int32_t kSitMinTime = 15000;           // ATTRACTOR_SIT_MIN_TIME
inline constexpr std::int32_t kSitMaxTime = 60000;           // ATTRACTOR_SIT_MAX_TIME
// CTaskSimpleSitIdle::StartAnim (0x631260): seat idle (group 0, 150) or step idle (53, 310),
// blend delta 256, speed 0.9 + rand / 32767 * 0.6.
inline constexpr std::int32_t kSeatIdleAnim = 150, kStepIdleAnim = 310, kAttractorsGroup = 53;
} // namespace attractor_use

// CGeneral::GetRandomNumberInRange(int, int) (0x407180): one rand().
SA_CORE_API std::int32_t AttractorRandomInt(CrtRandom& random, std::int32_t low, std::int32_t high);

// CTaskComplexUseAttractor::CreateFirstSubTask (0x6385D0), QT_SEAT and QT_STEP: a roll 0..99
// above 40 sits "forever" (9 999 999 ms), else a second roll 15 000..59 999 ms.
SA_CORE_API std::int32_t AttractorSitDuration(CrtRandom& random);

// The types whose use this file ports: seat (1), shelter (4) and step (9).
SA_CORE_API bool IsAttractorUsePorted(std::int8_t attractorType);

struct AttractorArrival {
    Vector3 position{};
    float heading{};
};
// CPedAttractor::RegisterPed (0x5EEE30) for a ped at `slot` (ComputeFreeSlot: the arrived peds),
// then CTaskComplexGoToAttractor::CreateFirstSubTask (0x670420) with bUseAttractorInstantly:
// CPedPlacement::FindZCoorForPed on the attract position, the position and both headings set.
// Seat and step: CPedAttractor::ComputeAttractPos (0x5EA110) and ComputeAttractHeading (0x5EA1C0)
// at slot 0, the effect position through the entity matrix and the angle of the use direction
// (no LimitRadianAngle). Shelter: CPedShelterAttractor::ComputeAttractPos (0x5EFC40, the pool's
// displacement of the slot) and ComputeAttractHeading (0x5E9690, one rand). nullopt for any
// other type or a seat or step slot above 0 (their capacity is 1).
SA_CORE_API std::optional<AttractorArrival> InstantAttractorArrival(const PedAttractorEffect& fx, const Matrix& entity,
    std::int32_t slot, ShelterDisplacements& displacements, CrtRandom& random,
    const std::function<void(Vector3&)>& findZCoorForPed);

// What the sitting tasks ask of the ped's clump and the streaming.
struct PedSitServices {
    // CAnimManager::BlendAnimation (0x4D4610) on the ped's clump; the clip must exist.
    PedSitDownBlend blend;
    // CTaskSimpleStandStill::ProcessPed (0x62F370): BlendAnimation(m_motionAnimGroup,
    // ANIM_STD_IDLE, delta) as its timer starts.
    std::function<void(float delta)> blendIdle;
    // CTaskComplexSitDownThenIdleThenStandUp::ControlSubTask (0x631730): whether the
    // "attractors" block is loaded, requesting it (STRFLAG_FORCE_LOAD) when it is not.
    std::function<bool()> attractorsBlockLoaded;
    // Nonthrowing acquire: return a release closure valid through task destruction.
    // Release only the block reference, without destroying clump associations.
    // Empty for the current host's permanently resident animation blocks.
    std::function<std::function<void()>()> retainAttractorsBlock{};
};

// CTaskComplexSitDownThenIdleThenStandUp (0x631460 .. 0x637DB0) with its sub tasks
// CTaskSimpleStandStill(100), CTaskSimpleSitDown (PedSitDownTask), CTaskSimpleSitIdle
// (0x631160 .. 0x637A60) and CTaskSimpleStandUp (PedStandUpTask). The clump owns the
// associations and must outlive the sequence.
class SA_CORE_API PedSitSequence {
public:
    enum class Stage : std::uint8_t { StandStill, SitDown, SitIdle, StandUp, Finished };

    PedSitSequence(std::int32_t duration, bool sitOnStep, bool doInstantly); // 0x631460
    ~PedSitSequence(); // 0x6314A0
    std::int32_t GetTaskType() const; // 0x631490
    using CloneAllocator = std::function<std::unique_ptr<PedSitSequence>(std::int32_t, bool, bool)>;
    // A fresh sequence with the same configuration, without active subtask/reference state.
    // The optional host factory may return null on allocation failure.
    std::unique_ptr<PedSitSequence> Clone(const CloneAllocator& allocate = {}) const; // 0x636390
    PedSitSequence(const PedSitSequence&) = delete;
    PedSitSequence& operator=(const PedSitSequence&) = delete;
    PedSitSequence(PedSitSequence&&) = delete;
    PedSitSequence& operator=(PedSitSequence&&) = delete;

    // One pass of the task manager: ControlSubTask (0x631730), the sub task's ProcessPed and,
    // when it ends, CreateNextSubTask (0x637DB0) / CreateSubTask (0x631550). True once the
    // sequence is finished (TASK_FINISHED). `now` is CTimer::m_snTimeInMilliseconds.
    bool Process(std::uint32_t now, const PedSitServices& services, CrtRandom& random);
    // MakeAbortable (0x631510) with ABORT_PRIORITY_IMMEDIATE: the sub task's own MakeAbortable(2).
    void AbortImmediately();

    Stage stage() const { return stage_; }
    bool sitOnStep() const { return sitOnStep_; }
    bool doInstantly() const { return doInstantly_; }
    bool animsReferenced() const { return animsReferenced_; }
    std::int32_t duration() const { return duration_; }
    const AnimBlendAssociation* idleAnimation() const { return idleAnim_; }

private:
    void StartStandStill(std::int32_t ms);
    void Next(); // CreateNextSubTask
    bool ProcessSitIdle(std::uint32_t now, const PedSitServices& services, CrtRandom& random);

    std::int32_t duration_{};
    std::function<void()> releaseAttractorsBlock_;
    bool sitOnStep_{}, doInstantly_{}, animsReferenced_{};
    Stage stage_{Stage::StandStill};
    // CTaskSimpleStandStill: its duration and timer (set at its first ProcessPed).
    std::int32_t standStillMs_{attractor_use::kSitDownWaitTime};
    TaskTimer standStill_;
    std::unique_ptr<PedSitDownTask> sitDown_;
    std::unique_ptr<PedStandUpTask> standUp_;
    // CTaskSimpleSitIdle: m_pAnim and m_timer.
    AnimBlendAssociation* idleAnim_{};
    TaskTimer idleTimer_;
};

// CTaskComplexWaitForDryWeather (0x632800 .. 0x6328F0, PedWaitingTasks) with its
// CTaskSimpleStandStill(1000) sub tasks: while CWeather::Rain is 0.2 or more another one.
class SA_CORE_API PedDryWeatherWait {
public:
    PedDryWeatherWait();
    ~PedDryWeatherWait();
    PedDryWeatherWait(const PedDryWeatherWait&) = delete;
    PedDryWeatherWait& operator=(const PedDryWeatherWait&) = delete;
    PedDryWeatherWait(PedDryWeatherWait&&) = delete;
    PedDryWeatherWait& operator=(PedDryWeatherWait&&) = delete;

    // One pass; true when the task ends (CreateNextSubTask found it dry). blendIdle as above.
    bool Process(std::uint32_t now, float rain, const std::function<void(float delta)>& blendIdle);
    std::int32_t standStills() const { return standStills_; }

private:
    struct Services;
    std::unique_ptr<Services> services_;
    DryWeatherWaitTask task_{};
    TaskTimer standStill_;
    std::int32_t standStillMs_{};
    std::int32_t standStills_{};
};

} // namespace sa

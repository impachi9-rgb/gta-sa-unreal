// Adapted from Almamu/gtasa-pc-matching@ac29aa596db878bc989dfff109052c0ed3f5845b (GPL-3.0),
// src/Game/Task/TaskBasic.cpp, src/Game/Task/TaskGoTo.cpp and src/Game/Peds/PedAttractor.cpp;
// constants and anim ids checked against the 1.0 US instructions. docs/notes/ped-attractor-use.ru.md.
#include "PedAttractorUse.h"
#include <new>

#include "AnimBlendClump.h"
#include "Collision.h"
#include "PlayerControl.h"

namespace sa {

std::int32_t AttractorRandomInt(CrtRandom& random, std::int32_t low, std::int32_t high) {
    // CGeneral::GetRandomNumberInRange(int32, int32) (0x407180): rand() * (1 / 32768) as float.
    const float roll = static_cast<float>(random.Next()) * 3.0517578e-05f;
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

std::int32_t AttractorSitDuration(CrtRandom& random) {
    // 0x6385D0, case QT_SEAT / QT_STEP.
    if (AttractorRandomInt(random, 0, 100) > attractor_use::kSitForeverPercent) {
        return attractor_use::kSitForeverTime;
    }
    return AttractorRandomInt(random, attractor_use::kSitMinTime, attractor_use::kSitMaxTime);
}

bool IsAttractorUsePorted(std::int8_t attractorType) {
    return attractorType == attractor_type::kSeat || attractorType == attractor_type::kShelter ||
           attractorType == attractor_type::kStep;
}

std::optional<AttractorArrival> InstantAttractorArrival(const PedAttractorEffect& fx, const Matrix& entity,
    std::int32_t slot, ShelterDisplacements& displacements, CrtRandom& random,
    const std::function<void(Vector3&)>& findZCoorForPed) {
    // CPedAttractor::CPedAttractor (0x5EDFB0): m_vPos by ComputeEffectPos (0x5E96C0), m_vUseDir by
    // ComputeEffectUseDir (0x5E96E0).
    const Vector3 position = TransformPoint(entity, fx.position);
    AttractorArrival out;
    if (fx.attractorType == attractor_type::kShelter) {
        // 0x5EFC40 then 0x5E9690, in RegisterPed's order: position first, then heading.
        ShelterAttractor shelter;
        shelter.position = position;
        ShelterAttractPosition(shelter, displacements, slot, out.position, random);
        out.heading = ShelterAttractHeading(random);
    } else if (fx.attractorType == attractor_type::kSeat || fx.attractorType == attractor_type::kStep) {
        if (slot != 0) {
            return std::nullopt; // capacity 1: RegisterPed refuses a second ped
        }
        // 0x5EA110 at slot 0: m_vPos - m_vQueueDir * 0 * m_fSpacing, no delta.
        out.position = position;
        // 0x5EA1C0 at slot 0: GetRadianAngleBetweenPoints(use.x, use.y, 0, 0), no delta.
        const Vector3 use = Multiply3x3(entity, fx.useDir);
        out.heading = GetRadianAngleBetweenPoints(use.x, use.y, 0.0f, 0.0f);
    } else {
        return std::nullopt;
    }
    // 0x670420 with bUseAttractorInstantly: FindZCoorForPed, SetPosition, both headings.
    if (findZCoorForPed) {
        findZCoorForPed(out.position);
    }
    return out;
}

// --- CTaskComplexSitDownThenIdleThenStandUp ------------------------------------------------

PedSitSequence::PedSitSequence(std::int32_t duration, bool sitOnStep, bool doInstantly)
    : duration_(duration), sitOnStep_(sitOnStep), doInstantly_(doInstantly) {
    // CreateFirstSubTask (0x6316A0): CTaskSimpleStandStill(SIT_DOWN_WAIT_TIME, false, false, 8).
    StartStandStill(attractor_use::kSitDownWaitTime);
}

// Lifecycle additions follow gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Task/TaskBasic.cpp/.h (GPL-3.0).
PedSitSequence::~PedSitSequence() {
    // 0x6314A0: the sequence's own block reference, before base/subtask destruction.
    if (animsReferenced_) {
        if (releaseAttractorsBlock_) { releaseAttractorsBlock_(); }
        animsReferenced_ = false;
    }
    if (idleAnim_) {
        idleAnim_->SetFinishCallback(nullptr); // the default callback, as the exe's association has
    }
}

std::int32_t PedSitSequence::GetTaskType() const { return 223; } // 0x631490

std::unique_ptr<PedSitSequence> PedSitSequence::Clone(const CloneAllocator& allocate) const { // 0x636390
    if (allocate) { return allocate(duration_, sitOnStep_, doInstantly_); }
    return std::unique_ptr<PedSitSequence>(new (std::nothrow) PedSitSequence(duration_, sitOnStep_, doInstantly_));
}

void PedSitSequence::StartStandStill(std::int32_t ms) {
    stage_ = Stage::StandStill;
    standStillMs_ = ms;
    standStill_ = {};
}

void PedSitSequence::Next() {
    // CreateNextSubTask (0x637DB0) and CreateSubTask (0x631550).
    switch (stage_) {
    case Stage::StandStill:
        if (sitOnStep_ && !animsReferenced_) {
            StartStandStill(attractor_use::kSitDownWaitTime);
            return;
        }
        if (doInstantly_) {
            stage_ = Stage::SitIdle;
            idleAnim_ = nullptr;
            idleTimer_ = {};
        } else {
            stage_ = Stage::SitDown;
            sitDown_ = std::make_unique<PedSitDownTask>(sitOnStep_);
        }
        return;
    case Stage::SitDown:
        sitDown_.reset();
        stage_ = Stage::SitIdle;
        idleAnim_ = nullptr;
        idleTimer_ = {};
        return;
    case Stage::SitIdle:
        // ~CTaskSimpleSitIdle leaves its association alone (0x6311B0) with the default callback.
        if (idleAnim_) {
            idleAnim_->SetFinishCallback(nullptr);
        }
        idleAnim_ = nullptr;
        stage_ = Stage::StandUp;
        standUp_ = std::make_unique<PedStandUpTask>(sitOnStep_);
        return;
    case Stage::StandUp:
        standUp_.reset();
        stage_ = Stage::Finished;
        return;
    case Stage::Finished:
        return;
    }
}

bool PedSitSequence::ProcessSitIdle(std::uint32_t now, const PedSitServices& services, CrtRandom& random) {
    // CTaskSimpleSitIdle::ProcessPed (0x637A60). The glances (g_ikChainMan.LookAt) are not ported.
    if (!idleAnim_) {
        // StartAnim (0x631260).
        idleTimer_.Start(now, static_cast<std::uint32_t>(duration_));
        idleAnim_ = &services.blend(sitOnStep_ ? attractor_use::kAttractorsGroup : 0,
            sitOnStep_ ? attractor_use::kStepIdleAnim : attractor_use::kSeatIdleAnim, 256.0f);
        // rand * (1/32767) (0x858C7C) * 0.6 (0x858CC8) + 0.9 (0x858C20).
        const float scaled = static_cast<float>(random.Next()) * (1.0f / 32767.0f);
        idleAnim_->speed = scaled * 0.6f + 0.9f;
        // The exe keeps m_pAnim with the default callback; a deleted association would leave it
        // dangling. The delete callback only forgets the pointer (the default one does nothing).
        idleAnim_->SetDeleteCallback([this](AnimBlendAssociation&) { idleAnim_ = nullptr; });
    }
    return idleTimer_.IsOutOfTime(now);
}

bool PedSitSequence::Process(std::uint32_t now, const PedSitServices& services, CrtRandom& random) {
    if (stage_ == Stage::Finished) {
        return true;
    }
    // ControlSubTask (0x631730): a step seat needs the "attractors" block referenced.
    if (!animsReferenced_ && sitOnStep_ && services.attractorsBlockLoaded()) {
        if (services.retainAttractorsBlock) { releaseAttractorsBlock_ = services.retainAttractorsBlock(); }
        animsReferenced_ = true; // CAnimManager::AddAnimBlockRef
    }
    bool done = false;
    switch (stage_) {
    case Stage::StandStill:
        // CTaskSimpleStandStill::ProcessPed (0x62F370): the timer and the idle at the first pass.
        if (!standStill_.started && standStillMs_ >= 0) {
            standStill_.Start(now, static_cast<std::uint32_t>(standStillMs_));
            if (services.blendIdle) {
                services.blendIdle(8.0f);
            }
        }
        done = standStill_.IsOutOfTime(now);
        break;
    case Stage::SitDown:
        done = sitDown_->ProcessPed(services.blend);
        break;
    case Stage::SitIdle:
        done = ProcessSitIdle(now, services, random);
        break;
    case Stage::StandUp:
        done = standUp_->ProcessPed(services.blend);
        break;
    case Stage::Finished:
        return true;
    }
    if (done) {
        Next();
    }
    return stage_ == Stage::Finished;
}

void PedSitSequence::AbortImmediately() {
    switch (stage_) {
    case Stage::SitDown:
        sitDown_->MakeAbortable(2);
        break;
    case Stage::SitIdle:
        // CTaskSimpleSitIdle::MakeAbortable (0x6311E0), immediate: delta -1000, default callback.
        if (idleAnim_) {
            idleAnim_->blendDelta = -1000.0f;
            idleAnim_->SetFinishCallback(nullptr);
            idleAnim_ = nullptr;
        }
        break;
    case Stage::StandUp:
        standUp_->MakeAbortable(2);
        break;
    default:
        break;
    }
    sitDown_.reset();
    standUp_.reset();
    stage_ = Stage::Finished;
}

// --- CTaskComplexWaitForDryWeather ---------------------------------------------------------

struct PedDryWeatherWait::Services final : PedWaitingServices {
    std::int32_t requestedMs{-1};
    WaitingTaskHandle CreateSubTask(const WaitingSubTaskRequest& request) override {
        requestedMs = request.kind == WaitingSubTaskKind::StandStill ? request.duration : -1;
        return requestedMs >= 0 ? 1u : 0u;
    }
    DryWeatherWaitTask* AllocateDryTask() override { return nullptr; }
    BusWaitTask* AllocateBusTask() override { return nullptr; }
    void DestroySubTask(WaitingTaskHandle, DryWeatherWaitTask&) override {}
    std::uint32_t FindPlayerPed() override { return 0; }
    bool IsPassenger(std::uint32_t, std::uint32_t) override { return false; }
    bool IsDriver(std::uint32_t, std::uint32_t) override { return false; }
    std::uint32_t& BusFares(std::uint32_t) override { return fares; }
    std::uint32_t fares{};
};

PedDryWeatherWait::PedDryWeatherWait() : services_(std::make_unique<Services>()) {
    InitializeDryWeatherWait(task_);
    task_.subTask = FirstDryWeatherWait(*services_);
    standStillMs_ = services_->requestedMs;
}

PedDryWeatherWait::~PedDryWeatherWait() {
    DestroyDryWeatherWait(task_, *services_);
}

bool PedDryWeatherWait::Process(std::uint32_t now, float rain, const std::function<void(float)>& blendIdle) {
    if (!ControlDryWeatherWait(task_)) {
        return true;
    }
    // CTaskSimpleStandStill(DRY_WEATHER_CHECK_TIME, false, false, 8) (0x62F370).
    if (!standStill_.started && standStillMs_ >= 0) {
        standStill_.Start(now, static_cast<std::uint32_t>(standStillMs_));
        ++standStills_;
        if (blendIdle) {
            blendIdle(8.0f);
        }
    }
    if (!standStill_.IsOutOfTime(now)) {
        return false;
    }
    // CreateNextSubTask (0x632840): another stand still while it rains, none when dry.
    task_.subTask = NextDryWeatherWait(rain, *services_);
    standStillMs_ = services_->requestedMs;
    standStill_ = {};
    return task_.subTask == 0;
}

} // namespace sa

// CTaskComplexJump, CTaskComplexInAirAndLand and the CTaskManager logic that runs them, from the
// gta_sa.exe 1.0 US disassembly.
#include "PedClimbInternal.h"

namespace sa::jumptask {
namespace {

constexpr std::uint32_t kInTheAir = PedFlag::kIsInTheAir;

}

Task* LastOf(Task* task) {
    Task* last = task;
    while (task) {
        last = task;
        task = task->IsSimple() ? nullptr : static_cast<Complex*>(task)->sub.get();
    }
    return last;
}

// CTaskManager::ParentsControlChildren (0x681A80): the first complex task that wants another
// subtask gets it: the old subtask's MakeAbortable(urgent) runs first (CTaskSimpleInAir's does
// nothing unless the ped drowns), then the new one is set and its subtasks are added.
void ParentsControlChildren(Task* task, Context& c) {
    while (task && !task->IsSimple()) {
        auto* complex = static_cast<Complex*>(task);
        std::unique_ptr<Task> next = complex->ControlSubTask(c);
        if (complex->dropSubTask) {
            complex->dropSubTask = false;
            complex->sub->MakeAbortable(c, kAbortUrgent, nullptr);
            complex->SetSubTask(nullptr);
            return;
        }
        if (next) {
            complex->sub->MakeAbortable(c, kAbortUrgent, nullptr);
            Task* added = next.get();
            complex->SetSubTask(std::move(next));
            AddSubTasks(added, c);
            return;
        }
        task = complex->sub.get();
    }
}

void AddSubTasks(Task* task, Context& c) {
    while (task && !task->IsSimple()) {
        auto* complex = static_cast<Complex*>(task);
        std::unique_ptr<Task> sub = complex->CreateFirstSubTask(c);
        Task* next = sub.get();
        if (next) {
            complex->SetSubTask(std::move(sub));
        } else {
            SetNextSubTask(complex->parent, c);
        }
        task = next;
    }
}

void SetNextSubTask(Complex* task, Context& c) {
    for (; task; task = task->parent) {
        std::unique_ptr<Task> next = task->CreateNextSubTask(c);
        if (next) {
            Task* added = next.get();
            task->SetSubTask(std::move(next));
            AddSubTasks(added, c);
            return;
        }
        task->SetSubTask(nullptr);
    }
}

// --- CTaskComplexJump ---------------------------------------------------------------------

std::unique_ptr<Task> ComplexJump::CreateFirstSubTask(Context& c) {
    return CreateSubTask(task_type::SimpleJump, c);
}

std::unique_ptr<Task> ComplexJump::CreateSubTask(std::int32_t type, Context& c) {
    switch (type) {
    case task_type::InAirAndLand: {
        auto land = std::make_unique<InAirAndLand>(true, false);
        if (sub && sub->Type() == task_type::SimpleClimb && static_cast<const Climb&>(*sub).invalidClimb) {
            land->invalidClimb = true;
        }
        return land;
    }
    case task_type::SimpleJump: {
        auto jump = std::make_unique<SimpleJump>(forceClimb == force_climb::Force);
        if (usePlayerLaunchForce || c.in.inPlayersGroup) {
            jump->highJump = true;
        }
        return jump;
    }
    case task_type::HitHead:
        return std::make_unique<HitHead>();
    case task_type::Finished:
        c.ped.pedFlags[0] &= ~kInTheAir;
        return nullptr;
    case task_type::SimpleClimb:
        return MakeJumpClimb(c, sub.get(), forceClimb);
    default:
        return nullptr;
    }
}

std::unique_ptr<Task> ComplexJump::CreateNextSubTask(Context& c) {
    PedPhysicsState& ped = c.ped;
    switch (sub->Type()) {
    case task_type::SimpleJump: {
        const auto& jump = static_cast<const SimpleJump&>(*sub);
        if (!jump.launchAnimStarted) {
            ped.pedFlags[0] &= ~PedFlag::kIsLanding;
            return CreateSubTask(task_type::Finished, c);
        }
        if (jump.blocked) {
            ped.pedFlags[0] |= PedFlag::kIsLanding;
            return CreateSubTask(task_type::HitHead, c);
        }
        ped.pedFlags[0] |= kInTheAir;
        if (jump.climbEntity >= 0 && forceClimb != force_climb::Disable) {
            return CreateSubTask(task_type::SimpleClimb, c);
        }
        return CreateSubTask(task_type::InAirAndLand, c);
    }
    case task_type::HitHead:
    case task_type::InAirAndLand:
        ped.pedFlags[0] &= ~PedFlag::kIsLanding;
        return CreateSubTask(task_type::Finished, c);
    case task_type::SimpleClimb:
        return CreateSubTask((ped.pedFlags[0] & kInTheAir) != 0 ? task_type::InAirAndLand : task_type::Finished, c);
    default:
        return nullptr;
    }
}

bool ComplexJump::MakeAbortable(Context& c, int priority, const Event* event) {
    // 0x67A080: an urgent fatal fall damage (CEventDamage, WEAPON_FALL, m_bHealthZero,
    // m_bAddToEventGroup) or a death (type 10) aborts at once.
    if (priority == kAbortUrgent && event) {
        if ((event->type == kEventDamage && event->damage && event->damage->weapon == weapon_type::Fall &&
             event->damage->response.healthZero) ||
            event->type == 0x0A) {
            c.ped.pedFlags[0] &= 0xFFFFF9FFu;
            return true;
        }
    }
    const bool aborted = sub->MakeAbortable(c, priority, event);
    if (aborted) {
        c.ped.pedFlags[0] &= 0xFFFFF9FFu; // bIsInTheAir, bIsLanding
    }
    return aborted;
}

// --- CTaskComplexInAirAndLand -------------------------------------------------------------

std::unique_ptr<Task> InAirAndLand::CreateFirstSubTask(Context& c) {
    return std::make_unique<InAir>(usingJumpGlide, usingFallGlide, false, c.in.timeInMilliseconds);
}

std::unique_ptr<Task> InAirAndLand::CreateNextSubTask(Context& c) {
    PedPhysicsState& ped = c.ped;
    if (sub->Type() == task_type::SimpleFall) {
        return std::make_unique<GetUp>(); // 0x67D19B
    }
    if (sub->Type() != task_type::SimpleInAir) {
        return nullptr; // TASK_SIMPLE_LAND, TASK_SIMPLE_GET_UP, TASK_SIMPLE_CLIMB
    }
    auto& inAir = static_cast<InAir&>(*sub);
    if (usingFallGlide) {
        if (AnimBlendAssociation* a = inAir.anim) {
            a->flags = static_cast<std::uint16_t>(a->flags | kAnimBlendAutoRemove);
            a->blendDelta = -8.0f;
            a->SetFinishCallback(nullptr);
            inAir.anim = nullptr;
        }
        return std::make_unique<Land>(ped.moveSpeed.z < -0.1f ? jump_anim::KoSkidBack : -1);
    }
    if (inAir.anim && inAir.anim->animId == jump_anim::FallFall) {
        // The player's CEventSoundQuiet (60 / 75) is not ported.
        c.pedAudioEvent = 59; // AE_PED_COLLAPSE_AFTER_FALL
        if (inAir.minZSpeed < -0.4f) {
            return std::make_unique<Fall>(jump_anim::KoSkidBack, 0, 700); // 0x67CE1B
        }
        return std::make_unique<Land>(jump_anim::FallCollapse);
    }
    std::int32_t animId = jump_anim::FallLand;
    if (IsPlayer(ped)) {
        if (inAir.anim && inAir.anim->animId == jump_anim::IdleHbhb1) {
            animId = jump_anim::IdleTired;
        } else if (c.player.moveBlendRatio > 1.5f && c.pad &&
                   (c.pad->GetPedWalkLeftRight() != 0 || c.pad->GetPedWalkUpDown() != 0)) {
            animId = jump_anim::JumpLand;
        }
    }
    // The player's CEventSoundQuiet (55 / 70) is not ported.
    c.pedAudioEvent = 58; // AE_PED_LAND_ON_FEET_AFTER_FALL
    return std::make_unique<Land>(animId);
}

}

namespace sa {

using namespace jumptask;

PedJumpTask::PedJumpTask(PedJumpContext& context, std::int32_t forceClimb, bool usePlayerLaunchForce)
    : root_(std::make_unique<ComplexJump>(forceClimb, usePlayerLaunchForce)) {
    AddSubTasks(root_.get(), context);
    if (!LastOf(root_.get())->IsSimple()) { // ChangeTaskInSlot: a tree must end with a simple task
        root_.reset();
        status_ = PedJumpStatus::Finished;
    }
}

PedJumpTask::PedJumpTask(PedJumpContext& context, PedInAirResponse)
    : root_(std::make_unique<InAirAndLand>(false, false)) {
    AddSubTasks(root_.get(), context);
    if (!LastOf(root_.get())->IsSimple()) {
        root_.reset();
        status_ = PedJumpStatus::Finished;
    }
}

PedJumpTask::~PedJumpTask() = default;

std::int32_t PedJumpTask::Type() const {
    return root_ ? root_->Type() : -1;
}

PedJumpStatus PedJumpTask::Process(PedJumpContext& context) {
    if (status_ != PedJumpStatus::Running) {
        return status_;
    }
    if (!LastOf(root_.get())->IsSimple()) {
        root_.reset();
        return status_ = PedJumpStatus::Finished;
    }
    // ManageTasks runs the tree up to 11 times while its simple tasks finish (0x681C80).
    for (int pass = 1;; ++pass) {
        const bool limit = pass > 10;
        // ParentsControlChildren (0x681A80): CTaskComplexJump::ControlSubTask (0x67A100) keeps
        // its subtask; CTaskComplexInAirAndLand::ControlSubTask (0x67D230) may start a climb.
        ParentsControlChildren(root_.get(), context);
        Task* last = LastOf(root_.get());
        if (!last->IsSimple()) {
            SetNextSubTask(last->parent, context);
            last = LastOf(root_.get());
            if (!last->IsSimple()) {
                root_.reset();
                return status_ = PedJumpStatus::Finished;
            }
        }
        if (!static_cast<Simple*>(last)->ProcessPed(context)) {
            return status_;
        }
        SetNextSubTask(last->parent, context);
        if (!root_->sub) {
            root_.reset();
            return status_ = PedJumpStatus::Finished;
        }
        if (limit) {
            return status_;
        }
    }
}

PedJumpTaskState PedJumpTask::State() const {
    PedJumpTaskState s;
    if (!root_) {
        return s;
    }
    s.root = root_->Type();
    if (s.root == task_type::ComplexJump) {
        const auto& jump = static_cast<const ComplexJump&>(*root_);
        s.forceClimb = jump.forceClimb;
        s.usePlayerLaunchForce = jump.usePlayerLaunchForce;
    }
    if (root_->sub) {
        s.subTask = root_->sub->Type();
    }
    for (const Task* task = root_.get(); task;) {
        s.chain.push_back(task->Type());
        if (task->IsSimple()) {
            s.leaf = task->Type();
        }
        switch (task->Type()) {
        case task_type::SimpleJump: {
            const auto& t = static_cast<const SimpleJump&>(*task);
            s.jumpFinished = t.finished;
            s.jumpBlocked = t.blocked;
            s.climbJump = t.climbJump;
            s.launchAnimStarted = t.launchAnimStarted;
            s.canClimb = t.canClimb;
            s.highJump = t.highJump;
            s.jumpAnim = t.anim;
            break;
        }
        case task_type::HitHead: {
            const auto& t = static_cast<const HitHead&>(*task);
            s.hitHeadFinished = t.finished;
            s.hitHeadAnim = t.anim;
            break;
        }
        case task_type::InAirAndLand: {
            const auto& t = static_cast<const InAirAndLand&>(*task);
            s.usingJumpGlide = t.usingJumpGlide;
            s.usingFallGlide = t.usingFallGlide;
            s.invalidClimb = t.invalidClimb;
            break;
        }
        case task_type::SimpleInAir: {
            const auto& t = static_cast<const InAir&>(*task);
            s.inAirFlags = t.flags;
            s.inAirAnim = t.anim;
            s.minZSpeed = t.minZSpeed;
            s.processCounter = t.processCounter;
            s.timerStart = t.timerStart;
            s.timerInterval = t.timerInterval;
            s.timerStarted = t.timerStarted;
            s.timerStopped = t.timerStopped;
            break;
        }
        case task_type::SimpleLand: {
            const auto& t = static_cast<const Land&>(*task);
            s.landAnimId = t.animId;
            s.landFinished = t.finished;
            s.landNoAnimation = t.noAnimation;
            s.landPedNotUpdated = t.pedNotUpdated;
            s.landAnim = t.anim;
            break;
        }
        case task_type::SimpleFall: {
            const auto& t = static_cast<const Fall&>(*task);
            s.fallFinished = t.finished;
            s.fallAnimId = t.animId;
            s.fallAnimGroup = t.animGroup;
            s.fallAnim = t.anim;
            s.fallTotalDownTime = t.totalDownTime;
            s.fallCurrentDownTime = t.currentDownTime;
            break;
        }
        case task_type::FallAndGetUp: {
            const auto& t = static_cast<const FallAndGetUp&>(*task);
            s.fallAndGetUpAnimId = t.animId;
            s.fallAndGetUpAnimGroup = t.animGroup;
            s.fallAndGetUpDownTime = t.downTime;
            break;
        }
        case task_type::SimpleGetUp: {
            const auto& t = static_cast<const GetUp&>(*task);
            s.getUpGotUp = t.gotUp;
            s.getUpFinished = t.finished;
            s.getUpAnim = t.anim;
            break;
        }
        default:
            break;
        }
        task = task->IsSimple() ? nullptr : static_cast<const Complex*>(task)->sub.get();
    }
    return s;
}

JumpCallback IdentifyJumpCallback(const AnimBlendAssociation& association) {
    const auto& f = association.callback;
    if (!f) {
        return JumpCallback::None;
    }
    if (f.target<JumpFinishCallback>()) {
        return JumpCallback::JumpFinish;
    }
    if (f.target<InAirDeleteCallback>()) {
        return JumpCallback::InAirDelete;
    }
    if (f.target<LandFinishCallback>()) {
        return JumpCallback::LandFinish;
    }
    if (f.target<HitHeadFinishCallback>()) {
        return JumpCallback::HitHeadFinish;
    }
    if (f.target<FallFinishCallback>()) {
        return JumpCallback::FallFinish;
    }
    if (f.target<GetUpFinishCallback>()) {
        return JumpCallback::GetUpFinish;
    }
    return JumpCallback::Other;
}

}

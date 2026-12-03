#include "PedStandUp.h"

#include "AnimBlendClump.h"

namespace sa {
// 0x6312E0 CTaskSimpleStandUp::Constructor.
PedStandUpTask::PedStandUpTask(bool sitOnStep) : sitOnStep_(sitOnStep) {}

// 0x631320 CTaskSimpleStandUp::Destructor.
PedStandUpTask::~PedStandUpTask() {
    if (animation_) {
        animation_->SetFinishCallback(nullptr);
    }
}

// 0x636310 CTaskSimpleStandUp::Clone.
std::unique_ptr<PedStandUpTask> PedStandUpTask::Clone() const {
    return std::make_unique<PedStandUpTask>(sitOnStep_);
}

// 0x631310 CTaskSimpleStandUp::GetTaskType.
std::int32_t PedStandUpTask::GetTaskType() const { return 222; }

// 0x631380 CTaskSimpleStandUp::MakeAbortable.
bool PedStandUpTask::MakeAbortable(std::int32_t priority) {
    if (priority == 2 || priority == 1) {
        if (animation_) {
            if (priority == 2) {
                animation_->blendDelta = -1000.0f;
            }
            animation_->SetFinishCallback(nullptr);
            animation_ = nullptr;
        }
        return true;
    }
    if (animation_) {
        animation_->flags |= kAnimBlendAutoRemove;
        animation_->blendDelta = -4.0f;
    }
    return false;
}

// 0x631400 CTaskSimpleStandUp::FinishAnimStandUpCB.
void PedStandUpTask::FinishAnim() {
    animation_ = nullptr;
    finished_ = true;
}

// 0x631410 CTaskSimpleStandUp::StartAnim. BlendAnimation remains the animation service;
// the oracle checks the exact request without loading any game content.
void PedStandUpTask::StartAnim(const PedStandUpBlend& blend) {
    animation_ = &blend(sitOnStep_ ? 53 : 0, sitOnStep_ ? 309 : 149, 4.0f);
    animation_->SetFinishCallback([this](AnimBlendAssociation&) { FinishAnim(); });
}

// 0x637D60 CTaskSimpleStandUp::ProcessPed.
bool PedStandUpTask::ProcessPed(const PedStandUpBlend& blend) {
    if (finished_) {
        return true;
    }
    if (!animation_) {
        StartAnim(blend);
    }
    return false;
}
} // namespace sa

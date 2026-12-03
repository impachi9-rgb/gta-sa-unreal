#include "PedSitDown.h"

#include "AnimBlendClump.h"

namespace sa {
// 0x631030 CTaskSimpleSitDown::Constructor.
PedSitDownTask::PedSitDownTask(bool sitOnStep) : sitOnStep_(sitOnStep) {}

// 0x631070 CTaskSimpleSitDown::Destructor.
PedSitDownTask::~PedSitDownTask() {
    if (animation_) {
        animation_->SetFinishCallback(nullptr);
    }
}

// 0x636200 CTaskSimpleSitDown::Clone.
std::unique_ptr<PedSitDownTask> PedSitDownTask::Clone() const {
    return std::make_unique<PedSitDownTask>(sitOnStep_);
}

// 0x631060 CTaskSimpleSitDown::GetTaskType.
std::int32_t PedSitDownTask::GetTaskType() const { return 220; }

// 0x6310D0 CTaskSimpleSitDown::MakeAbortable.
bool PedSitDownTask::MakeAbortable(std::int32_t priority) {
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

// 0x631150 CTaskSimpleSitDown::FinishAnimSitDownCB.
void PedSitDownTask::FinishAnim() {
    animation_ = nullptr;
    finished_ = true;
}

// 0x6379F0 CTaskSimpleSitDown::StartAnim. BlendAnimation remains the animation service;
// the oracle checks the exact request without loading any game content.
void PedSitDownTask::StartAnim(const PedSitDownBlend& blend) {
    animation_ = &blend(sitOnStep_ ? 53 : 0, sitOnStep_ ? 308 : 148, 4.0f);
    animation_->SetFinishCallback([this](AnimBlendAssociation&) { FinishAnim(); });
}

// 0x639960 CTaskSimpleSitDown::ProcessPed.
bool PedSitDownTask::ProcessPed(const PedSitDownBlend& blend) {
    if (finished_) {
        return true;
    }
    if (!animation_) {
        StartAnim(blend);
    }
    return false;
}
} // namespace sa

#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace sa {
class AnimBlendAssociation;
// The host supplies CAnimManager::BlendAnimation for the ped's clump. The requested
// group must be loaded and the returned association must remain alive through the callback.
using PedStandUpBlend = std::function<AnimBlendAssociation&(std::int32_t, std::int32_t, float)>;

// CTaskSimpleStandUp of 1.0 US. Adapted from gtasa-pc-matching TaskBasic.cpp/.h;
// revision, addresses and the animation lifetime contract: docs/notes/ped-stand-up.ru.md.
// The clump owns the association and must outlive this task. Do not remove its association
// without invoking the finish callback first, as in the original task's lifetime contract.
class SA_CORE_API PedStandUpTask {
public:
    explicit PedStandUpTask(bool sitOnStep); // 0x6312E0
    ~PedStandUpTask();                     // 0x631320
    PedStandUpTask(const PedStandUpTask&) = delete;
    PedStandUpTask& operator=(const PedStandUpTask&) = delete;
    PedStandUpTask(PedStandUpTask&&) = delete;
    PedStandUpTask& operator=(PedStandUpTask&&) = delete;

    std::unique_ptr<PedStandUpTask> Clone() const; // 0x636310: copies the option, not progress
    std::int32_t GetTaskType() const;             // 0x631310
    bool MakeAbortable(std::int32_t priority);    // 0x631380: 2 immediate, 1 urgent, else leisure
    void FinishAnim();                           // 0x631400 FinishAnimStandUpCB
    void StartAnim(const PedStandUpBlend& blend); // 0x631410
    bool ProcessPed(const PedStandUpBlend& blend); // 0x637D60

    bool sitOnStep() const { return sitOnStep_; }
    bool finished() const { return finished_; }
    const AnimBlendAssociation* animation() const { return animation_; }

private:
    bool sitOnStep_{};
    bool finished_{};
    AnimBlendAssociation* animation_{};
};
} // namespace sa

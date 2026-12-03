#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace sa {
class AnimBlendAssociation;
// The host supplies CAnimManager::BlendAnimation for the ped's clump. The requested
// group must be loaded and the returned association must remain alive through the callback.
using PedSitDownBlend = std::function<AnimBlendAssociation&(std::int32_t, std::int32_t, float)>;

// CTaskSimpleSitDown of 1.0 US. Adapted from gtasa-pc-matching TaskBasic.cpp/.h;
// revision, addresses and the animation lifetime contract: docs/notes/ped-sit-down.ru.md.
// The clump owns the association and must outlive this task. Do not remove its association
// without invoking the finish callback first, as in the original task's lifetime contract.
class SA_CORE_API PedSitDownTask {
public:
    explicit PedSitDownTask(bool sitOnStep); // 0x631030
    ~PedSitDownTask();                     // 0x631070
    PedSitDownTask(const PedSitDownTask&) = delete;
    PedSitDownTask& operator=(const PedSitDownTask&) = delete;
    PedSitDownTask(PedSitDownTask&&) = delete;
    PedSitDownTask& operator=(PedSitDownTask&&) = delete;

    std::unique_ptr<PedSitDownTask> Clone() const; // 0x636200: copies the option, not progress
    std::int32_t GetTaskType() const;             // 0x631060
    bool MakeAbortable(std::int32_t priority);    // 0x6310D0: 2 immediate, 1 urgent, else leisure
    void FinishAnim();                           // 0x631150 FinishAnimSitDownCB
    void StartAnim(const PedSitDownBlend& blend); // 0x6379F0
    bool ProcessPed(const PedSitDownBlend& blend); // 0x639960

    bool sitOnStep() const { return sitOnStep_; }
    bool finished() const { return finished_; }
    const AnimBlendAssociation* animation() const { return animation_; }

private:
    bool sitOnStep_{};
    bool finished_{};
    AnimBlendAssociation* animation_{};
};
} // namespace sa

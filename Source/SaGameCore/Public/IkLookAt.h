#pragma once

#include "IkChain.h"

#include <cstdint>
#include <memory>

namespace sa {

// Zero is null. Entity and ped identities are portable handles, never 32-bit pointers.
using IkLookAtEntity = std::uint32_t;

struct IkLookAtInfo {
    IkLookAtEntity entity{};
    std::int32_t duration{};
    std::int32_t offsetBone{-1};
    Vector3 offset;
    bool useTorso{};
    float speed{};
    std::int32_t blendDuration{};
};

// The inherited IK scheduler owns these values; Clone copies five of them only if
// the source has a chain. The original constructor leaves its times/pivot unspecified.
struct IkLookAtProgress {
    float blend{};
    std::uint32_t endTime{};
    float targetBlend{};
    std::uint32_t targetTime{};
    std::int16_t pivotBone{};
    bool blendingOut{};
};

struct IkLookAtChainRequest {
    std::int32_t slot{};
    IkLookAtEntity ped{};
    std::int16_t effectorBone{};
    Vector3 effectorOffset;
    std::int16_t pivotBone{};
    IkLookAtEntity entity{};
    std::int32_t offsetBone{};
    Vector3 offset;
    float speed{};
    std::int32_t priority{}; // sign-extended int8 stored by the task
};

// Entity registry and IKChainManager services. References are stable addresses of
// handles: the registry clears a registered handle when its entity disappears.
// The service and its chains must outlive their tasks. See docs/notes/ik-look-at.ru.md.
class SA_CORE_API IkLookAtServices {
public:
    virtual ~IkLookAtServices() = default;
    virtual void RegisterReference(IkLookAtEntity& reference) = 0;
    virtual void CleanUpReference(IkLookAtEntity& reference) = 0;
    virtual IkChain* AddChain(const IkLookAtChainRequest& request) = 0;
    virtual void RemoveChain(IkChain& chain) = 0;
    virtual void ClampLimits(IkChain& chain, std::int32_t bone, bool axisX, bool axisY, bool axisZ, bool current) = 0;
    virtual void UpdateEntity(IkChain& chain, IkLookAtEntity entity) = 0;
    virtual void UpdateOffset(IkChain& chain, std::int32_t bone, const Vector3& offset) = 0;
    virtual void UpdateTarget(IkChain& chain, bool update) = 0;
};

// CTaskSimpleIKLookAt, adapted from gtasa-pc-matching TaskBasic.cpp/.h, confirmed
// against 1.0 US. This ports the eight task functions, not the inherited scheduler
// or a skeletal look-at host. Source revisions and boundaries are in the note.
class SA_CORE_API IkLookAtTask {
public:
    IkLookAtTask(IkLookAtServices& services, const IkLookAtInfo& info, std::int32_t priority); // 0x633E00
    ~IkLookAtTask(); // 0x633EF0, including base cleanup 0x633A90
    IkLookAtTask(const IkLookAtTask&) = delete;
    IkLookAtTask& operator=(const IkLookAtTask&) = delete;
    IkLookAtTask(IkLookAtTask&&) = delete;
    IkLookAtTask& operator=(IkLookAtTask&&) = delete;

    std::int32_t GetTaskType() const; // 0x633EE0
    std::unique_ptr<IkLookAtTask> Clone() const; // 0x633F00
    bool CreateIKChain(IkLookAtEntity ped); // 0x633FC0
    // 0x634050: the last argument is ignored, including its priority value.
    void UpdateLookAtInfo(IkLookAtInfo info, std::uint32_t now, std::int32_t unusedPriority = 0);
    IkLookAtEntity GetLookAtEntity() const; // 0x634120
    Vector3 GetLookAtOffset() const; // 0x634130
    // CTaskSimpleIKChain::ProcessPed (0x633C80), the scheduler the look-at inherits, as
    // CTaskSimpleIKManager::ProcessPed runs it for the LOOK_AT slot: creates the chain on the
    // first step, then times the blend in and out and removes the chain at the end. True when the
    // task is over. rate: not in the exe, docs/notes/sim-rate.ru.md (IkPointArmTask::ProcessPed).
    bool ProcessPed(IkLookAtEntity ped, std::uint32_t timeInMilliseconds, float timeStep, const StepRate& rate = {});
    // CTaskSimpleIKChain::BlendOut (0x633C40), as IKChainManager_c::AbortLookAt (0x618280) calls it.
    void BlendOut(std::int32_t blendOutTime, std::uint32_t timeInMilliseconds);

    const IkLookAtInfo& info() const { return info_; }
    std::int8_t priority() const { return priority_; }
    bool entityExisted() const { return entityExisted_; }
    const IkChain* chain() const { return chain_; }
    IkChain* chain() { return chain_; }
    IkLookAtProgress& progress() { return progress_; }
    const IkLookAtProgress& progress() const { return progress_; }

private:
    IkLookAtServices& services_;
    IkLookAtInfo info_;
    std::int8_t priority_{};
    bool entityExisted_{};
    IkChain* chain_{};
    IkLookAtProgress progress_;
};
// IKChainManager_c::LookAt (0x618970) after CanAcceptLookAt: the ped's LOOK_AT slot of its
// CTaskSimpleIKManager. A request of lower priority than the running task is dropped; a request
// without the torso aborts a look-at that uses it (AbortLookAt, 250 ms) and one with the torso
// keeps the running task's choice; otherwise the running task takes the new target
// (UpdateLookAtInfo) or a new task is made. idString is not kept.
SA_CORE_API void IkLookAtRequest(std::unique_ptr<IkLookAtTask>& slot, IkLookAtServices& services, IkLookAtInfo info,
                                 std::int32_t priority, std::uint32_t timeInMilliseconds);

} // namespace sa

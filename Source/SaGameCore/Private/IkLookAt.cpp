#include "IkLookAt.h"

#include <bit>

namespace sa {
// 0x633E00. Only the low signed byte of the priority is stored by the executable.
IkLookAtTask::IkLookAtTask(IkLookAtServices& services, const IkLookAtInfo& info, std::int32_t priority)
    : services_(services), info_(info),
      priority_(std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(priority))), entityExisted_(info.entity != 0) {
    if (info_.entity) {
        services_.RegisterReference(info_.entity);
    }
}

// 0x633EF0 tail-calls CTaskSimpleIKChain::~CTaskSimpleIKChain (0x633A90).
IkLookAtTask::~IkLookAtTask() {
    if (chain_) {
        services_.RemoveChain(*chain_);
    }
    if (info_.entity) {
        services_.CleanUpReference(info_.entity);
    }
}

// 0x633EE0.
std::int32_t IkLookAtTask::GetTaskType() const { return 266; }

// 0x633F00: never share the chain or the source's registered reference address.
std::unique_ptr<IkLookAtTask> IkLookAtTask::Clone() const {
    auto copy = std::make_unique<IkLookAtTask>(services_, info_, priority_);
    if (chain_) {
        copy->progress_.blend = progress_.blend;
        copy->progress_.endTime = progress_.endTime;
        copy->progress_.targetBlend = progress_.targetBlend;
        copy->progress_.targetTime = progress_.targetTime;
        copy->progress_.pivotBone = progress_.pivotBone;
    }
    return copy;
}

// 0x633FC0: LOOK_AT slot, head effector, neck pivot; useTorso is not read here.
bool IkLookAtTask::CreateIKChain(IkLookAtEntity ped) {
    progress_.pivotBone = 4;
    chain_ = services_.AddChain({0, ped, 5, {0.0f, 0.05f, 0.0f}, 4,
        info_.entity, info_.offsetBone, info_.offset, info_.speed, priority_});
    if (!chain_) {
        return false;
    }
    services_.ClampLimits(*chain_, 5, false, true, false, true);
    return true;
}

// 0x634050. Unsigned additions preserve the 32-bit timer wrap without signed overflow.
void IkLookAtTask::UpdateLookAtInfo(IkLookAtInfo info, std::uint32_t now, std::int32_t) {
    if (info_.entity) {
        services_.CleanUpReference(info_.entity);
    }
    info_ = info;
    const bool hasEntity = info_.entity != 0;
    if (hasEntity) {
        services_.RegisterReference(info_.entity);
    }
    entityExisted_ = hasEntity;
    progress_.endTime = now + static_cast<std::uint32_t>(info_.duration);
    progress_.targetBlend = 1.0f;
    progress_.targetTime = now + static_cast<std::uint32_t>(info_.blendDuration);
    progress_.blendingOut = false;
    if (chain_) {
        services_.UpdateEntity(*chain_, info_.entity);
        services_.UpdateOffset(*chain_, info_.offsetBone, info_.offset);
        services_.UpdateTarget(*chain_, true);
    }
}

// 0x634120.
IkLookAtEntity IkLookAtTask::GetLookAtEntity() const { return info_.entity; }

// 0x634130: copy all three float bit patterns, including signed zero.
Vector3 IkLookAtTask::GetLookAtOffset() const { return info_.offset; }

// 0x633C40: m_time is the look-at's duration.
void IkLookAtTask::BlendOut(std::int32_t blendOutTime, std::uint32_t timeInMilliseconds) {
    if (progress_.blendingOut) {
        return;
    }
    if (info_.duration == -1) {
        info_.duration = 0;
    }
    progress_.endTime = timeInMilliseconds + static_cast<std::uint32_t>(blendOutTime);
    progress_.blendingOut = true;
}

// 0x633C80, with the same expressions as IkPointArmTask::ProcessPed (IkChain.cpp): the times
// are compared as int32, the step is CTimer::GetTimeStepInSeconds() * 1000 truncated.
bool IkLookAtTask::ProcessPed(IkLookAtEntity ped, std::uint32_t timeInMilliseconds, float timeStep, const StepRate& rate) {
    const std::int32_t stepMs = static_cast<std::int32_t>(
        rate.FrameMs(static_cast<std::uint32_t>(static_cast<std::int32_t>(timeStep * 0.02f * 1000.0f))));
    const std::int32_t now = static_cast<std::int32_t>(timeInMilliseconds);
    if (!chain_) {
        if (entityExisted_ && info_.entity == 0) {
            return true;
        }
        if (!CreateIKChain(ped)) {
            return true;
        }
        progress_.endTime = info_.duration == -1 ? static_cast<std::uint32_t>(-1)
                                                 : static_cast<std::uint32_t>(info_.duration) + timeInMilliseconds;
        progress_.targetBlend = 1.0f;
        progress_.targetTime = timeInMilliseconds + static_cast<std::uint32_t>(info_.blendDuration);
        chain_->blend = progress_.blend;
        return false;
    }
    const std::int32_t endTime = static_cast<std::int32_t>(progress_.endTime);
    if (info_.duration != -1 && now > endTime) {
        services_.RemoveChain(*chain_);
        chain_ = nullptr;
        return true;
    }
    if (entityExisted_ && info_.entity == 0) {
        entityExisted_ = false;
        services_.UpdateTarget(*chain_, false);
        BlendOut(250, timeInMilliseconds);
    }
    if (info_.duration != -1 && now >= static_cast<std::int32_t>(progress_.endTime) - info_.blendDuration) {
        progress_.targetBlend = 0.0f;
        progress_.targetTime = progress_.endTime;
    }
    const std::int32_t targetTime = static_cast<std::int32_t>(progress_.targetTime);
    if (now > targetTime) {
        progress_.blend = progress_.targetBlend;
    } else {
        float ratio = static_cast<float>(stepMs) / static_cast<float>(targetTime - now - stepMs);
        if (ratio > 1.0f) {
            ratio = 1.0f;
        }
        progress_.blend = (progress_.targetBlend - progress_.blend) * ratio + progress_.blend;
    }
    chain_->blend = progress_.blend;
    return false;
}

// 0x618970 from the slot lookup on: priority is compared before it is stored as a signed byte.
void IkLookAtRequest(std::unique_ptr<IkLookAtTask>& slot, IkLookAtServices& services, IkLookAtInfo info,
                     std::int32_t priority, std::uint32_t timeInMilliseconds) {
    if (IkLookAtTask* task = slot.get()) {
        if (priority < task->priority()) {
            return;
        }
        if (info.useTorso && !task->info().useTorso) {
            info.useTorso = false;
        } else if (!info.useTorso && task->info().useTorso) {
            task->BlendOut(250, timeInMilliseconds); // AbortLookAt (0x618280)
            return;
        }
        task->UpdateLookAtInfo(info, timeInMilliseconds, priority);
        return;
    }
    slot = std::make_unique<IkLookAtTask>(services, info, priority);
}
} // namespace sa

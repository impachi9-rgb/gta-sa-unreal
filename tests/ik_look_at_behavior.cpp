#include "IkLookAt.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

// The look-at's scheduler (CTaskSimpleIKChain::ProcessPed 0x633C80, BlendOut 0x633C40) and
// IKChainManager_c::LookAt's slot logic (0x618970) as the host runs them: expectations read from
// gtasa-pc-matching src/Game/Task/TaskBasic.cpp and src/Game/Ragdoll/IKChain.cpp, the same
// scheduler expressions IkPointArmTask::ProcessPed has (proven by use_gun_behavior's arm oracle).
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

struct Services : sa::IkLookAtServices {
    sa::IkChain chain;
    bool chainTaken{};
    bool refuse{};
    std::vector<std::string> calls;
    sa::IkLookAtEntity* registered{};
    void RegisterReference(sa::IkLookAtEntity& reference) override {
        calls.push_back("register");
        registered = &reference;
    }
    void CleanUpReference(sa::IkLookAtEntity&) override { calls.push_back("cleanup"); }
    sa::IkChain* AddChain(const sa::IkLookAtChainRequest& request) override {
        calls.push_back("add " + std::to_string(request.effectorBone) + " " + std::to_string(request.pivotBone));
        if (refuse) {
            return nullptr;
        }
        chainTaken = true;
        chain = {};
        return &chain;
    }
    void RemoveChain(sa::IkChain&) override {
        calls.push_back("remove");
        chainTaken = false;
    }
    void ClampLimits(sa::IkChain&, std::int32_t bone, bool, bool y, bool, bool current) override {
        calls.push_back("clamp " + std::to_string(bone) + (y ? " y" : "") + (current ? " current" : ""));
    }
    void UpdateEntity(sa::IkChain&, sa::IkLookAtEntity) override { calls.push_back("entity"); }
    void UpdateOffset(sa::IkChain&, std::int32_t, const sa::Vector3&) override { calls.push_back("offset"); }
    void UpdateTarget(sa::IkChain&, bool update) override { calls.push_back(update ? "target on" : "target off"); }
};

sa::IkLookAtInfo PointInfo(std::int32_t duration) {
    sa::IkLookAtInfo info;
    info.duration = duration;
    info.offset = {10.0f, 0.0f, 1.0f};
    info.speed = 0.25f;
    info.blendDuration = 500;
    return info;
}

void Scheduler() {
    Services s;
    std::unique_ptr<sa::IkLookAtTask> slot;
    // CCam::Process_FollowPed_SA's request: a point, 1500 ms, 500 ms blend, priority 3.
    sa::IkLookAtRequest(slot, s, PointInfo(1500), 3, 1000);
    Check(slot && slot->priority() == 3 && !slot->chain(), "LookAt makes the task without a chain");
    // 1.0 step = 20 ms.
    Check(!slot->ProcessPed(7, 1000, 1.0f), "the first step makes the chain");
    Check(s.calls.size() == 2 && s.calls[0] == "add 5 4" && s.calls[1] == "clamp 5 y current",
        "CreateIKChain: head effector, neck pivot, ClampLimits(head, y, current)");
    Check(slot->progress().endTime == 2500 && slot->progress().targetTime == 1500 && slot->progress().targetBlend == 1.0f,
        "the times: now + duration, now + blend");
    Check(slot->chain()->blend == 0.0f, "the chain starts with the task's blend");
    Check(!slot->ProcessPed(7, 1020, 1.0f), "the second step blends");
    // (1 - 0) * 20 / (1500 - 1020 - 20)
    const float expected = 1.0f * (20.0f / 460.0f);
    Check(slot->progress().blend == expected && s.chain.blend == expected, "the blend moves by step / (target - now - step)");
    Check(!slot->ProcessPed(7, 1600, 1.0f) && slot->progress().blend == 1.0f, "past the target time the blend is the target");
    Check(!slot->ProcessPed(7, 2000, 1.0f) && slot->progress().targetBlend == 0.0f && slot->progress().targetTime == 2500,
        "from end - blend time the blend heads to zero at the end");
    Check(!slot->ProcessPed(7, 2500, 1.0f), "at the end time the task still runs");
    Check(slot->ProcessPed(7, 2501, 1.0f) && !s.chainTaken && !slot->chain(), "after the end the chain is removed");

    // A higher priority takes over, a lower one is dropped.
    Services t;
    std::unique_ptr<sa::IkLookAtTask> other;
    sa::IkLookAtRequest(other, t, PointInfo(5000), 3, 0);
    other->ProcessPed(7, 0, 1.0f);
    sa::IkLookAtInfo low = PointInfo(9000);
    low.offset = {1.0f, 2.0f, 3.0f};
    sa::IkLookAtRequest(other, t, low, 2, 100);
    Check(other->info().duration == 5000, "a lower priority request is dropped");
    sa::IkLookAtRequest(other, t, low, 4, 100);
    Check(other->info().duration == 9000 && other->info().offset.y == 2.0f && other->progress().endTime == 9100 &&
              t.calls.back() == "target on",
        "a higher priority request updates the running task");
    Check(other->priority() == 3, "UpdateLookAtInfo keeps the task's priority");

    // A request without the torso aborts a look-at that uses it.
    Services u;
    std::unique_ptr<sa::IkLookAtTask> torso;
    sa::IkLookAtInfo withTorso = PointInfo(-1);
    withTorso.useTorso = true;
    sa::IkLookAtRequest(torso, u, withTorso, 3, 0);
    torso->ProcessPed(7, 0, 1.0f);
    Check(torso->progress().endTime == 0xFFFFFFFFu, "duration -1: no end time");
    sa::IkLookAtRequest(torso, u, PointInfo(1000), 3, 200);
    Check(torso->info().duration == 0 && torso->progress().endTime == 450 && torso->progress().blendingOut,
        "AbortLookAt: BlendOut(250) sets the duration to 0 and the end 250 ms on");
    torso->BlendOut(1000, 300);
    Check(torso->progress().endTime == 450, "BlendOut once");
    Check(torso->ProcessPed(7, 451, 1.0f), "the aborted look-at ends");

    // A chain that cannot be made ends the task at once.
    Services v;
    v.refuse = true;
    std::unique_ptr<sa::IkLookAtTask> refused;
    sa::IkLookAtRequest(refused, v, PointInfo(1000), 3, 0);
    Check(refused->ProcessPed(7, 0, 1.0f), "no chain: the task is over");
}

void EntityGone() {
    Services s;
    sa::IkLookAtInfo info = PointInfo(3000);
    info.entity = 42;
    std::unique_ptr<sa::IkLookAtTask> slot;
    sa::IkLookAtRequest(slot, s, info, 3, 0);
    slot->ProcessPed(7, 0, 1.0f);
    // The registry clears the handle when the entity goes (CleanUpOldReference's effect).
    Check(s.registered != nullptr, "the target is registered");
    *s.registered = 0;
    s.calls.clear();
    Check(!slot->ProcessPed(7, 100, 1.0f), "the step goes on");
    Check(!s.calls.empty() && s.calls[0] == "target off" && slot->progress().blendingOut && slot->progress().endTime == 350 &&
              !slot->entityExisted(),
        "a target that went: UpdateTarget(false) and BlendOut(250)");
}

} // namespace

int main() {
    Scheduler();
    EntityGone();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "ik_look_at_behavior: all checks passed\n";
    return 0;
}

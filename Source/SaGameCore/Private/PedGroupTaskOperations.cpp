// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Peds/PedGroup.cpp. Also consulted gta-reversed, 7beed6d04dc4a113dcce06e096c1d432882896de,
// source/game_sa/PedGroupIntelligence.cpp and PedGroupIntelligence.h (attribution retained):
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#include "PedGroupTaskOperations.h"
#include <cassert>

namespace sa {
namespace {
const GroupTaskPair* FindPair(const GroupTaskPairs& pairs, std::uint32_t ped) {
    for (const auto& pair : pairs) if (pair.ped == ped) return &pair;
    return nullptr;
}
std::uint32_t GetTask(const GroupTaskPairs& pairs, std::uint32_t ped) { // 0x5F7660
    const auto* pair = FindPair(pairs, ped);
    return pair ? pair->task : 0;
}
void FlushPairs(GroupTaskPairs& pairs, std::uint32_t ped, const GroupTaskServices& services) { // 0x5F79C0
    for (auto& pair : pairs) {
        if (ped != 0 && pair.ped != ped) continue;
        if (pair.task != 0) services.destroyTask(pair.task);
        pair.task = 0;
    }
}
bool FinishPair(GroupTaskPairs& pairs, std::uint32_t ped, std::uint32_t task, const GroupTaskServices& services) { // 0x5F76C0
    for (auto& pair : pairs) {
        if (pair.ped == ped && pair.task != 0 && services.taskType(pair.task) == services.taskType(task)) {
            services.destroyTask(pair.task);
            pair.task = 0;
            return true;
        }
    }
    return false;
}
}
void SetGroupScriptTask(GroupTaskState& state, std::uint32_t ped, std::uint32_t task, const GroupTaskServices& services) { // 0x5F8560 / SetTask 0x5F7540, force=true
    for (auto& pair : state.script) {
        if (pair.ped != ped) continue;
        const auto old = pair.task;
        pair.task = services.cloneTask(task);
        pair.slot = -1;
        if (old != 0) services.destroyTask(old);
        return;
    }
}
std::uint32_t GetGroupMainTask(const GroupTaskState& state, std::uint32_t ped) { // 0x5F85A0
    if (const auto task = GetTask(state.script, ped)) return task;
    if (const auto task = GetTask(state.main, ped)) return task;
    return GetTask(state.defaults, ped);
}
std::uint32_t GetGroupSecondaryTask(const GroupTaskState& state, std::uint32_t ped) { return GetTask(state.secondary, ped); } // 0x5F8620
std::int32_t GetGroupSecondarySlot(const GroupTaskState& state, std::uint32_t ped) { // 0x5F8650
    const auto* pair = FindPair(state.secondary, ped);
    return pair ? pair->slot : -1;
}
std::uint32_t GetGroupScriptTask(const GroupTaskState& state, std::uint32_t ped) { return GetTask(state.script, ped); } // 0x5F8690
std::uint32_t GetGroupDefaultTask(const GroupTaskState& state, std::uint32_t ped) { return GetTask(state.defaults, ped); } // 0x5F86C0
bool ReportGroupFinishedTask(GroupTaskState& state, std::uint32_t ped, std::uint32_t task, const GroupTaskServices& services) { // 0x5F86F0
    if (FinishPair(state.script, ped, task, services)) return true;
    if (FinishPair(state.main, ped, task, services)) return true;
    FinishPair(state.secondary, ped, task, services);
    FinishPair(state.defaults, ped, task, services);
    return false;
}
void ReportGroupNonScriptTasksFinished(GroupTaskState& state, const GroupTaskServices& services) { // 0x5F8780
    FlushPairs(state.main, 0, services);
    FlushPairs(state.secondary, 0, services);
}
void ProcessGroupIgnorePlayer(GroupTaskState& state, const IgnorePlayerGroupInputs& input, const GroupTaskServices& services) { // 0x5F87A0
    if (!input.everybodyBackOff) return;
    if (state.currentEvent != 0 && (input.eventType == 77 || input.eventType == 54)) return;
    if (input.player != input.leader) {
        if (state.currentEvent == 0 || input.source == 0 || (input.sourceTypeStatus & 7) != 3 ||
            !input.sourceHasGroup || input.sourceGroupLeader != input.player) return;
    }
    if (state.currentEvent == 0) return;
    services.destroyEvent(state.currentEvent);
    state.currentEvent = 0;
    if (state.responseAllocator != 0) services.destroyAllocator(state.responseAllocator);
    state.responseAllocator = 0;
    FlushPairs(state.main, 0, services);
    FlushPairs(state.secondary, 0, services);
}
void ComputeGroupDefaultTasks(GroupTaskState& state, std::uint32_t ped, const GroupTaskServices& services) { // 0x5F88D0
    FlushPairs(state.defaults, ped, services);
    services.allocateDefault(state.defaultAllocator, state.group, ped);
}
void SetGroupDefaultAllocator(GroupTaskState& state, std::uint32_t allocator, const GroupTaskServices& services) { // 0x5FB280
    state.defaultAllocator = allocator;
    ComputeGroupDefaultTasks(state, 0, services);
}
void SetGroupDefaultAllocatorType(GroupTaskState& state, std::uint32_t type,
    const std::array<std::uint32_t, 6>& allocators, const GroupTaskServices& services) { // 0x5FBB70
    assert(type < allocators.size());
    SetGroupDefaultAllocator(state, allocators[type], services);
}
std::uint32_t ComputeGroupEventResponseTasks(GroupTaskState& state, const GroupTaskServices& services) { // 0x5FC440
    FlushPairs(state.main, 0, services);
    FlushPairs(state.secondary, 0, services);
    return services.computeResponse(state.currentEvent, state.group);
}
} // namespace sa

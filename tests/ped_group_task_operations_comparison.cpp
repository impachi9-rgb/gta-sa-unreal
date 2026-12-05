// CPedGroupIntelligence operations against the original executable, bit for bit.
#include "PedGroupTaskOperations.h"
#include "OracleFixture.h"
#include <cstdio>
#include <exception>
#include <vector>

namespace {
std::vector<std::int64_t> Snapshot(const sa::GroupTaskState& state) {
    std::vector<std::int64_t> words{state.currentEvent, state.defaultAllocator, state.responseAllocator};
    for (const auto* table : {&state.main, &state.secondary, &state.script, &state.defaults}) {
        for (const auto& p : *table) words.insert(words.end(), {p.ped, p.task, p.slot, p.context[0], p.context[1]});
    }
    return words;
}
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    try {
        sa::oracle::Mismatches report("ped_group_task_operations");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            if (r.tag != "C") { report.Unknown(r); continue; }
            report.Case();
            sa::GroupTaskState state;
            state.group = 1;
            state.currentEvent = r.U32(4);
            state.responseAllocator = r.U32(5);
            state.defaultAllocator = r.U32(6);
            std::size_t input = 15;
            for (auto* table : {&state.main, &state.secondary, &state.script, &state.defaults}) {
                for (auto& pair : *table) {
                    pair.ped = r.U32(input++);
                    pair.task = r.U32(input++);
                    pair.slot = r.I32(input++);
                    pair.context[0] = r.U32(input++);
                    pair.context[1] = r.U32(input++);
                }
            }
            std::vector<std::int64_t> events;
            const auto append = [&](std::initializer_list<std::int64_t> prefix) {
                events.insert(events.end(), prefix);
                const auto snapshot = Snapshot(state);
                events.insert(events.end(), snapshot.begin(), snapshot.end());
            };
            sa::GroupTaskServices services;
            services.taskType = [&](std::uint32_t task) { return task == 40 || task == 100 ? r.I32(3) : static_cast<std::int32_t>(task % 4); };
            services.cloneTask = [&](std::uint32_t task) { append({4, task}); return r.U32(2); };
            services.destroyTask = [&](std::uint32_t task) { append({1, task}); };
            services.destroyEvent = [&](std::uint32_t event) { append({2, event}); };
            services.destroyAllocator = [&](std::uint32_t allocator) { append({3, allocator}); };
            services.allocateDefault = [&](std::uint32_t allocator, std::uint32_t group, std::uint32_t ped) {
                report.Check(r, "allocation group", 1, group);
                append({5, allocator, ped});
            };
            services.computeResponse = [&](std::uint32_t event, std::uint32_t group) { append({6, event, group}); return 0u; };
            const auto ped = r.U32(1);
            std::int64_t value = 0;
            switch (r.I32(0)) {
            case 0: sa::SetGroupScriptTask(state, ped, 40, services); break;
            case 1: value = sa::GetGroupMainTask(state, ped); break;
            case 2: value = sa::GetGroupSecondaryTask(state, ped); break;
            case 3: value = sa::GetGroupSecondarySlot(state, ped); break;
            case 4: value = sa::GetGroupScriptTask(state, ped); break;
            case 5: value = sa::GetGroupDefaultTask(state, ped); break;
            case 6: value = sa::ReportGroupFinishedTask(state, ped, 40, services); break;
            case 7: sa::ReportGroupNonScriptTasksFinished(state, services); break;
            case 8: {
                sa::IgnorePlayerGroupInputs world;
                world.everybodyBackOff = r.U32(8) != 0;
                world.player = 1;
                world.leader = r.U32(9);
                world.eventType = r.I32(10);
                world.source = r.U32(11);
                world.sourceTypeStatus = static_cast<std::uint8_t>(r.U32(12));
                world.sourceHasGroup = r.U32(13) != 0;
                world.sourceGroupLeader = r.U32(14);
                sa::ProcessGroupIgnorePlayer(state, world, services);
                break;
            }
            case 9: sa::ComputeGroupDefaultTasks(state, ped, services); break;
            case 10: sa::SetGroupDefaultAllocator(state, r.U32(7), services); break;
            case 11: sa::SetGroupDefaultAllocatorType(state, r.U32(7) - 1, {1, 2, 3, 4, 5, 6}, services); break;
            case 12: value = sa::ComputeGroupEventResponseTasks(state, services); break;
            default: report.Unknown(r); continue;
            }
            report.Check(r, "return", r.At(175), value);
            report.Check(r, "unchanged owner group", 1, state.group);
            const auto output = Snapshot(state);
            for (std::size_t i = 0; i < output.size(); ++i) report.Check(r, "state", r.At(176 + i), output[i]);
            report.Check(r, "trace size", r.At(339), static_cast<std::int64_t>(events.size()));
            for (std::size_t i = 0; i < events.size() && i < static_cast<std::size_t>(r.At(339)); ++i)
                report.Check(r, "trace", r.At(340 + i), events[i]);
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ped_group_task_operations_comparison: %s\n", error.what());
        return 1;
    }
}

// BeInGroup orchestration against the original executable. Group/manager providers in this
// harness model the synthetic world's helper contracts; expected values come only from the exe.
#include "GroupTaskMembership.h"
#include "OracleFixture.h"
#include <array>
#include <cstdio>
#include <exception>
#include <vector>

using namespace sa;
using Values = std::vector<std::int64_t>;
namespace {
struct Pair { std::uint32_t ped{}, task{}; std::int32_t slot{}; std::uint32_t context1{}, context2{}; };
void Membership(Values& v, const GroupTaskMembership& t) {
    v.insert(v.end(), {t.parent, t.child, t.group, t.leader, t.ped, t.mainTask, t.mainType,
        t.secondaryTask, t.secondarySlot});
}
}
int main(int argc, char** argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: group_task_membership_comparison <fixture>\n"); return 2; }
    try {
        sa::oracle::Mismatches report("group_task_membership");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            if (r.tag != "C") { report.Unknown(r); continue; }
            report.Case();
            const auto op = r.I32(0);
            GroupTaskMembership t, clone;
            t.parent = r.U32(1); t.child = r.U32(2); t.group = r.I32(3); t.leader = static_cast<std::uint8_t>(r.At(4));
            t.ped = r.U32(5); t.mainTask = r.U32(6); t.mainType = r.I32(7);
            t.secondaryTask = r.U32(8); t.secondarySlot = r.I32(9);
            const auto priority = r.I32(10);
            const auto event = r.U32(11), cloneResult = r.U32(13);
            const bool success = r.At(12) != 0;
            bool reference = r.At(14) != 0;
            std::size_t cursor = 15;
            std::array<std::int32_t, 64> types{};
            std::array<bool, 64> valid{};
            std::array<std::uint32_t, 64> masks{};
            std::array<std::uint32_t, 7> performed{}; // Explicit -1 alias, then the six secondary slots.
            std::array<std::array<Pair, 8>, 4> tables{};
            for (auto& v : types) v = r.I32(cursor++);
            for (auto& v : valid) v = r.At(cursor++) != 0;
            for (auto& v : masks) v = r.U32(cursor++);
            for (auto& v : performed) v = r.U32(cursor++);
            for (auto& table : tables) for (auto& pair : table) {
                pair = {r.U32(cursor), r.U32(cursor+1), r.I32(cursor+2), r.U32(cursor+3), r.U32(cursor+4)};
                cursor += 5;
            }
            Values events;
            auto emit = [&](std::int64_t kind, Values args) {
                events.push_back(kind); events.insert(events.end(), args.begin(), args.end());
                Membership(events, t);
                for (const auto& table : tables) for (const auto& pair : table) events.push_back(pair.task);
                for (const auto v : performed) events.push_back(v);
                events.push_back(reference);
            };
            auto destroy = [&](std::uint32_t task) { emit(8, {task}); valid.at(task - 1) = false; };
            auto find = [&](std::size_t table, std::uint32_t ped) -> Pair* {
                for (auto& pair : tables[table]) if (pair.ped == ped) return &pair;
                return nullptr;
            };
            GroupTaskMembershipServices s;
            s.allocateMembership = [&]() -> GroupTaskMembership* { emit(12, {success}); return success ? &clone : nullptr; };
            s.registerPed = [&](std::uint32_t& slot) {
                if (&slot != &t.ped || slot != 1) throw std::runtime_error("wrong reference slot");
                emit(10, {slot}); reference = true;
            };
            s.destroyTask = destroy;
            s.isTaskPointer = [&](std::uint32_t task) { emit(11, {task}); return valid.at(task - 1); };
            s.taskType = [&](std::uint32_t task) { return types.at(task - 1); };
            s.cloneTask = [&](std::uint32_t task) {
                emit(6, {task}); if (cloneResult != 0) valid.at(cloneResult - 1) = true; return cloneResult;
            };
            s.abortTask = [&](std::uint32_t task, std::uint32_t ped, std::int32_t p, std::uint32_t e) {
                emit(7, {task, ped, static_cast<std::uint32_t>(p), e});
                return ((masks.at(task - 1) >> (static_cast<std::uint32_t>(p) & 3u)) & 1u) != 0;
            };
            s.reportFinished = [&](std::int32_t group, std::uint32_t ped, std::uint32_t task) {
                emit(1, {group, ped, task});
                auto finish = [&](std::size_t table) {
                    for (auto& pair : tables[table]) if (pair.ped == ped && pair.task != 0 &&
                        types.at(pair.task - 1) == types.at(task - 1)) {
                        destroy(pair.task); pair.task = 0; return true;
                    }
                    return false;
                };
                if (finish(2) || finish(0)) return;
                finish(1); finish(3);
            };
            s.groupMain = [&](std::int32_t group, std::uint32_t ped) {
                emit(2, {group, ped});
                for (const auto table : {2u, 0u, 3u}) {
                    const auto* pair = find(table, ped);
                    if (pair && pair->task != 0) return pair->task;
                }
                return 0u;
            };
            s.groupSecondary = [&](std::int32_t group, std::uint32_t ped) {
                emit(3, {group, ped}); const auto* pair = find(1, ped); return pair ? pair->task : 0u;
            };
            s.groupSecondarySlot = [&](std::int32_t group, std::uint32_t ped) {
                emit(4, {group, ped}); const auto* pair = find(1, ped); return pair ? pair->slot : -1;
            };
            s.performedSecondary = [&](std::uint32_t ped, std::int32_t slot) {
                emit(5, {ped, slot}); return performed.at(static_cast<std::size_t>(slot + 1));
            };
            s.setSecondary = [&](std::uint32_t ped, std::uint32_t task, std::int32_t slot) {
                emit(9, {ped, task, slot});
                auto& old = performed.at(static_cast<std::size_t>(slot + 1));
                if (old != task) { if (old != 0) destroy(old); old = task; }
            };
            std::int64_t result{};
            GroupTaskMembership* cloned{};
            switch (op) {
            case 0: InitializeGroupTaskMembership(t, r.I32(3), static_cast<std::uint8_t>(r.At(4))); break;
            case 1: DestroyGroupTaskMembership(t, s); break;
            case 2: cloned = CloneGroupTaskMembership(t, s); result = cloned ? 1 : 0; break;
            case 3: result = GroupTaskMembershipType(); break;
            case 4: result = AbortGroupTaskMembership(t, 1, priority, event, s); break;
            case 5: result = NextGroupTaskMembership(t, 1, s); break;
            case 6: result = FirstGroupTaskMembership(t, 1, s); break;
            case 7: result = MonitorGroupMainTask(t, 1, s); break;
            case 8: MonitorGroupSecondaryTask(t, 1, s); break;
            case 9: result = ControlGroupTaskMembership(t, 1, s); break;
            default: throw std::runtime_error("unknown operation");
            }
            Values actual{result};
            Membership(actual, t);
            if (cloned) Membership(actual, *cloned);
            for (const auto& table : tables) for (const auto& pair : table)
                actual.insert(actual.end(), {pair.ped, pair.task, pair.slot, pair.context1, pair.context2});
            for (const auto v : performed) actual.push_back(v);
            for (const auto v : valid) actual.push_back(v);
            actual.push_back(reference); actual.push_back(static_cast<std::int64_t>(events.size()));
            actual.insert(actual.end(), events.begin(), events.end());
            report.Check(r, "record length", static_cast<std::int64_t>(r.values.size() - cursor),
                static_cast<std::int64_t>(actual.size()));
            for (std::size_t i = 0; i < actual.size() && i + cursor < r.values.size(); ++i)
                report.Check(r, ("output " + std::to_string(i)).c_str(), r.At(cursor + i), actual[i]);
        }
        return report.Finish();
    } catch (const std::exception& e) { std::fprintf(stderr, "group_task_membership: %s\n", e.what()); return 1; }
}

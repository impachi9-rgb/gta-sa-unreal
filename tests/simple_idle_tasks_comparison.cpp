// Generated from tools/new_oracle.py; shared fixture/report pieces in OracleFixture.h.
#include "../Private/SimpleIdleTasksInternal.h"
#include "OracleFixture.h"
#include "SurfaceInfos.h"
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <new>

namespace {
bool failNothrowAllocation{};
struct AllocationFailure {
    explicit AllocationFailure(bool fail) { failNothrowAllocation = fail; }
    ~AllocationFailure() { failNothrowAllocation = false; }
};
using namespace sa::jumptask;
void ReadStandStill(const sa::oracle::Record& r, std::size_t n, StandStill& task, Complex& parent) {
    task.parent = r.At(n++) ? &parent : nullptr;
    task.time = r.I32(n++);
    task.timer.start = r.U32(n++);
    task.timer.interval = r.I32(n++);
    task.timer.started = r.At(n++) != 0;
    task.timer.stopped = r.At(n++) != 0;
    task.looped = r.At(n++) != 0;
    task.useIdleStance = r.At(n++) != 0;
    task.blend = r.F32(n);
}
void CheckStandStill(sa::oracle::Mismatches& report, const sa::oracle::Record& r,
                    std::size_t n, const StandStill* task) {
    report.Check(r, "parent", r.At(n++), task && task->parent != nullptr);
    report.Check(r, "duration", r.At(n++), task ? task->time : 0);
    report.Check(r, "timer.start", r.At(n++), task ? task->timer.start : 0);
    report.Check(r, "timer.interval", r.At(n++), task ? task->timer.interval : 0);
    report.Check(r, "timer.started", r.At(n++), task && task->timer.started);
    report.Check(r, "timer.stopped", r.At(n++), task && task->timer.stopped);
    report.Check(r, "forever", r.At(n++), task && task->looped);
    report.Check(r, "idle", r.At(n++), task && task->useIdleStance);
    report.CheckFloat(r, "blend", r.At(n), task ? task->blend : 0.0f);
}
}

// Replacement is limited to nothrow allocation, and enabled only during the Clone call.
// Parsing, contexts and all other task allocations keep the normal allocator.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    if (failNothrowAllocation) return nullptr;
    try { return ::operator new(size); } catch (...) { return nullptr; }
}
void operator delete(void* pointer, const std::nothrow_t&) noexcept { ::operator delete(pointer); }

int main(int argc, char** argv) {
    if (argc != 1 && argc != 2) return 2;
    try {
        sa::oracle::Mismatches report("simple_idle_tasks");
        sa::CollisionWorld collision;
        sa::SurfaceInfos surfaces;
        sa::PedPhysicsWorld physics(collision, surfaces);
        sa::PedPhysicsState ped;
        sa::PlayerPedState player;
        sa::AnimBlendClump clump;
        sa::AnimManager anims;
        sa::PedJumpContext context{ped, player, nullptr, clump, anims, physics, {}};
        context.in.hasPlayerData = false;
        ped.pedType = 4;
        FallAndGetUp owner(0, 0, 0);
        if (argc == 1) {
            SimpleNone none;
            none.parent = &owner;
            auto noneCopy = none.Clone();
            Pause pause(INT32_MIN);
            pause.parent = &owner;
            pause.timer = {UINT32_MAX, -1, true, true};
            auto pauseCopy = pause.Clone();
            if (none.Type() != 200 || !none.MakeAbortable(context, INT32_MIN, nullptr) ||
                !none.ProcessPed(context) || !noneCopy || noneCopy->parent || !pauseCopy ||
                pauseCopy->time != INT32_MIN || pauseCopy->parent || pauseCopy->timer.started ||
                pauseCopy->timer.stopped || pauseCopy->timer.start || pauseCopy->timer.interval)
                throw std::runtime_error("clone reset or None contract");
            OnEscalator escalator;
            context.in.timeInMilliseconds = UINT32_MAX;
            const EscalatorContact stillStep{true, 100, 100, 101, 0.0f, 0.0f};
            if (escalator.ProcessPed(context, stillStep) || ped.moveState != 1 ||
                std::bit_cast<std::uint32_t>(ped.aimingRotation) != 0xC0490FDBu ||
                escalator.standStill.timer.start != UINT32_MAX)
                throw std::runtime_error("stationary step or standstill");
            const EscalatorContact negativeModel{true, -1, 0xFFFF, 0xFFFF, 1.0f, 1.0f};
            if (!escalator.ProcessPed(context, negativeModel))
                throw std::runtime_error("model signedness");
            std::puts("simple idle tasks behavior: clone freshness, signed models and stationary heading passed");
            return 0;
        }
        std::array<unsigned, 5> coverage{};
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            if (r.tag == "N") {
                ++coverage[0];
                SimpleNone source;
                source.parent = r.At(1) ? &owner : nullptr;
                std::unique_ptr<SimpleNone> clone;
                { AllocationFailure allocation(r.At(0) == 0); clone = source.Clone(); }
                const Event event{99, r.I32(2), nullptr};
                report.Check(r, "type", r.At(4), source.Type());
                report.Check(r, "abort", r.At(5), source.MakeAbortable(context, r.I32(2), r.At(3) ? &event : nullptr));
                report.Check(r, "process", r.At(6), source.ProcessPed(context));
                report.Check(r, "allocated", r.At(7), clone != nullptr);
                report.Check(r, "clone.parent", r.At(8), clone && clone->parent != nullptr);
                report.Check(r, "source.parent", r.At(9), source.parent != nullptr);
            } else if (r.tag == "D") {
                ++coverage[1];
                // Preserve storage and inspect bytes only after destruction; never access a dead member.
                alignas(SimpleNone) std::byte storage[sizeof(SimpleNone)];
                auto* task = ::new (static_cast<void*>(storage)) SimpleNone;
                task->parent = r.At(0) ? &owner : nullptr;
                const void* parentBytes = &task->parent;
                task->~SimpleNone();
                Complex* after{};
                std::memcpy(&after, parentBytes, sizeof after);
                report.Check(r, "destructor.parent", r.At(1), after != nullptr);
            } else if (r.tag == "P") {
                ++coverage[2];
                Pause source(r.I32(2));
                source.parent = r.At(1) ? &owner : nullptr;
                source.timer.start = r.U32(3);
                source.timer.interval = r.I32(4);
                source.timer.started = r.At(5) != 0;
                source.timer.stopped = r.At(6) != 0;
                std::unique_ptr<Pause> clone;
                { AllocationFailure allocation(r.At(0) == 0); clone = source.Clone(); }
                report.Check(r, "allocated", r.At(7), clone != nullptr);
                report.Check(r, "parent", r.At(8), clone && clone->parent != nullptr);
                report.Check(r, "start", r.At(9), clone ? clone->timer.start : 0);
                report.Check(r, "interval", r.At(10), clone ? clone->timer.interval : 0);
                report.Check(r, "started", r.At(11), clone && clone->timer.started);
                report.Check(r, "stopped", r.At(12), clone && clone->timer.stopped);
                report.Check(r, "pause time", r.At(13), clone ? clone->time : 0);
                report.Check(r, "source.parent", r.At(1), source.parent != nullptr);
                report.Check(r, "source.duration", r.At(2), source.time);
                report.Check(r, "source.start", r.At(3), source.timer.start);
                report.Check(r, "source.interval", r.At(4), source.timer.interval);
                report.Check(r, "source.started", r.At(5), source.timer.started);
                report.Check(r, "source.stopped", r.At(6), source.timer.stopped);
            } else if (r.tag == "E") {
                ++coverage[3];
                OnEscalator source;
                ReadStandStill(r, 2, source.standStill, owner);
                std::unique_ptr<OnEscalator> clone;
                if (r.At(0)) {
                    AllocationFailure allocation(r.At(1) == 0);
                    clone = source.Clone();
                } else {
                    clone = std::make_unique<OnEscalator>();
                }
                report.Check(r, "type", r.At(11), source.Type());
                report.Check(r, "allocated", r.At(12), clone != nullptr);
                CheckStandStill(report, r, 13, clone ? &clone->standStill : nullptr);
                if (r.At(0)) CheckStandStill(report, r, 2, &source.standStill);
            } else if (r.tag == "R") {
                ++coverage[4];
                OnEscalator task;
                task.standStill.timer.start = r.U32(9);
                task.standStill.timer.interval = r.I32(10);
                task.standStill.timer.started = r.At(11) != 0;
                task.standStill.timer.stopped = r.At(12) != 0;
                EscalatorContact contact{r.At(0) != 0,
                    std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(r.U32(1))),
                    static_cast<std::uint16_t>(r.U32(2)), static_cast<std::uint16_t>(r.U32(3)),
                    r.F32(4), r.F32(5)};
                ped.moveState = r.I32(7);
                ped.aimingRotation = player.aimingRotation = r.F32(6);
                context.in.timeInMilliseconds = r.U32(8);
                context.in.climb.animGroup = 0;
                report.Check(r, "result", r.At(13), task.ProcessPed(context, contact));
                CheckStandStill(report, r, 14, &task.standStill);
                report.Check(r, "move", r.At(23), ped.moveState);
                report.CheckFloat(r, "heading", r.At(24), ped.aimingRotation);
                report.CheckFloat(r, "heading mirror", r.At(24), player.aimingRotation);
            } else {
                report.Unknown(r);
            }
        }
        if (coverage != std::array<unsigned, 5>{512, 512, 512, 512, 2048})
            throw std::runtime_error("incomplete function coverage");
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "simple_idle_tasks_comparison: %s\n", error.what());
        return 1;
    }
}

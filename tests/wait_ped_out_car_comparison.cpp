#include "WaitPedOutCar.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::uint32_t Read() {
        std::uint32_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::uint32_t actual) {
        const auto expected = Read();
        if (expected != actual) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
sa::Vector3 ReadVector(Row& row) {
    sa::Vector3 vector;
    vector.x = std::bit_cast<float>(row.Read());
    vector.y = std::bit_cast<float>(row.Read());
    vector.z = std::bit_cast<float>(row.Read());
    return vector;
}
std::vector<std::uint32_t> State(const sa::WaitPedOutCarTask& task) {
    return {task.parentTask.value_or(0), task.targetPed.value_or(0), task.needsSetup,
            std::bit_cast<std::uint32_t>(task.direction.x), std::bit_cast<std::uint32_t>(task.direction.y),
            std::bit_cast<std::uint32_t>(task.direction.z)};
}
void CheckState(Row& row, const sa::WaitPedOutCarTask& task) {
    for (auto value : State(task)) row.Check(value);
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t cases = 0;
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto targetHandle = row.Read();
            const auto target = targetHandle == 0 ? std::nullopt : std::optional<std::uint32_t>(targetHandle);
            const auto direction = ReadVector(row);
            const auto setup = static_cast<std::uint8_t>(row.Read());
            const auto parent = row.Read();
            auto flags = row.Read();
            const auto nextFlags = row.Read();
            sa::WaitPedOutCarActor actor{2, std::bit_cast<float>(row.Read())};
            const bool clearRegister = row.Read() != 0, clearCleanup = row.Read() != 0;
            const bool mutate = row.Read() != 0, allocate = row.Read() != 0, invalidate = row.Read() != 0;
            const auto changedDirection = ReadVector(row);
            row.Read(); // Abort priority: ignored by the original method.
            sa::WaitPedOutCarTask task, clone;
            clone.parentTask = 99;
            clone.needsSetup = 128;
            clone.direction = {1, 2, 3};
            sa::WaitPedOutCarTask* processing = &task;
            std::vector<std::uint32_t> events;
            const auto referenceEvent = [&](std::uint32_t kind, sa::WaitPedOutCarTask& owner) {
                events.push_back(kind);
                events.push_back(&owner == &task ? 0u : 1u);
                const auto fields = State(owner);
                events.insert(events.end(), fields.begin(), fields.end());
            };
            sa::WaitPedOutCarServices services;
            services.registerReference = [&](auto& owner) {
                referenceEvent(1, owner);
                if (clearRegister) owner.targetPed.reset();
            };
            services.unregisterReference = [&](auto& owner) {
                referenceEvent(2, owner);
                if (clearCleanup) owner.targetPed.reset();
            };
            services.allocateTask = [&]() -> sa::WaitPedOutCarTask* {
                events.insert(events.end(), {3, 28});
                return allocate ? &clone : nullptr;
            };
            services.pedFlags = [&](std::uint32_t handle) {
                if (handle != targetHandle) throw std::runtime_error("wrong target flags lookup");
                return flags;
            };
            services.standstill = [&](auto& controlled, const auto& request) {
                if (&controlled != &actor) throw std::runtime_error("wrong controlled actor");
                events.insert(events.end(), {4, processing == &task ? 0u : 1u});
                const auto fields = State(*processing);
                events.insert(events.end(), fields.begin(), fields.end());
                events.insert(events.end(), {std::bit_cast<std::uint32_t>(actor.aimingRotation),
                    static_cast<std::uint32_t>(request.duration), request.flagA, request.flagB,
                    std::bit_cast<std::uint32_t>(request.blendDelta)});
                if (mutate) {
                    processing->direction = changedDirection;
                    flags ^= 0x100u;
                    actor.aimingRotation = std::bit_cast<float>(0x3F123456u);
                }
            };
            sa::InitializeWaitPedOutCar(task, target, direction, services);
            CheckState(row, task);
            row.Check(sa::WaitPedOutCarTaskType());
            row.Check(sa::MakeWaitPedOutCarAbortable());
            task.needsSetup = setup;
            task.parentTask = parent == 0 ? std::nullopt : std::optional<std::uint32_t>(parent);
            const auto process = [&](sa::WaitPedOutCarTask& owner) {
                processing = &owner;
                row.Check(sa::ProcessWaitPedOutCar(owner, actor, services));
                CheckState(row, owner);
                row.Check(std::bit_cast<std::uint32_t>(actor.aimingRotation));
                row.Check(flags);
            };
            process(task);
            flags = nextFlags;
            if (invalidate) task.targetPed.reset();
            process(task);
            auto* copied = sa::CloneWaitPedOutCar(task, services);
            row.Check(copied != nullptr);
            CheckState(row, task);
            CheckState(row, clone);
            if (copied) {
                if (copied != &clone) throw std::runtime_error("wrong clone allocation");
                process(clone);
                sa::DestroyWaitPedOutCar(clone, services);
            }
            CheckState(row, clone);
            sa::DestroyWaitPedOutCar(task, services);
            CheckState(row, task);
            row.Check(static_cast<std::uint32_t>(events.size()));
            for (auto value : events) row.Check(value);
            std::uint32_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "wait ped out car mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 1024) return 2;
    std::cout << "wait ped out car comparison: 1024 lifecycle scenarios, 0 mismatches\n";
}

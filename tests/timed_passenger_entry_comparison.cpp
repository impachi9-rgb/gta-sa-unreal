// Timed passenger entry against the hash-pinned original executable.
#include "TimedPassengerEntry.h"
#include "OracleFixture.h"
#include <array>
#include <cstdio>
#include <exception>
#include <vector>

namespace {
std::array<std::int64_t, 11> Snapshot(const sa::TimedPassengerEntry& task) {
    return {task.parent, task.subTask, task.vehicle, task.timeMs, task.targetDoor, task.carryOn,
        task.moveState, task.timer.start, task.timer.interval, task.timer.started, task.timerStopped};
}
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    try {
        sa::oracle::Mismatches report("timed_passenger_entry");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            if (r.tag != "C") { report.Unknown(r); continue; }
            report.Case();
            sa::TimedPassengerEntry task, clone;
            std::vector<std::int64_t> events;
            std::array<std::int64_t, 6> created{};
            const auto append = [&](std::initializer_list<std::int64_t> prefix) {
                events.insert(events.end(), prefix);
                const auto state = Snapshot(task);
                events.insert(events.end(), state.begin(), state.end());
            };
            const auto reference = [&](int code, std::uint32_t& field) {
                const bool cloned = &field == &clone.vehicle;
                report.Check(r, "live vehicle slot", 1, cloned || &field == &task.vehicle);
                append({code, cloned, field});
                if (cloned) {
                    const auto state = Snapshot(clone);
                    events.insert(events.end(), state.begin(), state.end());
                }
            };
            sa::TimedPassengerEntryServices services;
            services.registerVehicle = [&](std::uint32_t& field) { reference(1, field); };
            services.cleanUpVehicle = [&](std::uint32_t& field) { reference(2, field); };
            services.destroySubTask = [&](std::uint32_t sub) { append({5, sub}); };
            services.abortSubTask = [&](std::uint32_t sub, std::uint32_t ped, std::int32_t priority, std::uint32_t event) {
                append({4, sub, ped, priority, event});
                return static_cast<std::uint8_t>(r.U32(16));
            };
            services.allocateTask = [&] { append({3, 1}); return &clone; };
            services.createEnter = [&](std::uint32_t vehicle, std::int32_t door, std::uint8_t carry, std::int32_t move) {
                append({3, 2});
                created = {2, vehicle, door, carry, move, 0};
                return 2u;
            };
            services.createWarp = [&](std::uint32_t vehicle, std::int32_t door) {
                append({3, 3});
                created = {3, vehicle, door, 0, 0, 1};
                return 2u;
            };
            sa::InitializeTimedPassengerEntry(task, r.U32(1), r.I32(2), r.I32(3), static_cast<std::uint8_t>(r.U32(4)), services);
            if (r.I32(0) != 0) {
                task.parent = r.U32(6);
                task.subTask = r.U32(7) != 0 ? 3u : 0u;
                task.moveState = r.I32(5);
                task.timer = {r.U32(8), r.U32(9), r.U32(10) != 0};
                task.timerStopped = r.U32(11) != 0;
                events.clear();
            }
            std::int64_t result = 0;
            switch (r.I32(0)) {
            case 0: break;
            case 1: result = sa::TimedPassengerEntryType(); break;
            case 2: sa::DestroyTimedPassengerEntry(task, services); break;
            case 3: result = sa::AbortTimedPassengerEntry(task, 1, r.I32(13), r.U32(14), r.I32(15), r.U32(12), services); break;
            case 4: result = sa::NextTimedPassengerEntry(); break;
            case 5: {
                sa::CarDoorVehicle vehicle;
                vehicle.vehicleType = r.I32(20);
                vehicle.modelFlags = r.U32(21);
                vehicle.driver.present = r.U32(22) != 0;
                vehicle.passengerSeats = static_cast<std::uint8_t>(r.U32(19));
                for (std::size_t i = 0; i < vehicle.passengers.size(); ++i)
                    vehicle.passengers[i].present = (r.U32(23) & (1u << i)) != 0;
                result = sa::ControlTimedPassengerEntry(task, 1, r.U32(17) != 0, vehicle,
                    static_cast<std::uint8_t>(r.U32(18)), r.U32(12), services);
                break;
            }
            case 6:
                sa::StopTimedPassengerEntryTimer(task, r.I32(15), r.U32(12));
                if (r.U32(24) != 0) sa::StopTimedPassengerEntryTimer(task, r.I32(15), r.U32(12) + 17u);
                break;
            case 7:
                report.Check(r, "clone identity", 1, sa::CloneTimedPassengerEntry(task, services) == &clone);
                result = 2;
                break;
            case 8: result = sa::FirstTimedPassengerEntry(task, r.U32(12), services); break;
            default: report.Unknown(r); continue;
            }
            report.Check(r, "return", r.At(25), result);
            const auto state = Snapshot(task);
            const auto cloned = r.I32(0) == 7 ? Snapshot(clone) : std::array<std::int64_t, 11>{};
            for (std::size_t i = 0; i < state.size(); ++i) {
                report.Check(r, "state", r.At(26 + i), state[i]);
                report.Check(r, "clone state", r.At(37 + i), cloned[i]);
            }
            for (std::size_t i = 0; i < created.size(); ++i) report.Check(r, "created request", r.At(48 + i), created[i]);
            report.Check(r, "trace length", r.At(54), static_cast<std::int64_t>(events.size()));
            for (std::size_t i = 0; i < events.size() && i < static_cast<std::size_t>(r.At(54)); ++i)
                report.Check(r, "trace", r.At(55 + i), events[i]);
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "timed_passenger_entry_comparison: %s\n", error.what());
        return 1;
    }
}

// Boat entry lifecycle and transitions against the original executable.
#include "BoatDriverEntry.h"
#include "OracleFixture.h"
#include <array>
#include <cstdio>
#include <exception>
#include <vector>

namespace {
std::array<std::int64_t, 3> Snapshot(const sa::BoatDriverEntry& state) {
    return {state.parent, state.subTask, state.vehicle};
}
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    try {
        sa::oracle::Mismatches report("boat_driver_entry");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            if (r.tag != "C") { report.Unknown(r); continue; }
            report.Case();
            sa::BoatDriverEntry state, clone;
            std::vector<std::int64_t> events;
            std::array<std::int64_t, 4> created{};
            const auto append = [&](std::initializer_list<std::int64_t> prefix) {
                events.insert(events.end(), prefix);
                const auto snapshot = Snapshot(state);
                events.insert(events.end(), snapshot.begin(), snapshot.end());
            };
            const auto reference = [&](int code, std::uint32_t& field) {
                const bool cloned = &field == &clone.vehicle;
                report.Check(r, "live vehicle slot", 1, cloned || &field == &state.vehicle);
                append({code, cloned, field});
                if (cloned) {
                    const auto snapshot = Snapshot(clone);
                    events.insert(events.end(), snapshot.begin(), snapshot.end());
                }
            };
            sa::BoatDriverEntryServices services;
            services.registerVehicle = [&](std::uint32_t& field) { reference(1, field); };
            services.cleanUpVehicle = [&](std::uint32_t& field) { reference(2, field); };
            services.destroySubTask = [&](std::uint32_t sub) { append({5, sub}); };
            services.allocateTask = [&]() -> sa::BoatDriverEntry* {
                append({3, 0, r.At(6)});
                return r.U32(6) != 0 ? &clone : nullptr;
            };
            services.createChild = [&](std::int32_t type, std::uint32_t vehicle) {
                append({3, type, r.At(6)});
                if (r.U32(6) == 0) return 0u;
                created = {type, vehicle, 0, 0};
                return 5u;
            };
            sa::InitializeBoatDriverEntry(state, r.U32(1), services);
            if (r.I32(0) != 0) {
                state.parent = r.U32(2);
                state.subTask = r.U32(3);
                events.clear();
            }
            std::int64_t result = 0;
            switch (r.I32(0)) {
            case 0: break;
            case 1: result = sa::BoatDriverEntryType(); break;
            case 2: sa::DestroyBoatDriverEntry(state, services); break;
            case 3: result = sa::ControlBoatDriverEntry(state); break;
            case 4: result = sa::CreateBoatDriverEntryChild(state, r.I32(4), services); break;
            case 5: {
                const auto* cloned = sa::CloneBoatDriverEntry(state, services);
                report.Check(r, "clone allocation", r.U32(6) != 0, cloned == &clone);
                result = cloned != nullptr ? 5 : 0;
                break;
            }
            case 6: result = sa::NextBoatDriverEntry(state, r.I32(4), static_cast<std::uint8_t>(r.U32(5)), services); break;
            case 7: result = sa::FirstBoatDriverEntry(state, r.U32(7), r.U32(8), services); break;
            default: report.Unknown(r); continue;
            }
            report.Check(r, "result", r.At(9), result);
            const auto snapshot = Snapshot(state);
            const auto cloned = r.I32(0) == 5 && r.U32(6) != 0 ? Snapshot(clone) : std::array<std::int64_t, 3>{};
            for (std::size_t i = 0; i < snapshot.size(); ++i) {
                report.Check(r, "state", r.At(10 + i), snapshot[i]);
                report.Check(r, "clone state", r.At(13 + i), cloned[i]);
            }
            for (std::size_t i = 0; i < created.size(); ++i) report.Check(r, "child ctor", r.At(16 + i), created[i]);
            report.Check(r, "trace length", r.At(20), static_cast<std::int64_t>(events.size()));
            for (std::size_t i = 0; i < events.size() && i < static_cast<std::size_t>(r.At(20)); ++i)
                report.Check(r, "trace", r.At(21 + i), events[i]);
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "boat_driver_entry_comparison: %s\n", error.what());
        return 1;
    }
}

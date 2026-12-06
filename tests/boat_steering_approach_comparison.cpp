// Boat-steering target and task operations against the original executable.
#include "BoatSteeringApproach.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <cstdio>
#include <exception>
#include <vector>

namespace {
std::array<std::int64_t, 9> Snapshot(const sa::BoatSteeringApproach& task) {
    const auto target = task.target.value_or(sa::Vector3{});
    return {task.parent, task.subTask, task.vehicle, task.target.has_value(),
        sa::oracle::BitsOfFloat(target.x), sa::oracle::BitsOfFloat(target.y), sa::oracle::BitsOfFloat(target.z),
        task.achieved, task.startTime};
}
std::array<std::int64_t, 6> GoToSnapshot(const sa::SteeringGoToView& task) {
    return {sa::oracle::BitsOfFloat(task.target.x), sa::oracle::BitsOfFloat(task.target.y),
        sa::oracle::BitsOfFloat(task.target.z), sa::oracle::BitsOfFloat(task.targetRadius),
        sa::oracle::BitsOfFloat(task.slowDownDistance), task.flags};
}
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    try {
        sa::oracle::Mismatches report("boat_steering_approach");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            if (r.tag != "C") { report.Unknown(r); continue; }
            report.Case();
            sa::BoatSteeringApproach task, clone;
            sa::SteeringBoatView boat;
            boat.modelInfoType = r.I32(22);
            boat.matrix = {{r.F32(23), r.F32(24), r.F32(25)}, {r.F32(26), r.F32(27), r.F32(28)},
                {r.F32(29), r.F32(30), r.F32(31)}, {r.F32(32), r.F32(33), r.F32(34)}};
            boat.frontSeat = {r.F32(35), r.F32(36), r.F32(37)};
            boat.boatDummy = {r.F32(38), r.F32(39), r.F32(40)};
            sa::SteeringGoToView goTo;
            goTo.hasInner = r.U32(14) != 0;
            goTo.innerType = r.I32(15);
            goTo.target = {r.F32(16), r.F32(17), r.F32(18)};
            goTo.targetRadius = r.F32(19);
            goTo.slowDownDistance = r.F32(20);
            goTo.flags = static_cast<std::uint8_t>(r.U32(21));
            std::vector<std::int64_t> events;
            std::array<std::int64_t, 10> created{};
            const auto append = [&](std::initializer_list<std::int64_t> prefix) {
                events.insert(events.end(), prefix);
                const auto snapshot = Snapshot(task);
                events.insert(events.end(), snapshot.begin(), snapshot.end());
            };
            const auto reference = [&](int code, std::uint32_t& field) {
                const bool cloned = &field == &clone.vehicle;
                report.Check(r, "live reference slot", 1, cloned || &field == &task.vehicle);
                append({code, cloned, field});
                if (cloned) {
                    const auto snapshot = Snapshot(clone);
                    events.insert(events.end(), snapshot.begin(), snapshot.end());
                }
            };
            sa::BoatSteeringServices services;
            services.registerVehicle = [&](std::uint32_t& field) { reference(1, field); };
            services.cleanUpVehicle = [&](std::uint32_t& field) { reference(2, field); };
            services.destroySubTask = [&](std::uint32_t sub) { append({5, sub}); };
            services.allocateTask = [&]() -> sa::BoatSteeringApproach* {
                append({3, 0, r.At(9)});
                return r.U32(9) != 0 ? &clone : nullptr;
            };
            services.createChild = [&](const sa::SteeringChildRequest& request) {
                append({3, request.type, r.At(9)});
                if (r.U32(9) == 0) return 0u;
                if (request.type == 903) {
                    created = {903, sa::oracle::BitsOfFloat(request.target.x), sa::oracle::BitsOfFloat(request.target.y),
                        sa::oracle::BitsOfFloat(request.target.z), request.moveState,
                        sa::oracle::BitsOfFloat(request.targetRadius), sa::oracle::BitsOfFloat(request.slowDownDistance), 0, 0, 4};
                } else {
                    created = {203, 0, 0, 0, 0, 0, 0, request.duration, sa::oracle::BitsOfFloat(request.blendDelta), 0};
                }
                return 5u;
            };
            sa::InitializeBoatSteeringApproach(task, r.U32(1), services);
            if (r.I32(0) != 0) {
                task.parent = r.U32(2);
                task.subTask = r.U32(3);
                task.achieved = static_cast<std::uint8_t>(r.U32(4));
                task.startTime = r.U32(5);
                task.target = sa::Vector3{r.F32(6), r.F32(7), r.F32(8)};
                events.clear();
            }
            std::int64_t result = 0;
            switch (r.I32(0)) {
            case 0: break;
            case 1: sa::DestroyBoatSteeringApproach(task, services); break;
            case 2: sa::ComputeBoatSteeringTarget(task, boat); break;
            case 3: {
                const auto* cloned = sa::CloneBoatSteeringApproach(task, services);
                report.Check(r, "clone allocation", r.U32(9) != 0, cloned == &clone);
                result = cloned != nullptr ? 5 : 0;
                break;
            }
            case 4: result = sa::CreateBoatSteeringChild(task, r.I32(10), boat, services); break;
            case 5: result = sa::NextBoatSteeringApproach(task, r.I32(10)); break;
            case 6: result = sa::FirstBoatSteeringApproach(task, r.U32(11), boat, services); break;
            case 7: {
                sa::PlayerQuitCarEnterInputs quit;
                quit.vehicle = boat.matrix;
                quit.vehicleOnFire = r.U32(13) != 0;
                quit.pedPosition = boat.matrix.position;
                quit.subTaskType = r.I32(10);
                quit.timeInMs = std::bit_cast<std::int32_t>(r.U32(11));
                quit.disablePlayerControls = 1;
                result = sa::ControlBoatSteeringApproach(task, r.U32(12) != 0, quit, boat, goTo, services);
                break;
            }
            default: report.Unknown(r); continue;
            }
            report.Check(r, "return", r.At(42), result);
            const auto snapshot = Snapshot(task);
            const auto cloned = r.I32(0) == 3 && r.U32(9) != 0 ? Snapshot(clone) : std::array<std::int64_t, 9>{};
            for (std::size_t i = 0; i < snapshot.size(); ++i) {
                report.Check(r, "state", r.At(43 + i), snapshot[i]);
                report.Check(r, "clone", r.At(52 + i), cloned[i]);
            }
            const auto goToState = GoToSnapshot(goTo);
            for (std::size_t i = 0; i < goToState.size(); ++i) report.Check(r, "go-to state", r.At(61 + i), goToState[i]);
            for (std::size_t i = 0; i < created.size(); ++i) report.Check(r, "child ctor", r.At(67 + i), created[i]);
            report.Check(r, "trace size", r.At(77), static_cast<std::int64_t>(events.size()));
            for (std::size_t i = 0; i < events.size() && i < static_cast<std::size_t>(r.At(77)); ++i)
                report.Check(r, "trace", r.At(78 + i), events[i]);
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "boat_steering_approach_comparison: %s\n", error.what());
        return 1;
    }
}

// FollowPatrolRoute against the original executable: every state field, route entry,
// allocation outcome, child request and observable cleanup/abort order.
#include "PatrolRouteFollowing.h"
#include "OracleFixture.h"
#include <bit>
#include <cstdio>
#include <exception>
#include <vector>

using Values = std::vector<std::int64_t>;
using namespace sa;
using sa::oracle::BitsOfFloat;
namespace {
void Vector(Values& out, Vector3 v) {
    out.insert(out.end(), {BitsOfFloat(v.x), BitsOfFloat(v.y), BitsOfFloat(v.z)});
}
template<std::size_t N> void String(Values& out, const std::array<char, N>& text) {
    bool ended = false;
    for (char c : text) { ended = ended || c == 0; out.push_back(ended ? 0 : static_cast<unsigned char>(c)); }
}
void Snapshot(Values& out, const PatrolRouteTask& task, std::int32_t defined) {
    out.insert(out.end(), {task.parent, task.subTask, task.mode, task.traversals, task.moveState,
        task.progress, BitsOfFloat(task.radius), BitsOfFloat(task.slowDown), task.flags,
        task.abortedPosition.has_value()});
    Vector(out, task.abortedPosition.value_or(Vector3{}));
    out.push_back(task.route != nullptr);
    out.push_back(task.route ? task.route->count : 0);
    for (std::int32_t i = 0; i < 8; ++i) {
        if (task.route && i < defined) {
            const auto& point = task.route->points[i];
            Vector(out, point.position); String(out, point.animation); String(out, point.file);
        } else out.insert(out.end(), 43, 0);
    }
}
void Request(Values& out, const PatrolChildRequest& r) {
    out.insert(out.end(), {7, r.type, static_cast<std::uint32_t>(r.moveState)});
    Vector(out, r.target);
    out.insert(out.end(), {BitsOfFloat(r.radius), BitsOfFloat(r.slowDown), BitsOfFloat(r.heightChange),
        r.animationFlags, BitsOfFloat(r.blend), static_cast<std::uint32_t>(r.duration),
        r.type == 906 ? static_cast<std::int64_t>(static_cast<std::uint32_t>(r.node)) : r.node,
        r.keepNodes});
    String(out, r.animation); String(out, r.file);
}
Vector3 ReadVector(const sa::oracle::Record& r, std::size_t i) { return {r.F32(i), r.F32(i+1), r.F32(i+2)}; }
}
int main(int argc, char** argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: patrol_route_following_comparison <fixture>\n"); return 2; }
    try {
        sa::oracle::Mismatches report("patrol_route_following");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            if (r.tag != "C") { report.Unknown(r); continue; }
            report.Case();
            const auto op = r.I32(0), count = r.I32(1), type = r.I32(15);
            const bool success = r.At(9) != 0;
            PatrolRoute route;
            route.count = count;
            std::size_t index = 23;
            for (auto& point : route.points) {
                point.position = ReadVector(r, index); index += 3;
                for (auto& c : point.animation) c = static_cast<char>(r.At(index++));
                for (auto& c : point.file) c = static_cast<char>(r.At(index++));
            }
            PatrolRouteTask task, clone;
            task.mode = static_cast<std::int16_t>(r.I32(2));
            task.traversals = static_cast<std::int16_t>(r.I32(3));
            task.moveState = static_cast<std::int16_t>(r.I32(4));
            task.progress = static_cast<std::int16_t>(r.I32(5));
            task.flags = r.U32(6); task.radius = r.F32(7); task.slowDown = r.F32(8);
            task.parent = r.U32(12); task.subTask = r.U32(13);
            if (r.At(14)) task.route = std::make_unique<PatrolRoute>(route);
            const auto position = ReadVector(r, 17);
            task.abortedPosition = ReadVector(r, 20);
            Values events;
            PatrolServices services;
            services.allocateRoute = [&] { events.push_back(1); return std::make_unique<PatrolRoute>(); };
            services.allocateTask = [&]() -> PatrolRouteTask* {
                events.insert(events.end(), {2, success}); return success ? &clone : nullptr;
            };
            services.releaseRoute = [&] { events.push_back(3); };
            services.destroyChild = [&](std::uint32_t child) { events.insert(events.end(), {4, child}); };
            services.abortChild = [&](std::uint32_t child, std::int32_t priority, std::uint32_t event) {
                report.Check(r, "abort child", 2, child);
                events.insert(events.end(), {5, static_cast<std::uint32_t>(priority), event,
                    task.route->count, task.progress, task.flags});
                Vector(events, *task.abortedPosition);
                return r.At(10) != 0;
            };
            services.createChild = [&](const PatrolChildRequest& request) -> std::uint32_t {
                const auto size = request.type == 200 ? 8 : request.type == 401 ? 0x64 :
                    request.type == 900 ? 0x30 : request.type == 903 ? 0x28 : 0x60;
                events.insert(events.end(), {6, size, success});
                if (success) Request(events, request);
                return success ? 1u : 0u;
            };
            std::int64_t result{};
            PatrolRouteTask* cloned{};
            switch (op) {
            case 0: InitializePatrolRoute(task, r.I32(4), route, r.I32(2), r.F32(7), r.F32(8), services); result = 3; break;
            case 1: DestroyPatrolRoute(task, services); break;
            case 2: cloned = ClonePatrolRoute(task, services); result = cloned ? 1 : 0; break;
            case 3: result = PatrolRouteTaskType(); break;
            case 4: result = AbortPatrolRoute(task, position, r.I32(11), r.At(16) ? 4u : 0u, services); break;
            case 5: result = NextPatrolChildType(task); break;
            case 6: result = CreatePatrolChild(task, type, services); break;
            case 7: result = NextPatrolRoute(task, type, services); break;
            case 8: result = FirstPatrolRoute(task, position, services); break;
            case 9: result = ControlPatrolRoute(task, position, services); break;
            default: throw std::runtime_error("unknown operation");
            }
            Values actual{result};
            Snapshot(actual, task, count);
            if (cloned) {
                task.route->points[0].position.x = 12345.0f;
                task.route->points[0].animation[0] = 'Z';
                Snapshot(actual, *cloned, count);
            }
            actual.push_back(static_cast<std::int64_t>(events.size()));
            actual.insert(actual.end(), events.begin(), events.end());
            report.Check(r, "record length", static_cast<std::int64_t>(r.values.size() - index),
                static_cast<std::int64_t>(actual.size()));
            for (std::size_t i = 0; i < actual.size() && i + index < r.values.size(); ++i)
                report.Check(r, ("output " + std::to_string(i)).c_str(), r.At(index + i), actual[i]);
        }
        return report.Finish();
    } catch (const std::exception& e) { std::fprintf(stderr, "patrol_route_following: %s\n", e.what()); return 1; }
}

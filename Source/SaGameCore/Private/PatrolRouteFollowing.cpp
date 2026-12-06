// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Task/TaskGoTo.cpp/.h. Also consulted gta-reversed,
// 7beed6d04dc4a113dcce06e096c1d432882896de, TaskComplexFollowPatrolRoute.cpp/.h.
#include "PatrolRouteFollowing.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace sa {
namespace {
std::int16_t Narrow(std::int32_t value) {
    return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(value));
}
Vector3 Subtract(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float LengthSquared(Vector3 v) { return (v.z * v.z + v.y * v.y) + v.x * v.x; }
Vector3 Normalize(Vector3 v) { // Original CVector::Normalise, 0x59C910.
    const float lengthSquared = (v.x * v.x + v.y * v.y) + v.z * v.z;
    if (lengthSquared <= 0.0f) { v.x = 1.0f; return v; }
    const float inverse = 1.0f / std::sqrt(lengthSquared);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}
}
void InitializePatrolRoute(PatrolRouteTask& task, std::int32_t moveState, const PatrolRoute& route,
    std::int32_t mode, float radius, float slowDown, const PatrolServices& services) { // 0x674930
    task.parent = task.subTask = 0;
    task.moveState = Narrow(moveState);
    task.mode = Narrow(mode);
    task.flags &= ~2u;
    task.route = services.allocateRoute(); // Like the executable, requires a successful route allocation.
    task.route->count = route.count;
    std::copy_n(route.points.begin(), route.count, task.route->points.begin());
    task.radius = radius;
    task.slowDown = slowDown;
    task.flags |= 1u;
    task.progress = task.traversals = 0;
    task.abortedPosition.reset();
}
void DestroyPatrolRoute(PatrolRouteTask& task, const PatrolServices& services) { // 0x6709F0
    if (task.route) { services.releaseRoute(); task.route.reset(); }
    if (task.subTask != 0) services.destroyChild(task.subTask);
    task.subTask = 0;
}
PatrolRouteTask* ClonePatrolRoute(const PatrolRouteTask& task, const PatrolServices& services) { // 0x674BB0
    auto* clone = services.allocateTask();
    if (clone) InitializePatrolRoute(*clone, task.moveState, *task.route, task.mode,
        task.radius, task.slowDown, services);
    return clone;
}
std::int32_t PatrolRouteTaskType() { return 931; } // 0x670A60
bool AbortPatrolRoute(PatrolRouteTask& task, Vector3 position, std::int32_t priority,
    std::uint32_t event, const PatrolServices& services) { // 0x66BA90
    if (priority == 0) task.route->count = 0;
    task.abortedPosition = position;
    const bool result = services.abortChild(task.subTask, priority, event);
    task.flags = (task.flags & ~2u) | (result ? 2u : 0u);
    return result;
}
std::int32_t NextPatrolChildType(PatrolRouteTask& task) { // 0x670A70
    const auto count = task.route->count;
    if (count == 0) return 1302;
    if (task.progress + 1 < count) return 900;
    if (task.progress + 1 == count) return 903;
    if (task.progress != count) return 200;
    task.traversals = Narrow(task.traversals + 1);
    switch (task.mode) {
    case 0: return 1302;
    case 1: if (task.traversals != 1) return 1302; [[fallthrough]];
    case 2: std::reverse(task.route->points.begin(), task.route->points.begin() + count); [[fallthrough]];
    case 3: task.progress = 0; return NextPatrolChildType(task);
    default: return 200;
    }
}
std::uint32_t CreatePatrolChild(PatrolRouteTask& task, std::int32_t type,
    const PatrolServices& services) { // 0x670B00
    PatrolChildRequest request;
    request.type = type;
    if (type == 906) {
        if (task.route->count == 0) return 0;
        if (task.progress == task.route->count) task.progress = Narrow(task.progress - 1);
    }
    if (type == 900 || type == 903 || type == 906) {
        request.moveState = task.moveState;
        request.target = task.route->points[task.progress].position;
        request.radius = task.radius;
        if (type == 903) {
            request.slowDown = (task.mode == 1 && task.traversals == 0) || task.mode == 2 || task.mode == 3
                ? 0.0f : task.slowDown;
        } else if (type == 906) {
            request.radius = 0.5f;
            request.slowDown = 3.0f;
            request.heightChange = 2.0f;
            request.keepNodes = true;
        }
    } else if (type == 401) {
        request.animation = task.route->points[task.progress].animation;
        request.file = task.route->points[task.progress].file;
        request.animationFlags = 0x58;
        request.blend = 4.0f;
        request.duration = -1;
    } else if (type != 200) return 0;
    return services.createChild(request);
}
std::uint32_t NextPatrolRoute(PatrolRouteTask& task, std::int32_t type,
    const PatrolServices& services) { // 0x670D80
    if (type == 906) return CreatePatrolChild(task, NextPatrolChildType(task), services);
    if (type == 200) return CreatePatrolChild(task, 1302, services);
    if (type == 401 || task.route->points[task.progress].animation[0] == '\0') {
        task.progress = Narrow(task.progress + 1);
        return CreatePatrolChild(task, NextPatrolChildType(task), services);
    }
    return CreatePatrolChild(task, 401, services);
}
std::uint32_t FirstPatrolRoute(PatrolRouteTask& task, Vector3 position,
    const PatrolServices& services) { // 0x670E20
    task.flags &= ~1u;
    const auto count = task.route->count;
    if (count == 0) return CreatePatrolChild(task, 200, services);
    std::int32_t closest = -1;
    float minimum = std::numeric_limits<float>::max();
    for (std::int32_t i = 0; i < count; ++i) {
        const auto next = (i + 1) % count;
        const auto from = task.route->points[i].position;
        const auto segment = Subtract(task.route->points[next].position, from);
        // This length has z,x,y order; Normalise has x,y,z order in the executable.
        const float segmentSquared = (segment.z * segment.z + segment.x * segment.x) + segment.y * segment.y;
        const auto direction = Normalize(segment);
        const auto delta = Subtract(position, from);
        const float projection = (delta.z * direction.z + delta.x * direction.x) + delta.y * direction.y;
        if (!(projection > 0.0f && projection < std::sqrt(segmentSquared))) continue;
        const Vector3 point{from.x + direction.x * projection, from.y + direction.y * projection,
            from.z + direction.z * projection};
        const float distance = LengthSquared(Subtract(position, point));
        // Original quirk: minimum already holds a squared distance.
        if (distance < minimum * minimum) { minimum = distance; closest = next; }
    }
    if (closest == -1) {
        minimum = std::numeric_limits<float>::max();
        for (std::int32_t i = 0; i < count; ++i) {
            const float distance = LengthSquared(Subtract(position, task.route->points[i].position));
            if (distance < minimum * minimum) { minimum = distance; closest = i; }
        }
    }
    // Like the original, requires finite route/ped positions yielding an in-bounds point.
    task.progress = Narrow(closest);
    const bool aborting = (task.flags & 2u) != 0;
    task.flags &= ~2u;
    return CreatePatrolChild(task, aborting ? 906 : NextPatrolChildType(task), services);
}
std::uint32_t ControlPatrolRoute(PatrolRouteTask& task, Vector3 position,
    const PatrolServices& services) { // 0x66BB00
    if ((task.flags & 3u) != 0) { task.progress = 0; return FirstPatrolRoute(task, position, services); }
    return task.subTask;
}
}

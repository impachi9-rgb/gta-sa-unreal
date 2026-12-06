#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace sa {
struct PatrolPoint {
    Vector3 position{};
    std::array<char, 24> animation{};
    std::array<char, 16> file{};
};
struct PatrolRoute {
    std::int32_t count{}; // Valid routes contain at most eight points; Flush retains their storage.
    std::array<PatrolPoint, 8> points{};
};
struct SA_CORE_API PatrolRouteTask {
    PatrolRouteTask() = default;
    PatrolRouteTask(const PatrolRouteTask&) = delete;
    PatrolRouteTask& operator=(const PatrolRouteTask&) = delete;
    PatrolRouteTask(PatrolRouteTask&&) noexcept = default;
    PatrolRouteTask& operator=(PatrolRouteTask&&) noexcept = default;
    std::uint32_t parent{}, subTask{};
    std::int16_t mode{}, traversals{}, moveState{}, progress{};
    float radius{}, slowDown{};
    std::unique_ptr<PatrolRoute> route;
    std::uint32_t flags{};
    std::optional<Vector3> abortedPosition; // Not initialized by the executable's constructor.
};
struct PatrolChildRequest {
    std::int32_t type{}, moveState{};
    Vector3 target{};
    float radius{}, slowDown{}, heightChange{};
    std::array<char, 24> animation{};
    std::array<char, 16> file{};
    std::uint32_t animationFlags{};
    float blend{};
    std::int32_t duration{}, node{-1};
    bool keepNodes{};
};
struct PatrolServices {
    std::function<std::unique_ptr<PatrolRoute>()> allocateRoute;
    std::function<PatrolRouteTask*()> allocateTask;
    std::function<void()> releaseRoute;
    std::function<void(std::uint32_t)> destroyChild;
    std::function<std::uint32_t(const PatrolChildRequest&)> createChild;
    std::function<bool(std::uint32_t, std::int32_t, std::uint32_t)> abortChild;
};
SA_CORE_API void InitializePatrolRoute(PatrolRouteTask&, std::int32_t moveState, const PatrolRoute&,
    std::int32_t mode, float radius, float slowDown, const PatrolServices&);
SA_CORE_API void DestroyPatrolRoute(PatrolRouteTask&, const PatrolServices&);
SA_CORE_API PatrolRouteTask* ClonePatrolRoute(const PatrolRouteTask&, const PatrolServices&);
SA_CORE_API std::int32_t PatrolRouteTaskType();
SA_CORE_API bool AbortPatrolRoute(PatrolRouteTask&, Vector3 pedPosition, std::int32_t priority,
    std::uint32_t event, const PatrolServices&);
SA_CORE_API std::int32_t NextPatrolChildType(PatrolRouteTask&);
SA_CORE_API std::uint32_t CreatePatrolChild(PatrolRouteTask&, std::int32_t type, const PatrolServices&);
SA_CORE_API std::uint32_t NextPatrolRoute(PatrolRouteTask&, std::int32_t currentType, const PatrolServices&);
SA_CORE_API std::uint32_t FirstPatrolRoute(PatrolRouteTask&, Vector3 pedPosition, const PatrolServices&);
SA_CORE_API std::uint32_t ControlPatrolRoute(PatrolRouteTask&, Vector3 pedPosition, const PatrolServices&);
}

// CTaskComplexWalkRoundCar and the event that starts it (docs/notes/ped-avoidance.ru.md).

#include "PedWalkRoundCar.h"

#include "PlayerControl.h"

namespace sa {

namespace {

using pedgeometry::Entity;
using pedgeometry::LineOfSight;

constexpr std::uint32_t kScanInterval = 500;   // 0x603793
constexpr float kScanRadius = 5.0f;            // 0x86C8DC
constexpr float kScanMinLength = 0.5f;         // 0x86C8E0
constexpr float kScanHeight = 0.5f;            // 0x86C8E8
constexpr float kDoorPlaneGap = 0.05f;         // 0x858C28
constexpr float kBigCarRadius = 0.7f;          // 0x656BD9 (0x3F333333)
constexpr float kCarMovedSq = 0.0625f;         // 0x86F140
constexpr float kCarTurned = 0.9f;             // 0x86F144

} // namespace

// 0x603720: CTaskTimer::IsOutOfTime of the 500 ms timer, restarted when it fires.
bool VehiclePotentialCollisionScanner::Due(std::uint32_t now) {
    if (!started) {
        start = now;
        started = true;
        interval = kScanInterval;
    }
    if (reset) {
        start = now;
        reset = false;
    }
    if (now < interval + start) {
        return false;
    }
    start = now;
    interval = kScanInterval;
    started = true;
    return true;
}

// 0x60377B..0x603A15.
bool ScanForVehiclePotentialCollision(const Vector3& p, bool hasJustLeftCar, const Vector3& gotoTarget, const Entity& car,
                                      std::int32_t carSubClass) {
    const Matrix& m = car.matrix;
    const Vector3 low = pedgeometry::FromMultiply(m, car.model->boxMin);
    const Vector3 high = pedgeometry::FromMultiply(m, car.model->boxMax);
    const Vector3& up = m.up;
    // Within half a metre of the car's top and bottom planes.
    const float top = -(up.z * high.z + up.y * high.y + up.x * high.x);
    const float downX = up.x * -1.0f, downY = up.y * -1.0f, downZ = up.z * -1.0f;
    const float bottom = -(low.y * downY + low.z * downZ + downX * low.x);
    const bool beside = up.z * p.z + up.y * p.y + up.x * p.x + top < kScanHeight &&
                        downY * p.y + downZ * p.z + downX * p.x + bottom < kScanHeight;
    float radius = kScanRadius;
    if (carSubClass == vehiclesubclass::Train) {
        radius = kScanRadius + kScanRadius;
    }
    if (!beside) {
        return false;
    }
    if (!hasJustLeftCar) {
        const float x = p.x - m.position.x, y = p.y - m.position.y, z = p.z - m.position.z;
        if (radius * radius <= x * x + y * y + z * z) {
            return false;
        }
    }
    float length = 0.0f;
    if (pedgeometry::IsLineOfSightClear(p, gotoTarget, car, length)) {
        return false;
    }
    return kScanMinLength < length;
}

// 0x4AE420 for a ped that is not the player and has no CTaskComplexEnterCarAsDriver.
bool WalkIntoVehicleAffectsPed(const WalkIntoVehicleQuery& q, const Vector3& pedPosition, const Entity& car) {
    if (!q.alive || q.inVehicle || q.eventMoveState == pedmove::Still) {
        return false;
    }
    if (q.walkingRoundCar) {
        // Another car: only a towed or towing one replaces it (SetNewVehicle); not ported, as the
        // port has no trailers.
        return false;
    }
    if (q.attached || q.carSubClass == -1 || q.carSubClass == vehiclesubclass::FakeHeli ||
        q.carSubClass == vehiclesubclass::FakePlane) {
        return false;
    }
    if (!q.goToPoint) {
        return true;
    }
    Vector3 surface{};
    pedgeometry::ClosestSurfacePoint(pedPosition, car, surface);
    return pedgeometry::HitSide(surface, car) != pedgeometry::HitSide(q.goToTarget, car);
}

// 0x6544F0.
float WalkRoundCar::ComputeRouteRoundSmallCar(const Vector3& p, const Entity& car, const LineOfSight& lineOfSight) {
    const pedgeometry::Planes planes = pedgeometry::BoundingBoxPlanes(pedgeometry::BoundingBoxCorners(p.z, car));
    const std::int32_t side = pedgeometry::HitSide(p, car);
    const Vector3& n = planes.normals[static_cast<std::size_t>(side)];
    const float outside = n.x * p.x + n.y * p.y + n.z * p.z + planes.d[static_cast<std::size_t>(side)];
    if (goingForDoor) {
        // A door target inside the box is moved just out of the side it is on.
        std::array<float, 4> distance{};
        std::int32_t i = 0;
        for (; i < 4; ++i) {
            const Vector3& ni = planes.normals[static_cast<std::size_t>(i)];
            distance[static_cast<std::size_t>(i)] =
                target.y * ni.y + ni.z * target.z + ni.x * target.x + planes.d[static_cast<std::size_t>(i)];
            if (0.0f <= distance[static_cast<std::size_t>(i)]) {
                break;
            }
        }
        if (i == 4) {
            const std::int32_t inside = pedgeometry::HitSide(target, car);
            const float s = -distance[static_cast<std::size_t>(inside)] + kDoorPlaneGap;
            const Vector3& ni = planes.normals[static_cast<std::size_t>(inside)];
            target = {s * ni.x + target.x, s * ni.y + target.y, s * ni.z + target.z};
        }
    }
    routeSide = pedgeometry::RouteRoundEntityBoundingBox(p, p, car, target, route, forceDirection, lineOfSight) & 0xF;
    return outside;
}

// 0x656BB0.
float WalkRoundCar::ComputeRouteRoundBigCar(const Vector3& p, const Entity& car, const LineOfSight& lineOfSight) {
    const std::int32_t pedSide = pedgeometry::HitSide(p, car);
    const std::int32_t targetSide = pedgeometry::HitSide(target, car);
    Vector3 pedSurface{}, targetSurface{};
    pedgeometry::ClosestSurfacePoint(p, car, pedSurface, kBigCarRadius);
    pedgeometry::ClosestSurfacePoint(target, car, targetSurface, kBigCarRadius);
    if (pedSide == targetSide) {
        route.Add(pedSurface);
    } else {
        // The small car's route between the two surface points, after the ped's one.
        const Vector3 savedTarget = target;
        target = targetSurface;
        ComputeRouteRoundSmallCar(pedSurface, car, lineOfSight);
        target = savedTarget;
        const pedgeometry::PointRoute between = route;
        route.count = 0;
        route.Add(pedSurface);
        for (std::int32_t i = 0; i < between.count; ++i) {
            route.Add(between.points[static_cast<std::size_t>(i)]);
        }
        pedgeometry::ClosestSurfacePoint(target, car, targetSurface, kBigCarRadius);
    }
    route.Add(targetSurface);
    return 0.0f;
}

// 0x658200.
WalkRoundCar::SubTask WalkRoundCar::CreateFirstSubTask(const Vector3& p, const Vector3& forward, const Entity& car,
                                                       bool bigCar, std::uint32_t now, const LineOfSight& lineOfSight) {
    route.count = 0;
    const float outside = bigCar ? ComputeRouteRoundBigCar(p, car, lineOfSight) : ComputeRouteRoundSmallCar(p, car, lineOfSight);
    if (route.count == 0) {
        subTask = SubTask::None;
        return subTask;
    }
    // The duration of a towed or towing car (m_pTowingVehicle, m_pVehicleBeingTowed) is not
    // ported: the port has no trailers.
    timerStart = now;
    timerInterval = moveState == pedmove::Walk ? 20000u : 15000u;
    timerStarted = true;
    carPosition = car.matrix.position;
    carForward = car.matrix.forward;
    carRight = car.matrix.right;
    Vector3 toFirst{route.points[0].x - p.x, route.points[0].y - p.y, route.points[0].z - p.z};
    const float distance = pedgeometry::NormaliseAndMag(toFirst);
    const float ahead = toFirst.x * forward.x + toFirst.y * forward.y + toFirst.z * forward.z;
    const float near = moveState == pedmove::Walk ? 2.0f : (moveState == pedmove::Run ? 4.0f : 6.0f);
    if (!bigCar && near < distance && near < outside && 0.0f < ahead) {
        subTask = SubTask::FollowRoute;
        return subTask;
    }
    // CTaskSimpleStandStill processed once, then CTaskSimpleAchieveHeading(heading, 1.0, 0.1).
    heading = LimitRadianAngle(GetRadianAngleBetweenPoints(route.points[0].x - p.x, route.points[0].y - p.y, 0.0f, 0.0f));
    subTask = SubTask::AchieveHeading;
    return subTask;
}

// 0x654370 for a ped that is not the player.
bool WalkRoundCar::ControlSubTask(const Matrix* car, std::uint32_t now) {
    // CTaskTimer::IsOutOfTime (0x420E30) while following the route.
    const bool outOfTime = subTask == SubTask::FollowRoute && timerStarted && now >= timerStart + timerInterval;
    if (car != nullptr && !outOfTime) {
        const float x = carPosition.x - car->position.x, y = carPosition.y - car->position.y,
                    z = carPosition.z - car->position.z;
        if (x * x + y * y + z * z <= kCarMovedSq &&
            kCarTurned <= car->forward.x * carForward.x + car->forward.y * carForward.y + car->forward.z * carForward.z &&
            kCarTurned <= car->right.x * carRight.x + carRight.y * car->right.y + carRight.z * car->right.z) {
            return true;
        }
    }
    return false;
}

} // namespace sa

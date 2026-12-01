// CTaskComplexWalkRoundObject, the events that start it, and the ped's response to touching a
// car (docs/notes/ped-avoidance.ru.md, bug 247).

#include "PedWalkRoundObject.h"

#include "CollisionTests.h"
#include "PlayerControl.h"

#include <cmath>

namespace sa {

namespace {

using pedgeometry::Entity;
using pedgeometry::LineOfSight;

constexpr float kScanRadius = 7.5f;          // 0x86C8FC
constexpr float kScanHeight = 1.0f;          // 0x858624
constexpr float kScanMinLength = 0.5f;       // 0x86C900
constexpr float kScanFeetDrop = 0.75f;       // 0x606AEF (0x3F400000)
constexpr float kMinBoxSize = 0.01f;         // 0x858C58
constexpr float kObjectRadius = 0.7f;        // 0x6551E0 (0x3F333333)
constexpr float kObjectMovedSq = 0.0625f;    // 0x86F15C
constexpr float kObjectTurned = 0.9f;        // 0x86F160
constexpr std::int32_t kStaticCounterLimit = 30; // 0x86C938
constexpr std::uint32_t kStandStillMs = 500; // 0x655314
constexpr float kLightTouchPed = 1.0f;       // 0x8D23B0
constexpr float kLightTouchPlayer = 2.0f;    // 0x8D23AC
constexpr float kFacingVehicle = 0.35f;      // 0x858F9C
constexpr float kHitPedWithCarSpeed = 0.05f; // 0x85AAD0
constexpr float kBumpSpeed = 0.001f;         // 0x858CDC
constexpr float kJumpHeading = 0.01f;        // 0x858C58

// CVector::MagnitudeSqr (0x406DA0).
float MagnitudeSqr(float x, float y, float z) { return x * x + y * y + z * z; }

// CVector::DotProduct (0x40FDB0).
float Dot(const Vector3& a, const Vector3& b) { return a.z * b.z + a.y * b.y + a.x * b.x; }

} // namespace

// 0x6069A6..0x606B2D.
bool ScanForObjectPotentialCollision(const Vector3& p, const Vector3& target, const WalkRoundObjectTarget& object,
                                     ColModel& model) {
    if ((object.objectFlags & objectflag::Broken) != 0 || (object.objectFlags & objectflag::Pickup) != 0 ||
        !object.usesCollision) {
        return false;
    }
    const Matrix& m = object.entity.matrix;
    if (!(MagnitudeSqr(p.x - m.position.x, p.y - m.position.y, p.z - m.position.z) < kScanRadius * kScanRadius)) {
        return false;
    }
    // CEntity::GetBoundCentre (0x534250): within a metre of the bounding sphere's height.
    const float centreZ = TransformPoint(m, model.sphereCentre).z;
    const float r = model.sphereRadius;
    // The x87 flag tests let a NaN through both.
    if (p.z - kScanHeight > r + centreZ || p.z + kScanHeight < centreZ - r) {
        return false;
    }
    float length = 0.0f;
    if (pedgeometry::IsLineOfSightClear(p, target, object.entity, length) || !(kScanMinLength < length)) {
        return false;
    }
    // CPedGeometryAnalyser::GetIsLineOfSightClear (0x5F2F00): the line from 0.75 m below the ped to
    // the target against the object's own collision (CCollision::TestLineOfSight).
    const LineSegment line{{p.x - 0.0f, p.y - 0.0f, p.z - kScanFeetDrop}, target};
    return TestLineOfSight(line, m, model);
}

// 0x4B4950.
bool WalkIntoObjectAffectsPed(const WalkIntoObjectQuery& q, const WalkRoundObjectTarget& object) {
    if (q.player || !q.alive || !q.objectValid || q.eventMoveState == pedmove::Still || q.pedAttached ||
        object.attachedToPed || (object.physicalFlags & 0x20) != 0) {
        return false;
    }
    const ColModel& model = *object.entity.model;
    if (!(kMinBoxSize <= model.boxMax.x - model.boxMin.x) || !(kMinBoxSize <= model.boxMax.y - model.boxMin.y) ||
        !(kMinBoxSize <= model.boxMax.z - model.boxMin.z)) {
        return false;
    }
    return !q.avoidingObject && !q.walkingRoundObject;
}

// 0x604F70..0x605003.
bool ObjectCollisionIsLight(const ObjectCollisionTouch& t) {
    float intensity = t.damageIntensity;
    if (t.standing && !t.objectStatic) {
        // The ped walking into the object hits it softer by its own push.
        const float push = t.impactNormal.y * t.animMovingShiftY + t.impactNormal.x * t.animMovingShiftX;
        if (push < 0.0f) {
            // 0x420800: max(0, push * mass + intensity), the second argument on a tie.
            const float reduced = push * t.mass + intensity;
            intensity = 0.0f <= reduced ? reduced : 0.0f;
        }
    }
    const float limit = t.player ? kLightTouchPlayer : kLightTouchPed;
    return !(intensity > limit) || t.objectStatic || !t.standing || t.objectIsContact || t.objectAttachedToItself;
}

// 0x4ACE30.
bool ObjectCollisionAffectsPed(bool pedAttached, bool objectValid, std::uint32_t objectPhysicalFlags, bool player,
                               bool alive) {
    if (pedAttached || !objectValid || (objectPhysicalFlags & 0x20) != 0) {
        return false;
    }
    return !player && alive;
}

// 0x4B92B0. The call at 0x4B92F4 (0x4ACE80) only reads.
bool ObjectCollisionStartsWalkRound(bool simplestIsGoTo, std::int32_t eventMoveState, bool objectValid) {
    return simplestIsGoTo && eventMoveState != pedmove::Still && objectValid;
}

// 0x4BBB90.
bool ObjectPassiveCollisionStartsWalkRound(bool simplestIsGoTo, std::int32_t eventMoveState, bool objectValid,
                                           bool inVehicle) {
    return objectValid && !inVehicle && eventMoveState != pedmove::Still && simplestIsGoTo;
}

// 0x6551D0: ms_fPedNominalRadius is 0.7 for the route and the planes after it are at 0.35.
float WalkRoundObject::ComputeRouteRoundObject(const Vector3& p, const Entity& entity, const LineOfSight& lineOfSight) {
    pedgeometry::RouteRoundEntityBoundingBox(p, p, entity, target, route, 0, lineOfSight, kObjectRadius);
    const pedgeometry::Planes planes = pedgeometry::BoundingBoxPlanes(pedgeometry::BoundingBoxCorners(p.z, entity));
    const std::int32_t side = pedgeometry::HitSide(p, entity);
    const Vector3& n = planes.normals[static_cast<std::size_t>(side)];
    return n.z * p.z + n.y * p.y + n.x * p.x + planes.d[static_cast<std::size_t>(side)];
}

// 0x657380.
WalkRoundObject::SubTask WalkRoundObject::CreateFirstSubTask(const Vector3& p, const Vector3& forward,
                                                             const Entity* entity, std::uint32_t now,
                                                             const LineOfSight& lineOfSight) {
    subTask = SubTask::None;
    if (entity == nullptr) {
        return subTask;
    }
    route.count = 0;
    const float outside = ComputeRouteRoundObject(p, *entity, lineOfSight);
    if (route.count == 0) {
        return subTask;
    }
    timerStart = now;
    timerInterval = moveState == pedmove::Walk ? 8000u : 4000u;
    timerStarted = true;
    objectPosition = entity->matrix.position;
    objectForward = entity->matrix.forward;
    objectRight = entity->matrix.right;
    const Vector3& first = route.points[0];
    Vector3 toFirst{first.x - p.x, first.y - p.y, first.z - p.z};
    const float distance = pedgeometry::NormaliseAndMag(toFirst);
    const float ahead = toFirst.z * forward.z + toFirst.y * forward.y + toFirst.x * forward.x;
    const float near = moveState == pedmove::Walk ? 2.0f : (moveState == pedmove::Run ? 4.0f : 6.0f);
    if (near < distance && near < outside && 0.0f < ahead) {
        subTask = SubTask::FollowRoute;
        return subTask;
    }
    heading = LimitRadianAngle(GetRadianAngleBetweenPoints(first.x - p.x, first.y - p.y, 0.0f, 0.0f));
    subTask = SubTask::AchieveHeading;
    return subTask;
}

// 0x6575F0.
bool WalkRoundObject::ControlSubTask(const Matrix* m, std::int32_t staticCounter, std::uint32_t now, bool abortable) {
    bool abort = m == nullptr;
    if (!abort && subTask == SubTask::FollowRoute && timerStarted) {
        if (timerReset) {
            timerStart = now;
            timerReset = false;
        }
        abort = timerInterval + timerStart <= now;
    }
    if (!abort) {
        abort = staticCounter > kStaticCounterLimit;
    }
    if (!abort) {
        if (subTask == SubTask::StandStill) {
            return false;
        }
        const float x = objectPosition.x - m->position.x, y = objectPosition.y - m->position.y,
                    z = objectPosition.z - m->position.z;
        // z first (0x6576B8); the x87 flag tests keep the subtask on a NaN.
        abort = z * z + y * y + x * x > kObjectMovedSq ||
                m->forward.z * objectForward.z + m->forward.y * objectForward.y + objectForward.x * m->forward.x <
                    kObjectTurned ||
                Dot(objectRight, m->right) < kObjectTurned;
    }
    if (!abort || !abortable) {
        return false;
    }
    // CreateSubTask(TASK_SIMPLE_STAND_STILL) (0x655290): CTaskSimpleStandStill(500, false, false, 8).
    subTask = SubTask::StandStill;
    standStillMs = kStandStillMs;
    return true;
}

// 0x657220.
WalkRoundObject::SubTask WalkRoundObject::CreateNextSubTask(const Vector3& p, const Entity* entity) {
    const SubTask done = subTask;
    subTask = SubTask::None;
    if (entity == nullptr) {
        return subTask;
    }
    switch (done) {
    case SubTask::AchieveHeading:
        if (route.count == 0) {
            // CPedGeometryAnalyser::ComputeClosestSurfacePoint of the ped (0x5F3B70).
            Vector3 surface{};
            pedgeometry::ClosestSurfacePoint(p, *entity, surface);
            if (pedgeometry::HitSide(surface, *entity) != pedgeometry::HitSide(target, *entity)) {
                goToPoint = surface;
                subTask = SubTask::GoToPointAndStandStill;
                return subTask;
            }
            route.Add(surface);
            pedgeometry::ClosestSurfacePoint(target, *entity, surface);
            route.Add(surface);
        }
        [[fallthrough]];
    case SubTask::GoToPointAndStandStill:
        // CreateRouteTask (0x655140): CTaskComplexFollowPointRoute over a non-empty route.
        subTask = route.count != 0 ? SubTask::FollowRoute : SubTask::None;
        return subTask;
    default:
        return subTask;
    }
}

// 0x4B2EE0.
bool VehicleCollisionAffectsPed(const VehicleCollisionEvent& e, const VehicleCollisionQuery& q, const Vector3& p,
                                const Entity& vehicle) {
    if (!q.alive) {
        return false;
    }
    if (e.evadeType != 0) {
        return true;
    }
    if (!q.vehicleValid || q.inVehicle || q.vehicleType == 5) {
        return false;
    }
    if (-Dot(e.impactNormal, q.pedForward) < kFacingVehicle) {
        return false;
    }
    if (q.simplestIsGoTo && pedgeometry::HitSide(p, vehicle) == pedgeometry::HitSide(q.goToTarget, vehicle)) {
        // Only a towed or towing vehicle goes on to the plane count (0x4B2F9F): the port has none.
        return false;
    }
    if (q.activeTaskType == tasktype::WalkRoundCar) {
        // Another vehicle: SetNewVehicle only for a towed or towing one; the event affects the ped.
        return !q.activeTaskOnVehicle;
    }
    if (q.activeTaskType == tasktype::HitPedWithCar) {
        return !q.activeTaskOnVehicle;
    }
    return true;
}

// 0x4BD6A0 for a ped that is not the player.
VehicleCollisionResponse ComputeVehicleCollisionResponse(const VehicleCollisionEvent& e, const VehicleCollisionPed& ped) {
    VehicleCollisionResponse r;
    const Vector3& v = ped.vehicleMoveSpeed;
    const float speed = std::sqrt(MagnitudeSqr(v.x, v.y, v.z));
    if (e.evadeType == 1) {
        r.kind = VehicleCollisionResponse::Kind::EvasiveStep;
        return r;
    }
    if (kHitPedWithCarSpeed < speed) {
        r.kind = VehicleCollisionResponse::Kind::HitPedWithCar;
        r.intensity = e.damageIntensity;
        r.pushedAlongByCar = !ped.ignoresVehicle;
        return r;
    }
    if (!ped.simplestIsGoTo) {
        if (kBumpSpeed < speed) {
            r.kind = VehicleCollisionResponse::Kind::HitPedWithCar;
            r.intensity = e.damageIntensity;
        }
        return r;
    }
    if (ped.standingOnVehicle) {
        if (std::fabs(ped.headingCurrent - ped.headingGoal) < kJumpHeading && ped.canJumpObstacle) {
            r.kind = VehicleCollisionResponse::Kind::Jump;
        }
        return r;
    }
    if (e.moveState == pedmove::Still) {
        return r;
    }
    r.kind = VehicleCollisionResponse::Kind::WalkRoundCar;
    r.moveState = ped.inGroup ? pedmove::Run : e.moveState;
    r.forceDirection = e.walkRoundDirection;
    return r;
}

} // namespace sa

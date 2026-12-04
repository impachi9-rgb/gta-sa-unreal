// Peds getting round other peds while they wander (docs/notes/ped-avoidance.ru.md).

#include "PedAvoidOtherPed.h"
#include "PedGeometry.h"

#include <bit>
#include <cmath>

// Newer MSVC (the CI runners) reports C4723 "potential divide by 0" at code generation for the
// exe's float 1/count below, and /WX makes it an error. The arithmetic must stay the exe's.
#ifdef _MSC_VER
#pragma warning(disable : 4723)
#endif

namespace sa {

namespace {

constexpr float kScanRange = 2.5f;          // 0x86C8C0, squared: the scan compares squared lengths
constexpr float kScanPedRadius = 0.7f;      // 0x6066BB (0x3F333333)
constexpr float kSameWay = 0.923f;          // 0x86CD98
constexpr float kOvertakeSpeedSq = 0.25f;   // 0x86CD94 (0x870144 in ControlSubTask)
constexpr float kNearSq = 1.0f;             // 0x86CD90 (0x870140 in ControlSubTask)
constexpr float kAvoidRadius = 1.05f;       // 0x86FCC0
constexpr float kQuitHeight = 3.0f;         // 0x858B3C
constexpr std::int32_t kStuckSteps = 30;    // 0x86C938
constexpr float kStaticMoveSq = 0.0625f;    // 0x86C940
constexpr float kTimeStepsPerSecond = 50.0f;// 0x42480000
constexpr float kIkMinDistSq = 9.0f;        // 0x85EED4
constexpr float kIkLookAhead = 2.0f;        // added as d + d (0x66A98E)
constexpr float kIkHeadHeight = 0.61f;      // 0x86FD40

// CVector::Normalise (0x59C910): x is set to 1 when the squared length is not positive.
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f) && !std::isnan(squared)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v.x = inverse * v.x;
    v.y = inverse * v.y;
    v.z = inverse * v.z;
}

// FUN_00406DA0: (x² + y²) + z².
float SquaredMagnitude(const Vector3& v) {
    return v.x * v.x + v.y * v.y + v.z * v.z;
}

// CVector::DotProduct (0x40FDB0): (z·z' + y·y') + x·x'.
float Dot(const Vector3& a, const Vector3& b) {
    return a.z * b.z + a.y * b.y + a.x * b.x;
}

// FUN_004EEA80: |a - b| < epsilon.
bool ApproxEqual(float a, float b, float epsilon) {
    return std::fabs(a - b) < epsilon;
}

// The move speed per second in xy (FUN_0040FEC0 by 50, z cleared), squared.
float SpeedSqXY(const Vector3& moveSpeed) {
    const Vector3 v{kTimeStepsPerSecond * moveSpeed.x, kTimeStepsPerSecond * moveSpeed.y, 0.0f};
    return SquaredMagnitude(v);
}

} // namespace

namespace pedgeometry {

// 0x410040: d = centre - point, ((dz² + dx²) + dy²) < r².
bool SphereIntersectPoint(const ColSphere& sphere, const Vector3& point) {
    const float dx = sphere.centre.x - point.x, dy = sphere.centre.y - point.y, dz = sphere.centre.z - point.z;
    const float squared = dz * dz + dx * dx + dy * dy;
    return sphere.radius * sphere.radius > squared;
}

// 0x410090: as IntersectPoint with the radii's sum.
bool SphereIntersectSphere(const ColSphere& sphere, const ColSphere& other) {
    const float dx = sphere.centre.x - other.centre.x, dy = sphere.centre.y - other.centre.y,
                dz = sphere.centre.z - other.centre.z;
    const float r = other.radius + sphere.radius;
    const float squared = dz * dz + dx * dx + dy * dy;
    return r * r > squared;
}

// 0x4100E0.
bool SphereIntersectEdge(const ColSphere& sphere, const Vector3& start, const Vector3& end, Vector3& out1, Vector3& out2) {
    const float ox = start.x - sphere.centre.x, oy = start.y - sphere.centre.y, oz = start.z - sphere.centre.z;
    Vector3 d{end.x - start.x, end.y - start.y, end.z - start.z};
    const float length = std::sqrt(d.z * d.z + d.y * d.y + d.x * d.x);
    Normalise(d);
    float b = d.z * oz + d.x * ox + d.y * oy;
    b = b + b;
    const float c = oz * oz + ox * ox + oy * oy - sphere.radius * sphere.radius;
    const float discriminant = b * b - c * 4.0f;
    if (discriminant < 0.0f) {
        return false;
    }
    const float root = std::sqrt(discriminant);
    const float far = (root - b) * 0.5f;
    const float near = (-b - root) * 0.5f;
    if (near > length || far < 0.0f) {
        return false;
    }
    // Ghidra lists the register forms of FSUB/FSUBR swapped; the oracle settles which root is
    // which: out1 is the entry (start when it starts inside), out2 the exit (end when it ends inside).
    out1 = start;
    if (near > 0.0f) {
        out1 = {near * d.x + start.x, near * d.y + start.y, near * d.z + start.z};
    }
    out2 = end;
    if (far < length) {
        out2 = {far * d.x + start.x, far * d.y + start.y, far * d.z + start.z};
    }
    return true;
}

// 0x5F1890.
bool RouteRoundSphere(const Vector3& pedPosition, const ColSphere& sphere, const Vector3& start, const Vector3& target,
                      Vector3& newTarget, Vector3& detour) {
    newTarget = target;
    Vector3 nearPoint, farPoint;
    if (SphereIntersectPoint(sphere, target)) {
        Vector3 dir{target.x - start.x, target.y - start.y, target.z - start.z};
        Normalise(dir);
        if (IntersectRay(sphere, pedPosition, dir, nearPoint, farPoint)) {
            newTarget = farPoint;
        }
    }
    Vector3 dir{newTarget.x - pedPosition.x, newTarget.y - pedPosition.y, newTarget.z - pedPosition.z};
    Normalise(dir);
    if (!IntersectRay(sphere, newTarget, dir, nearPoint, farPoint)) {
        detour = newTarget;
        return false;
    }
    // The target nearer the ped than where the ray enters the sphere (0x5F19D9).
    const float ax = newTarget.x - pedPosition.x, ay = newTarget.y - pedPosition.y, az = newTarget.z - pedPosition.z;
    const float bx = nearPoint.x - pedPosition.x, by = nearPoint.y - pedPosition.y, bz = nearPoint.z - pedPosition.z;
    const float toTarget = az * az + ay * ay + ax * ax;
    const float toSphere = bz * bz + by * by + bx * bx;
    if (toSphere > toTarget) {
        detour = newTarget;
        return false;
    }
    if (IntersectRay(sphere, pedPosition, dir, nearPoint, farPoint)) {
        const float cx = sphere.centre.x - pedPosition.x, cy = sphere.centre.y - pedPosition.y,
                    cz = sphere.centre.z - pedPosition.z;
        const float along = cz * dir.z + cy * dir.y + cx * dir.x;
        // The point of the way closest to the centre, pushed out onto the sphere.
        Vector3 out{dir.x * along + pedPosition.x - sphere.centre.x, dir.y * along + pedPosition.y - sphere.centre.y,
                    dir.z * along + pedPosition.z - sphere.centre.z};
        Normalise(out);
        detour = {out.x * sphere.radius + sphere.centre.x, out.y * sphere.radius + sphere.centre.y,
                  out.z * sphere.radius + sphere.centre.z};
    }
    return true;
}

} // namespace pedgeometry

// 0x606580.
std::int32_t ScanForPedPotentialCollision(const AvoidSelf& self, const AvoidPedList& peds, bool closestValid) {
    if (!closestValid || !self.usesCollision || !self.goingTo || self.moveState == 1) {
        return -1;
    }
    float best = kScanRange * kScanRange;
    std::int32_t found = -1;
    for (std::int32_t i = 0; i < 16; ++i) {
        const AvoidPed& other = peds[static_cast<std::size_t>(i)];
        if (other.id < 0 || !other.alive || !other.usesCollision) {
            continue;
        }
        const Vector3 diff{other.position.x - self.position.x, other.position.y - self.position.y,
                           other.position.z - self.position.z};
        // (dy·fy + dz·fz) + dx·fx > 0: ahead of the ped.
        const float ahead = diff.y * self.forward.y + diff.z * self.forward.z + diff.x * self.forward.x;
        if (!(ahead > 0.0f)) {
            continue;
        }
        const ColSphere sphere{other.position, kScanPedRadius};
        Vector3 a, b;
        if (!pedgeometry::SphereIntersectEdge(sphere, self.position, self.goToTarget, a, b)) {
            continue;
        }
        const float squared = SquaredMagnitude(diff);
        if (squared < best) {
            best = squared;
            found = i;
        }
    }
    if (found < 0) {
        return -1;
    }
    const AvoidPed& other = peds[static_cast<std::size_t>(found)];
    // The ped ahead goes the same way at least as fast: no event (0x606768).
    if (other.goingTo && Dot(self.forward, other.forward) >= kSameWay) {
        const float mine = SpeedSqXY(self.moveSpeed);
        const float theirs = SpeedSqXY(other.moveSpeed) + kOvertakeSpeedSq;
        if (best > kNearSq && !ApproxEqual(theirs, 0.0f, 0.01f) && theirs > mine) {
            return -1;
        }
    }
    return found;
}

// 0x4AE800.
bool WalkIntoPedAffectsPed(const WalkIntoPedQuery& query) {
    if (!query.alive || !query.otherValid || query.eventMoveState == 1) {
        return false;
    }
    if (query.sameGroupTaskType || query.fightingOther) {
        return false;
    }
    return query.goingTo;
}

// 0x4C2610.
std::int32_t AvoidOtherPedMoveState(bool goingTo, std::int32_t eventMoveState) {
    return goingTo ? eventMoveState : 4;
}

// 0x605650.
void StaticCounter::Process(std::int32_t goToMoveState, bool hasDamageEntity, const Vector3& pedPosition) {
    const auto bump = [this] {
        ++counter;
        if (counter == 0xFFFFFFFFu) {
            counter = 4;
        }
    };
    if (goToMoveState != 4 && goToMoveState != 6 && goToMoveState != 7) {
        bump();
        anotherCounter = 0;
        return;
    }
    if (hasDamageEntity) {
        if (counter > 4u) {
            lastPosition = pedPosition;
        }
        counter = 0;
    } else {
        bump();
    }
    if (counter > 4u) {
        anotherCounter = 0;
        return;
    }
    const float dx = pedPosition.x - lastPosition.x, dy = pedPosition.y - lastPosition.y, dz = pedPosition.z - lastPosition.z;
    if (dz * dz + dy * dy + dx * dx < kStaticMoveSq) {
        ++anotherCounter;
    } else {
        anotherCounter = 0;
        lastPosition = pedPosition;
    }
}

// 0x66A320.
ColSphere AvoidOtherPedWhileWandering::ComputeSphere(const std::array<const AvoidPed*, 16>& peds) {
    std::int32_t count = 0;
    Vector3 centre{};
    for (const AvoidPed* ped : peds) {
        if (ped) {
            ++count;
            centre.x = centre.x + ped->position.x;
            centre.y = centre.y + ped->position.y;
            centre.z = centre.z + ped->position.z;
        }
    }
    // As in the exe: a float division, so no peds gives +inf, not a trap (C4723 is disabled for
    // this file at its top).
    const float inverse = 1.0f / static_cast<float>(count);
    centre = {centre.x * inverse, centre.y * inverse, centre.z * inverse};
    float farthest = 0.0f;
    for (const AvoidPed* ped : peds) {
        if (ped) {
            const float dx = ped->position.x - centre.x, dy = ped->position.y - centre.y;
            const float squared = dx * dx + dy * dy;
            if (squared > farthest) {
                farthest = squared;
            }
        }
    }
    return ColSphere{centre, std::sqrt(farthest) + kAvoidRadius};
}

// 0x671FE0.
bool AvoidOtherPedWhileWandering::NearbyPedsInSphere(const ColSphere& sphere, std::array<const AvoidPed*, 16>& toCheck,
                                                      std::array<const AvoidPed*, 16>& inSphere) {
    bool any = false;
    for (const AvoidPed*& ped : toCheck) {
        if (!ped) {
            continue;
        }
        const ColSphere around{ped->position, kAvoidRadius};
        if (!pedgeometry::SphereIntersectSphere(sphere, around)) {
            continue;
        }
        for (const AvoidPed*& slot : inSphere) {
            if (!slot) {
                slot = ped;
                ped = nullptr;
                any = true;
                break;
            }
        }
    }
    return any;
}

// 0x672080.
ColSphere AvoidOtherPedWhileWandering::ComputeAvoidSphere(const AvoidPed& avoidedPed, const AvoidPedList& peds) {
    ColSphere sphere{avoidedPed.position, kAvoidRadius};
    std::array<const AvoidPed*, 16> toCheck{};
    for (std::size_t i = 0; i < 16; ++i) {
        const AvoidPed& ped = peds[i];
        toCheck[i] = ped.id < 0 || ped.id == avoidedPed.id || ped.sameGroup ? nullptr : &ped;
    }
    std::array<const AvoidPed*, 16> inSphere{};
    inSphere[0] = &avoidedPed;
    while (NearbyPedsInSphere(sphere, toCheck, inSphere)) {
        sphere = ComputeSphere(inSphere);
    }
    return sphere;
}

// 0x66A7B0.
bool AvoidOtherPedWhileWandering::ComputeRouteRoundSphere(const Vector3& pedPosition, ColSphere sphere) {
    const Vector3 from{start.x, start.y, pedPosition.z};
    const Vector3 to{target.x, target.y, pedPosition.z};
    sphere.centre.z = pedPosition.z;
    return pedgeometry::RouteRoundSphere(pedPosition, sphere, from, to, newTarget, detour);
}

// 0x672180.
bool AvoidOtherPedWhileWandering::ComputeDetourTarget(const Vector3& pedPosition, const AvoidPed& avoidedPed,
                                                      const AvoidPedList& peds) {
    return ComputeRouteRoundSphere(pedPosition, ComputeAvoidSphere(avoidedPed, peds));
}

// 0x674610.
AvoidOtherPedWhileWandering::SubTask AvoidOtherPedWhileWandering::CreateFirstSubTask(const Vector3& pedPosition,
    const AvoidPed* avoidedPed, const AvoidPedList& peds, std::uint32_t now) {
    subTask = SubTask::None;
    if (!avoidedPed) {
        return subTask;
    }
    start = pedPosition;
    if (ComputeDetourTarget(pedPosition, *avoidedPed, peds)) {
        // CTaskSimpleGoToPoint(moveState, detour, 0.5); CPed::bIgnoreHeightCheckOnGotoPointTask.
        dontQuitYet.Start(now, 2000);
        subTask = SubTask::GoToPoint;
    }
    return subTask;
}

// 0x66A2C0.
AvoidOtherPedWhileWandering::SubTask AvoidOtherPedWhileWandering::CreateNextSubTask(const Vector3& pedPosition,
    const AvoidPed* avoidedPed, const AvoidPedList& peds, std::uint32_t now) {
    if (subTask == SubTask::StandStill) {
        return CreateFirstSubTask(pedPosition, avoidedPed, peds, now);
    }
    subTask = SubTask::None;
    return subTask;
}

// 0x66A850.
std::optional<Vector3> AvoidOtherPedWhileWandering::SetUpIk(const Vector3& pedPosition, const Vector3& pedForward,
                                                            bool blocked) {
    if (blocked || doingIk) {
        return std::nullopt;
    }
    Vector3 toTarget{target.x - pedPosition.x, target.y - pedPosition.y, target.z - pedPosition.z};
    if (!(SquaredMagnitude(toTarget) > kIkMinDistSq)) {
        return std::nullopt;
    }
    Normalise(toTarget);
    // g_PedIkDiffDot (0xC18D48): CMaths::Cos(PI / 8) stored at start-up, 0x3F6C835E.
    static const float kPedIkDiffDot = std::bit_cast<float>(0x3F6C835Eu);
    if (!(Dot(toTarget, pedForward) < kPedIkDiffDot)) {
        return std::nullopt;
    }
    static_assert(kIkLookAhead == 2.0f);
    Vector3 point{target.x + (toTarget.x + toTarget.x), target.y + (toTarget.y + toTarget.y),
                  pedPosition.z + (toTarget.z + toTarget.z)};
    point.z = point.z + kIkHeadHeight;
    doingIk = true;
    return point;
}

// 0x6721B0.
AvoidOtherPedWhileWandering::Control AvoidOtherPedWhileWandering::ControlSubTask(const AvoidSelf& self,
    const AvoidPed* avoidedPed, const AvoidPedList& peds, std::int32_t staticCounter, std::uint32_t now,
    std::int32_t random2000, bool abortable) {
    if (!avoidedPed) {
        return Control::Quit;
    }
    if (wantsToQuit && abortable) {
        return Control::Quit;
    }
    if (!timer.started) {
        timer.Start(now, 200);
    }
    // SetUpIK (0x66A850) here: AvoidOtherPedWhileWandering::SetUpIk, which the host calls.
    if (subTask == SubTask::StandStill) {
        return Control::Keep;
    }
    if (staticCounter > kStuckSteps) {
        standStillMs = static_cast<std::uint32_t>(random2000 + 500);
        subTask = SubTask::StandStill;
        return Control::StandStill;
    }
    const Vector3& p = self.position;
    const Vector3& o = avoidedPed->position;
    if (!(std::fabs(p.z - o.z) <= kQuitHeight)) {
        return Control::Quit;
    }
    const float dx = p.x - o.x, dy = p.y - o.y;
    const float apartSq = dy * dy + dx * dx;
    // The avoided ped goes the same way, not slower, more than 1 m away (0x672369).
    if (avoidedPed->goingTo && dontQuitYet.IsOutOfTime(now) && Dot(self.forward, avoidedPed->forward) >= kSameWay) {
        const float theirs = SpeedSqXY(avoidedPed->moveSpeed) + kOvertakeSpeedSq;
        const float mine = SpeedSqXY(self.moveSpeed);
        if (mine <= theirs && apartSq > kNearSq) {
            return Control::Quit;
        }
    }
    // A static of the function: 2.5² + 1 (0xC18D24).
    static const float kFarSq = kScanRange * kScanRange + 1.0f;
    if (apartSq > kFarSq) {
        return Control::Quit;
    }
    if (!timer.IsOutOfTime(now)) {
        return Control::Keep;
    }
    timer.Start(now, 200);
    // gangFollower: the target follows the leader (CTaskComplexGangFollower::CalculateOffsetPosition);
    // the host passes the target in for such a ped.
    if (ComputeDetourTarget(p, *avoidedPed, peds)) {
        return Control::UpdatePoint;
    }
    return Control::Quit;
}

} // namespace sa

#include "CarRails.h"

#include "CarCtrl.h"
#include "Curves.h"

#include <bit>
#include <cmath>

// CCarCtrl::UpdateCarOnRails (0x436540), SlowCarOnRailsDownForTrafficAndLights (0x434790),
// DragCarToPoint (0x42EC90), CAutoPilot::ModifySpeed (0x41B980) and
// CCollision::IsStoredPolyStillValidVerticalLine (0x414D70), read in the gta_sa.exe 1.0 US
// disassembly. The x87 runs at precision control 24: sums, products and quotients are floats;
// fpatan, fsin and fcos leave full-width results that the next operation rounds.
namespace sa {
namespace {

bool Loaded(const PathFind& paths, NaviAddress address) {
    return address != kNoNavi && (address >> 10) < 64 && paths.Areas()[address >> 10].loaded;
}

bool NodeLoaded(const PathFind& paths, PathNodeAddress address) {
    return address.IsValid() && address.area < 64 && paths.Areas()[address.area].loaded;
}

Vector3 LinkDirection(const PathNavigationNode& navi, std::int8_t sign) {
    return {static_cast<float>(navi.direction[0]) * 0.01f * static_cast<float>(sign),
            static_cast<float>(navi.direction[1]) * 0.01f * static_cast<float>(sign), 0.0f};
}

float LaneOffset(const PathNavigationNode& navi, std::int8_t lane) {
    return (OneWayLaneOffset(navi) + static_cast<float>(lane)) * 5.4f;
}

// The lane point of a link: start of a curve (0x4368BA) or its end (0x43685C).
Vector3 LanePoint(const PathNavigationNode& navi, float offset, const Vector3& direction) {
    return {static_cast<float>(navi.position[0]) * 0.125f + offset * direction.y,
            static_cast<float>(navi.position[1]) * 0.125f - offset * direction.x, 0.0f};
}

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

Vector3 Cross(const Vector3& a, const Vector3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// _ftol (0x821B40) of the x87 value: fistp to a 64-bit integer towards zero, of which the low
// half is returned; what does not fit (and a NaN) stores the integer indefinite, low half 0.
std::int32_t Truncate(float value) {
    if (!(value > -9.2233720e18f && value < 9.2233720e18f)) {
        return 0;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(value)));
}

// A 32-bit time read as unsigned (0x4365D2, 0x41B9AE): fild of the signed value, exact, and for
// a negative one 2^32 added, which rounds to a float.
double Milliseconds(std::uint32_t time) {
    const auto value = static_cast<std::int32_t>(time);
    if (value >= 0) {
        return static_cast<double>(value);
    }
    return static_cast<double>(static_cast<float>(static_cast<double>(value) + 4294967296.0));
}

CarAIState AsAIState(const RailsCar& car) {
    CarAIState state;
    state.id = car.id;
    state.model = car.model;
    state.position = car.matrix.position;
    state.forward = car.matrix.forward;
    state.moveSpeed = car.moveSpeed;
    state.boxMin = car.boxMin;
    state.boxMax = car.boxMax;
    state.physics = false;
    return state;
}

}

bool IsStoredPolyStillValidVerticalLine(const Vector3& origin, float endZ, Vector3& point, StoredCollPoly& poly) {
    if (!poly.valid) {
        return false;
    }
    const Vector3& v0 = poly.vertices[0];
    const Vector3& v1 = poly.vertices[1];
    const Vector3& v2 = poly.vertices[2];
    const Vector3 first{v1.x - v0.x, v1.y - v0.y, v1.z - v0.z};
    const Vector3 second{v2.x - v0.x, v2.y - v0.y, v2.z - v0.z};
    Vector3 normal = Cross(second, first);
    Normalise(normal);
    const float plane = normal.z * v0.z + normal.y * v0.y + normal.x * v0.x;
    const auto magnitude = [](float value) { return value < 0.0f ? -value : value; };
    // The axis the triangle is projected along, and its winding there (the jump table 0x415210).
    int axis;
    if (magnitude(normal.x) > magnitude(normal.y) && magnitude(normal.x) > magnitude(normal.z)) {
        axis = normal.x > 0.0f ? 0 : 1;
    } else if (magnitude(normal.y) > magnitude(normal.z)) {
        axis = normal.y > 0.0f ? 2 : 3;
    } else {
        axis = normal.z > 0.0f ? 4 : 5;
    }
    const float originY = origin.y * normal.y;
    const float originX = origin.x * normal.x;
    const float originZ = origin.z * normal.z;
    const float endSide = origin.y * normal.y + origin.x * normal.x + normal.z * endZ - plane;
    const float startSide = originX + originY + originZ - plane;
    if (startSide * endSide > 0.0f) {
        poly.valid = false;
        return false;
    }
    const float dx = origin.x - origin.x, dy = origin.y - origin.y, dz = endZ - origin.z;
    const float t = (plane - originX - originY - originZ) / (dz * normal.z + dy * normal.y + dx * normal.x);
    const Vector3 hit{dx * t + origin.x, dy * t + origin.y, dz * t + origin.z};
    // The two coordinates kept: of the first vertex, the two others (swapped for the other
    // winding) and the point.
    float a0, b0, a1, b1, a2, b2, pa, pb;
    const auto pick = [&](float Vector3::* a, float Vector3::* b, bool swapped) {
        a0 = v0.*a;
        b0 = v0.*b;
        const Vector3& one = swapped ? v2 : v1;
        const Vector3& two = swapped ? v1 : v2;
        a1 = one.*a;
        b1 = one.*b;
        a2 = two.*a;
        b2 = two.*b;
        pa = hit.*a;
        pb = hit.*b;
    };
    switch (axis) {
    case 0: pick(&Vector3::y, &Vector3::z, false); break;
    case 1: pick(&Vector3::y, &Vector3::z, true); break;
    case 2: pick(&Vector3::z, &Vector3::x, false); break;
    case 3: pick(&Vector3::z, &Vector3::x, true); break;
    case 4: pick(&Vector3::x, &Vector3::y, false); break;
    default: pick(&Vector3::x, &Vector3::y, true); break;
    }
    const float toB = pb - b0, toA = pa - a0;
    if ((a2 - a0) * toB - (b2 - b0) * toA < 0.0f || (a1 - a0) * toB - (b1 - b0) * toA > 0.0f ||
        (pb - b2) * (a1 - a2) - (pa - a2) * (b1 - b2) < 0.0f) {
        poly.valid = false;
        return false;
    }
    point = hit;
    return true;
}

void CarRails::ModifySpeed(const PathFind& paths, AutoPilot& pilot, float target, std::uint32_t timeInMs) {
    if (!(target > 0.01f)) {
        target = 0.01f;
    }
    // How far along the curve the car is.
    const float done = static_cast<float>(Milliseconds(timeInMs - pilot.timeEnteredCurve) /
                                          static_cast<double>(static_cast<std::int32_t>(pilot.timeToSpendOnCurve)));
    pilot.speed = target;
    if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi)) {
        return;
    }
    const std::int32_t toSpend = CurveTime(paths, pilot);
    pilot.timeToSpendOnCurve = static_cast<std::uint32_t>(toSpend);
    pilot.timeEnteredCurve = static_cast<std::uint32_t>(
        Truncate(static_cast<float>(Milliseconds(timeInMs) - static_cast<double>(static_cast<float>(toSpend) * done))));
}

std::int32_t CarRails::CurveTime(const PathFind& paths, const AutoPilot& pilot) {
    const PathNavigationNode& current = *CarAI::Navigation(paths, pilot.currentNavi);
    const PathNavigationNode& next = *CarAI::Navigation(paths, pilot.nextNavi);
    const Vector3 currentDirection = LinkDirection(current, pilot.currentDirection);
    const Vector3 nextDirection = LinkDirection(next, pilot.nextDirection);
    const Vector3 end = LanePoint(next, LaneOffset(next, pilot.nextLane), nextDirection);
    const Vector3 start = LanePoint(current, LaneOffset(current, pilot.currentLane), currentDirection);
    const float length = Curves::CalcSpeedScaleFactor(start, end, currentDirection.x, currentDirection.y,
                                                      nextDirection.x, nextDirection.y);
    return Truncate(length * (1000.0f / pilot.speed));
}

void CarRails::SlowCarOnRailsDownForTrafficAndLights(const PathFind& paths, const RailsCar& car, AutoPilot& pilot,
                                                     const CarAIInputs& in) {
    if (((in.frameCounter + (car.entitySeed & 0xFFu)) & 3u) == 0) {
        const CarAIState state = AsAIState(car);
        // CTrafficLights::ShouldCarStopForBridge (0x49D420) is not ported.
        if (CarAI::ShouldCarStopForLight(paths, state, pilot, in.timeInMs, in.greenLights)) {
            pilot.timeToStartMission = in.timeInMs;  // CCarAI::CarHasReasonToStop
            pilot.maxTrafficSpeed = 0.0f;
        } else {
            pilot.maxTrafficSpeed = CarAI::FindMaximumSpeedForThisCarInTraffic(state, pilot, in);
        }
    }
    const float limit = pilot.maxTrafficSpeed;
    if (limit < pilot.speed) {
        if (pilot.speed == 0.0f) {
            return;
        }
        if (pilot.speed < 0.1f) {
            ModifySpeed(paths, pilot, 0.0f, in.timeInMs);
            return;
        }
        const float slower = pilot.speed - in.timeStep * 0.7f;
        ModifySpeed(paths, pilot, slower > limit ? slower : limit, in.timeInMs);
    } else if (limit > pilot.speed) {
        const float faster = in.timeStep * 0.05f + pilot.speed;
        ModifySpeed(paths, pilot, faster < limit ? faster : limit, in.timeInMs);
    }
}

void CarRails::DragCarToPoint(CollisionWorld& world, RailsCar& car, AutoPilot& pilot, const Vector3& target) {
    const float length = (car.boxMax.y - car.boxMin.y) * 0.95f;
    // How far up and down the road is looked for; further once it has been lost for 16 steps.
    const float reach = static_cast<std::int8_t>(pilot.dragCounter) > 16 ? 100.0f : 3.0f;
    const Vector3 oldForward = car.matrix.forward;
    const Vector3& position = car.matrix.position;
    Vector3 rear{position.x - oldForward.x * length * 0.5f, position.y - oldForward.y * length * 0.5f, 0.0f};
    // The rear end runs on along the old heading until it is a car's length behind the target
    // (CCollision::ProcessLineSphere, 0x42EE55); when it cannot, it is pulled straight to that
    // distance.
    const LineSegment ahead{rear, {oldForward.x * 1.5f + rear.x, oldForward.y * 1.5f + rear.y, 0.0f}};
    ColSphere around;
    around.centre = {target.x, target.y, 0.0f};
    around.radius = length;
    ColPoint touch;
    float nearest = 1.0f;
    if (ProcessLineSphere(ahead, around, touch, nearest)) {
        rear.x = touch.point.x;
        rear.y = touch.point.y;
    } else {
        const float dy = target.y - rear.y, dx = target.x - rear.x;
        const float scale = length / std::sqrt(dx * dx + dy * dy);
        rear.x = (rear.x - target.x) * scale + target.x;
        rear.y = (rear.y - target.y) * scale + target.y;
    }
    const float halfRise = oldForward.z * length * 0.5f;
    ++pilot.dragCounter;
    // The road under an end: the triangle it stood on last time, else the world from 1.5 m above
    // to 2 m below, else over the whole reach; none keeps the height of the last step.
    const auto road = [&](float x, float y, float middle, StoredCollPoly& poly, float& height) {
        const Vector3 top{x, y, middle + reach};
        Vector3 hit{};
        if (IsStoredPolyStillValidVerticalLine(top, middle - reach, hit, poly)) {
            height = hit.z;
            return;
        }
        ColPoint point;
        std::int32_t entity = -1;
        bool found = world.ProcessVerticalLine({x, y, middle + 1.5f}, middle - 2.0f, point, entity, false, &poly);
        if (!found) {
            found = world.ProcessVerticalLine(top, middle - reach, point, entity, false, &poly);
        }
        if (found) {
            // m_pEntityWeAreOn; its tunnel flags (CEntity +0x1C bits 30 and 31) are not kept here.
            car.entityWeAreOn = entity;
            pilot.dragCounter = 0;
            height = point.point.z;
        }
    };
    float frontHeight = car.frontHeight;
    road(target.x, target.y, halfRise + position.z, car.frontPoly, frontHeight);
    car.frontHeight = frontHeight;
    float rearHeight = car.rearHeight;
    road(rear.x, rear.y, position.z - halfRise, car.rearPoly, rearHeight);
    car.rearHeight = rearHeight;
    const float inverse = 1.0f / length;
    const double pitch = std::atan(static_cast<double>((frontHeight - rearHeight) * inverse));
    const double level = std::cos(pitch);
    Matrix& m = car.matrix;
    m.right = {(target.y - rear.y) * inverse, (target.x - rear.x) * (-1.0f / length), 0.0f};
    m.forward = {-static_cast<float>(level * static_cast<double>(m.right.y)),
                 static_cast<float>(level * static_cast<double>(m.right.x)), static_cast<float>(std::sin(pitch))};
    m.up = Cross(m.right, m.forward);
    const float middleX = (target.x + rear.x) * 0.5f;
    const float middleY = (target.y + rear.y) * 0.5f;
    const float middleZ = (rearHeight + frontHeight) * 0.5f;
    m.position = {middleX, middleY, car.heightAboveRoad + middleZ};
    // CVehicle::SetCollisionLighting from the two stored triangles (0x6D0CC0).
    car.collisionLighting = {car.frontPoly.light, car.frontPoly.light, car.rearPoly.light, car.rearPoly.light};
    // The front wheels turn with the change of heading.
    const float turned = Cross(m.forward, oldForward).z * -10.0f;
    car.steerAngle = turned < 0.5f ? (turned > -0.5f ? turned : -0.5f) : 0.5f;
}

bool CarRails::PlaceNewCar(const PathFind& paths, const Vector3& creationPoint, float fraction, std::int32_t model,
                           bool bmx, AutoPilot& pilot, std::uint32_t timeInMs, CrtRandom& random, Vector3& point,
                           Vector3& speed) {
    if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi) || !NodeLoaded(paths, pilot.currentNode) ||
        !NodeLoaded(paths, pilot.nextNode)) {
        return false;
    }
    const auto length = [](float x, float y) { return std::sqrt(x * x + y * y); };
    const auto toNavi = [&](const Vector3& from, NaviAddress address) {
        const PathNavigationNode& navi = *CarAI::Navigation(paths, address);
        return length(from.x - static_cast<float>(navi.position[0]) * 0.125f,
                      from.y - static_cast<float>(navi.position[1]) * 0.125f);
    };
    Vector3 current = paths.GetPathNode(pilot.currentNode)->Position();
    const float toNext = toNavi(current, pilot.nextNavi);
    const float beyond = toNavi(paths.GetPathNode(pilot.nextNode)->Position(), pilot.nextNavi);
    float along;
    if (toNext / (beyond + toNext) > fraction) {
        // 0x430D8C: between the node behind and the point of the link ahead.
        const float behind = toNavi(current, pilot.currentNavi);
        along = (length(creationPoint.x - current.x, creationPoint.y - current.y) + behind) / (behind + toNext);
    } else {
        // 0x430E62: beyond that point - the link ahead becomes the current one.
        CarAIState state;
        state.model = model;
        CarAI::PickNextNodeRandomly(paths, state, pilot, timeInMs, random);
        if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi) ||
            !NodeLoaded(paths, pilot.currentNode) || !NodeLoaded(paths, pilot.nextNode)) {
            return false;
        }
        current = paths.GetPathNode(pilot.currentNode)->Position();
        const float ahead = toNavi(current, pilot.nextNavi);
        const float behind = toNavi(current, pilot.currentNavi);
        along = (behind - length(creationPoint.x - current.x, creationPoint.y - current.y)) / (ahead + behind);
    }
    if (0.0f > along) {
        along = 0.0f;
    } else if (1.0f < along) {
        along = 1.0f;
    }
    const PathNavigationNode& currentLink = *CarAI::Navigation(paths, pilot.currentNavi);
    const PathNavigationNode& nextLink = *CarAI::Navigation(paths, pilot.nextNavi);
    const Vector3 currentDirection = LinkDirection(currentLink, pilot.currentDirection);
    const Vector3 nextDirection = LinkDirection(nextLink, pilot.nextDirection);
    float currentOffset = LaneOffset(currentLink, pilot.currentLane);
    float nextOffset = LaneOffset(nextLink, pilot.nextLane);
    if (bmx) {
        currentOffset = currentOffset + 1.458f;
        nextOffset = nextOffset + 1.458f;
    }
    // 0x43118D: the speed class of the node ahead (CPathNode +0x19 bits 4 and 5) and its
    // multiplier (0x424130); the speed on rails is the cruise speed times it.
    const unsigned speedClass = (paths.GetPathNode(pilot.nextNode)->flags >> 12) & 3;
    pilot.speedMultiplier = speedClass == 0 ? 0.65f : speedClass == 2 ? 2.3f : 1.0f;
    pilot.speed = static_cast<float>(pilot.cruiseSpeed) * pilot.speedMultiplier;
    const Vector3 start = LanePoint(currentLink, currentOffset, currentDirection);
    const Vector3 end = LanePoint(nextLink, nextOffset, nextDirection);
    const float scale = Curves::CalcSpeedScaleFactor(start, end, currentDirection.x, currentDirection.y, nextDirection.x,
                                                     nextDirection.y);
    const std::int32_t toSpend = Truncate(scale * (1000.0f / pilot.speed));
    pilot.timeToSpendOnCurve = static_cast<std::uint32_t>(toSpend);
    pilot.timeEnteredCurve = static_cast<std::uint32_t>(
        Truncate(static_cast<float>(Milliseconds(timeInMs) - static_cast<double>(along * static_cast<float>(toSpend)))));
    const float done = static_cast<float>(Milliseconds(timeInMs - pilot.timeEnteredCurve) /
                                          static_cast<double>(static_cast<float>(toSpend)));
    Curves::CalcCurvePoint(start, end, currentDirection, nextDirection, done, toSpend, point, speed);
    return true;
}

void CarRails::UpdateCarOnRails(const PathFind& paths, CollisionWorld& world, RailsCar& car, AutoPilot& pilot,
                                const CarAIInputs& in, CrtRandom& random) {
    // CCarCtrl::StopCarIfNodesAreInvalid.
    if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi) || !NodeLoaded(paths, pilot.currentNode) ||
        !NodeLoaded(paths, pilot.nextNode)) {
        return;
    }
    if (pilot.tempAction == 1 || pilot.tempAction == 24) {
        // TEMPACT_WAIT: stands until the time runs out.
        car.moveSpeed = {};
        ModifySpeed(paths, pilot, 0.0f, in.timeInMs);
        if (in.timeInMs > pilot.tempActionTime) {
            pilot.tempAction = 0;
            pilot.timeToStartMission = in.timeInMs;
            pilot.timeSwitchedToRealPhysics = in.timeInMs;
        }
        return;
    }
    if (pilot.tempAction == 12) {
        car.moveSpeed = {};
        ModifySpeed(paths, pilot, 0.0f, in.timeInMs);
        return;
    }
    SlowCarOnRailsDownForTrafficAndLights(paths, car, pilot, in);
    const std::int32_t leaves = static_cast<std::int32_t>(pilot.timeEnteredCurve + pilot.timeToSpendOnCurve);
    if (leaves < 0 || in.timeInMs >= static_cast<std::uint32_t>(leaves)) {
        // PickNextNodeAccordingStrategy for MISSION_CRUISE.
        CarAIState state = AsAIState(car);
        CarAI::PickNextNodeRandomly(paths, state, pilot, in.timeInMs, random);
    }
    if (!pilot.onRails) {
        return;
    }
    if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi)) {
        return;
    }
    const float done = static_cast<float>(Milliseconds(in.timeInMs - pilot.timeEnteredCurve) /
                                          static_cast<double>(static_cast<std::int32_t>(pilot.timeToSpendOnCurve)));
    const PathNavigationNode& current = *CarAI::Navigation(paths, pilot.currentNavi);
    const PathNavigationNode& next = *CarAI::Navigation(paths, pilot.nextNavi);
    const Vector3 currentDirection = LinkDirection(current, pilot.currentDirection);
    const Vector3 nextDirection = LinkDirection(next, pilot.nextDirection);
    float currentOffset = LaneOffset(current, pilot.currentLane);
    float nextOffset = LaneOffset(next, pilot.nextLane);
    if (car.bmx) {
        currentOffset = currentOffset + 1.458f;
        nextOffset = nextOffset + 1.458f;
    }
    // Each car leaves and enters a link a little off its direction, by its random seed and the
    // link (0x43676F).
    const auto wobble = [&car](NaviAddress navi, const Vector3& direction) {
        const std::int32_t mixed = static_cast<std::int32_t>(car.entitySeed) + static_cast<std::int32_t>(navi);
        Vector3 result{static_cast<float>((mixed & 7) - 3) * 0.009f + direction.x,
                       static_cast<float>(((mixed >> 3) & 7) - 3) * 0.009f + direction.y, 0.0f};
        Normalise(result);
        return result;
    };
    const Vector3 startDirection = wobble(pilot.currentNavi, currentDirection);
    const Vector3 endDirection = wobble(pilot.nextNavi, nextDirection);
    const Vector3 end = LanePoint(next, nextOffset, nextDirection);
    const Vector3 start = LanePoint(current, currentOffset, currentDirection);
    Vector3 point{}, speed{};
    Curves::CalcCurvePoint(start, end, startDirection, endDirection, done,
                           static_cast<std::int32_t>(pilot.timeToSpendOnCurve), point, speed);
    DragCarToPoint(world, car, pilot, point);
    if (pilot.currentNavi != pilot.nextNavi) {
        const float perFrame = std::bit_cast<float>(0x3C888889u);  // 0x859044: 1 / 60
        car.moveSpeed = {speed.x * perFrame, speed.y * perFrame, speed.z * perFrame};
    }
}

}

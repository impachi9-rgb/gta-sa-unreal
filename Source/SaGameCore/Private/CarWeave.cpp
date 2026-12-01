// CCarCtrl::FindAngleToWeaveThroughTraffic (0x4325C0) and its parts, read in the gta_sa.exe
// 1.0 US disassembly (CarWeave.h). The x87 runs at 24-bit precision in this game, so every
// operation rounds to float; fsin, fcos and fpatan leave their results unrounded, hence the
// doubles where their results are used before a store.
#include "CarWeave.h"

#include "CarAIInternal.h"

#include <bit>
#include <cmath>
#include <vector>

namespace sa {

namespace {

using car_ai_detail::GetATanOfXY;
using car_ai_detail::GetATanOfXYWide;

constexpr float Bits(std::uint32_t value) { return std::bit_cast<float>(value); }

constexpr float kPi = Bits(0x40490FDB);            // 0x858CB8
constexpr float kMinusPi = Bits(0xC0490FDB);       // 0x858CC0
constexpr float kTwoPi = Bits(0x40C90FDB);         // 0x858CBC
constexpr float kHalfPi = Bits(0x3FC90FDB);        // 0x858FE4
constexpr float kBoxMargin = Bits(0x3E4CCCCD);     // 0x858CC4: 0.2 m around each box
constexpr float kWeaveStep = Bits(0x3DD67750);     // 0x858FAC: 6 degrees a try
constexpr float kLookAhead = Bits(0x42C80000);     // 0x858628: 100 frames
constexpr float kWidthScale = Bits(0x4019999A);    // 0x858FB0: 2.4
constexpr float kPedMargin = Bits(0x3F4CCCCD);     // 0x858C98: 0.8
constexpr float kObjectMargin = Bits(0x3E99999A);  // 0x858C24: 0.3
constexpr float kScanSpeedScale = Bits(0x40200000); // 0x858FA0: 2.5
constexpr float kScanMax = Bits(0x40000000);       // 0x858CA0: 2.0
constexpr float kScanScale = Bits(0x41400000);     // 0x858CCC: 12.0
constexpr float kSectorScale = Bits(0x3CA3D70A);   // 0x858B38: 0.02
constexpr float kSectorOffset = Bits(0x42700000);  // 0x858B34: 60
constexpr float kChoiceMargin = Bits(0x3DA3D70A);  // 0x859018: 0.08 rad
constexpr float kCarHeight = Bits(0x41000000);     // 0x859000: 8 m
constexpr float kPedHeight = Bits(0x40800000);     // 0x858B90: 4 m
constexpr float kObjectUpright = Bits(0x3F666666); // 0x858C20: 0.9
constexpr float kNoAngle = Bits(0xC61C3F9A);       // -9999.9, the first "previous" angles

// The wrap loops the weave writes out each time: into [-pi, pi].
float WrapAngle(float angle) {
    while (angle < kMinusPi) {
        angle = angle + kTwoPi;
    }
    while (angle > kPi) {
        angle = angle - kTwoPi;
    }
    return angle;
}

float Abs(float value) { return value < 0.0f ? -value : value; }

// CWorld::GetSectorX (floor, then _ftol) on the float the exe stores first.
std::int32_t Sector(float coordinate) {
    const float scaled = coordinate * kSectorScale + kSectorOffset;
    return static_cast<std::int32_t>(std::floor(static_cast<double>(scaled)));
}

// Whether an entity whose CPhysical::GetBoundRect (the sphere around its bound centre) spans
// these sectors sits in the list of repeat sector (x & 15, y & 15).
struct SectorRect {
    std::int32_t left{}, right{}, bottom{}, top{};
    bool Holds(std::int32_t x, std::int32_t y) const {
        const auto spans = [](std::int32_t low, std::int32_t high, std::int32_t cell) {
            return high - low >= 15 || ((cell - low) & 15) <= high - low;
        };
        return spans(left, right, x) && spans(bottom, top, y);
    }
};

SectorRect RectOf(const Vector3& centre, float radius) {
    return {Sector(centre.x - radius), Sector(centre.x + radius), Sector(centre.y - radius),
            Sector(centre.y + radius)};
}

// The box FindAngleToWeaveThroughTraffic scans and the dz test of each list.
struct ScanBox {
    float minX, minY, maxX, maxY;
    bool Contains(float x, float y) const { return minX < x && x < maxX && minY < y && y < maxY; }
};

float AbsHeight(float z, float carZ) {
    const float dz = z - carZ;
    return dz < 0.0f ? -dz : dz;
}

// The corners of a box swept along the relative speed, as 0x421A50 tests them: o, o + edge,
// o + speed, o + edge + speed, joined in that order (two of the four sides are diagonals).
bool SweptEdgeHitsLine(const Vector3& linePoint, const Vector3& lineDir, const Vector3& origin, const Vector3& edge,
                       float relX, float relY) {
    const float ox = origin.x, oy = origin.y;
    const float c1x = edge.x + ox, c1y = oy + edge.y;
    const float c2x = relX + ox, c2y = relY + oy;
    const float c3x = c1x + relX, c3y = c1y + relY;
    const auto test = [&](float x, float y, float dx, float dy) {
        return CarWeave::Test2DLineAgainst2DLine(linePoint.x, linePoint.y, lineDir.x, lineDir.y, x, y, dx, dy);
    };
    return test(ox, oy, c1x - ox, c1y - oy) || test(c1x, c1y, c2x - c1x, c2y - c1y) ||
           test(c2x, c2y, c3x - c2x, c3y - c2y) || test(c3x, c3y, ox - c3x, oy - c3y);
}

}

bool CarWeave::Test2DLineAgainst2DLine(float x1, float y1, float dx1, float dy1, float x2, float y2, float dx2,
                                       float dy2) {
    // 0x4138D0: both ends of each line on opposite sides of (or on) the other line.
    {
        const float a = x2 - x1, b = y2 - y1;
        const float end = (a + dx2) * dy1 - (b + dy2) * dx1;
        const float start = a * dy1 - b * dx1;
        if (start * end > 0.0f) {
            return false;
        }
    }
    const float a = x1 - x2, b = y1 - y2;
    const float end = (a + dx1) * dy2 - (b + dy1) * dx2;
    const float start = a * dy2 - b * dx2;
    return !(start * end > 0.0f);
}

bool CarWeave::TestMovingRects(float angle, const Vector3& p1, const Vector3& v1, const Vector3& p2,
                               const Vector3& v2, const Vector3& p3, const Vector3& v3, const Vector3& p4,
                               const Vector3& v4, float otherSpeedX, float otherSpeedY, float speed,
                               bool carNarrower) {
    // 0x421A50: the other car's speed less the car's along `angle`, over 100 frames (fcos and fsin
    // stay at full width into the products).
    const double wide = static_cast<double>(angle);
    const float alongX = static_cast<float>(std::cos(wide) * static_cast<double>(speed));
    const float alongY = static_cast<float>(std::sin(wide) * static_cast<double>(speed));
    float relX = (otherSpeedX - alongX) * kLookAhead;
    float relY = (otherSpeedY - alongY) * kLookAhead;
    // The narrower box is the one that moves, against the two lines of the other.
    const Vector3* lines[4] = {&p1, &v1, &p2, &v2};
    const Vector3* rects[4] = {&p3, &v3, &p4, &v4};
    if (carNarrower) {
        relX = -relX;
        relY = -relY;
        lines[0] = &p3;
        lines[1] = &v3;
        lines[2] = &p4;
        lines[3] = &v4;
        rects[0] = &p1;
        rects[1] = &v1;
        rects[2] = &p2;
        rects[3] = &v2;
    }
    for (int rect = 0; rect < 2; ++rect) {
        for (int line = 0; line < 2; ++line) {
            if (SweptEdgeHitsLine(*lines[2 * line], *lines[2 * line + 1], *rects[2 * rect], *rects[2 * rect + 1],
                                  relX, relY)) {
                return true;
            }
        }
    }
    return false;
}

void CarWeave::WeaveForOtherCar(const WeaveVehicle& other, const WeaveVehicle& car, const WeaveWorld& world,
                                float& lower, float& upper) {
    // 0x426367: the vehicles a mission leaves alone. (Mission 55's test of a ped in the target car
    // at 0x4263C2 reads an entity type a vehicle list entry never has.)
    if (car.mission == 3 && world.playerVehicle >= 0 && other.id == world.playerVehicle) {
        return;
    }
    if (car.mission == 16 && car.target >= 0 && other.id == car.target) {
        return;
    }
    if (car.mission == 53 && ((car.target >= 0 && other.id == car.target) || other.partOfConvoy)) {
        return;
    }
    // 0x4263EE: an escort (27..32) does not weave around the car it escorts... nor the other way.
    const std::uint8_t m = other.mission;
    if ((m == 29 || m == 30 || m == 32 || m == 31 || m == 27 || m == 28) && other.target == car.id) {
        return;
    }
    const Matrix& cm = car.matrix;
    const Matrix& om = other.matrix;
    const float dx = om.position.x - cm.position.x;
    const float dy = om.position.y - cm.position.y;
    const float ahead = dy * cm.forward.y + dx * cm.forward.x;
    if (ahead < 0.0f) {
        return; // 0x426470: only the cars in front
    }
    const float side = dy * cm.right.y + dx * cm.right.x;
    // The car's front (or back) edge and its side towards the other car, 0.2 m out.
    const Vector3 p1 = TransformPoint(cm, {car.boxMin.x - kBoxMargin,
                                           ahead > 0.0f ? car.boxMax.y + kBoxMargin : car.boxMin.y - kBoxMargin, 0.0f});
    const Vector3 v1 = Multiply3x3(cm, {car.boxMax.x + kBoxMargin - car.boxMin.x - kBoxMargin, 0.0f, 0.0f});
    const Vector3 p2 = TransformPoint(cm, {side > 0.0f ? car.boxMax.x + kBoxMargin : car.boxMin.x - kBoxMargin,
                                           car.boxMin.y - kBoxMargin, 0.0f});
    const Vector3 v2 = Multiply3x3(cm, {0.0f, car.boxMax.y + kBoxMargin - car.boxMin.y - kBoxMargin, 0.0f});
    // The other car's edges towards the car (0x426616).
    const float otherSide = dy * om.right.y + dx * om.right.x;
    const float otherAhead = dy * om.forward.y + dx * om.forward.x;
    const Vector3 p3 = TransformPoint(om, {other.boxMin.x - kBoxMargin,
                                           otherAhead < 0.0f ? other.boxMax.y + kBoxMargin : other.boxMin.y - kBoxMargin,
                                           0.0f});
    const Vector3 v3 = Multiply3x3(om, {other.boxMax.x + kBoxMargin - other.boxMin.x - kBoxMargin, 0.0f, 0.0f});
    const Vector3 p4 = TransformPoint(om, {otherSide < 0.0f ? other.boxMax.x + kBoxMargin : other.boxMin.x - kBoxMargin,
                                           other.boxMin.y - kBoxMargin, 0.0f});
    const Vector3 v4 = Multiply3x3(om, {0.0f, other.boxMax.y + kBoxMargin - other.boxMin.y - kBoxMargin, 0.0f});
    const bool carNarrower = car.boxMax.x < other.boxMax.x;
    const float speed = std::sqrt(car.moveSpeed.x * car.moveSpeed.x + car.moveSpeed.y * car.moveSpeed.y);
    // 0x426851: up to 8 steps of 6 degrees each way while the swept boxes meet; the lower angle
    // wraps at 0, the upper at 2 pi.
    for (std::int32_t tries = 0; tries < 8;) {
        if (!TestMovingRects(lower, p1, v1, p2, v2, p3, v3, p4, v4, other.moveSpeed.x, other.moveSpeed.y, speed,
                             carNarrower)) {
            break;
        }
        ++tries;
        const float turned = lower - kWeaveStep;
        lower = turned < 0.0f ? turned + kTwoPi : turned;
    }
    for (std::int32_t tries = 0; tries < 8;) {
        if (!TestMovingRects(upper, p1, v1, p2, v2, p3, v3, p4, v4, other.moveSpeed.x, other.moveSpeed.y, speed,
                             carNarrower)) {
            break;
        }
        ++tries;
        const float turned = upper + kWeaveStep;
        upper = turned > kTwoPi ? turned - kTwoPi : turned;
    }
}

void CarWeave::WeaveForPed(const WeavePed& ped, const WeaveVehicle& car, const WeaveWorld& world, float& lower,
                           float& upper) {
    // 0x426978: a ramming car runs at the player, mission 55 at its target.
    if (car.mission == 3 && world.playerPed >= 0 && ped.id == world.playerPed) {
        return;
    }
    if (car.mission == 55 && car.target >= 0 && ped.id == car.target) {
        return;
    }
    const float dx = ped.position.x - car.matrix.position.x;
    const float dy = ped.position.y - car.matrix.position.y;
    const float angle = GetATanOfXY(dx, dy); // stored (0x4269FE)
    const float distance = std::sqrt(dy * dy + dx * dx);
    if (distance < 1.0f) {
        return;
    }
    // Half the angle a disc of 1.2 widths + 0.4 m covers at that distance (in radians).
    float half = (car.boxMax.x * kWidthScale + kPedMargin) / distance;
    const float offLower = Abs(WrapAngle(angle - lower));
    half = half * 0.5f;
    if (offLower < half) {
        lower = angle - half;
        while (lower < kMinusPi) {
            lower = lower + kTwoPi;
        }
    }
    const float offUpper = Abs(WrapAngle(angle - upper));
    if (offUpper < half) {
        upper = angle + half;
        while (upper > kPi) {
            upper = upper - kTwoPi;
        }
    }
}

void CarWeave::WeaveForObject(const WeaveObject& object, const WeaveVehicle& car, float& lower, float& upper) {
    // 0x426BC0: where the pole stands in the object's frame (right, forward).
    float right = 0.0f, forward = 0.0f;
    switch (object.model) {
    case WeaveObjectModel::TrafficLights:
        right = Bits(0x403D3F7D); // 2.957
        forward = Bits(0x3E16872B); // 0.147
        break;
    case WeaveObjectModel::SingleStreetLights1:
        right = Bits(0x3F3E76C9); // 0.744
        break;
    case WeaveObjectModel::SingleStreetLights2:
        right = Bits(0x3D3020C5); // 0.043
        break;
    case WeaveObjectModel::SingleStreetLights3:
        right = Bits(0x3F924DD3); // 1.143
        forward = Bits(0x3E147AE1); // 0.145
        break;
    case WeaveObjectModel::DoubleStreetLights:
        forward = Bits(0xBD449BA6); // -0.048
        break;
    case WeaveObjectModel::SwaysInWind:
        break;
    case WeaveObjectModel::Other:
        return;
    }
    const Matrix& om = object.matrix;
    const float x = forward * om.forward.x + right * om.right.x + om.position.x;
    const float y = right * om.right.y + forward * om.forward.y + om.position.y;
    const float dx = x - car.matrix.position.x;
    const float dy = y - car.matrix.position.y;
    // The arc tangent stays at full width: each use rounds once (0x426D64).
    const double angle = GetATanOfXYWide(dx, dy);
    float half = (car.boxMax.x * kWidthScale + kObjectMargin) / std::sqrt(dy * dy + dx * dx);
    const float offLower = Abs(WrapAngle(static_cast<float>(angle - static_cast<double>(lower))));
    half = half * 0.5f;
    if (offLower < half) {
        lower = static_cast<float>(angle - static_cast<double>(half));
        while (lower < kMinusPi) {
            lower = lower + kTwoPi;
        }
    }
    const float offUpper = Abs(WrapAngle(static_cast<float>(angle - static_cast<double>(upper))));
    if (offUpper < half) {
        upper = static_cast<float>(angle + static_cast<double>(half));
        while (upper > kPi) {
            upper = upper - kTwoPi;
        }
    }
}

std::int32_t CarWeave::IgnoredEntity(std::uint8_t mission, std::int32_t target, std::int32_t playerVehicle) {
    switch (mission) {
    case 3:
    case 44:
        return playerVehicle;
    case 16:
    case 53:
    case 55:
        return target;
    default:
        return -1;
    }
}

float CarWeave::FindAngleToWeaveThroughTraffic(const WeaveVehicle& car, std::uint8_t drivingStyle,
                                               std::int32_t ignore, float angleToTarget, float heading, float factor,
                                               const WeaveWorld& world) {
    // 0x4325CB: a box of 12 m (24 m from 0.4 a frame) around the car, times the factor.
    float reach = std::sqrt(car.moveSpeed.x * car.moveSpeed.x + car.moveSpeed.y * car.moveSpeed.y) * kScanSpeedScale +
                  1.0f;
    if (!(reach < kScanMax)) {
        reach = kScanMax;
    }
    reach = reach * factor * kScanScale;
    const Vector3& at = car.matrix.position;
    const ScanBox box{at.x - reach, at.y - reach, reach + at.x, reach + at.y};
    std::int32_t left = Sector(box.minX), bottom = Sector(box.minY);
    std::int32_t right = Sector(box.maxX), top = Sector(box.maxY);
    left = left <= 0 ? 0 : left;
    bottom = bottom <= 0 ? 0 : bottom;
    right = right >= 119 ? 119 : right;
    top = top >= 119 ? 119 : top;

    std::vector<SectorRect> vehicleRects, pedRects, objectRects;
    for (const WeaveVehicle& v : world.vehicles) {
        vehicleRects.push_back(RectOf(v.boundCentre, v.boundRadius));
    }
    for (const WeavePed& p : world.peds) {
        pedRects.push_back(RectOf(p.boundCentre, p.boundRadius));
    }
    for (const WeaveObject& o : world.objects) {
        objectRects.push_back(RectOf(o.boundCentre, o.boundRadius));
    }
    // CWorld::ms_nCurrentScanCode, advanced once (0x432794): each entity is looked at once.
    std::vector<bool> vehicleSeen(world.vehicles.size()), pedSeen(world.peds.size()),
        objectSeen(world.objects.size());

    // WeaveThroughCarsSectorList (0x42D680).
    const auto cars = [&](std::int32_t x, std::int32_t y, float& lower, float& upper) {
        for (std::size_t i = 0; i < world.vehicles.size(); ++i) {
            const WeaveVehicle& other = world.vehicles[i];
            if (!vehicleRects[i].Holds(x, y) || vehicleSeen[i] || !other.usesCollision || other.id == ignore) {
                continue;
            }
            vehicleSeen[i] = true;
            if (!box.Contains(other.boundCentre.x, other.boundCentre.y)) {
                continue;
            }
            if (AbsHeight(other.matrix.position.z, at.z) < kCarHeight && other.id != car.id &&
                !(car.partOfConvoy && other.partOfConvoy)) {
                WeaveForOtherCar(other, car, world, lower, upper);
            }
        }
    };
    // WeaveThroughPedsSectorList (0x42D7E0).
    const auto peds = [&](std::int32_t x, std::int32_t y, float& lower, float& upper) {
        for (std::size_t i = 0; i < world.peds.size(); ++i) {
            const WeavePed& ped = world.peds[i];
            if (!pedRects[i].Holds(x, y) || pedSeen[i] || !ped.usesCollision || ped.id == ignore) {
                continue;
            }
            pedSeen[i] = true;
            if (!box.Contains(ped.position.x, ped.position.y)) {
                continue;
            }
            if (AbsHeight(ped.position.z, at.z) < kPedHeight && ped.contactEntity != car.id &&
                ped.attachedTo != car.id) {
                WeaveForPed(ped, car, world, lower, upper);
            }
        }
    };
    // WeaveThroughObjectsSectorList (0x42D950): upright objects only.
    const auto objects = [&](std::int32_t x, std::int32_t y, float& lower, float& upper) {
        for (std::size_t i = 0; i < world.objects.size(); ++i) {
            const WeaveObject& object = world.objects[i];
            if (!objectRects[i].Holds(x, y) || objectSeen[i] || !object.usesCollision) {
                continue;
            }
            objectSeen[i] = true;
            if (!box.Contains(object.matrix.position.x, object.matrix.position.y)) {
                continue;
            }
            if (AbsHeight(object.matrix.position.z, at.z) < kCarHeight && object.matrix.up.z > kObjectUpright) {
                WeaveForObject(object, car, lower, upper);
            }
        }
    };

    float lower = angleToTarget, upper = angleToTarget;
    float lastLower = kNoAngle, lastUpper = kNoAngle;
    // 0x4327E0: again while an angle changed (the scan code leaves nothing for a second pass).
    while (!(lastLower == lower) || !(lastUpper == upper)) {
        lastUpper = upper;
        lastLower = lower;
        for (std::int32_t y = bottom; y <= top; ++y) {
            for (std::int32_t x = left; x <= right; ++x) {
                const std::int32_t rx = x & 15, ry = y & 15;
                cars(rx, ry, lower, upper);
                if (drivingStyle != 6) {
                    peds(rx, ry, lower, upper);
                }
                objects(rx, ry, lower, upper);
                cars(rx, ry, lower, upper);
            }
        }
    }

    // 0x432922: half way between the heading and the target, then the angle nearer to it.
    float middle = WrapAngle(heading - angleToTarget) * 0.5f + angleToTarget;
    middle = WrapAngle(middle);
    const float offLower = Abs(WrapAngle(lower - middle));
    const float offUpper = Abs(WrapAngle(upper - middle));
    if (offLower > kHalfPi && offUpper > kHalfPi) {
        return middle;
    }
    if (!(Abs(offLower - offUpper) < kChoiceMargin) && offLower < offUpper) {
        return lower;
    }
    return upper;
}

}

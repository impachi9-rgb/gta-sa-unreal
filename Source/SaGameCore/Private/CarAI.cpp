// The steering and speed part of CCarCtrl's cruising AI, read in the gta_sa.exe 1.0 US
// disassembly: SteerAICarWithPhysics (0x437C20) and its mission dispatch (0x436A90),
// SteerAICarWithPhysicsFollowPath (0x434900), FindMaximumSpeedForThisCarInTraffic (0x434400),
// SlowCarDownForCarsSectorList (0x432420), SlowCarDownForOtherCar (0x42D0E0) and
// TestCollisionBetween2MovingRects (0x425B30). FindMaxSteerAngle, FindSpeedMultiplier,
// CTrafficLights and CGeneral::GetATanOfXY follow gta-reversed.
#include "CarAI.h"
#include "CarAIInternal.h"
#include "CarAIMission.h"

#include "CarCtrl.h"
#include "Collision.h"

#include "PlayerControl.h"
#include "VehiclePhysics.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace car_ai_detail {

// CGeneral::GetATanOfXY (0x53CC70): the angle of (x, y) in [0, 2 pi), with the quotients and
// the quadrant sums of the exe. fpatan leaves its result at full width whatever the precision
// control, so a quadrant sum rounds once to float, and the first octant's bare arc tangent comes
// back unrounded: what the caller does next with it (a store or a difference) rounds it. Hence
// the double.
double GetATanOfXYWide(float x, float y) {
    if (x == 0.0f && y == 0.0f) {
        return 0.0;
    }
    const auto arc = [](float ratio) { return std::atan(static_cast<double>(ratio)); };
    const auto rounded = [](double value) { return static_cast<double>(static_cast<float>(value)); };
    const float ax = x < 0.0f ? -x : x, ay = y < 0.0f ? -y : y;
    if (ax < ay) {
        if (y > 0.0f) {
            return rounded(x > 0.0f ? double{kHalfPi} - arc(x / y) : arc(-1.0f / y * x) + double{kHalfPi});
        }
        return rounded(x > 0.0f ? arc(-1.0f / y * x) + double{kThreeHalfPi} : double{kThreeHalfPi} - arc(x / y));
    }
    if (y > 0.0f) {
        return x > 0.0f ? arc(y / x) : rounded(double{kPi} - arc(-1.0f / x * y));
    }
    return rounded(x > 0.0f ? double{kTwoPi} - arc(-1.0f / x * y) : arc(y / x) + double{kPi});
}

// The angle stored to a float.
float GetATanOfXY(float x, float y) { return static_cast<float>(GetATanOfXYWide(x, y)); }

}

using car_ai_detail::GetATanOfXY;
using car_ai_detail::GetATanOfXYWide;
using car_ai_detail::kHalfPi;
using car_ai_detail::kPi;
using car_ai_detail::kThreeHalfPi;
using car_ai_detail::kTwoPi;

namespace {

bool Loaded(const PathFind& paths, NaviAddress address) {
    return address != kNoNavi && (address >> 10) < 64 && paths.Areas()[address >> 10].loaded;
}

bool NodeLoaded(const PathFind& paths, PathNodeAddress address) {
    return address.IsValid() && address.area < 64 && paths.Areas()[address.area].loaded;
}

// The direction of travel along a link: its navigation direction times the car's sign.
Vector3 LinkDirection(const PathNavigationNode& navi, std::int8_t sign) {
    return {static_cast<float>(sign) * (static_cast<float>(navi.direction[0]) * 0.01f),
            static_cast<float>(sign) * (static_cast<float>(navi.direction[1]) * 0.01f), 0.0f};
}

bool IsBike(const CarAIState&) { return false; }

}

unsigned LightForCars1(std::uint32_t timeInMs, bool greenLights) {
    if (greenLights) {
        return 0;
    }
    const std::uint32_t masked = (timeInMs / 2) & 16383;
    return masked < 5000 ? 0 : masked < 6000 ? 1 : 2;
}

unsigned LightForCars2(std::uint32_t timeInMs, bool greenLights) {
    if (greenLights) {
        return 0;
    }
    const std::uint32_t masked = (timeInMs / 2) & 16383;
    return masked < 6000 ? 2 : masked < 11000 ? 0 : masked < 12000 ? 1 : 2;
}

float CarAI::FindMaxSteerAngle(const Vector3& moveSpeed) {
    const float speed = std::sqrt(moveSpeed.x * moveSpeed.x + moveSpeed.y * moveSpeed.y + moveSpeed.z * moveSpeed.z);
    if (speed > 0.7f) {
        return 0.2f;
    }
    const float angle = 0.9f - speed;
    return 0.7f < angle ? 0.7f : angle;
}

float CarAI::FindSpeedMultiplier(float angleChange, float minAngle, float maxAngle, float minMultiplier) {
    float angle = angleChange;
    while (angle < -kPi) {
        angle = angle + kTwoPi;
    }
    while (angle > kPi) {
        angle = angle - kTwoPi;
    }
    if (angle < 0.0f) {
        angle = -angle;
    }
    angle = angle - minAngle;
    if (0.0f > angle) {
        angle = 0.0f;
    }
    const float range = maxAngle - minAngle;
    const float multiplier = 1.0f - angle / range * (1.0f - minMultiplier);
    return angle <= range ? multiplier : minMultiplier;
}

bool CarAI::ShouldCarStopForLight(const PathFind& paths, const CarAIState& car, const AutoPilot& pilot,
                                  std::uint32_t timeInMs, bool greenLights) {
    // Per link: -1 its light is green (the exe returns false at once), 1 the car waits at
    // it, 0 it has no light for this direction or the car is not at the stop line.
    const auto test = [&](NaviAddress address, PathNodeAddress node, std::int8_t sign, float reach, bool needPhysics) {
        const PathNavigationNode* navi = Navigation(paths, address);
        if (!navi || !TrafficLightState(*navi) || (needPhysics && !car.physics)) {
            return 0;
        }
        const bool direction = TrafficLightDirection(*navi);
        if ((direction && navi->attachedTo != node) || (!direction && navi->attachedTo == node)) {
            return 0;
        }
        const bool stop = (TrafficLightState(*navi) == 1 && LightForCars1(timeInMs, greenLights) != 0) ||
                          (TrafficLightState(*navi) == 2 && LightForCars2(timeInMs, greenLights) != 0);
        if (!stop) {
            return -1;
        }
        const float dot = (car.position.x - static_cast<float>(navi->position[0]) * 0.125f) *
                              (static_cast<float>(navi->direction[0]) * 0.01f) +
                          (car.position.y - static_cast<float>(navi->position[1]) * 0.125f) *
                              (static_cast<float>(navi->direction[1]) * 0.01f);
        return (sign == -1 ? dot > 0.0f && dot < reach : dot < 0.0f && dot > -reach) ? 1 : 0;
    };
    for (const int result : {test(pilot.currentNavi, pilot.currentNode, pilot.currentDirection, 12.0f, false),
                             test(pilot.nextNavi, pilot.nextNode, pilot.nextDirection, 12.0f, false),
                             test(pilot.previousNavi, pilot.previousNode, pilot.previousDirection, 6.0f, true)}) {
        if (result != 0) {
            return result > 0;
        }
    }
    return false;
}

float CarAI::TestCollisionBetween2MovingRects(const Vector3& firstPosition, const Vector3& firstForward,
                                              const Vector3& firstBoxMax, const Vector3& secondPosition,
                                              const Vector3& secondForward, const Vector3& secondBoxMin,
                                              const Vector3& secondBoxMax, float relativeX, float relativeY) {
    const float dX = firstPosition.x - secondPosition.x, dY = firstPosition.y - secondPosition.y;
    const float hx = secondBoxMax.x, hy = secondBoxMax.y, ly = -secondBoxMin.y;
    const float ax = firstBoxMax.x, ay = firstBoxMax.y;
    const Vector3& s = firstForward;
    const Vector3& c = secondForward;
    // The relative velocity in the frame of the second car: across and along it.
    const float vS = relativeX * c.y - relativeY * c.x;
    const float vT = relativeX * c.x + relativeY * c.y;
    float best = 1.0f;
    for (int corner = 0; corner < 2; ++corner) {
        // The front corners of the first car (0x425C36, 0x425C0A).
        float px, py;
        if (corner == 0) {
            px = (ay * s.x + ax * s.y) + dX;
            py = (ay * s.y + dY) - ax * s.x;
        } else {
            px = (ay * s.x + dX) - ax * s.y;
            py = (ax * s.x + ay * s.y) + dY;
        }
        // Across the second car: when the corner is within its half width.
        const float S = px * c.y - py * c.x;
        float enterS = 0.0f, exitS = 1.0f;
        if (S > hx) {
            enterS = 1.0f;
            if (vS < 0.0f) {
                const float inverse = 1.0f / vS;
                const float t = -((S - hx) * inverse);
                if (t < 1.0f) {
                    enterS = t;
                    const float out = t - inverse * (hx + hx);
                    exitS = out < 1.0f ? out : 1.0f;
                }
            }
        } else if (-hx <= S) {
            if (vS > 0.0f) {
                exitS = (hx - S) / vS;
            } else if (vS < 0.0f) {
                exitS = -((S + hx) / vS);
            }
        } else {
            enterS = 1.0f;
            if (vS > 0.0f) {
                const float inverse = 1.0f / vS;
                const float t = -((S + hx) * inverse);
                if (t < 1.0f) {
                    enterS = t;
                    const float out = inverse * (hx + hx) + t;
                    exitS = out < 1.0f ? out : 1.0f;
                }
            }
        }
        // Along it: between its rear and its front.
        const float T = py * c.y + px * c.x;
        float enterT = 0.0f, exitT = 1.0f;
        if (T > hy) {
            enterT = 1.0f;
            if (vT < 0.0f) {
                const float inverse = 1.0f / vT;
                const float t = -((T - hy) * inverse);
                if (t < 1.0f) {
                    enterT = t;
                    const float out = t - (ly + hy) * inverse;
                    if (out < 1.0f) {
                        exitT = out;
                    }
                }
            }
        } else if (-ly <= T) {
            if (vT > 0.0f) {
                exitT = (hy - T) / vT;
            } else if (vT < 0.0f) {
                exitT = -((T + ly) / vT);
            }
        } else {
            enterT = 1.0f;
            if (vT > 0.0f) {
                const float inverse = 1.0f / vT;
                const float t = -((T + ly) * inverse);
                if (t < 1.0f) {
                    enterT = t;
                    const float out = (ly + hy) * inverse + t;
                    if (out < 1.0f) {
                        exitT = out;
                    }
                }
            }
        }
        const float enter = enterS > enterT ? enterS : enterT;
        if (enter < exitS && enter < exitT && !(best < enter)) {
            best = enter;
        }
    }
    return best;
}

float CarAI::TestCollisionBetween2MovingRectsOnlyFrontBumper(const Vector3& firstPosition, const Vector3& firstForward,
                                                             const Vector3& firstBoxMin, const Vector3& firstBoxMax,
                                                             const Vector3& secondPosition,
                                                             const Vector3& secondForward, const Vector3& secondBoxMax,
                                                             float relativeX, float relativeY) {
    const float ax = firstBoxMax.x, ay = firstBoxMax.y, al = -firstBoxMin.y;
    const float bx = secondBoxMax.x, by = secondBoxMax.y;
    const Vector3& s = firstForward;
    const Vector3& c = secondForward;
    // The ends of the front bumper of the second car.
    const float p1x = (by * c.x + bx * c.y) + secondPosition.x;
    const float p1y = (by * c.y + secondPosition.y) - bx * c.x;
    const float p2x = (by * c.x + secondPosition.x) - bx * c.y;
    const float p2y = secondPosition.y + (bx * c.x + by * c.y);
    float best = 1.0f;
    for (int corner = 0; corner < 4; ++corner) {
        // The corners of the first car: front right, front left, rear right, rear left
        // (the jump table 0x426210).
        float x, y;
        switch (corner) {
        case 0:
            x = (ax * s.y + ay * s.x) + firstPosition.x;
            y = (ay * s.y + firstPosition.y) - ax * s.x;
            break;
        case 1:
            x = (ay * s.x + firstPosition.x) - ax * s.y;
            y = (ay * s.y + ax * s.x) + firstPosition.y;
            break;
        case 2:
            x = (firstPosition.x - al * s.x) + ax * s.y;
            y = (firstPosition.y - al * s.y) - ax * s.x;
            break;
        default:
            x = (firstPosition.x - al * s.x) - ax * s.y;
            y = (firstPosition.y - al * s.y) + ax * s.x;
            break;
        }
        const float x2 = x + relativeX, y2 = y + relativeY;
        // How far ahead of the bumper line the corner is now and a second on.
        const float now = (y - p1y) * c.y + (x - p1x) * c.x;
        const float then = (y2 - p1y) * c.y + (x2 - p1x) * c.x;
        if (!(now > 0.0f) || !(then < 0.0f)) {
            continue;
        }
        // Its path passes between the ends of the bumper.
        const float left = (p2x - x) * relativeY - (p2y - y) * relativeX;
        const float right = (p1x - x) * relativeY - (p1y - y) * relativeX;
        if (!(left * right < 0.0f)) {
            continue;
        }
        const float t = now / (now - then);
        if (!(best < t)) {
            best = t;
        }
    }
    return best;
}

void CarAI::SlowCarDownForOtherCar(const TrafficCar& other, const CarAIState& car, AutoPilot& pilot,
                                   float& maxSpeed, float cruise, std::uint32_t timeInMs) {
    float fx = car.forward.x, fy = car.forward.y;
    const float length = std::sqrt(fy * fy + fx * fx);
    if (length != 0.0f) {
        const float inverse = 1.0f / length;
        fx = inverse * fx;
        fy = inverse * fy;
    } else {
        fx = 1.0f;
    }
    // Only cars ahead.
    if ((other.position.y - car.position.y) * fy + (other.position.x - car.position.x) * fx < 0.0f) {
        return;
    }
    const float otherX = other.moveSpeed.x * 60.0f, otherY = other.moveSpeed.y * 60.0f;
    const float ownX = fx * cruise, ownY = fy * cruise;
    float ox = other.forward.x, oy = other.forward.y;
    const float otherLength = std::sqrt(oy * oy + ox * ox);
    if (otherLength != 0.0f) {
        const float inverse = 1.0f / otherLength;
        ox = ox * inverse;
        oy = inverse * oy;
    } else {
        ox = 1.0f;
    }
    const float relativeX = otherX - ownX;
    const float relativeY = otherY - ownY;
    // A corner of the other car comes through this car's front bumper (0x425F70), or a front
    // corner of this car enters the other's box (0x425B30).
    const float first = TestCollisionBetween2MovingRectsOnlyFrontBumper(other.position, {ox, oy, 0.f}, other.boxMin,
                                                                        other.boxMax, car.position, {fx, fy, 0.f},
                                                                        car.boxMax, relativeX, relativeY);
    const float second = TestCollisionBetween2MovingRects(car.position, {fx, fy, 0.f}, car.boxMax, other.position,
                                                          {ox, oy, 0.f}, other.boxMin, other.boxMax, -relativeX,
                                                          -relativeY);
    const float time = first < second ? first : second;
    if (time < 0.0f) {
        return;
    }
    // What the nose-to-nose rule below compares with 0.5: the time, or, once the limit came
    // from the scaled time, that scale (the exe keeps both in one stack slot, 0x42D3BF).
    float gate = time;
    if (time < 1.5f) {
        // 0x42D31E: the car notes whom it slows down for (CAutoPilot +0x420, not ported) and
        // that it may honk at a car (+0x3DB bit 0, CarHorn::PlayHornIfNecessary).
        pilot.honkAtCar = true;
        const float inverse = 1.0f / cruise;
        if (time < inverse) {
            maxSpeed = 0.0f;
        } else if (time < 3.0f * inverse) {
            if (!(maxSpeed < 1.0f)) {
                maxSpeed = 1.0f;
            }
        } else {
            float scale = (time - 0.2f) * std::bit_cast<float>(0x3F44EC4Fu);
            if (0.0f > scale) {
                scale = 0.0f;
            }
            gate = scale;
            const float limited = scale * cruise;
            if (limited <= maxSpeed) {
                maxSpeed = limited;
            }
        }
    }
    // Two vehicles that have both stood for 15 s (CAutoPilot +0x3B0, UpdateCarAI) nose to nose:
    // the one at the lower address avoids the other for 1 s.
    if (gate < 0.5f && other.isVehicle && timeInMs - pilot.timeSwitchedToRealPhysics > 15000 &&
        timeInMs - other.timeSwitchedToRealPhysics > 15000) {
        const float facing = other.forward.y * car.forward.y + other.forward.x * car.forward.x;
        if (!other.playerVehicle && facing < -0.5f && car.id < other.id) {
            // 0x42D498: it keeps at least a fifth of its cruise speed to get round.
            const float creep = cruise * 0.2f;
            if (!(creep < maxSpeed)) {
                maxSpeed = creep;
            }
            // 0x42D4B5: a car on rails (status STATUS_SIMPLE) goes under real physics first.
            if (pilot.onRails) {
                SwitchVehicleToRealPhysics(pilot, timeInMs);
            }
            pilot.drivingStyle = DrivingStyle::AvoidCars;
            pilot.tempActionTime = timeInMs + 1000;
        }
    }
}

float CarAI::FindMaximumSpeedForThisCarInTraffic(const CarAIState& car, AutoPilot& pilot, const CarAIInputs& in) {
    const float cruise = static_cast<float>(pilot.cruiseSpeed) * pilot.speedMultiplier;
    if (pilot.drivingStyle == DrivingStyle::AvoidCars || pilot.drivingStyle == DrivingStyle::PloughThrough ||
        pilot.drivingStyle == DrivingStyle::AvoidCarsObeyLights) {
        return cruise;
    }
    float maxSpeed = cruise;
    const float minX = car.position.x - 14.0f, maxX = car.position.x + 14.0f;
    const float minY = car.position.y - 14.0f, maxY = car.position.y + 14.0f;
    if (pilot.drivingStyle != DrivingStyle::AvoidCarsStopForPedsObeyLights) {
        // SlowCarDownForCarsSectorList over the vehicles of the box.
        float fx = car.forward.x, fy = car.forward.y;
        for (const TrafficCar& other : in.cars) {
            if (other.id == car.id || !other.usesCollision) {
                continue;
            }
            const Vector3 centre = other.boundCentre ? *other.boundCentre : Vector3{
                                 other.position.x + other.forward.x * 0.5f * (other.boxMin.y + other.boxMax.y),
                                 other.position.y + other.forward.y * 0.5f * (other.boxMin.y + other.boxMax.y),
                                 other.position.z + 0.5f * (other.boxMin.z + other.boxMax.z)};
            if (!(centre.x > minX && centre.x < maxX && centre.y > minY && centre.y < maxY)) {
                continue;
            }
            if (!(std::abs(centre.z - car.position.z) < 10.0f)) {
                continue;
            }
            // CCollision::DistAlongLine2D: how far ahead, then the height there.
            const float along = (centre.x - car.position.x) * fx + (centre.y - car.position.y) * fy;
            if (std::abs(centre.z - (along * car.forward.z + car.position.z)) < 3.0f) {
                SlowCarDownForOtherCar(other, car, pilot, maxSpeed, cruise, in.timeInMs);
            }
        }
    }
    // SlowCarDownForPedsSectorList (0x425440): a ped in the lane ahead within 13 m slows the
    // car linearly to a stop; the executable's tests of ped type and state are not ported.
    for (const TrafficPed& ped : in.peds) {
        if (!(ped.position.x > minX && ped.position.x < maxX && ped.position.y > minY && ped.position.y < maxY)) {
            continue;
        }
        const float ahead = (ped.position.x - car.position.x) * car.forward.x + (ped.position.y - car.position.y) * car.forward.y;
        const float side = (ped.position.x - car.position.x) * car.forward.y - (ped.position.y - car.position.y) * car.forward.x;
        if (std::abs(ped.position.z - car.position.z) < 3.0f && ahead > car.boxMax.y && std::abs(side) < car.boxMax.x + 0.5f) {
            const float scale = std::clamp((ahead - car.boxMax.y - 1.0f) * 0.0769231f, 0.0f, 1.0f);
            maxSpeed = std::min(maxSpeed, scale * cruise);
            // 0x4258C6: it may honk at the ped (+0x3DB bit 1).
            pilot.honkAtPed = true;
        }
    }
    if (pilot.drivingStyle == DrivingStyle::StopForCars || pilot.drivingStyle == DrivingStyle::StopForCarsIgnoreLights) {
        return maxSpeed;
    }
    return (cruise + maxSpeed) * 0.5f;
}

CarAIControls CarAI::SteerAICarWithPhysicsFollowPath(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                                     const CarAIInputs& in, CrtRandom& random) {
    CarAIControls out;
    // CCarCtrl::StopCarIfNodesAreInvalid and the function's own test of the two links (0x43497F).
    if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi) || !NodeLoaded(paths, pilot.currentNode) ||
        !NodeLoaded(paths, pilot.nextNode)) {
        out.brakePedal = 1.0f;
        return out;
    }
    float fx = car.forward.x, fy = car.forward.y;
    const float forwardLength = std::sqrt(fy * fy + fx * fx);
    if (forwardLength != 0.0f) {
        const float inverse = 1.0f / forwardLength;
        fx = inverse * fx;
        fy = inverse * fy;
    } else {
        fx = 1.0f;
    }
    const bool bike = IsBike(car);
    const auto direction = [&paths](NaviAddress address, std::int8_t sign) {
        return LinkDirection(*Navigation(paths, address), sign);
    };
    const auto laneOffset = [&paths](NaviAddress address, std::int8_t lane) {
        return (OneWayLaneOffset(*Navigation(paths, address)) + static_cast<float>(lane)) * 5.4f;
    };
    const auto naviX = [&paths](NaviAddress address) {
        return static_cast<float>(Navigation(paths, address)->position[0]) * 0.125f;
    };
    const auto naviY = [&paths](NaviAddress address) {
        return static_cast<float>(Navigation(paths, address)->position[1]) * 0.125f;
    };
    Vector3 currentDirection = direction(pilot.currentNavi, pilot.currentDirection);
    Vector3 nextDirection = direction(pilot.nextNavi, pilot.nextDirection);
    float currentOffset = laneOffset(pilot.currentNavi, pilot.currentLane);
    float nextOffset = laneOffset(pilot.nextNavi, pilot.nextLane);
    if (bike) {
        currentOffset = currentOffset + 1.458f;
        nextOffset = nextOffset + 1.458f;
    }
    // The lane points of the two links and the car against the first.
    const float currentX = naviX(pilot.currentNavi) + currentOffset * currentDirection.y;
    const float currentY = naviY(pilot.currentNavi) - currentOffset * currentDirection.x;
    const float nextX = naviX(pilot.nextNavi) + nextOffset * nextDirection.y;
    const float nextY = naviY(pilot.nextNavi) - nextOffset * nextDirection.x;
    const float dx = car.position.x - currentX, dy = car.position.y - currentY;
    float distance = std::sqrt(dy * dy + dx * dx);
    const float sx = nextX - currentX, sy = nextY - currentY;
    const float segment = std::sqrt(sy * sy + sx * sx);
    const float dot = sy * dy + sx * dx;
    bool advance = distance < 5.0f || (dot > 0.0f && distance < 8.0f);
    if (!advance) {
        advance = dot / (segment * distance) > 0.7f || pilot.nextNavi == pilot.currentNavi;
    }
    if (advance) {
        // PickNextNodeAccordingStrategy (0x432B10): at the end of a mission's route the car
        // heads straight for its destination (CarAIMission.h).
        if (const std::optional<CarAIControls> end = CarAIMission::PickNextNodeAccordingStrategy(paths, car, pilot, in, random)) {
            return *end;
        }
        if (!Loaded(paths, pilot.currentNavi) || !Loaded(paths, pilot.nextNavi)) {
            out.brakePedal = 1.0f;
            return out;
        }
        // 0x434EB0: the distance to the new link's lane point, with the lane still laid across
        // the direction of the link just left, and without the bicycle's extra offset.
        currentOffset = laneOffset(pilot.currentNavi, pilot.currentLane);
        const float ddx = naviX(pilot.currentNavi) + currentOffset * currentDirection.y - car.position.x;
        const float ddy = naviY(pilot.currentNavi) - currentOffset * currentDirection.x - car.position.y;
        distance = std::sqrt(ddy * ddy + ddx * ddx);
        currentDirection = direction(pilot.currentNavi, pilot.currentDirection);
        nextDirection = direction(pilot.nextNavi, pilot.nextDirection);
    }
    // The point steered at: the lane point, pulled back along the lane by 0.35 x the distance
    // to it within 40 m.
    const float laneX = naviX(pilot.currentNavi) + currentOffset * currentDirection.y;
    const float laneY = naviY(pilot.currentNavi) - currentOffset * currentDirection.x;
    float targetX = laneX - distance * currentDirection.x * 0.35f;
    float targetY = laneY - distance * currentDirection.y * 0.35f;
    if (distance > 40.0f) {
        targetX = laneX;
        targetY = laneY;
    }
    const float angleToTarget = GetATanOfXY(targetX - car.position.x, targetY - car.position.y);
    const float heading = GetATanOfXY(fx, fy);
    // FindAngleToWeaveThroughTraffic (0x4325C0; styles 2, 5, 6) is not ported: those styles steer
    // straight at the lane.
    float steer = angleToTarget - heading;
    while (steer < -kPi) {
        steer = steer + kTwoPi;
    }
    while (steer > kPi) {
        steer = steer - kTwoPi;
    }
    const float maxSteer = FindMaxSteerAngle(car.moveSpeed);
    if (steer < -maxSteer) {
        steer = -maxSteer;
    }
    if (steer > maxSteer) {
        steer = maxSteer;
    }
    const float speed = (car.moveSpeed.z * car.forward.z + car.moveSpeed.y * car.forward.y +
                         car.moveSpeed.x * car.forward.x) * 60.0f;
    const auto style = pilot.drivingStyle;
    float traffic = 1.0f;
    if (style == DrivingStyle::StopForCars || style == DrivingStyle::SlowDownForCars ||
        style == DrivingStyle::StopForCarsIgnoreLights || style == DrivingStyle::AvoidCarsStopForPedsObeyLights) {
        traffic = FindMaximumSpeedForThisCarInTraffic(car, pilot, in) / static_cast<float>(pilot.cruiseSpeed);
    }
    if ((style == DrivingStyle::StopForCars || style == DrivingStyle::SlowDownForCars ||
         style == DrivingStyle::AvoidCarsObeyLights || style == DrivingStyle::AvoidCarsStopForPedsObeyLights) &&
        ShouldCarStopForLight(paths, car, pilot, in.timeInMs, in.greenLights)) {
        // CCarAI::CarHasReasonToStop.
        pilot.timeToStartMission = in.timeInMs;
        traffic = 0.0f;
    }
    // CTrafficLights::ShouldCarStopForBridge (0x49D420) is not ported.
    // Slower into the bend: the angle to the lane point (0x43539B, never with the bicycle's
    // offset) and the turn between the links.
    const float pointOffset = laneOffset(pilot.currentNavi, pilot.currentLane);
    const float pointX = naviX(pilot.currentNavi) + pointOffset * currentDirection.y - car.position.x;
    const float pointY = naviY(pilot.currentNavi) - pointOffset * currentDirection.x - car.position.y;
    // 0x435457 and 0x43549E take the differences straight from the angle on the x87 stack.
    const float toPoint = FindSpeedMultiplier(static_cast<float>(GetATanOfXYWide(pointX, pointY) - double{heading}), 0.4f,
                                              1.2f, 0.4f);
    const float currentAngle = GetATanOfXY(currentDirection.x, currentDirection.y);
    const float bend = FindSpeedMultiplier(
        static_cast<float>(double{currentAngle} - GetATanOfXYWide(nextDirection.x, nextDirection.y)), 0.1f, 1.2f, 0.4f);
    float blend = 1.0f;
    if (!(distance > 40.0f) && pilot.cruiseSpeed >= 12) {
        blend = 1.0f - (1.0f - distance * 0.025f) * (1.0f - bend);
    }
    float factor = toPoint < blend ? toPoint : blend;
    if (!(factor < traffic)) {
        factor = traffic;
    }
    const float wanted = static_cast<float>(pilot.cruiseSpeed) * factor;
    const float difference = wanted - speed;
    if (wanted < 0.05f && difference < 0.03f) {
        out.brakePedal = 1.0f;
        out.gasPedal = 0.0f;
    } else if (difference > 0.0f) {
        const float gas = difference * (speed < 2.0f ? 0.25f : 0.125f);
        out.gasPedal = 1.0f < gas ? 1.0f : gas;
    } else {
        const float brake = difference * std::bit_cast<float>(0xBDAAAAABu);
        out.gasPedal = 0.0f;
        out.brakePedal = 0.5f < brake ? 0.5f : brake;
    }
    out.steerAngle = steer;
    return out;
}

void CarAI::SwitchVehicleToRealPhysics(AutoPilot& pilot, std::uint32_t timeInMs) {
    pilot.onRails = false;
    pilot.tempAction = 0;
    pilot.timeToStartMission = timeInMs + 2000;
    pilot.timeSwitchedToRealPhysics = timeInMs;
}

TrafficCar TrafficCarFromVehicle(const VehiclePhysicsState& state, std::int32_t id, std::uint32_t lastMoved,
                                 bool playerVehicle) {
    TrafficCar out;
    out.id = id;
    out.position = state.matrix.position;
    out.forward = state.matrix.forward;
    out.moveSpeed = state.moveSpeed;
    out.boxMin = state.collision.boxMin;
    out.boxMax = state.collision.boxMax;
    out.usesCollision = (state.entityFlags & VehicleEntityFlag::kUsesCollision) != 0;
    out.isVehicle = true;
    out.timeSwitchedToRealPhysics = lastMoved;
    out.playerVehicle = playerVehicle;
    out.boundCentre = TransformPoint(state.matrix, state.collision.sphereCentre);
    return out;
}

void NoteVehicleProgress(const Vector3& moveSpeed, std::uint32_t& lastMoved, std::uint32_t timeInMs) {
    if (moveSpeed.y * moveSpeed.y + moveSpeed.x * moveSpeed.x > 0.0025f) {
        lastMoved = timeInMs;
    }
}

void CarAI::UpdateCarAI(const CarAIState& car, AutoPilot& pilot, std::uint32_t timeInMs) {
    if (car.moveSpeed.y * car.moveSpeed.y + car.moveSpeed.x * car.moveSpeed.x > 0.0025f) {
        pilot.timeSwitchedToRealPhysics = timeInMs;
        pilot.timeToStartMission = timeInMs;
    }
}

CarAIControls CarAI::SteerAICarWithPhysics(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                           const CarAIInputs& in, CrtRandom& random) {
    CarAIControls out;
    CarAIMission::ClearMissionWithoutTarget(pilot, in);
    if (pilot.tempAction == 1) {
        // TEMPACT_WAIT: held on the brake until the time runs out.
        out.brakePedal = 0.2f;
        if (in.timeInMs > pilot.tempActionTime) {
            pilot.tempAction = 0;
            pilot.timeToStartMission = in.timeInMs;
            pilot.timeSwitchedToRealPhysics = in.timeInMs;
        }
        return out;
    }
    if (pilot.tempAction == 6) {
        // TEMPACT_HANDBRAKESTRAIGHT (0x437C20, case 6), set when the driver dies
        // (CTaskComplexDieInCar::PreparePedVehicleForPedDeath): no gas, no brake, the wheel
        // straight and the handbrake on until the time is past.
        out.steerAngle = 0.0f;
        out.gasPedal = 0.0f;
        out.brakePedal = 0.0f;
        out.handbrake = true;
        if (in.timeInMs > pilot.tempActionTime) {
            pilot.tempAction = 0;
        }
        return out;
    }
    if (pilot.drivingStyle == DrivingStyle::AvoidCars && pilot.tempActionTime && in.timeInMs > pilot.tempActionTime) {
        // The 1 s of avoiding SlowCarDownForOtherCar set is over.
        pilot.drivingStyle = DrivingStyle::StopForCars;
        pilot.tempActionTime = 0;
    }
    switch (pilot.mission) {
    case 1: case 2: case 4: case 8:
        return SteerAICarWithPhysicsFollowPath(paths, car, pilot, in, random);
    default:
        // The missions of CCarCtrl::SteerAICarWithPhysics_OnlyMission (0x436A90) a script gives.
        return CarAIMission::SteerAICarWithPhysicsOnlyMission(paths, car, pilot, in, random);
    }
}

}

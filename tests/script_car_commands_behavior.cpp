#include "ScriptCarCommands.h"

#include <bit>
#include <cmath>
#include <cstdio>

// SET_CAR_FORWARD_SPEED and FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION on a vehicle's physics
// (ScriptCarCommands.h): the values the cases 0x48B900 and 0x48DC3F write.
namespace {

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

}

int main() {
    sa::VehiclePhysicsState car;
    car.matrix.forward = {0.6f, 0.8f, 0.0f};
    sa::scriptcar::SetForwardSpeed(car, 20.0f);
    const float scaled = 20.0f * std::bit_cast<float>(0x3C888889u);
    Check(car.moveSpeed.x == 0.6f * scaled && car.moveSpeed.y == 0.8f * scaled && car.moveSpeed.z == 0.0f,
          "forward speed is forward * (speed / 60)");
    Check(car.heli.rotorSpeed == 0.0f, "an automobile's rotor speed stays");
    car.kind = sa::VehicleKind::Heli;
    sa::scriptcar::SetForwardSpeed(car, 0.0f);
    Check(car.heli.rotorSpeed == std::bit_cast<float>(0x3E6147AEu), "a helicopter's rotor speed is 0.22");
    Check(car.moveSpeed.x == 0.0f && car.moveSpeed.y == 0.0f, "speed 0 stops it");

    car.physicalFlags = sa::VehiclePhysicalFlag::kApplyGravity;
    car.fakePhysics = 3;
    Check(sa::scriptcar::FreezePosition(car, true, true), "a mission script's freeze waits for collision");
    Check(car.physicalFlags == (sa::VehiclePhysicalFlag::kApplyGravity | 0x2004u), "freeze sets 0x2004");
    Check(car.fakePhysics == 3, "freeze keeps m_nFakePhysics");
    Check(!sa::scriptcar::FreezePosition(car, true, false), "another script's freeze does not");
    Check(!sa::scriptcar::FreezePosition(car, false, true), "unfreeze never waits");
    Check(car.physicalFlags == sa::VehiclePhysicalFlag::kApplyGravity, "unfreeze clears 0x2004 only");
    Check(car.fakePhysics == 0, "unfreeze clears m_nFakePhysics");

    // CAutomobile::PlaceOnRoadProperly on a road rising 0.1 per metre of y, the car above it
    // facing +y: both ends find the road below, the matrix follows the slope.
    sa::VehiclePhysicsState auto1;
    auto1.collision.lines.resize(4);
    auto1.collision.lines[0].start.y = 1.5f;
    auto1.collision.lines[3].start.y = -1.3f;
    auto1.frontHeightAboveRoad = 0.5f;
    auto1.rearHeightAboveRoad = 0.4f;
    auto1.matrix.right = {1.0f, 0.0f, 0.0f};
    auto1.matrix.forward = {0.0f, 1.0f, 0.0f};
    auto1.matrix.up = {0.0f, 0.0f, 1.0f};
    auto1.moveSpeed = {1.0f, 2.0f, 3.0f};
    auto1.turnSpeed = {0.1f, 0.2f, 0.3f};
    auto1.wheelsSuspensionCompression = {0.5f, 0.5f, 0.5f, 0.5f};
    auto1.wheelRotation = {1.0f, 1.0f, 1.0f, 1.0f};
    sa::scriptcar::TeleportAutomobile(auto1, {0.0f, 10.0f, 3.0f});
    Check(auto1.matrix.position.y == 10.0f && auto1.moveSpeed.y == 0.0f && auto1.turnSpeed.z == 0.0f,
          "teleport moves the car and clears its speeds");
    Check(auto1.wheelsSuspensionCompression[2] == 1.0f && auto1.wheelRotation[1] == 0.0f, "teleport resets the suspension");
    int lines = 0;
    const auto slope = [&](const sa::Vector3& origin, float toZ, float& hitZ, std::uint8_t& lighting) {
        ++lines;
        const float ground = 0.1f * origin.y;
        const bool between = (ground - origin.z) * (ground - toZ) <= 0.0f;
        if (between) {
            hitZ = ground;
            lighting = 7;
        }
        return between;
    };
    const sa::scriptcar::PlaceOnRoadResult placed = sa::scriptcar::PlaceAutomobileOnRoadProperly(auto1, slope);
    Check(lines == 4, "two lines at each end");
    Check(placed.frontFound && placed.rearFound && placed.frontLighting == 7, "both ends on the road");
    const float frontZ = 0.1f * 11.5f + 0.5f, rearZ = 0.1f * 8.7f + 0.4f;
    const float expectZ = (frontZ * 1.3f + rearZ * 1.5f) * (1.0f / 2.8f);
    Check(std::fabs(auto1.matrix.position.z - expectZ) < 1e-5f, "the centre between the two ends");
    Check(auto1.matrix.forward.z > 0.13f && auto1.matrix.forward.z < 0.14f, "the forward axis follows the slope");
    Check(std::fabs(auto1.matrix.up.y + auto1.matrix.forward.z) < 1e-5f && auto1.matrix.up.z > 0.99f, "up is right x forward");
    // No road within 5 m: the ends keep the car's height.
    sa::VehiclePhysicsState auto2 = auto1;
    auto2.matrix.forward = {0.0f, 1.0f, 0.0f};
    auto2.matrix.position = {0.0f, 0.0f, 100.0f};
    const auto none = [](const sa::Vector3&, float, float&, std::uint8_t&) { return false; };
    const sa::scriptcar::PlaceOnRoadResult missed = sa::scriptcar::PlaceAutomobileOnRoadProperly(auto2, none);
    Check(!missed.frontFound && !missed.rearFound, "nothing found");
    Check(std::fabs(auto2.matrix.position.z - (100.0f + (0.5f * 1.3f + 0.4f * 1.5f) / 2.8f)) < 1e-4f,
          "the heights above the road are added to the car's own height");
    // The nearer of an up and a down hit: a roof 2 m up and a road 3 m down, the roof wins.
    sa::VehiclePhysicsState auto3 = auto2;
    auto3.matrix.forward = {0.0f, 1.0f, 0.0f};
    auto3.matrix.position = {0.0f, 0.0f, 10.0f};
    const auto roof = [](const sa::Vector3& origin, float toZ, float& hitZ, std::uint8_t&) {
        hitZ = toZ > origin.z ? origin.z + 2.0f : origin.z - 3.0f;
        return true;
    };
    sa::scriptcar::PlaceAutomobileOnRoadProperly(auto3, roof);
    Check(std::fabs(auto3.matrix.position.z - (12.0f + (0.5f * 1.3f + 0.4f * 1.5f) / 2.8f)) < 1e-4f, "the nearer hit wins");

    // TURN_CAR_TO_FACE_COORD: a car at the origin facing a point due north (+y) gets heading 0
    // (forward = (-sin h, cos h)); due west (-x) gets pi/2.
    const float north = sa::scriptcar::TurnToFaceCoordHeading({0.0f, 0.0f, 0.0f}, 0.0f, 10.0f);
    const float west = sa::scriptcar::TurnToFaceCoordHeading({0.0f, 0.0f, 0.0f}, -10.0f, 0.0f);
    Check(std::fabs(north) < 1e-5f || std::fabs(north - 6.2831855f) < 1e-5f, "facing north: heading 0");
    Check(std::fabs(west - 1.5707964f) < 1e-5f, "facing west: heading pi/2");

    if (failures == 0) {
        std::printf("script car commands: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}

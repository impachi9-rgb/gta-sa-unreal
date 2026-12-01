// Tyres a bullet bursts (CarTyres.h). The functions are read from gta_sa.exe 1.0 US; the
// addresses are next to each one. docs/notes/car-tyres.ru.md.
#include "CarTyres.h"

#include "VehiclePhysicsInternal.h"
#include "Weather.h"

#include <cmath>

namespace sa {
namespace {

constexpr float kRandToFloat = 3.0518509e-05f;   // 0x858C7C (0x38000100): 1 / 32767
constexpr float kRandToUnit16 = 3.0517578e-05f;  // 0x858B14: 1 / 32768
constexpr std::uint8_t kSurfaceRubber = 0x43;    // SURFACE_RUBBER

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90): rand() * (1 / 32767) times
// (b - a), plus a.
float RandomRange(CrtRandom& random, float a, float b) {
    const float unit = static_cast<float>(random.Next()) * kRandToFloat;
    return unit * (b - a) + a;
}

// CColSphere::Set (0x40FD10).
ColSphere WheelSphere(float radius, const Vector3& centre, std::uint8_t piece) {
    ColSphere sphere;
    sphere.centre = centre;
    sphere.radius = radius;
    sphere.surface.material = kSurfaceRubber;
    sphere.surface.flag = piece;
    sphere.surface.brightness = 0xFF;
    return sphere;
}

}  // namespace

bool SetUpWheelColModel(const ColModel& carCollision, const WheelColSetup& setup, ColModel& out) {
    // 0x6A30A2: MODEL_TRACTOR, MODEL_COMBINE, MODEL_KART.
    if (setup.modelId == 0x213 || setup.modelId == 0x214 || setup.modelId == 0x23B) {
        return false;
    }
    out = ColModel{};
    out.boxMin = carCollision.boxMin;
    out.boxMax = carCollision.boxMax;
    out.sphereCentre = carCollision.sphereCentre;
    out.sphereRadius = carCollision.sphereRadius;
    const float front = setup.wheelSizeFront * 0.5f;  // * 0x858B8C (0.5)
    const float rear = setup.wheelSizeRear * 0.5f;
    out.spheres.push_back(WheelSphere(front, setup.leftFront, car_piece::WheelLf));
    out.spheres.push_back(WheelSphere(rear, setup.leftBack, car_piece::WheelRl));
    out.spheres.push_back(WheelSphere(front, setup.rightFront, car_piece::WheelRf));
    out.spheres.push_back(WheelSphere(rear, setup.rightBack, car_piece::WheelRr));
    if (setup.hasMiddle) {
        // 0x6A31F0: the middle wheels count as the rear ones.
        out.spheres.push_back(WheelSphere(rear, setup.leftMiddle, car_piece::WheelRl));
        out.spheres.push_back(WheelSphere(rear, setup.rightMiddle, car_piece::WheelRr));
    }
    return true;
}

bool ProcessVehicleLineOfSight(const LineSegment& line, const Matrix& matrix, ColModel& body, bool usesCollision,
                               ColModel* wheels, ColPoint& point, float& touch, bool shootThroughCheck,
                               const SurfaceFilters* surfaces) {
    // 0x566FE0: an entity that does not use collision is passed over (bIncludeDeadPeds and
    // bIncludeBikers only apply to a ped list).
    if (!usesCollision) {
        return false;
    }
    // 0x567000: the tyres start from the touch the list had before this vehicle.
    float wheelTouch = touch;
    bool hit = ProcessLineOfSight(line, matrix, body, point, touch, false, shootThroughCheck, surfaces);
    if (!wheels) {
        return hit;
    }
    // 0x5672DC: the wheels are never see-through checked.
    ColPoint wheelPoint;
    if (!ProcessLineOfSight(line, matrix, *wheels, wheelPoint, wheelTouch, false, shootThroughCheck, surfaces)) {
        return hit;
    }
    // 0x5672EC: a wheel nearer than the body (or the nearest so far) wins.
    if (wheelTouch < touch) {
        touch = wheelTouch;
        point = wheelPoint;
        return true;
    }
    // 0x567351: further away, it wins when the line runs across the car from the far side
    // (its direction and the wheel's offset on opposite sides of the right axis) ...
    const float dx = line.end.x - line.start.x;
    const float dy = line.end.y - line.start.y;
    const float dz = line.end.z - line.start.z;
    const float lineRight = dy * matrix.right.y + dz * matrix.right.z + dx * matrix.right.x;
    const float px = wheelPoint.point.x - matrix.position.x;
    const float py = wheelPoint.point.y - matrix.position.y;
    const float pz = wheelPoint.point.z - matrix.position.z;
    const float wheelRight = py * matrix.right.y + pz * matrix.right.z + px * matrix.right.x;
    const bool across = (lineRight < 0.0f && wheelRight > 0.0f) || (lineRight > 0.0f && wheelRight < 0.0f);
    if (!across) {
        return hit;
    }
    // 0x56740E: ... and not more than 60 degrees from that axis.
    const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(std::fabs(lineRight) / length > 0.5f)) {
        return hit;
    }
    touch = wheelTouch;
    point = wheelPoint;
    return true;
}

std::int32_t FindTyreNearestPoint(const Matrix& matrix, bool bike, float x, float y) {
    const float dx = x - matrix.position.x;
    const float dy = y - matrix.position.y;
    // 0x6D7BE4: the matrix's z components times 0, added last.
    const float forward = dy * matrix.forward.y + dx * matrix.forward.x + matrix.forward.z * 0.0f;
    const float right = dy * matrix.right.y + dx * matrix.right.x + matrix.right.z * 0.0f;
    // The result is the car piece minus 13: 0 front left, 1 front right, 2 rear left, 3 rear
    // right. A bike (m_nVehicleType 9; a BMX takes the car's branch) has 0 and 2.
    if (bike) {
        return forward > 0.0f ? 0 : 2;
    }
    if (forward > 0.0f) {
        return right > 0.0f ? 1 : 0;
    }
    return right > 0.0f ? 3 : 2;
}

TyreBurst BurstTyre(VehiclePhysicsState& car, std::uint8_t piece, bool physicalEffect, CrtRandom& random) {
    TyreBurst result;
    // 0x6A32B7: the rhino, bTyresDontBurst (+0x42B bit 7), bRenderScorched (+0x40 bit 29).
    if (car.modelId == 0x1B0 || (car.vehicleFlags & 0x80000000u) != 0 || (car.physicalFlags & 0x20000000u) != 0) {
        return result;
    }
    // 0x6A32E3: CAR_PIECE_WHEEL_* to CAR_WHEEL_*; another piece is taken as the wheel itself.
    std::int32_t wheel = piece;
    switch (piece) {
    case car_piece::WheelLf: wheel = 0; break;
    case car_piece::WheelRf: wheel = 2; break;
    case car_piece::WheelRl: wheel = 1; break;
    case car_piece::WheelRr: wheel = 3; break;
    default: break;
    }
    // The exe reads CDamageManager past its four wheels for a piece above 3 that is no wheel;
    // DoBulletImpact and InflictDamage pass only 13..16. Such a piece bursts nothing here.
    if (wheel < 0 || wheel > 3) {
        return result;
    }
    auto& status = car.wheelStatus[static_cast<std::size_t>(wheel)];
    if (status != wheel_status::Ok) {
        return result;
    }
    status = wheel_status::Burst;
    result.burst = true;
    result.wheel = wheel;
    // 0x6A3347: STATUS_SIMPLE (a car on rails) is put under real physics.
    result.switchToRealPhysics = car.status == 2;
    if (physicalEffect) {
        // 0x6A3365: ApplyMoveForce(right * (rand(-0.03, 0.03) * mass)), then
        // ApplyTurnForce(right * (rand(-0.03, 0.03) * turnMass), forward).
        constexpr float kForce = 0.03f;  // 0x8D3168
        const float push = RandomRange(random, -kForce, kForce) * car.mass;
        const Vector3& right = car.matrix.right;
        vehphys::ApplyMoveForce(car, {right.x * push, right.y * push, right.z * push});
        const float turn = RandomRange(random, -kForce, kForce) * car.turnMass;
        vehphys::ApplyTurnForce(car, {right.x * turn, right.y * turn, right.z * turn}, car.matrix.forward);
        car.fakePhysics = 0;
    }
    return result;
}

void BurstTyreCompression(float& compression, float lineLength, float springLength, float forwardSpeed,
                          CrtRandom& random) {
    // 0x6A4870: GetRandomNumberInRange(0, (uint16)(int)(speed * 40) + 98) inlined as
    // (rand() & 0xFFFF) / 32768 times the range, truncated.
    const float unit = static_cast<float>(random.Next() & 0xFFFF) * kRandToUnit16;
    const std::int32_t range =
        static_cast<std::int32_t>(static_cast<std::uint16_t>(static_cast<std::int32_t>(forwardSpeed * 40.0f))) + 0x62;
    const std::int32_t roll = static_cast<std::int32_t>(unit * static_cast<float>(range));
    if (roll >= 100) {
        return;
    }
    // 0x6A48B3: a quarter of the spring's share of the line, up to 1.
    compression = (lineLength - springLength) / lineLength * 0.25f + compression;
    if (compression > 1.0f) {
        compression = 1.0f;
    }
}

float BurstTyreSideForce(float right, float fwdSpeed, CrtRandom& random) {
    // 0x6D6D34: min(fwdSpeed, 0.3) (signed, not its size), GetRandomNumberInRange(-0.13, 0.13)
    // inlined with the bounds 0.13 and 0.13 * -1.
    constexpr float kBurstSpeedMax = 0.3f;   // 0x8D34B8
    constexpr float kBurstTyreMod = 0.13f;   // 0x8D34B4
    const float speed = fwdSpeed < kBurstSpeedMax ? fwdSpeed : kBurstSpeedMax;
    const float low = kBurstTyreMod * -1.0f;
    const float unit = static_cast<float>(random.Next()) * kRandToFloat;
    const float wobble = unit * (kBurstTyreMod - low) + low;
    return wobble * speed + right;
}

float BurstTyreWheelAngle(float steerAngle, float xAngle) {
    // 0x6AA6AA: fsin of the x angle in extended precision (the precision control rounds only
    // the arithmetic), times 0x858C24 (0.3) rounded to single, plus the steer.
    const float wobble = static_cast<float>(std::sin(static_cast<double>(xAngle)) * static_cast<double>(0.3f));
    return wobble + steerAngle;
}

}  // namespace sa

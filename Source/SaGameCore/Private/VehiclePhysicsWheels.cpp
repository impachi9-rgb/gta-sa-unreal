#include "CarTyres.h"
#include "VehiclePhysicsInternal.h"

// Ported from the gta_sa.exe 1.0 US disassembly (x87 at single precision, so each operation
// rounds to float in the order written). gta-reversed served as the map of names; where it
// differs from the instructions, the instructions are followed (docs/notes/vehicle-physics.ru.md).
namespace sa::vehphys {
namespace {

constexpr std::uint32_t kHandlingNpcNeutral = 0x8;
constexpr std::uint32_t kHandlingSteerRear = 0x20;
constexpr std::uint32_t kHandlingHandbrakeRearSteer = 0x40;
constexpr std::uint32_t kHandlingHydraulicGeom = 0x10000;
constexpr std::uint32_t kHandlingHydraulicInst = 0x20000;
constexpr std::uint32_t kHandlingNos = 0x80000;
constexpr std::uint32_t kHandlingOffroad = 0x100000;
constexpr std::uint32_t kHandlingOffroad2 = 0x200000;
constexpr float kWheelFriction = std::bit_cast<float>(0x3F666666u); // cHandlingDataMgr+4, set by CGame::Init2

float Min(float a, float b) { return a < b ? a : b; } // 0x404330: a when a < b

}

// CPhysical::ApplySpringCollisionAlt (0x543D60).
void ApplySpringCollisionAlt(Context& c, float forceLevel, const Vector3& direction, const Vector3& point,
                             float springLength, float bias, Vector3& normal, float& dampingLimit) {
    auto& car = c.car;
    const float stress = 1.0f - springLength;
    if (!(stress > 0.0f)) {
        return;
    }
    if (DotYZX(direction, normal) > 0.0f) {
        normal = {normal.x * -1.0f, normal.y * -1.0f, normal.z * -1.0f};
    }
    const float ts = c.ts() < 3.0f ? c.ts() : 3.0f;
    dampingLimit = ts * car.mass * stress * forceLevel * bias * 0.016f;
    if ((car.physicalFlags & VehiclePhysicalFlag::kMakeMassTwiceAsBig) != 0) {
        dampingLimit = dampingLimit * 0.75f;
    }
    const float f = dampingLimit;
    ApplyForce(car, {f * normal.x, f * normal.y, f * normal.z}, point, true);
}

// CPhysical::ApplySpringDampening (0x543E90).
void ApplySpringDampening(Context& c, float damping, float springLimit, const Vector3& direction,
                          const Vector3& point, const Vector3& contactSpeed) {
    auto& car = c.car;
    const Vector3& d = direction;
    const float along = contactSpeed.y * d.y + contactSpeed.z * d.z + d.x * contactSpeed.x;
    const Vector3 v = GetSpeed(car, point);
    const float pointAlong = v.y * d.y + v.z * d.z + d.x * v.x;
    // Sim-rate: the 30 FPS frame's capped fraction (DAMPING_LIMIT_IN_FRAME 0.25, which most cars
    // reach at 30 FPS) taken to this step's share (HighFpsFixes suspensionDampingLimit).
    const float ts = c.rate().scaled ? c.ts() / c.rate().frames : c.ts() < 3.0f ? c.ts() : 3.0f;
    float k = ts * damping;
    if ((car.physicalFlags & VehiclePhysicalFlag::kMakeMassTwiceAsBig) != 0) {
        k = k + k;
    }
    if (k > 0.25f) {
        k = 0.25f;
    } else if (k < -0.25f) {
        k = -0.25f;
    }
    k = c.rate().scaled ? c.rate().Share(k) : k;
    float impulse = -(k * along);
    if (impulse > 0.0f && impulse + pointAlong > 0.0f) {
        impulse = pointAlong < 0.0f ? -pointAlong : 0.0f;
    } else if (impulse < 0.0f && impulse + pointAlong < 0.0f) {
        impulse = pointAlong <= 0.0f ? 0.0f : -pointAlong;
    }
    const Vector3 com = Multiply3x3(car.matrix, car.centreOfMass);
    float force = EffectiveMass(car, Sub(point, com), d) * impulse;
    const float limit = std::fabs(springLimit) * 0.999f;
    if (force > limit) {
        force = limit;
    }
    ApplyForce(car, {force * d.x, force * d.y, force * d.z}, point, true);
}

namespace {

// CVehicle::ProcessWheel (0x6D6C00). The braking / driving flags are statics of the exe that
// are set on every call; "already skidding" (0xC1CDAC) is set and never cleared.
void ProcessWheel(Context& c, const Vector3& wheelFwd, const Vector3& wheelRight, const Vector3& contactSpeed,
                  const Vector3& contactPoint, std::int32_t wheelsOnGround, float thrust, float brake, float adhesion,
                  std::int32_t wheelId, std::uint32_t& state, std::uint16_t wheelStatus) {
    auto& car = c.car;
    const float fwdSpeed = wheelFwd.y * contactSpeed.y + wheelFwd.x * contactSpeed.x + contactSpeed.z * wheelFwd.z;
    bool braking = false;
    bool driving = false;
    if (brake != 0.0f) {
        braking = true;
    } else {
        driving = thrust != 0.0f;
    }
    adhesion = c.ts() * adhesion;
    if (state != 0) {
        adhesion = adhesion * car.handling.tractionLoss;
        c.world.wheelAlreadySkidding = true;
        if (state == 1 && car.status == kStatusPlayer) {
            adhesion = (1.0f - std::fabs(car.gasPedal) * 0.2f) * adhesion;
        }
    }
    state = 0;
    float right = 0.0f;
    float fwd = 0.0f;
    const float rightSpeed = wheelRight.y * contactSpeed.y + wheelRight.z * contactSpeed.z + wheelRight.x * contactSpeed.x;
    if (rightSpeed != 0.0f) {
        right = -(rightSpeed / static_cast<float>(wheelsOnGround));
        // Sim-rate: the slip one 30 FPS frame cancels times this step's share, so that it compares
        // with the adhesion budget (which carries the time step) as at 30 FPS (HighFpsFixes
        // wheelSlipRate).
        right = c.rate().PerFrame(right);
        if (wheelStatus == 1) {
            // 0x6D6D34: a burst tyre wobbles sideways (CarTyres.h).
            if (c.world.random) {
                right = BurstTyreSideForce(right, fwdSpeed, *c.world.random);
            } else {
                ++c.world.unportedPaths;
            }
        }
    }
    if (driving) {
        fwd = thrust;
        if (right > 0.0f) {
            if (right > adhesion) {
                right = adhesion;
            }
        } else if (right < -adhesion) {
            right = -adhesion;
        }
    } else if (fwdSpeed != 0.0f) {
        fwd = c.rate().PerFrame(-(fwdSpeed / static_cast<float>(wheelsOnGround)));
        if (!braking && std::fabs(car.gasPedal) < 0.01f) {
            // Rolling friction of a free wheel (cars: not bikes, not planes): a loss per frame
            // without the time step (sim-rate: its share; HighFpsFixes wheelFriction).
            brake = c.rate().PerFrame(kWheelFriction) / car.handling.mass;
            if (car.handling.mass < 500.0f) {
                brake = brake * 0.1f;
            } else if (car.modelId == 0x1B9) {
                brake = brake * 0.2f;
            }
        }
        if (brake > adhesion) {
            if (std::fabs(fwdSpeed) > 0.005f) {
                state = 3;
            }
        } else if (fwd > 0.0f) {
            if (fwd > brake) {
                fwd = brake;
            }
        } else if (fwd < -brake) {
            fwd = -brake;
        }
    }
    const float slip = right * right + fwd * fwd;
    if (slip > adhesion * adhesion) {
        if (state != 3) {
            float limit = 0.3f;
            if (fwdSpeed > 0.15f && (wheelId == 0 || wheelId == 2)) {
                limit = limit + limit;
            }
            if (driving && limit * adhesion < std::fabs(fwd)) {
                state = 1;
            } else {
                state = 2;
            }
        }
        float loss = car.handling.tractionLoss;
        if (c.world.wheelAlreadySkidding) {
            loss = 1.0f;
        } else if (state == 1 && car.status == kStatusPlayer) {
            loss = (1.0f - std::fabs(car.gasPedal) * 0.2f) * loss;
        }
        const float scale = loss / std::sqrt(slip) * adhesion;
        fwd = fwd * scale;
        right = right * scale;
    }
    if (fwd == 0.0f && right == 0.0f) {
        return;
    }
    const Vector3 moveFwd{fwd * wheelFwd.x, fwd * wheelFwd.y, fwd * wheelFwd.z};
    const Vector3 move{right * wheelRight.x + moveFwd.x, right * wheelRight.y + moveFwd.y,
                       right * wheelRight.z + moveFwd.z};
    Vector3 turn = move;
    bool separate = false;
    if (car.handling.suspensionAntiDive > 0.0f && (braking || driving)) {
        const float k = braking ? car.handling.suspensionAntiDive : car.handling.suspensionAntiDive * 0.5f;
        separate = true;
        const Vector3 a{k * wheelFwd.x * fwd, k * wheelFwd.y * fwd, k * wheelFwd.z * fwd};
        turn = {move.x - a.x, move.y - a.y, move.z - a.z};
    }
    const float speed = std::sqrt(move.z * move.z + move.y * move.y + move.x * move.x);
    float turnSpeed = speed;
    if (separate) {
        turnSpeed = std::sqrt(turn.z * turn.z + turn.y * turn.y + turn.x * turn.x);
    }
    Vector3 dir = move;
    if (speed > 0.0f) {
        const float inverse = 1.0f / speed;
        dir = {move.x * inverse, move.y * inverse, move.z * inverse};
    } else {
        dir.x = 1.0f;
    }
    Vector3 turnDir = dir;
    if (separate) {
        turnDir = turn;
        if (turnSpeed > 0.0f) {
            const float inverse = 1.0f / turnSpeed;
            turnDir = {turn.x * inverse, turn.y * inverse, turn.z * inverse};
        } else {
            turnDir.x = 1.0f;
        }
    }
    const float massSpeed = car.mass * speed;
    const float turnImpulse = EffectiveMass(car, contactPoint, turnDir) * turnSpeed;
    ApplyMoveForce(car, {massSpeed * dir.x, massSpeed * dir.y, massSpeed * dir.z});
    ApplyTurnForce(car, {turnDir.x * turnImpulse, turnDir.y * turnImpulse, turnDir.z * turnImpulse}, contactPoint);
}

}

// CVehicle::ProcessWheelRotation (0x6D1230).
float ProcessWheelRotation(std::uint32_t state, const Vector3& fwd, const Vector3& speed, float radius) {
    if (state == 1) {
        return std::bit_cast<float>(0xBF8CCCCDu); // -1.1
    }
    if (state == 3) {
        return 0.0f;
    }
    return -((fwd.z * speed.z + fwd.y * speed.y + fwd.x * speed.x) / radius);
}

void Steer(float angle, float& sine, float& cosine) {
    // fsin / fcos of the stored float; Unicorn evaluates them through binary64.
    sine = static_cast<float>(std::sin(static_cast<double>(angle)));
    cosine = static_cast<float>(std::cos(static_cast<double>(angle)));
}

namespace {

// One wheel of CAutomobile::ProcessCarWheelPair (0x6A4EC0): the stored floats of the
// unoptimised function are kept.
void PairWheel(Context& c, int wheel, bool steering, float sine, float cosine, bool driven, float acceleration,
               float brake, float traction, float suspensionBias, float brakeBias, float tractionBias,
               Vector3* contactSpeeds, Vector3* contactPoints) {
    auto& car = c.car;
    const auto w = static_cast<std::size_t>(wheel);
    const float thrust = driven ? acceleration : 0.0f;
    ColPoint& point = car.wheelColPoint[w];
    Vector3 fwd = car.matrix.forward;
    const float d = DotZYX(fwd, point.normal); // DotProduct (0x40FDB0)
    fwd = Sub(fwd, {point.normal.x * d, point.normal.y * d, point.normal.z * d});
    Normalise(fwd);
    Vector3 right = CrossProduct(fwd, point.normal);
    Normalise(right);
    if (steering && (wheel != 0 || car.modelId != 0x208)) {
        const Vector3 newFwd = Sub(Scale(fwd, cosine), Scale(right, sine));
        right = Add(Scale(fwd, sine), Scale(right, cosine));
        fwd = newFwd;
    }
    point.surfaceA = kSurfaceWheelBase;
    float adhesion = c.world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) * traction;
    if (car.status == kStatusPlayer) {
        adhesion = c.world.Surfaces().GetWetMultiplier(point.surfaceB, c.world.wetRoads) * adhesion;
        const float load = (1.0f - car.wheelsSuspensionCompression[w]) * 4.0f * car.handling.suspensionForceLevel *
            suspensionBias;
        adhesion = Min(2.0f, load) * adhesion;
        const auto group = static_cast<int>(c.world.Surfaces().GetAdhesionGroup(point.surfaceB));
        if ((car.handlingFlags & kHandlingOffroad2) != 0 && group > 2) {
            adhesion = adhesion * 1.4f;
        } else if ((car.handlingFlags & kHandlingOffroad) != 0 && group > 2) {
            adhesion = adhesion * 1.15f;
        }
    }
    std::uint32_t state = car.wheelStates[w];
    if (car.wheelStatus[w] == 1) {
        ProcessWheel(c, fwd, right, contactSpeeds[wheel], contactPoints[wheel], car.numContactWheels, thrust,
                     brake * brakeBias, adhesion * car.wheelDamageEffect * tractionBias, wheel, state, 1);
    } else {
        ProcessWheel(c, fwd, right, contactSpeeds[wheel], contactPoints[wheel], car.numContactWheels, thrust,
                     brake * brakeBias, adhesion * tractionBias, wheel, state, 0);
    }
    if (driven && car.gasPedal < 0.0f && state == 1) {
        car.wheelStates[w] = 0;
    } else {
        car.wheelStates[w] = state;
    }
}

// The rotation of a wheel off the ground (0x6A5D34).
void SpinInAir(Context& c, int wheel, bool driven, float acceleration) {
    auto& car = c.car;
    const auto w = static_cast<std::size_t>(wheel);
    float& speed = car.wheelSpeed[w];
    // Per-frame steps without the time step (sim-rate: their shares; HighFpsFixes wheelSpin).
    const StepRate& rate = c.rate();
    if (driven && acceleration != 0.0f) {
        if (acceleration > 0.0f) {
            if (speed < 1.0f) {
                speed = speed - rate.PerFrame(0.1f);
            }
        } else if (speed > -1.0f) {
            speed = speed + rate.PerFrame(0.05f);
        }
    } else {
        speed = speed * rate.Decay(0.95f);
    }
    car.wheelRotation[w] = c.ts() * speed + car.wheelRotation[w];
}

bool HasFrontDrive(const VehiclePhysicsState& car) { return car.handling.transmission.driveType != 'R'; } // 0x6A0480
bool HasRearDrive(const VehiclePhysicsState& car) { return car.handling.transmission.driveType != 'F'; }  // 0x6A04B0

}

void ProcessSuspension(Context& c) {
    auto& car = c.car;
    std::array<float, 4> spring = car.wheelsSuspensionCompression;
    std::array<float, 4> limits{};
    const Matrix& m = car.matrix;
    const float forwardSpeed = std::fabs(DotZYX(car.moveSpeed, m.forward));
    std::array<Vector3, 4> directions{};
    std::array<Vector3, 4> points{};
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        directions[w] = {m.up.x * -1.0f, m.up.y * -1.0f, m.up.z * -1.0f};
        points[w] = spring[w] < 1.0f ? Sub(car.wheelColPoint[w].point, m.position) : Vector3{};
    }
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (!(spring[w] < 1.0f)) {
            continue;
        }
        float bias = car.handling.suspensionBias;
        if (i == 1 || i == 3) {
            bias = 1.0f - bias;
        }
        const bool geometry = (car.handlingFlags & kHandlingHydraulicGeom) != 0;
        if (geometry && (car.handlingFlags & kHandlingHydraulicInst) != 0 &&
            (car.handlingFlags & kHandlingNpcNeutral) != 0 && car.status == kStatusPhysics) {
            bias = 0.5f;
        }
        float level = car.handling.suspensionForceLevel;
        if ((car.handlingFlags & kHandlingHydraulicInst) != 0 && std::fabs(forwardSpeed) < 0.15f) {
            level = (geometry ? 1.5f : 1.0f) * level;
        }
        ApplySpringCollisionAlt(c, level, directions[w], points[w], spring[w], bias, car.wheelColPoint[w].normal,
                                limits[w]);
    }
    std::array<Vector3, 4> speeds{};
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        speeds[w] = GetSpeed(car, points[w]);
        if (car.wheelsSuspensionCompression[w] < 1.0f && car.wheelColPoint[w].normal.z > 0.35f) {
            const Vector3& n = car.wheelColPoint[w].normal;
            directions[w] = {-n.x, -n.y, -n.z};
        }
    }
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        float damping = car.handling.suspensionDampingLevel;
        if ((car.handlingFlags & kHandlingHydraulicInst) != 0 && 0.1f < damping && std::fabs(forwardSpeed) < 0.15f) {
            damping = 0.1f;
        }
        if (spring[w] < std::bit_cast<float>(0x3F7FFF58u) && (car.autoFlags & 0x80) == 0) {
            ApplySpringDampening(c, damping, limits[w], directions[w], points[w], speeds[w]);
        }
    }
    // 0x6B042B: a car on two wheels at a stand still is rolled back onto its wheels.
    float threshold = 0.02f;
    float rollForce = std::bit_cast<float>(0x3B23D70Au); // 0.0025 (0x8D3170)
    if (car.status != kStatusPlayer && car.status != 8) {
        threshold = 0.04f;
        rollForce = rollForce + rollForce;
    }
    if (!(forwardSpeed < threshold)) {
        return;
    }
    const auto& comp = car.wheelsSuspensionCompression;
    float side;
    if (comp[0] == 1.0f && comp[1] == 1.0f && (comp[2] < 1.0f || comp[3] < 1.0f)) {
        side = 1.0f;
    } else if (forwardSpeed < threshold && comp[2] == 1.0f && comp[3] == 1.0f && (comp[0] < 1.0f || comp[1] < 1.0f)) {
        side = -1.0f;
    } else {
        return;
    }
    const Vector3 axis = CrossProduct(m.forward, {0.0f, 0.0f, 1.0f});
    if (!(std::fabs(axis.y * m.right.y + axis.z * m.right.z + axis.x * m.right.x) < 0.6f)) {
        return;
    }
    const float turn = rollForce * car.turnMass * side;
    const float boxX = car.collision.boxMax.x;
    ApplyTurnForce(car, {turn * m.up.x, turn * m.up.y, turn * m.up.z}, {boxX * m.right.x, boxX * m.right.y, boxX * m.right.z});
    const Vector3 back = CrossProduct({0.0f, 0.0f, 1.0f}, m.forward);
    const float push = rollForce * car.mass * side;
    ApplyMoveForce(car, {push * back.x, push * back.y, push * back.z});
}

void ProcessCarWheelPair(Context& c, int left, int right, float steer, Vector3* contactSpeeds,
                         Vector3* contactPoints, float traction, float acceleration, float brake, bool front) {
    auto& car = c.car;
    const bool driven = front ? HasFrontDrive(car) : HasRearDrive(car);
    float suspensionBias = 2.0f * car.handling.suspensionBias;
    if (!front) {
        suspensionBias = 2.0f - suspensionBias;
        if (car.IsHandbrakeOn() && (car.handlingFlags & kHandlingHandbrakeRearSteer) == 0) {
            brake = 20000.0f;
        } else if (driven && car.doingBurnout) {
            // 0x6A4FBA: a burnout releases the rear brake and drops the rear traction.
            brake = 0.0f;
            traction = 0.0f;
            const float k = -0.002f * car.turnMass;
            const float spin = Min(1.0f, 3000.0f / car.turnMass) * k;
            // Applied once a frame without the time step (sim-rate: its share; HighFpsFixes burnout).
            const float amount = c.rate().PerFrame(spin * car.steerAngle);
            // 0x6A5073 passes the arguments the other way round: the left contact point is the
            // force and the scaled right axis its point of application.
            ApplyTurnForce(car, contactPoints[left], Scale(car.matrix.right, amount));
        } else if ((car.handlingFlags & kHandlingNos) == 0 && HasRearDrive(car)) {
            traction = traction * car.tireTemperature;
        }
    }
    const auto l = static_cast<std::size_t>(left);
    const auto r = static_cast<std::size_t>(right);
    if (car.wheelCounts[l] > 0.0f || car.wheelCounts[r] > 0.0f) {
        float sine = 0.0f, cosine = 0.0f;
        const bool steering = steer > -100.0f;
        if (steering) {
            Steer(steer, sine, cosine);
        }
        const bool neutral = car.status != kStatusPlayer && car.status != 8 &&
            (car.handlingFlags & kHandlingNpcNeutral) != 0;
        float brakeBias, tractionBias;
        if (front) {
            brakeBias = neutral ? 1.0f : 2.0f * car.handling.brakeBias;
            tractionBias = neutral ? 1.0f : 2.0f * car.handling.tractionBias;
        } else {
            brakeBias = neutral ? 1.0f : 2.0f - 2.0f * car.handling.brakeBias;
            tractionBias = neutral ? 1.0f : 2.0f - 2.0f * car.handling.tractionBias;
        }
        if (car.wheelCounts[l] > 0.0f) {
            PairWheel(c, left, steering, sine, cosine, driven, acceleration, brake, traction, suspensionBias, brakeBias,
                      tractionBias, contactSpeeds, contactPoints);
        }
        if (car.wheelCounts[r] > 0.0f) {
            PairWheel(c, right, steering, sine, cosine, driven, acceleration, brake, traction, suspensionBias,
                      brakeBias, tractionBias, contactSpeeds, contactPoints);
        }
    }
    if (!front && (car.handlingFlags & kHandlingNos) == 0) {
        // The tyres warm up in a burnout and cool down (0x6A5C31).
        if (car.doingBurnout && driven && (car.wheelStates[1] == 1 || car.wheelStates[3] == 1)) {
            car.tireTemperature = c.ts() * 0.001f + car.tireTemperature;
            if (car.tireTemperature > 3.0f) {
                car.tireTemperature = 3.0f;
            }
        } else if (car.tireTemperature > 1.0f) {
            const float above = car.tireTemperature - 1.0f;
            // pow (0x470000) leaves its binary64 result on the x87 stack.
            car.tireTemperature = MulPow(PowDouble(std::bit_cast<float>(0x3F7EB852u), c.ts()), above) + 1.0f;
        }
    }
    if ((car.handling.modelFlags & 0x2000000u) != 0) {
        return;
    }
    if (!(car.wheelCounts[l] > 0.0f)) {
        SpinInAir(c, left, driven, acceleration);
    }
    if (!(car.wheelCounts[r] > 0.0f)) {
        SpinInAir(c, right, driven, acceleration);
    }
}

float CalculateDriveAcceleration(VehiclePhysicsState& car, float timeStep, const float& gas, std::uint8_t& gear,
                                 float& velocity, float* inertia1, float* inertia2, std::uint8_t driveWheels,
                                 std::uint8_t cheat, const StepRate& rate) {
    Transmission& t = car.handling.transmission;
    const float speed = velocity;
    if (speed < t.maxReverseVelocity) {
        return 0.0f;
    }
    for (;;) {
        if (speed > t.maxVelocity) {
            return 0.0f;
        }
        t.velocity = speed;
        std::uint8_t g = gear;
        bool changed = false;
        if (speed > t.gears[g].changeUpVelocity) {
            if (g != 0 || gas > 0.0f) {
                ++g;
                changed = true;
            }
        } else if (speed < t.gears[g].changeDownVelocity && g != 0) {
            if (g != 1 || gas < 0.0f) {
                --g;
                changed = true;
            }
        }
        if (!changed) {
            break;
        }
        gear = g;
        inertia1 = nullptr;
        inertia2 = nullptr;
        driveWheels = 0;
        cheat = 0;
        if (speed < t.maxReverseVelocity) {
            return 0.0f;
        }
    }
    const std::uint8_t g = gear;
    float driveFactor;
    if (t.numberOfGears == 1) {
        driveFactor = 1.0f;
    } else if (g < 1) {
        driveFactor = 4.5f;
    } else {
        const float x = (static_cast<float>(g) - 1.0f) / (static_cast<float>(t.numberOfGears) - 1.0f);
        const float y = 1.0f - x;
        const float k = (t.handlingFlags & 1) != 0 ? 5.0f : (t.handlingFlags & 2) != 0 ? 4.0f : 3.0f;
        driveFactor = y * y * k + 1.0f;
    }
    float cheatFactor = 1.0f;
    float gearMult = 1.0f; // 0xC1CB3C
    if (cheat == 1) {
        gearMult = 1.2f;
    } else if (cheat == 2) {
        cheatFactor = 2.0f;
    }
    float acceleration = driveFactor * (gearMult * t.engineAcceleration) * cheatFactor * 0.4f * gas * timeStep;
    if (inertia1 && inertia2) {
        if (driveWheels == 0) {
            float spin = std::fabs(gas) / t.engineInertia * timeStep * 0.1f + *inertia1;
            if (1.0f < spin) {
                spin = 1.0f;
            }
            *inertia1 = spin;
            *inertia2 = 0.1f;
        } else {
            float ratio;
            if (g == 0) {
                const float upper = t.maxVelocity / static_cast<float>(t.numberOfGears) * (1.0f - 0.6667f);
                ratio = (upper - speed) / (upper - t.gears[0].changeDownVelocity);
            } else if (g == 1) {
                const float upper = t.maxVelocity / static_cast<float>(t.numberOfGears) * (1.0f - 0.6667f);
                ratio = (speed + upper) / (upper + t.gears[1].changeUpVelocity);
            } else {
                ratio = (speed - t.gears[g].changeDownVelocity) / (t.gears[g].changeUpVelocity - t.gears[g].changeDownVelocity);
            }
            // The change through the gear's band since the last call, per frame; sim-rate takes it
            // per 30 FPS frame (HighFpsFixes gearChangeInertia).
            float d = ratio - *inertia1;
            if (rate.scaled) {
                d = d / rate.frames;
            }
            if (cheat == 1) {
                d = d * 0.75f;
            } else if (cheat == 2) {
                d = d * 0.5f;
            }
            float x = 1.0f - d * t.engineInertia;
            if (1.0f < x) {
                x = 1.0f;
            } else if (0.1f > x) {
                x = 0.1f;
            }
            // A per-frame smoother (sim-rate: 0.85 taken to this step's share).
            const float kept = rate.Decay(0.85f);
            const float smoothed = rate.scaled ? x * (1.0f - kept) + kept * *inertia2 : x * (1.0f - 0.85f) + 0.85f * *inertia2;
            acceleration = acceleration * smoothed;
            *inertia2 = smoothed;
            *inertia1 = ratio;
        }
    }
    const float gearMax = t.gears[gear].maxVelocity;
    if (gearMax < 0.0f) {
        const float limit = gearMult * gearMax;
        if (speed < limit) {
            float over = (limit - speed) / 0.05f;
            if (1.0f < over) {
                over = 1.0f;
            }
            acceleration = (1.0f - over) * acceleration;
        }
    } else if (gearMax > 0.0f) {
        const float limit = gearMult * gearMax;
        if (speed > limit) {
            float over = (speed - limit) / 0.05f;
            if (1.0f < over) {
                over = 1.0f;
            }
            acceleration = (1.0f - over) * acceleration;
        }
    }
    return acceleration;
}

void DoBurstAndSoftGroundRatios(Context& c) {
    auto& car = c.car;
    const float forward = std::fabs(DotZYX(car.moveSpeed, car.matrix.forward));
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        float& comp = car.wheelsSuspensionCompression[w];
        if (car.wheelStatus[w] == 2) {
            comp = 1.0f;
            continue;
        }
        if (car.wheelStatus[w] == 1) {
            // 0x6A4870: a burst tyre sinks now and then (CarTyres.h).
            if (c.world.random) {
                BurstTyreCompression(comp, car.suspensionLineLength[w], car.suspensionSpringLength[w], forward,
                                     *c.world.random);
            } else {
                ++c.world.unportedPaths;
            }
            continue;
        }
        const ColPoint& point = car.wheelColPoint[w];
        const float line = car.suspensionLineLength[w];
        const float spring = car.suspensionSpringLength[w];
        if (comp < 1.0f && c.world.Surfaces().GetAdhesionGroup(point.surfaceB) == AdhesionGroup::Sand &&
            car.modelId != 0x1B0) {
            float offroad = 0.3f;
            if ((car.handlingFlags & kHandlingOffroad2) != 0) {
                offroad = 0.15f;
            } else if ((car.handlingFlags & kHandlingOffroad) != 0) {
                offroad = 0.2f;
            }
            float a = 1.0f - forward / 0.3f * 0.7f - c.world.wetRoads * 0.7f;
            if (!(0.4f <= a)) {
                a = 0.4f;
            }
            comp = offroad * ((line - spring) / line * a) + comp;
            if (comp > 1.0f) {
                comp = 1.0f;
            }
        } else if (comp < 1.0f && point.surfaceB == kSurfaceRailTrack) {
            const float size = i == 0 || i == 2 ? car.wheelSizeFront : car.wheelSizeRear;
            float s = 1.5f / (size * 0.5f);
            if (forward > 0.3f) {
                s = forward / 0.3f * s;
            }
            const float inverse = 1.0f / s;
            const float a = inverse * car.wheelRotation[w];
            const float before = a - static_cast<float>(std::floor(static_cast<double>(a)));
            const float b = (c.ts() * car.wheelSpeed[w] + car.wheelRotation[w]) * inverse;
            const float after = b - static_cast<float>(std::floor(static_cast<double>(b)));
            const float speed = car.wheelSpeed[w];
            if ((speed > 0.0f && after < before) || (speed < 0.0f && after > before)) {
                float bumped = comp - (line - spring) / line * 0.3f;
                if (!(bumped > 0.2f)) {
                    bumped = 0.2f;
                }
                comp = bumped;
            }
        }
    }
}

}

namespace sa {

using namespace vehphys;

void VehiclePhysicsWorld::PreRender(VehiclePhysicsState& car) {
    Context c{*this, car};
    if (car.kind==VehicleKind::Plane) PlanePreRender(c);
    if (car.kind==VehicleKind::Heli) { HeliPreRender(c); return; }
    if (IsBike(car)) {
        BikePreRender(c);
        return;
    }
    if ((car.vehicleFlags & VehicleFlag::kVehicleColProcessed) != 0) {
        DoBurstAndSoftGroundRatios(c);
        // Wheel positions (0x6AABBB): the wheel follows its line, rising at once and
        // dropping smoothly.
        for (int i = 0; i < 4; ++i) {
            const auto w = static_cast<std::size_t>(i);
            const float rest = 1.0f - car.suspensionSpringLength[w] / car.suspensionLineLength[w];
            const float compression = car.wheelsSuspensionCompression[w];
            const float ratio = (compression - rest) / (1.0f - rest);
            float position = car.collision.lines[w].start.z;
            if (ratio > 0.0f) {
                position = position - ratio * car.suspensionSpringLength[w];
            }
            if (compression < 1.0f && position > car.wheelPosition[w]) {
                car.wheelPosition[w] = position;
            } else {
                car.wheelPosition[w] = (position - car.wheelPosition[w]) * 0.75f + car.wheelPosition[w];
            }
        }
    }
    // The rotation of the wheels on the ground (0x6ABD47).
    const Matrix& m = car.matrix;
    float sine = 0.0f, cosine = 0.0f;
    Steer(car.steerAngle, sine, cosine);
    const Vector3 frontFwd = Multiply3x3(m, {-sine, cosine, 0.0f});
    Vector3 rearFwd = m.forward;
    if ((car.handlingFlags & kHandlingSteerRear) != 0) {
        rearFwd = Multiply3x3(m, {sine, cosine, 0.0f});
    } else if ((car.handlingFlags & kHandlingHandbrakeRearSteer) != 0 && car.secondSteerAngle != 0.0f) {
        float s2 = 0.0f, c2 = 0.0f;
        Steer(car.secondSteerAngle, s2, c2);
        rearFwd = Multiply3x3(m, {-s2, c2, 0.0f});
    }
    const bool frontOnly = (car.handling.modelFlags & 0x2000000u) != 0;
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (!(car.wheelCounts[w] > 0.0f)) {
            continue;
        }
        const bool frontWheel = i == 0 || i == 2;
        if (frontOnly && !frontWheel) {
            continue;
        }
        const Vector3& p = car.wheelColPoint[w].point;
        const Vector3 r{p.x - m.position.x, p.y - m.position.y, p.z - m.position.z};
        const Vector3 speed = GetSpeed(car, r);
        const float radius = (frontWheel ? car.wheelSizeFront : car.wheelSizeRear) * 0.5f;
        car.wheelSpeed[w] = ProcessWheelRotation(car.wheelStates[w], frontWheel ? frontFwd : rearFwd, speed, radius);
        car.wheelRotation[w] = timeStep * car.wheelSpeed[w] + car.wheelRotation[w];
    }
}

}

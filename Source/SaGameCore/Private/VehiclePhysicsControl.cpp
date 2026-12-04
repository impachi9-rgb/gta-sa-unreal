#include "VehiclePhysicsInternal.h"
#include "PlanePhysics.h"

#include "Placement.h"

// Ported from the gta_sa.exe 1.0 US disassembly (x87 at single precision, so each operation
// rounds to float in the order written). gta-reversed served as the map of names; where it
// differs from the instructions, the instructions are followed (docs/notes/vehicle-physics.ru.md).
namespace sa::vehphys {
namespace {

constexpr std::uint32_t kHandlingHbRearSteer = 0x40;
constexpr std::uint32_t kHandlingSteerRear = 0x20;
constexpr std::uint32_t kHandlingProcRearFirst = 0x800000;
constexpr std::uint32_t kHandlingNos = 0x80000;
constexpr std::uint32_t kHandlingHydraulicInst = 0x20000;
constexpr std::uint32_t kHandlingOffroad = 0x100000;
constexpr std::uint32_t kHandlingOffroad2 = 0x200000;
constexpr float kTractionScale = std::bit_cast<float>(0x3B83126Eu); // 1 / (50 * 50) * 10 (0xC1BFEC)
constexpr float kSteerTractionCheck = 4.0f;                         // 0x8D3214

}

// A binary64 value divided by a float at x87 precision control 24: the exact quotient
// rounded once to float (round-to-odd in binary64 keeps the single rounding exact).
float DivRound24(double numerator, float denominator) {
    const double d = denominator;
    double q = numerator / d;
    const double remainder = std::fma(-q, d, numerator);
    if (remainder != 0.0) {
        auto bits = std::bit_cast<std::uint64_t>(q);
        if ((bits & 1u) == 0) {
            const bool up = (remainder > 0.0) == (d > 0.0);
            q = std::nextafter(q, up ? HUGE_VAL : -HUGE_VAL);
        }
    }
    return static_cast<float>(q);
}

// x87 arithmetic at precision control 24: each result's mantissa is rounded once to 24 bits
// while the exponent keeps the extended range (round-to-odd in binary64, then Round24).
// Storing such a value to a float rounds again only in the denormal range.
double Odd(double value, double error) {
    if (error != 0.0 && (std::bit_cast<std::uint64_t>(value) & 1u) == 0) {
        value = std::nextafter(value, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
    }
    return value;
}
double Add24(double a, double b) {
    const double s = a + b;
    const double bb = s - a;
    return pedphys::Round24(Odd(s, (a - (s - bb)) + (b - bb)));
}
double Mul24(double a, double b) {
    const double p = a * b;
    return pedphys::Round24(Odd(p, std::fma(a, b, -p)));
}

// CPhysical::ProcessControl (0x5485E0) for a vehicle that is not attached.
void PhysicalProcessControl(Context& c, bool extraAirResistance) {
    auto& car = c.car;
    car.physicalFlags &= ~VehiclePhysicalFlag::kSubmergedInWater;
    car.entityFlags &= 0xFFFFEF97u;
    if (car.status == kStatusSimple) {
        return;
    }
    car.physicalFlags &= 0xBFFFFDFFu; // door hit end stop, on solid surface
    car.numEntitiesCollided = 0;
    car.pieceType = 0;
    car.damageIntensity = 0.0f;
    car.damageEntity = -1;
    // CPhysical::ApplyFriction() (0x5483D0) without the disable-Z (snooker) part.
    car.moveSpeed = Add(car.frictionMoveSpeed, car.moveSpeed);
    car.turnSpeed = Add(car.frictionTurnSpeed, car.turnSpeed);
    car.frictionMoveSpeed = {};
    car.frictionTurnSpeed = {};
    // 0x548540: an abandoned bike lying on its side (|up.z| under 0.707) that has nearly stopped
    // (speed under 0.05, turn under 0.01) loses half its speed per 50 Hz step.
    if ((car.kind == VehicleKind::Bike || car.kind == VehicleKind::Bmx) && (car.physicalFlags & 0x80000000u) == 0 &&
        car.status == 4 && std::fabs(car.matrix.up.z) < std::bit_cast<float>(0x3F34FDF4u) &&
        SquaredXYZ(car.moveSpeed) < std::bit_cast<float>(0x3D4CCCCDu) * std::bit_cast<float>(0x3D4CCCCDu) &&
        SquaredXYZ(car.turnSpeed) < std::bit_cast<float>(0x3C23D70Au) * std::bit_cast<float>(0x3C23D70Au)) {
        const float keep = pedphys::Pow(0.5f, c.ts());
        // CVector::operator*= (0x40FEF0): fmul at 24 bits with the x87's exponent range, then the
        // store to float (a tiny product rounds twice, as there).
        const auto scale = [keep](float v) {
            return static_cast<float>(pedphys::Round24(static_cast<double>(keep) * static_cast<double>(v)));
        };
        car.moveSpeed = {scale(car.moveSpeed.x), scale(car.moveSpeed.y), scale(car.moveSpeed.z)};
    }
    // ApplyGravity (0x542FE0).
    if ((car.physicalFlags & VehiclePhysicalFlag::kApplyGravity) != 0 &&
        (car.physicalFlags & VehiclePhysicalFlag::kDisableMoveForce) == 0) {
        if ((car.physicalFlags & VehiclePhysicalFlag::kInfiniteMass) != 0) {
            const float down = c.ts() * car.mass * -0.008f;
            ApplyForce(car, {0.0f, 0.0f, down}, Multiply3x3(car.matrix, car.centreOfMass), true);
        } else if ((car.entityFlags & VehicleEntityFlag::kUsesCollision) != 0) {
            car.moveSpeed.z = car.moveSpeed.z - c.ts() * 0.008f;
        }
    }
    // ApplyAirResistance (0x544C40): the vehicle branch.
    float drag = std::sqrt(SquaredXYZ(car.moveSpeed)) * car.airResistance;
    if (extraAirResistance) {
        drag = std::bit_cast<float>(0x40200000u) * drag; // CVehicle::m_fAirResistanceMult 2.5
    }
    const double factor = PowDouble(1.0f - drag, c.ts());
    car.moveSpeed = {MulPow(factor, car.moveSpeed.x), MulPow(factor, car.moveSpeed.y), MulPow(factor, car.moveSpeed.z)};
    // The turn speed loses a flat 0.99 once a frame (0x862CD0, no time step); sim-rate takes
    // 0.99 to this step's share of a 30 FPS frame (HighFpsFixes turnAirResistance). Aircraft
    // keep it: CVehicle::FlyingControl's TurnRes^(ts*ts) is not corrected yet, and the one
    // without the other turns them faster than at 30 FPS (docs/notes/sim-rate.ru.md).
    const bool aircraft = car.kind == VehicleKind::Plane || car.kind == VehicleKind::Heli;
    const float turnKept = aircraft ? 0.99f : c.rate().Decay(0.99f);
    car.turnSpeed = {car.turnSpeed.x * turnKept, car.turnSpeed.y * turnKept, car.turnSpeed.z * turnKept};
}

namespace {

// CAutomobile::ProcessControlInputs (0x6AD690) for the driver's pad, keyboard steering.
void ProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    auto& car = c.car;
    if (car.kind==VehicleKind::Plane) { PlaneProcessControlInputs(c,input); return; }
    if (car.kind==VehicleKind::Heli) { HeliProcessControlInputs(c,input); return; }
    const VehiclePadInput& pad = input.pad;
    const float forward = DotZYX(car.moveSpeed, car.matrix.forward);
    const bool automatic = input.driverLeaving;
    if (automatic) {
        car.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
    } else if (pad.handbrake) {
        car.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
    } else {
        car.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    }
    const float steerInput = static_cast<float>(-static_cast<std::int32_t>(pad.steerLeftRight)) * 0.0078125f;
    if (c.rate().scaled) {
        // Sim-rate: the share of the gap one 30 FPS frame closes (0.2 * its time step), taken
        // to this step (HighFpsFixes steerInputRate).
        const float frameStep = c.ts() / c.rate().frames;
        car.rawSteerAngle = (steerInput - car.rawSteerAngle) * c.rate().Share(0.2f * frameStep) + car.rawSteerAngle;
    } else {
        car.rawSteerAngle = (steerInput - car.rawSteerAngle) * 0.2f * c.ts() + car.rawSteerAngle;
    }
    if (1.0f < car.rawSteerAngle) {
        car.rawSteerAngle = 1.0f;
    } else if (-1.0f > car.rawSteerAngle) {
        car.rawSteerAngle = -1.0f;
    }
    const std::int32_t pedal = static_cast<std::int32_t>(pad.accelerate) - static_cast<std::int32_t>(pad.brake);
    float gasInput = static_cast<float>(pedal) * std::bit_cast<float>(0x3B808081u); // 1 / 255
    if ((car.vehicleFlags & VehicleFlag::kEngineOn) == 0 && (car.vehicleFlags & VehicleFlag::kIsDrowning) != 0) {
        gasInput = 0.0f;
    }
    if (automatic) {
        car.brakePedal = 1.0f;
        car.gasPedal = 0.0f;
    } else if (std::fabs(forward) < 0.01f) {
        if (static_cast<float>(pad.accelerate) > 150.0f && static_cast<float>(pad.brake) > 150.0f) {
            car.gasPedal = static_cast<float>(pad.accelerate) * std::bit_cast<float>(0x3B808081u);
            car.doingBurnout = true;
            car.brakePedal = static_cast<float>(pad.brake) * std::bit_cast<float>(0x3B808081u);
        } else {
            car.gasPedal = gasInput;
            car.brakePedal = 0.0f;
        }
    } else if (!(forward < 0.0f)) {
        if (gasInput < 0.0f) {
            car.gasPedal = 0.0f;
            car.brakePedal = -gasInput;
        } else {
            car.gasPedal = gasInput;
            car.brakePedal = 0.0f;
        }
    } else if (gasInput < 0.0f) {
        car.gasPedal = gasInput;
        car.brakePedal = 0.0f;
    } else if (car.gasPedal > 0.5f && forward > -0.15f) {
        car.gasPedal = gasInput;
        car.brakePedal = 0.0f;
    } else {
        car.gasPedal = 0.0f;
        car.brakePedal = gasInput;
    }
    // CGameLogic::IsPlayerAllowedToGoInThisDirection: the host limits the map itself.
    // The square goes through the static 0xC1C218 and the angle to the field: each product is
    // rounded to 24 bits with the x87 exponent first, so a tiny angle rounds twice (0x6ADCED).
    float shaped = static_cast<float>(Mul24(car.rawSteerAngle, car.rawSteerAngle));
    if (car.rawSteerAngle < 0.0f) {
        shaped = -shaped;
    }
    car.steerAngle = static_cast<float>(
        Mul24(Mul24(car.handling.steeringLock, std::bit_cast<float>(0x3C8EFA35u)), shaped)); // 0.0174533
    if ((car.handlingFlags & kHandlingHbRearSteer) != 0) {
        if (car.IsHandbrakeOn()) {
            car.secondSteerAngle = 0.9f * car.secondSteerAngle - (1.0f - 0.9f) * car.steerAngle;
        } else {
            car.secondSteerAngle = 0.9f * car.secondSteerAngle;
        }
    }
    // bComedyControls (rand) and the forced stop of DisablePlayerControls / bApplyBrakes are
    // not ported.
    if ((car.vehicleLowerFlags & VehicleFlag::kEngineBroken) != 0) {
        car.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
        car.brakePedal = 0.05f;
        car.gasPedal = 0.0f;
    }
}

// DoSoftGroundResistance without sand (0x6A4D88): a wheel on RAILTRACK drags the car's speed
// across the up axis by 0.003 of its mass per step.
void RailTrackResistance(Context& c) {
    auto& car = c.car;
    bool rail = false;
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (car.wheelsSuspensionCompression[w] < 1.0f && car.wheelColPoint[w].surfaceB == kSurfaceRailTrack) {
            rail = true;
            break;
        }
    }
    if (!rail || car.modelId == 0x1B9 || car.modelId == 0x1B0) {
        return;
    }
    const Matrix& m = car.matrix;
    const Vector3& v = car.moveSpeed;
    const float upSpeed = v.z * m.up.z + v.y * m.up.y + v.x * m.up.x;
    const Vector3 h{v.x - upSpeed * m.up.x, v.y - upSpeed * m.up.y, v.z - upSpeed * m.up.z};
    const float s = -(c.ts() * car.mass * std::bit_cast<float>(0x3B449BA6u)); // 0.003 (0x8D34AC)
    ApplyMoveForce(car, {h.x * s, h.y * s, h.z * s});
}

// CAutomobile::DoSoftGroundResistance (0x6A4AF0).
void DoSoftGroundResistance(Context& c, std::uint32_t& extraFlags) {
    auto& car = c.car;
    bool sand = false;
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (car.wheelsSuspensionCompression[w] < 1.0f &&
            c.world.Surfaces().GetAdhesionGroup(car.wheelColPoint[w].surfaceB) == AdhesionGroup::Sand) {
            sand = true;
            break;
        }
    }
    if (!sand || car.modelId == 0x1B9 || car.modelId == 0x1B0) {
        RailTrackResistance(c);
        return;
    }
    const Matrix& m = car.matrix;
    const Vector3& v = car.moveSpeed;
    const float upSpeed = v.z * m.up.z + v.y * m.up.y + v.x * m.up.x;
    Vector3 h{v.x - upSpeed * m.up.x, v.y - upSpeed * m.up.y, v.z - upSpeed * m.up.z};
    const float squared = h.z * h.z + h.y * h.y + h.x * h.x;
    float k;
    if (squared > 0.3f * 0.3f) {
        const float length = std::sqrt(squared);
        const float inverse = 1.0f / length;
        h = {h.x * 0.3f * inverse, h.y * 0.3f * inverse, h.z * 0.3f * inverse};
        k = 1.0f - (length + length);
        if (!(0.2f <= k)) {
            k = 0.2f;
        }
        k = k * 0.005f;
    } else {
        car.autoFlags |= 0x40; // bIsBoggedDownInSand
        k = 0.005f;
    }
    if ((car.handlingFlags & kHandlingOffroad2) != 0) {
        k = k * 0.3f;
    } else if ((car.handlingFlags & kHandlingOffroad) != 0) {
        k = k * 0.6f;
    }
    if (c.world.wetRoads > 0.2f) {
        k = (1.2f - c.world.wetRoads) * k;
    }
    const float s = -(c.ts() * car.mass * k);
    ApplyMoveForce(car, {h.x * s, h.y * s, h.z * s});
    extraFlags |= 8;
}

// CAutomobile::BoostJumpControl (0x6A3A60): the PerfectHandling hop. The exe tests the
// compression of wheel 0 four times (not of each wheel); kept.
void BoostJumpControl(Context& c, const VehicleFrameInput& input) {
    auto& car = c.car;
    if (!input.pad.hornJustDown) {
        return;
    }
    for (int i = 0; i < 4; ++i) {
        if (!(car.wheelsSuspensionCompression[0] < 1.0f)) {
            return;
        }
    }
    const float lift = car.mass * 0.15f;
    ApplyMoveForce(car, {0.0f * lift, 0.0f * lift, 1.0f * lift});
    const Matrix& m = car.matrix;
    const float s = car.turnMass * 0.01f;
    ApplyTurnForce(car, {m.up.x * s, m.up.y * s, m.up.z * s}, {m.forward.x * 1.0f, m.forward.y * 1.0f, m.forward.z * 1.0f});
}

// CAutomobile::NitrousControl (0x6A3EA0) with argument 0. tireTemperature is m_fNitroValue: 1
// charged, below 0 burning down to -1, between 0 and 1 recharging. The flames
// (DoNitroEffect 0x6A3BD0, FxSystem_c::Kill) and CVehicle::RemoveUpgrade(15) of the last boost
// are not ported.
void NitrousControl(Context& c, const VehicleFrameInput& input) {
    auto& car = c.car;
    const bool pad = car.status == kStatusPlayer;
    if (car.tireTemperature == 1.0f && car.nitroBoosts > 0) {
        if (car.status != kStatusPhysics) {
            if (!pad || input.pad.carGunFired == 0 || input.pad.lookLeft || input.pad.lookRight ||
                input.pad.lookBehind) {
                return;
            }
        }
        car.tireTemperature = std::bit_cast<float>(0xB58637BDu); // -1e-6
        if (car.nitroBoosts < 101) {
            --car.nitroBoosts;
        }
        return;
    }
    if (!(car.tireTemperature >= 0.0f)) {
        car.tireTemperature = car.tireTemperature - c.ts() * 0.001f;
        if (!(car.tireTemperature >= -1.0f)) {
            car.tireTemperature = std::bit_cast<float>(0x358637BDu); // 1e-6
            if (car.nitroBoosts == 0) {
                car.handlingFlags &= ~kHandlingNos;
                car.tireTemperature = 1.0f;
            }
        }
        return;
    }
    float left = 1.0f - car.gasPedal;
    if (!(0.25f <= left)) {
        left = 0.25f;
    }
    car.tireTemperature = c.ts() * 0.001f * left + car.tireTemperature;
    if (car.tireTemperature > 1.0f) {
        car.tireTemperature = 1.0f;
    }
}

// The model controls of CAutomobile::ProcessControl (0x6B1F41..0x6B2069). The fire truck, tank,
// moving collision, tow truck and hydraulic controls are not ported; PerfectHandling's
// BoostJumpControl and the nitro are.
void ModelControls(Context& c, const VehicleFrameInput& input) {
    auto& car = c.car;
    const std::int32_t model = car.modelId;
    const bool fireTruck = car.status == kStatusPlayer && (model == 407 || model == 601);
    const bool special = model == 432 || model == 564 || model == 443 || model == 486 || model == 406 ||
                         model == 524 || model == 592 || model == 530 || model == 525 || model == 531;
    if (!fireTruck && !special && (car.handlingFlags & kHandlingHydraulicInst) == 0 && input.perfectHandling &&
        car.status == kStatusPlayer && SquaredXYZ(car.moveSpeed) > 0.04f) {
        BoostJumpControl(c, input);
    }
    if ((car.handlingFlags & kHandlingNos) != 0) {
        NitrousControl(c, input);
    }
}

// CAutomobile::ProcessAI (0x6B4800) for the player's car; for an AI-driven car the
// STATUS_PHYSICS branch (0x6B52A1): the AI's steering angle, pedals and handbrake as set.
void ProcessAI(Context& c, const VehicleFrameInput& input, std::uint32_t& extraFlags) {
    auto& car = c.car;
    car.centreOfMass = car.handling.centreOfMass;
    // 0x6B498F: PerfectHandling (or bExtraHandlingPerfect, the RC Bandit, not ported) lowers the
    // centre of mass under the front suspension.
    if (input.perfectHandling) {
        car.centreOfMass.z = car.suspensionSpringLength[0] * 0.3f - car.frontHeightAboveRoad;
    }
    if (input.aiDriven) {
        if (car.kind == VehicleKind::Heli) {
            // CCarCtrl::SteerAICarWithPhysics's heli missions write the four controls (0x429A70).
            car.heli.lateral = input.aiHeliYaw;
            car.heli.pitch = input.aiHeliPitch;
            car.heli.roll = input.aiHeliRoll;
            car.heli.throttle = input.aiHeliThrottle;
        }
        car.steerAngle = input.aiSteerAngle;
        car.gasPedal = input.aiGasPedal;
        car.brakePedal = input.aiBrakePedal;
        if (input.aiHandbrake) {
            car.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
        } else {
            car.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
        }
        DoSoftGroundResistance(c, extraFlags);
        return;
    }
    ProcessControlInputs(c, input);
    // CPlayerInfo::m_nCarLess3WheelCounter tips the car's balance with the steering (0x6B4D0D);
    // without it 0x6B4E05 resets the height, PerfectHandling's too.
    car.centreOfMass.z = car.handling.centreOfMass.z;
    if (input.carLess3WheelCounter > 500) {
        std::uint32_t counter = input.carLess3WheelCounter - 500;
        if (counter >= 1000) {
            counter = 1000;
        }
        float balance = static_cast<float>(counter) * 0.002f;
        const float boxZ = car.collision.boxMax.z;
        if (car.matrix.up.z > -0.4f) {
            if (!(car.matrix.right.z > 0.0f)) {
                balance = balance * -1.0f;
            }
            const float steer = static_cast<float>(input.pad.steerLeftRight) * 0.0078125f;
            car.centreOfMass.z = steer * boxZ * 0.08f * balance + car.handling.centreOfMass.z;
        } else {
            car.centreOfMass.z = car.handling.centreOfMass.z - 0.08f * boxZ * 0.5f;
        }
    }
    if (car.numContactWheels == 0 && car.kind != VehicleKind::Heli && car.kind != VehicleKind::Plane) {
        // Control in the air (0x6B4E42): each torque is (ts * steering) * weight (0x6B4FED,
        // 0x6B508D, 0x6B515B).
        float weight = 0.0007f * input.drivingSkill;
        weight = (3000.0f / car.turnMass < 1.0f ? 3000.0f / car.turnMass : 1.0f) * weight * car.turnMass;
        const float steerLR = static_cast<float>(input.pad.steerLeftRight) * 0.0078125f;
        const float steerUD = static_cast<float>(input.pad.steerUpDown) * 0.0078125f;
        const Matrix& m = car.matrix;
        const auto turns = [](float dot, float steer) {
            return (dot < 0.02f && steer < 0.0f) || (dot > -0.02f && steer > 0.0f);
        };
        if (input.pad.handbrake) {
            if (turns(DotZYX(car.turnSpeed, m.up), steerLR)) {
                const float s = c.ts() * steerLR * weight;
                ApplyTurnForce(car, Scale(m.right, s), Add(car.centreOfMass, m.forward));
            }
        } else if (input.pad.accelerate == 0) {
            if (turns(DotZYX(car.turnSpeed, m.forward), steerLR)) {
                const float s = c.ts() * steerLR * weight;
                ApplyTurnForce(car, Scale(m.right, s), Add(car.centreOfMass, m.up));
            }
        }
        if (input.pad.accelerate == 0) {
            if (turns(DotZYX(car.turnSpeed, m.right), steerUD)) {
                const float s = c.ts() * steerUD * weight;
                ApplyTurnForce(car, Scale(m.up, s), Add(car.centreOfMass, m.forward));
            }
        }
    }
    DoSoftGroundResistance(c, extraFlags);
}

// --- CQuadBike (docs/notes/quad-bike.ru.md) ------------------------------------------------

// CQuadBike::ProcessControl (0x6CDCC0) before CAutomobile::ProcessControl: for the player
// (STATUS_PLAYER and the static 0x8D3450, which is 1 and written nowhere) the turn speed in the
// quad's axes is damped about its right axis and its forward axis, more gently with both front
// wheels hanging free (a wheelie) or with m_fWheelCounts of both rear wheels at 1 (a stoppie).
void QuadStabilise(Context& c) {
    auto& car = c.car;
    if (car.status != kStatusPlayer) {
        return;
    }
    const BikeHandling& bh = car.quad.handling;
    const Matrix& m = car.matrix;
    const Vector3 local = VectorTimesMatrix(car.turnSpeed, m);      // 0x59C810
    constexpr float kOnOneAxle = std::bit_cast<float>(0x3F7EB852u); // 0.995 (0x871ABC)
    float rollKeep = std::bit_cast<float>(0x3F7EB852u);             // 0.995 (0x8D3458)
    float rollWeight = 0.5f;                                         // 0x871AC0
    float pitchWeight = 1.0f;                                        // 0x871AC4
    const float pitchKeep = std::bit_cast<float>(0x3F7EB852u);      // 0.995 (0x8D345C)
    const auto& ratio = car.wheelsSuspensionCompression;
    if (ratio[0] == 1.0f && ratio[2] == 1.0f) {
        // 0x6CDD37: both front wheels hang free.
        rollWeight = kOnOneAxle;
        if ((ratio[1] < 1.0f || ratio[3] < 1.0f) && m.forward.z > 0.0f) {
            const float d = std::fabs(bh.wheelieAngle - m.forward.z) * 0.25f;
            rollKeep = rollKeep - (0.07f < d ? 0.07f : d);
        } else {
            rollKeep = kOnOneAxle;
            pitchWeight = 1.0f; // 0x871AC8
        }
    } else if (car.wheelCounts[1] == 1.0f && car.wheelCounts[3] == 1.0f) {
        // 0x6CDDC4.
        rollWeight = kOnOneAxle;
        if (m.forward.z < 0.0f) {
            const float d = std::fabs(bh.stoppieAngle - m.forward.z) * 0.3f;
            rollKeep = ((0.1f < d ? 0.1f : d) + 0.9f) * rollKeep;
        }
    }
    const float rollDamp = rollKeep / (local.x * local.x * rollWeight + 1.0f);
    const float pitchDamp = pitchKeep / (local.y * local.y * pitchWeight + 1.0f);
    const float rollPow = pedphys::Pow(rollDamp, c.ts()); // pow (0x822130) stored as a float
    const double pitchPow = PowDouble(pitchDamp, c.ts()); // left on the x87 stack
    const float dRoll = local.x * rollPow - local.x;
    const float dPitch = MulPow(pitchPow, local.y) - local.y;
    const float tm = car.turnMass;
    const Vector3 a{-1.0f * m.up.x * dPitch, -1.0f * m.up.y * dPitch, -1.0f * m.up.z * dPitch};
    ApplyTurnForce(car, {a.x * tm, a.y * tm, a.z * tm}, Add(Multiply3x3(m, car.centreOfMass), m.right)); // 0x59C790
    const Vector3 b{dRoll * m.up.x, dRoll * m.up.y, dRoll * m.up.z};
    ApplyTurnForce(car, {b.x * tm, b.y * tm, b.z * tm}, Add(Multiply3x3(m, car.centreOfMass), m.forward));
}

// CQuadBike::ProcessControlInputs (0x6CE020) after CAutomobile's: the rider's lean follows the
// steering up/down by 0.2 of the gap per time step, within -1..1, and is 0 while the player's
// controls are disabled. The mouse branch (CVehicle::m_bEnableMouseSteering, 0xC1CC02, off by
// default; the port's cars have no mouse steering) is not ported.
void QuadProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    auto& q = c.car.quad;
    const float target = static_cast<float>(-static_cast<std::int32_t>(input.pad.steerUpDown)) * 0.0078125f;
    q.leanInput = (target - q.leanInput) * c.ts() * 0.2f + q.leanInput;
    if (q.leanInput <= -1.0f || q.leanInput < 1.0f) {
        q.leanInput = q.leanInput <= -1.0f ? -1.0f : q.leanInput;
    } else {
        q.leanInput = 1.0f;
    }
    if (input.pad.disablePlayerControls) {
        q.leanInput = 0.0f;
    }
}

// CQuadBike::ProcessAI (0x6CE460) for the player (STATUS_PLAYER), in place of CAutomobile's
// player branch: no PerfectHandling centre of mass, no three-wheel balance, no control in the
// air of CAutomobile and no DoSoftGroundResistance.
void QuadProcessAI(Context& c, const VehicleFrameInput& input) {
    auto& car = c.car;
    const BikeHandling& bh = car.quad.handling;
    car.centreOfMass = car.handling.centreOfMass; // 0x6CE4B2
    if (input.driverLeaving) {
        // 0x6CEAAC: the driver gets out, is dragged out or arrested.
        car.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
        car.brakePedal = 1.0f;
        car.gasPedal = 0.0f;
        return;
    }
    ProcessControlInputs(c, input);
    QuadProcessControlInputs(c, input);
    const Matrix& m = car.matrix;
    const float tm = car.turnMass;
    const float lean = car.quad.leanInput;
    // 0x6CE5B1: the turn speed about the right axis against the lean limits; leaning back lifts
    // the nose (without the brake or the handbrake), leaning forward lowers it (with the brake).
    const float pitch = DotZYX(car.turnSpeed, m.right);
    bool push = false;
    float torque = 0.0f;
    const auto speed = [&] {
        const float v = pedphys::Magnitude(car.moveSpeed); // 0x4082C0
        return v <= 0.1f ? pedphys::Magnitude(car.moveSpeed) : 0.1f;
    };
    if (lean < 0.0f && pitch < bh.leanBackCOM) {
        push = true;
        if (car.numContactWheels == 0) {
            torque = tm * lean * 0.0015f; // 0x871ACC
        } else if (car.brakePedal == 0.0f && !car.IsHandbrakeOn()) {
            const float v = speed();
            torque = bh.leanBackForce * tm * lean * v;
        }
    } else if (lean > 0.0f && pitch > -bh.leanForwardCOM) {
        push = true;
        if (car.numContactWheels == 0) {
            torque = tm * lean * 0.0015f;
        } else if (car.brakePedal > 0.0f) {
            const float v = speed();
            torque = bh.leanForwardForce * tm * lean * v;
        }
    }
    if (push) {
        ApplyTurnForce(car, Scale(m.up, -(c.ts() * torque)), Add(car.centreOfMass, m.forward));
    }
    // 0x6CE7D9: all four wheels in the air, steering turns the quad.
    const auto& ratio = car.wheelsSuspensionCompression;
    if (ratio[0] == 1.0f && ratio[1] == 1.0f && ratio[2] == 1.0f && ratio[3] == 1.0f) {
        float steer = static_cast<float>(input.pad.steerLeftRight) * 0.0078125f;
        if (input.useMouse3rdPerson && std::fabs(steer) < 0.05f) {
            const float mouse = input.mouseX * 0.01f;        // 0x871AD4
            const float low = mouse < -1.5f ? -1.5f : mouse; // 0x420800
            steer = 1.5f < low ? 1.5f : low;                 // 0x404330
        }
        const auto turns = [&](float dot) {
            return (dot < 0.02f && steer < 0.0f) || (dot > -0.02f && steer > 0.0f);
        };
        const auto force = [&] { return Scale(m.right, c.ts() * tm * 0.0015f * steer); };
        if (car.IsHandbrakeOn()) {
            if (turns(DotZYX(car.turnSpeed, m.up))) {
                ApplyTurnForce(car, force(), Add(car.centreOfMass, m.forward));
            }
        } else if (input.pad.accelerate == 0) {
            if (turns(DotZYX(car.turnSpeed, m.forward))) {
                ApplyTurnForce(car, force(), Add(car.centreOfMass, m.up));
            }
        }
    }
    // 0x6CEA39: the rider's animation lean follows the steering.
    const double keep = PowDouble(bh.desiredLean, c.ts());
    const float toward = bh.fullAnimationLean * car.steerAngle /
        (car.handling.steeringLock * std::bit_cast<float>(0x3C8EFA35u)); // 0.0174533 (0x8595EC)
    car.quad.animLean = MulPow(keep, car.quad.animLean) - static_cast<float>(1.0 - keep) * toward;
    // CVehicle::DoDriveByShootings runs in the host (SaBootstrapDriveBy.cpp). CARS_ON_WATER calls
    // CAutomobile::DoHoverSuspensionRatios (0x6A45C0), which is not ported.
    if (input.carsOnWater) {
        ++c.world.unportedPaths;
    }
}

}

}

namespace sa {

using namespace vehphys;

VehiclePhysicsWorld::VehiclePhysicsWorld(CollisionWorld& world, const SurfaceInfos& surfaces)
    : riderCollision(PedPhysicsWorld::MakePedColModel()), world_(world), surfaces_(surfaces) {}

void MakeQuadBike(VehiclePhysicsState& car, const BikeHandling& bikeHandling) {
    car.subTypeOverride = 2;
    car.quad = {};
    car.quad.handling = bikeHandling;
    car.steerAngle = 0.0f;
}

VehiclePhysicsState MakeAutomobile(const VehicleModelSetup& model, const VehicleHandling& handling,
                                   const Vector3& position, float heading) {
    VehiclePhysicsState car;
    car.modelId = model.modelId;
    car.handling = handling;
    car.collision = model.collision;
    car.wheelSizeFront = model.wheelSizeFront;
    car.wheelSizeRear = model.wheelSizeRear;
    SetRotateZOnly(car.matrix, heading);
    car.matrix.position = position;
    car.handlingFlags = handling.handlingFlags;
    // 0x6B0C33: the van, bus, big and low flags from the model flags.
    const std::uint32_t flags = handling.modelFlags;
    std::uint32_t kinds = 0;
    kinds |= (flags & 1) ? 0x100u : 0u;
    kinds |= (flags & 2) ? 0x200u : 0u;
    kinds |= (flags & 8) ? 0x400u : 0u;
    kinds |= (flags & 4) ? 0x800u : 0u;
    car.vehicleFlags |= kinds;
    car.mass = handling.mass;
    car.turnMass = handling.turnMass;
    car.centreOfMass = handling.centreOfMass;
    car.elasticity = 0.05f;
    car.buoyancyConstant = handling.buoyancyConstant;
    car.airResistance = handling.dragMultiplier > 0.01f ? handling.dragMultiplier / 1000.0f * 0.5f
                                                        : handling.dragMultiplier;
    // CAutomobile::SetupSuspensionLines (0x6A65D0).
    ColModel& col = car.collision;
    const bool allocated = col.lines.empty();
    if (allocated) {
        col.lines.assign(4, ColLine{});
    }
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        const Vector3& p = model.wheelPositions[w];
        ColLine& line = col.lines[w];
        car.wheelPosition[w] = p.z;
        line.start = {p.x, p.y, p.z + handling.suspensionUpperLimit};
        const float size = i == 0 || i == 2 ? model.wheelSizeFront : model.wheelSizeRear;
        line.end = {p.x, p.y,
                    handling.suspensionLowerLimit - handling.suspensionUpperLimit - size * 0.5f + line.start.z};
        car.suspensionSpringLength[w] = handling.suspensionUpperLimit - handling.suspensionLowerLimit;
        car.suspensionLineLength[w] = line.start.z - line.end.z;
    }
    const float stiffness = 1.0f - 1.0f / (handling.suspensionForceLevel * 4.0f);
    car.frontHeightAboveRoad = stiffness * car.suspensionSpringLength[0] +
        (model.wheelSizeFront * 0.5f - col.lines[0].start.z);
    car.rearHeightAboveRoad = stiffness * car.suspensionSpringLength[3] +
        (model.wheelSizeRear * 0.5f - col.lines[3].start.z);
    for (int i = 0; i < 4; ++i) {
        const float size = i == 0 || i == 2 ? model.wheelSizeFront : model.wheelSizeRear;
        car.wheelPosition[static_cast<std::size_t>(i)] = size * 0.5f - car.frontHeightAboveRoad;
    }
    if (col.lines[0].end.z < col.boxMin.z) {
        col.boxMin.z = col.lines[0].end.z;
    }
    const float lowCorner = std::sqrt(SquaredXYZ(col.boxMin));
    const float highCorner = std::sqrt(SquaredXYZ(col.boxMax));
    const float corner = lowCorner > highCorner ? lowCorner : highCorner;
    if (corner > col.sphereRadius) {
        col.sphereRadius = corner;
    }
    if ((flags & 0x40000000u) != 0 && allocated) {
        // bForceGroundClearance: spheres are lifted above the lowest wheel bottom.
        const float lowest = (model.modelId == 0x23B ? 0.12f : 0.25f) - car.frontHeightAboveRoad;
        for (ColSphere& sphere : col.spheres) {
            if (sphere.centre.z - sphere.radius < lowest) {
                if (sphere.radius > 0.4f) {
                    const float r = sphere.centre.z - lowest;
                    sphere.radius = 0.4f > r ? 0.4f : r;
                }
                sphere.centre.z = lowest + sphere.radius;
            }
        }
    }
    car.collisionWithoutLines = col;
    car.collisionWithoutLines.lines.clear();
    return car;
}

void VehiclePhysicsWorld::ProcessControl(VehiclePhysicsState& car, const VehicleFrameInput& input) {
    car.playerVehicle = !input.notPlayerVehicle;
    car.missionVehicle = input.missionVehicle;
    ProcessVehicleControl(car,input);
    if (car.kind==VehicleKind::Plane) FinishPlaneControl(car.plane);
}

void VehiclePhysicsWorld::ProcessVehicleControl(VehiclePhysicsState& car, const VehicleFrameInput& input) {
    Context c{*this, car};
    timeStep = input.timeStep;
    timeInMilliseconds = input.timeInMilliseconds;
    frameCounter = input.frameCounter;
    stepRate = input.rate;
    wetRoads = input.wetRoads;
    if (car.kind == VehicleKind::Boat) {
        BoatProcessControl(c, input);
        return;
    }
    if (IsBike(car)) {
        BikeProcessControl(c, input);
        return;
    }
    if (car.IsQuad()) {
        QuadStabilise(c);
    }
    std::uint32_t extraFlags = 0;
    car.doingBurnout = false;
    car.autoFlags &= ~0x40;
    car.vehicleFlags &= ~VehicleFlag::kWarnedPeds;
    car.vehicleLowerFlags &= ~VehicleFlag::kRestingOnPhysical;
    // The driver is in: bDriverLastFrame (bombs are not ported).
    car.vehicleLowerFlags |= VehicleFlag::kDriverLastFrame;
    // 0x6B19B7: ALL_CARS_HAVE_NITRO (or the taxi boost, not ported) installs a nitro that never
    // runs out of boosts.
    if (input.allCarsHaveNitro) {
        car.handlingFlags |= kHandlingNos;
        car.nitroBoosts = 101;
    }
    if (car.IsQuad() && car.status == kStatusPlayer && !input.aiDriven) {
        QuadProcessAI(c, input); // virtual CQuadBike::ProcessAI; other statuses take CAutomobile's
    } else {
        ProcessAI(c, input, extraFlags);
    }
    // CAutomobile::VehicleDamage (CarDamage.h); model controls (tanks, tow trucks, hydraulics,
    // nitro) and car bombs are not ported.
    if (vehicleDamage) {
        vehicleDamage(car);
    }
    ModelControls(c, input);
    if ((car.vehicleFlags & VehicleFlag::kVehicleColProcessed) == 0) {
        ProcessControlCollisionCheck(c, true);
    }
    const bool wasSubmerged = (car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) != 0;
    PhysicalProcessControl(c, input.extraAirResistance);
    car.water = {};
    if (car.modelId == 460) {
        // 0x6B217D: the Skimmer floats with CVehicle::ProcessBoatControl and its boat handling,
        // which the port has for boats only; it is kept out of the water.
        car.vehicleFlags &= ~VehicleFlag::kIsDrowning;
        car.physicalFlags &= ~(VehiclePhysicalFlag::kSubmergedInWater | VehiclePhysicalFlag::kTouchingWater);
        ++unportedPaths;
    } else {
        AutomobileProcessBuoyancy(c, input);
    }
    // 0x6B21D6: submerged this frame and not before (a collision with the water does not count:
    // the flag CPhysical::ProcessControl cleared is the one read).
    if (!wasSubmerged && (car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) != 0) {
        car.water.resetBreath = true;
    }
    if ((car.autoFlags & 0x80) == 0) {
        for (int i = 0; i < 4; ++i) {
            const auto w = static_cast<std::size_t>(i);
            const float rest = 1.0f - car.suspensionSpringLength[w] / car.suspensionLineLength[w];
            car.wheelsSuspensionCompression[w] = (car.wheelsSuspensionCompression[w] - rest) / (1.0f - rest);
        }
    }
    ProcessSuspension(c);
    std::array<Vector3, 4> contactPoints{};
    std::array<Vector3, 4> contactSpeeds{};
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (!(car.wheelsSuspensionCompression[w] < 1.0f)) {
            contactPoints[w] = Multiply3x3(car.matrix, car.collision.lines[w].end);
        } else {
            car.wheelSkidmarkMuddy[w] = 0;
            car.wheelSkidmarkType[w] = Surfaces().GetSkidmarkType(car.wheelColPoint[w].surfaceB);
            if (car.wheelSkidmarkType[w] == 2) {
                car.wheelSkidmarkMuddy[w] = 1;
            }
            contactPoints[w] = Sub(car.wheelColPoint[w].point, car.matrix.position);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        contactSpeeds[w] = GetSpeed(car, contactPoints[w]);
    }
    const float speedForward = DotZYX(car.moveSpeed, car.matrix.forward);
    // bAudioChangingGear is set by the engine sound (not ported): the shift kick of 0x6B24D0.
    const float brake = car.brakePedal * car.handling.brakeDeceleration * timeStep;
    car.numDriveWheelsOnGroundLastFrame = car.numDriveWheelsOnGround;
    car.numContactWheels = 0;
    car.numDriveWheelsOnGround = 0;
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (!(car.wheelsSuspensionCompression[w] < 1.0f)) {
            float count = car.wheelCounts[w] - timeStep;
            if (!(count > 0.0f)) {
                count = 0.0f;
            }
            car.wheelCounts[w] = count;
            if (!(count > 0.0f)) {
                continue;
            }
        } else {
            car.wheelCounts[w] = 4.0f;
        }
        ++car.numContactWheels;
        const char drive = car.handling.transmission.driveType;
        if (drive == '4' || (drive == 'F' && (i == 0 || i == 2)) || (drive == 'R' && (i == 1 || i == 3))) {
            ++car.numDriveWheelsOnGround;
        }
    }
    std::uint8_t cheat = 0;
    if ((car.handlingFlags & kHandlingNos) != 0 && car.tireTemperature < 0.0f) {
        cheat = 2;
    } else if ((extraFlags & 1) != 0 || input.perfectHandling) {
        cheat = 1;
    }
    float acceleration = 0.0f;
    if ((car.vehicleFlags & VehicleFlag::kEngineOn) != 0 && (car.handling.modelFlags & 0x6000000u) == 0) {
        float speed = speedForward;
        acceleration = CalculateDriveAcceleration(car, timeStep, car.gasPedal, car.currentGear, speed,
                                                  &car.inertiaValue1, &car.inertiaValue2,
                                                  car.numDriveWheelsOnGround, cheat, stepRate) /
            car.velocityFrequency;
    }
    float traction;
    if (car.status == kStatusPhysics) {
        traction = car.carTraction * car.handling.tractionMultiplier * kTractionScale;
    } else {
        traction = kTractionScale * car.handling.tractionMultiplier;
    }
    traction = traction * 0.25f / car.velocityFrequency;
    // 0x6B2838: PerfectHandling grips four times as hard (the Vortex branch, model 539, is not
    // ported); the other cars also get more grip and drive (0x6B2884).
    if (input.perfectHandling) {
        traction = traction * 4.0f;
    }
    if (input.notPlayerVehicle && ((extraFlags & 1) != 0 || input.perfectHandling)) {
        traction = traction * 1.2f;
        acceleration = acceleration * 1.4f;
        if ((extraFlags & 2) != 0 || input.perfectHandling) {
            traction = traction * 1.3f;
            acceleration = acceleration * 1.4f;
        }
    }
    // Steering limited by the grip at speed (0x6B28D6).
    float factor = 1.0f;
    if (speedForward > 0.01f && (car.wheelCounts[0] > 0.0f || car.wheelCounts[1] > 0.0f) &&
        car.status == kStatusPlayer) {
        const float speedRight = DotZYX(car.moveSpeed, car.matrix.right);
        const float grip = Surfaces().GetAdhesiveLimit(kSurfaceWheelBase, kSurfaceTarmac);
        float x = grip * traction * kSteerTractionCheck * 4.0f / (speedForward * speedForward);
        if (1.0f < x) {
            x = 1.0f;
        }
        const float lock = car.handling.steeringLock * std::bit_cast<float>(0x3C8EFA35u);
        // CRT asin (0x821E70) keeps the precision control (single) and returns
        // fpatan(x, sqrt((1 + x) * (1 - x))); Unicorn evaluates fpatan as a binary64 atan2.
        const float cosine = std::sqrt((1.0f + x) * (1.0f - x));
        const double a64 = x < 1.0f ? std::atan2(static_cast<double>(x), static_cast<double>(cosine))
                                    : 1.5707963267948966;
        const float a = DivRound24(a64, lock);
        if ((car.steerAngle < 0.0f && speedRight > 0.05f) || (car.steerAngle > 0.0f && speedRight < -0.05f) ||
            car.IsHandbrakeOn() || 1.0f < a) {
            factor = 1.0f;
        } else {
            factor = a;
        }
    }
    car.steerAngle = static_cast<float>(Mul24(factor, car.steerAngle)); // 0x6B2A2E, see 0x6ADCED
    const bool rearFirst = (car.handlingFlags & kHandlingProcRearFirst) != 0;
    const float frontSteer = (car.handlingFlags & kHandlingSteerRear) != 0 ? -999.0f : car.steerAngle;
    if (!rearFirst) {
        ProcessCarWheelPair(c, 0, 2, frontSteer, contactSpeeds.data(), contactPoints.data(), traction, acceleration,
                            brake, true);
    }
    float rearSteer = -999.0f;
    if ((car.handlingFlags & kHandlingSteerRear) != 0) {
        rearSteer = -car.steerAngle;
    } else if ((car.handlingFlags & kHandlingHbRearSteer) != 0) {
        rearSteer = car.secondSteerAngle;
    }
    ProcessCarWheelPair(c, 1, 3, rearSteer, contactSpeeds.data(), contactPoints.data(), traction, acceleration, brake,
                        false);
    if (rearFirst) {
        ProcessCarWheelPair(c, 0, 2, frontSteer, contactSpeeds.data(), contactPoints.data(), traction, acceleration,
                            brake, true);
    }
    if (car.kind==VehicleKind::Heli) HeliProcessFlyingCarStuff(c,input);
    if (car.kind==VehicleKind::Plane) PlaneProcessFlyingCarStuff(c,input);
    if (car.kind==VehicleKind::Automobile) AutomobileFlyingCarStuff(car,input);
    // Sirens, horns and the pad's shake are not ported; the fire and the explosion are CarDamage.h.
    if (carOnFire) {
        carOnFire(car);
    }
    float spin = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        const char drive = car.handling.transmission.driveType;
        const bool driven = ((i == 0 || i == 2) && drive != 'R') || ((i == 1 || i == 3) && drive != 'F');
        if (!(car.wheelCounts[w] > 0.0f) && (car.gasPedal > 0.5f || car.gasPedal < -0.5f) && driven) {
            spin = spin + 10.0f; // WHEELSPIN_INAIR_TARGET_RATE (0x8D349C)
        } else if (car.wheelStates[w] == 1) {
            spin = spin + 1.0f;  // WHEELSPIN_TARGET_RATE (0x8D3498)
        }
        car.wheelsSuspensionCompressionPrev[w] = car.wheelsSuspensionCompression[w];
        car.wheelsSuspensionCompression[w] = 1.0f;
    }
    spin = car.handling.transmission.driveType == '4' ? spin * 0.25f : spin * 0.5f;
    const float rate = spin < car.wheelSpinForAudio ? 0.7f : 0.95f;
    const double p = PowDouble(rate, timeStep);
    // 1 - p, (1 - p) * spin and p * audio stay on the x87 stack until the sum is stored.
    car.wheelSpinForAudio = static_cast<float>(Add24(Mul24(Add24(1.0, -p), spin), Mul24(p, car.wheelSpinForAudio)));
    car.vehicleFlags &= ~(VehicleFlag::kVehicleColProcessed | VehicleFlag::kAudioChangingGear);
    // CCarCtrl::ScanForPedDanger and the hydraulics' turn are not ported.
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0 &&
        (car.physicalFlags & VehiclePhysicalFlag::kCollidable) != 0) {
        car.moveSpeed = {};
        car.turnSpeed = {};
        car.frictionMoveSpeed = {};
        car.frictionTurnSpeed = {};
        return;
    }
    // 0x6B33C0: a car at rest with no gas stops creeping.
    // 0x6B345E: a plane with nonzero flight throttle must keep its small takeoff impulses.
    if ((car.kind != VehicleKind::Plane || car.plane.throttle == 0.f) &&
        car.gasPedal == 0.0f && std::fabs(car.moveSpeed.x) < 0.005f && std::fabs(car.moveSpeed.y) < 0.005f &&
        std::fabs(car.moveSpeed.z) < 0.005f &&
        (car.miscComponentAngle == 0 || car.miscComponentAngle == car.miscComponentAnglePrev) &&
        (car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) == 0) {
        const auto& prev = car.wheelsSuspensionCompressionPrev;
        if (prev[0] < 1.0f || prev[1] < 1.0f || prev[2] < 1.0f || prev[3] < 1.0f) {
            car.moveSpeed = {};
            car.turnSpeed.z = 0.0f;
        }
    }
}

void VehiclePhysicsWorld::ProcessFrame(VehiclePhysicsState& car, const VehicleFrameInput& input) {
    ProcessControl(car, input);
    ProcessCollisionPasses(car);
    if (car.kind != VehicleKind::Boat) {
        PreRender(car);
    }
}

void VehiclePhysicsWorld::ProcessCollisionPasses(VehiclePhysicsState& car) {
    VehiclePhysicsState* const one[]{&car};
    ProcessCollisionPasses(one);
}

void VehiclePhysicsWorld::ProcessCollisionPasses(std::span<VehiclePhysicsState* const> cars) {
    std::vector<VehiclePassEntry> entries;
    entries.reserve(cars.size());
    for (VehiclePhysicsState* car : cars) {
        entries.push_back({this, car});
    }
    ProcessVehicleCollisionPasses(entries);
}

void ProcessVehicleCollisionPasses(std::span<const VehiclePassEntry> cars) {
    const auto safe = [](const VehiclePhysicsState& car) {
        return (car.entityFlags & VehicleEntityFlag::kIsInSafePosition) != 0;
    };
    const auto stuck = [](VehiclePhysicsState& car) { car.entityFlags |= VehicleEntityFlag::kIsStuck; };
    // CWorld::bNoMoreCollisionTorque and CWorld::bSecondShift are one global each; every world
    // here keeps a copy (secondShift keeps its last value through the collision rounds).
    const auto setTorque = [&cars](bool value) {
        for (const VehiclePassEntry& e : cars) {
            e.world->noMoreCollisionTorque = value;
        }
    };
    const auto setShift = [&cars](bool value) {
        for (const VehiclePassEntry& e : cars) {
            e.world->secondShift = value;
        }
    };
    const auto collisionRound = [&cars, &safe]() {
        for (const VehiclePassEntry& e : cars) {
            if (!safe(*e.state)) {
                e.world->ProcessCollision(*e.state);
            }
        }
    };
    setTorque(false);
    collisionRound();
    setTorque(true);
    for (int i = 0; i < 4; ++i) {
        collisionRound();
    }
    for (const VehiclePassEntry& e : cars) {
        if (!safe(*e.state)) {
            stuck(*e.state);
            e.world->ProcessCollision(*e.state);
            if (!safe(*e.state)) {
                stuck(*e.state);
            }
        }
    }
    setShift(false);
    for (const VehiclePassEntry& e : cars) {
        if (!safe(*e.state)) {
            e.world->ProcessShift(*e.state);
            if (!safe(*e.state)) {
                stuck(*e.state);
            }
        }
    }
    setShift(true);
    for (const VehiclePassEntry& e : cars) {
        VehiclePhysicsState* car = e.state;
        if (!safe(*car)) {
            e.world->ProcessShift(*car);
            if (!safe(*car)) {
                stuck(*car);
                if (car->status == kStatusPlayer) {
                    // The stuck player damping of CWorld::Process (0x568952).
                    VehiclePhysicsWorld& world = *e.world;
                    const double damp = PowDouble(0.707f, world.timeStep);
                    car->moveSpeed = {MulPow(damp, car->moveSpeed.x), MulPow(damp, car->moveSpeed.y),
                                      MulPow(damp, car->moveSpeed.z)};
                    vehphys::Context c{world, *car};
                    vehphys::ApplyMoveSpeed(c);
                    vehphys::ApplyTurnSpeed(c);
                }
            }
        }
    }
    // CTimer::ms_fTimeStep is the frame's again after the sub-steps; the ped's routines read
    // their world's copy.
    for (const VehiclePassEntry& e : cars) {
        if (e.world->pedWorld) {
            e.world->pedWorld->timeStep = e.world->timeStep;
            e.world->pedWorld->stepRate = e.world->stepRate;
        }
    }
}

}

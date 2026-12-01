#include "VehiclePhysicsInternal.h"
#include "FollowCameraMath.h"

#include "PlayerControl.h"

#include <cstddef>

// CBike::ProcessControl (0x6B9250) with CBike::ProcessAI (0x6BC930, player branch) and
// ProcessControlInputs (0x6BE310), ported from the gta_sa.exe 1.0 US disassembly (x87 at single
// precision, so each operation rounds to float in the order written). These functions are not
// reversed in gta-reversed, which served only for names and field offsets
// (docs/notes/bikes.ru.md lists the left-out branches).
namespace sa::vehphys {
namespace {

constexpr float kDegToRad = std::bit_cast<float>(0x3C8EFA35u);     // 0.0174533 (0x8595EC)
constexpr float kOneOver255 = std::bit_cast<float>(0x3B808081u);   // 0x859A3C
constexpr float kTractionScale = std::bit_cast<float>(0x3B83126Eu); // 0xC1C818, as CAutomobile's
constexpr float kStillLean = std::bit_cast<float>(0x3E32B8C3u);    // 0.174533 (0x871498)
constexpr float kBoostForce = std::bit_cast<float>(0x3AD1B718u);   // 0.0016 (0x87149C)
constexpr std::uint8_t kStatusAbandoned = 4;
constexpr float kSideStandLean = std::bit_cast<float>(0x3E860A92u); // 0x858F1C, 15 degrees
constexpr std::uint8_t kStatusWrecked = 5;
constexpr std::uint32_t kHandlingProcRearFirst = 0x800000;
constexpr std::int32_t kAnimBikeStill = 195;
constexpr std::int32_t kAnimBikeFwd = 199;
// m_nBikeFlags (+0x614).
constexpr std::uint8_t kBikePickedUp = 0x8;
constexpr std::uint8_t kBikeOnSideStand = 0x10;
constexpr std::uint8_t kBikePlayerBoost = 0x20;

float Stat(const VehicleFrameInput& input, std::size_t id) { return input.statModifiers[id]; }

float Magnitude(const Vector3& v) { return std::sqrt(SquaredXYZ(v)); }

Vector3 ScaleBy(float f, const Vector3& v) { return {f * v.x, f * v.y, f * v.z}; } // 0x40FE90

// CBike::ProcessControlInputs (0x6BE310) for the pad (keyboard steering; the mouse steering
// branch of CVehicle::m_bEnableMouseSteering is not ported).
void ProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    auto& bike = c.car;
    auto& b = bike.bike;
    const VehiclePadInput& pad = input.pad;
    const float forward = DotZYX(bike.moveSpeed, bike.matrix.forward);
    if (pad.exitVehicle || pad.handbrake) {
        bike.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
    } else {
        bike.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    }
    const float steerInput = static_cast<float>(-static_cast<std::int32_t>(pad.steerLeftRight)) * 0.0078125f;
    const float leanInput = static_cast<float>(-static_cast<std::int32_t>(pad.steerUpDown)) * 0.0078125f;
    if (c.rate().scaled) {
        // Sim-rate: the share of the gap one 30 FPS frame closes, taken to this step
        // (HighFpsFixes steerInputRate).
        const float slew = c.rate().Share(c.ts() / c.rate().frames * 0.2f);
        bike.rawSteerAngle = (steerInput - bike.rawSteerAngle) * slew + bike.rawSteerAngle;
        b.leanForward = (leanInput - b.leanForward) * slew + b.leanForward;
    } else {
        bike.rawSteerAngle = (steerInput - bike.rawSteerAngle) * c.ts() * 0.2f + bike.rawSteerAngle;
        b.leanForward = (leanInput - b.leanForward) * c.ts() * 0.2f + b.leanForward;
    }
    if (!(bike.rawSteerAngle > -1.0f)) {
        bike.rawSteerAngle = -1.0f;
    } else if (!(bike.rawSteerAngle < 1.0f)) {
        bike.rawSteerAngle = 1.0f;
    }
    if (!(b.leanForward > -1.0f)) {
        b.leanForward = -1.0f;
    } else if (!(b.leanForward < 1.0f)) {
        b.leanForward = 1.0f;
    }
    const std::int32_t pedal = static_cast<std::int32_t>(pad.accelerate) - static_cast<std::int32_t>(pad.brake);
    const float gasInput = static_cast<float>(pedal) * kOneOver255;
    if (std::fabs(forward) < 0.01f) {
        if (static_cast<float>(pad.accelerate) > 150.0f && static_cast<float>(pad.brake) > 150.0f &&
            bike.kind != VehicleKind::Bmx) {
            bike.gasPedal = static_cast<float>(pad.accelerate) * kOneOver255;
            b.brakesOn = 1;
            bike.brakePedal = static_cast<float>(pad.brake) * kOneOver255;
        } else {
            bike.gasPedal = gasInput;
            bike.brakePedal = 0.0f;
        }
    } else if (!(forward < 0.0f)) {
        if (!(gasInput < 0.0f)) {
            bike.gasPedal = gasInput;
            bike.brakePedal = 0.0f;
        } else {
            bike.gasPedal = 0.0f;
            bike.brakePedal = -gasInput;
        }
    } else if (gasInput < 0.0f) {
        bike.gasPedal = gasInput;
        bike.brakePedal = 0.0f;
    } else {
        bike.brakePedal = gasInput;
        bike.gasPedal = 0.0f;
    }
    // The square goes through the static 0xC1C804: the x87 product is rounded with the wide
    // exponent first, so a tiny angle rounds twice, as in CAutomobile (0x6ADCED).
    float shaped = static_cast<float>(Mul24(bike.rawSteerAngle, bike.rawSteerAngle));
    if (bike.rawSteerAngle < 0.0f) {
        shaped = -shaped;
    }
    bike.steerAngle = static_cast<float>(Mul24(Mul24(bike.handling.steeringLock, kDegToRad), shaped));
    if ((bike.vehicleFlags & VehicleFlag::kComedyControls) != 0) {
        const std::uint32_t time = c.world.timeInMilliseconds;
        if ((time & 0x3C00u) < 0x3000u) {
            bike.gasPedal = 1.0f;
        }
        if ((((time >> 10) + 6u) & 0xFu) < 12u) {
            bike.brakePedal = 0.0f;
        }
        bike.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
        bike.steerAngle = (time & 0x800u) != 0 ? bike.steerAngle + std::bit_cast<float>(0x3DA3D70Au)  // 0.08
                                                : bike.steerAngle - std::bit_cast<float>(0x3CF5C28Fu); // 0.03
    }
    if (pad.disablePlayerControls) {
        // 0x6BE954 (CGameLogic::GameState != 2): a full stop, the speed held under 0.28.
        bike.brakePedal = 1.0f;
        bike.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
        bike.gasPedal = 0.0f;
        const float speed = Magnitude(bike.moveSpeed);
        if (speed > std::bit_cast<float>(0x3E8F5C29u)) { // 0.28
            const float scale = std::bit_cast<float>(0x3E8F5C29u) / speed;
            bike.moveSpeed = {scale * bike.moveSpeed.x, scale * bike.moveSpeed.y, scale * bike.moveSpeed.z};
        }
    }
}

// The rider's weight shift of CBike::ProcessAI (0x6BCA68 / 0x6BCB31): a torque about the right
// axis, applied at the local centre of mass plus the forward axis.
void LeanTorque(Context& c, const VehicleFrameInput& input, float force, float pedal) {
    auto& bike = c.car;
    const float speed = Magnitude(bike.moveSpeed);
    const float limited = 0.1f < speed ? 0.1f : speed;       // 0x404330
    const float scaled = limited / 0.1f;
    const float larger = scaled > pedal ? scaled : pedal;      // 0x420800
    const float amount = force * bike.turnMass * bike.bike.leanForward * limited * (larger + pedal) * 0.5f;
    const float torque = Stat(input, 11) * amount;
    const Vector3 point = Add(bike.centreOfMass, bike.matrix.forward);
    ApplyTurnForce(bike, ScaleBy(-(c.ts() * torque), bike.matrix.up), point);
}

// CBike::ProcessAI (0x6BC930), STATUS_PLAYER.
// CBike::ProcessAI's STATUS_ABANDONED (0x6BCDFB) and STATUS_WRECKED (0x6BCF29) cases, and CBmx's
// (0x6C1D33, 0x6C1E87): no pedal, the handbrake on while (nearly) still or on the side stand,
// and the riderless bike keeps no balance (extraFlags stays without bit 2) unless somebody sits
// on it. m_nHornCounter (+0x514), which both clear, is the host's horn; nobody here sets
// bIsBeingCarJacked (+0x42A bit 3), whose branch would hold the bike with the brake. Returns
// false for the other statuses.
bool RiderlessAI(Context& c, std::uint32_t& extraFlags) {
    auto& bike = c.car;
    auto& b = bike.bike;
    const bool bmx = bike.kind == VehicleKind::Bmx;
    if (bike.status == kStatusAbandoned) {
        bike.brakePedal = 0.0f;
        // CVector::MagnitudeSqr (0x406DA0) in CBike, the same sum written out in CBmx.
        if (SquaredXYZ(bike.moveSpeed) < std::bit_cast<float>(0x3C23D70Au) || (b.flags & kBikeOnSideStand) != 0) { // 0x858C58, 0.01
            bike.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
        } else {
            bike.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
        }
        bike.gasPedal = 0.0f;
        if (b.hasRider && (b.flags & kBikeOnSideStand) == 0) {
            extraFlags += 2;
        }
        b.animLeanLeft = 0.0f;
        b.animLeanForward = 0.0f;
        b.flags &= 0x7F;
        if (bmx) {
            b.controlPedaling = 0.0f;
        }
        return true;
    }
    if (bike.status == kStatusWrecked) {
        bike.brakePedal = std::bit_cast<float>(0x3D4CCCCDu); // 0.05
        bike.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
        bike.steerAngle = 0.0f;
        bike.gasPedal = 0.0f;
        b.flags &= 0x7F;
        b.animLeanLeft = 0.0f;
        b.animLeanForward = 0.0f;
        if (bmx) {
            b.controlPedaling = 0.0f;
        }
        return true;
    }
    return false;
}

// CBike::ProcessAI and CBmx::ProcessAI, STATUS_PHYSICS (0x6BCD7A, 0x6C1C5A): the controls
// CCarCtrl::SteerAICarWithPhysics chose (VehicleFrameInput::ai*, as CAutomobile's), the bike under
// the rider's weight (extra flag 2), no boost and not picked up. CCarAI::UpdateCarAI and the horn
// (PlayHornIfNecessary) are the host's; nobody here sets bIsBeingCarJacked (+0x42A bit 3), whose
// branch would hold the bike with the handbrake and the brake. Returns false for a bike the AI
// does not drive.
bool PhysicsAI(Context& c, const VehicleFrameInput& input, std::uint32_t& extraFlags) {
    if (!input.aiDriven) {
        return false;
    }
    auto& bike = c.car;
    bike.steerAngle = input.aiSteerAngle;
    bike.gasPedal = input.aiGasPedal;
    bike.brakePedal = input.aiBrakePedal;
    if (input.aiHandbrake) {
        bike.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
    } else {
        bike.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    }
    extraFlags += 2;
    bike.bike.flags &= static_cast<std::uint8_t>(0x7F & ~kBikePickedUp);
    return true;
}

void ProcessAI(Context& c, const VehicleFrameInput& input, std::uint32_t& extraFlags) {
    auto& bike = c.car;
    auto& b = bike.bike;
    const BikeHandling& bh = b.handling;
    if (RiderlessAI(c, extraFlags) || PhysicsAI(c, input, extraFlags)) {
        return;
    }
    extraFlags += 2;
    b.flags &= static_cast<std::uint8_t>(~kBikePickedUp);
    if (b.hasRider) {
        ProcessControlInputs(c, input);
    }
    if (b.leanForward < 0.0f) {
        bike.centreOfMass.y = bh.leanBackCOM * b.leanForward + bike.handling.centreOfMass.y;
        if ((bike.brakePedal == 0.0f && !bike.IsHandbrakeOn()) || bike.numContactWheels == 0) {
            LeanTorque(c, input, bh.leanBackForce, bike.gasPedal);
        }
    } else {
        bike.centreOfMass.y = bh.leanForwardCOM * b.leanForward + bike.handling.centreOfMass.y;
        if (bike.brakePedal < 0.0f || bike.numContactWheels == 0) {
            LeanTorque(c, input, bh.leanForwardForce, bike.brakePedal);
        }
    }
    BikeDoSoftGroundResistance(c, extraFlags);
}

struct WheelSetup {
    std::array<Vector3, 4> contactPoint{}, springDir{}, contactSpeed{};
    std::array<float, 4> springLimit{};
    float traction{}, brake{}, driveAcceleration{};
    float frontBrakeBias{}, rearBrakeBias{}, frontTraction{}, rearTraction{};
    int frontLine{}, rearLine{};
    Vector3 frontOffset{}, rearOffset{};
    bool knockedOver{};
};

// The front wheel of CBike::ProcessControl: at 0x6BAC51 before the rear wheel, or at 0x6BB575
// after it (handling flag PROCESS_REAR_WHEEL_1ST), which differs in two details.
void FrontWheel(Context& c, WheelSetup& w, bool afterRear) {
    auto& bike = c.car;
    auto& world = c.world;
    if (!(bike.wheelCounts[0] > 0.0f) && !(bike.wheelCounts[1] > 0.0f)) {
        // Once a frame without the time step (sim-rate: shares of a 30 FPS frame; HighFpsFixes
        // bikeWheelSpin).
        bike.wheelSpeed[0] = bike.wheelSpeed[0] * c.rate().Decay(0.95f);
        bike.wheelRotation[0] = afterRear ? bike.wheelSpeed[0] * c.ts() + bike.wheelRotation[0]
                                          : c.rate().PerFrame(bike.wheelSpeed[0]) + bike.wheelRotation[0];
        return;
    }
    float sine = 0.0f;
    float cosine = 0.0f;
    Steer(bike.bike.barSteerAngle, sine, cosine);
    Vector3 fwd = Multiply3x3(bike.matrix, {-sine, cosine, 0.0f});
    ColPoint& point = bike.wheelColPoint[static_cast<std::size_t>(w.frontLine)];
    const Vector3& n = point.normal;
    const float along = (fwd.y * n.y + fwd.z * n.z) + fwd.x * n.x;
    fwd = {fwd.x - along * n.x, fwd.y - along * n.y, fwd.z - along * n.z};
    Normalise(fwd);
    Vector3 right = CrossProduct(fwd, n);
    Normalise(right);
    if (!afterRear && w.knockedOver) {
        right.z = 0.0f;
    }
    world.bikeWheelThrust = 0.0f;
    point.surfaceA = kSurfaceWheelBase;
    float adhesion = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) * w.traction;
    float destab = 1.0f;
    if (bike.bike.brakingSlide > 0.0f) {
        const auto group = static_cast<int>(world.Surfaces().GetAdhesionGroup(point.surfaceB));
        if (group == 1 || group == 3) {
            destab = std::bit_cast<float>(0x3F666666u); // 0.9
        } else if (group == 2) {
            destab = std::bit_cast<float>(0x3F333333u); // 0.7
        }
    }
    if (bike.status == kStatusPlayer) {
        adhesion = world.Surfaces().GetWetMultiplier(point.surfaceB, world.wetRoads) * adhesion;
    }
    if (bike.wheelStatus[0] == 1) {
        adhesion = adhesion * 0.4f;
    }
    world.bikeWheelStates[0] = bike.wheelStates[0];
    const Vector3 speed = GetSpeed(bike, w.frontOffset);
    ProcessBikeWheel(c, fwd, right, speed, w.frontOffset, 2, world.bikeWheelThrust, w.frontBrakeBias * w.brake,
                     adhesion * w.frontTraction, destab, 0, bike.wheelSpeed[0], world.bikeWheelStates[0], 0,
                     bike.wheelStatus[0]);
}

void RearWheel(Context& c, WheelSetup& w, std::uint32_t extraFlags) {
    auto& bike = c.car;
    auto& world = c.world;
    const float ts = c.ts();
    if (!(bike.wheelCounts[2] > 0.0f) && !(bike.wheelCounts[3] > 0.0f)) {
        if (bike.IsHandbrakeOn()) {
            bike.wheelSpeed[1] = 0.0f;
        } else if (w.driveAcceleration != 0.0f) {
            if (w.driveAcceleration > 0.0f) {
                if (bike.wheelSpeed[1] < 1.0f) {
                    bike.wheelSpeed[1] = bike.wheelSpeed[1] - 0.1f;
                }
            } else if (bike.wheelSpeed[1] > -1.0f) {
                bike.wheelSpeed[1] = bike.wheelSpeed[1] + 0.05f;
            }
        }
        bike.wheelRotation[1] = ts * bike.wheelSpeed[1] + bike.wheelRotation[1];
        return;
    }
    float brake = w.brake;
    float traction = w.traction;
    Vector3 fwd = bike.matrix.forward;
    ColPoint& point = bike.wheelColPoint[static_cast<std::size_t>(w.rearLine)];
    const Vector3& n = point.normal;
    const float along = (fwd.y * n.y + fwd.z * n.z) + fwd.x * n.x;
    fwd = {fwd.x - along * n.x, fwd.y - along * n.y, fwd.z - along * n.z};
    Normalise(fwd);
    Vector3 right = CrossProduct(fwd, n);
    Normalise(right);
    if (w.knockedOver) {
        right.z = 0.0f;
    }
    const Matrix& m = bike.matrix;
    if (bike.IsHandbrakeOn()) {
        brake = 20000.0f;
        bike.tireTemperature = 1.0f;
    } else if (bike.bike.brakesOn != 0) {
        // The burnout turns the bike about its rear wheel with the steering (0x6BB148).
        const float f = bike.steerAngle * bike.turnMass * std::bit_cast<float>(0xBA378034u); // -0.0007
        brake = 0.0f;
        traction = 0.0f;
        // 0x6BB1D1: the contact point goes as the force and the torque as the point.
        ApplyTurnForce(bike, w.contactPoint[2], {f * m.right.x * ts, f * m.right.y * ts, f * m.right.z * ts});
    } else if (bike.tireTemperature < 1.0f && bike.gasPedal > 0.75f) {
        traction = w.traction * bike.tireTemperature;
        const float f = (1.0f - bike.tireTemperature) * bike.steerAngle * bike.turnMass *
            std::bit_cast<float>(0xBA378034u);
        // 0x6BB1D1: the contact point goes as the force and the torque as the point.
        ApplyTurnForce(bike, w.contactPoint[2], {f * m.right.x * ts, f * m.right.y * ts, f * m.right.z * ts});
    }
    if (world.bikeWheelThrust > 0.0f && w.brake > 0.0f) {
        w.brake = 0.0f;
    }
    world.bikeWheelThrust = w.driveAcceleration;
    point.surfaceA = kSurfaceWheelBase;
    float adhesion = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) * traction;
    float destab = 1.0f;
    if (bike.bike.brakingSlide > 0.0f) {
        const auto group = static_cast<int>(world.Surfaces().GetAdhesionGroup(point.surfaceB));
        if (group == 1 || group == 3) {
            destab = std::bit_cast<float>(0x3F666666u); // 0.9
        } else if (group == 2) {
            destab = std::bit_cast<float>(0x3F333333u); // 0.7
        }
    }
    if (bike.status == kStatusPlayer) {
        adhesion = world.Surfaces().GetWetMultiplier(point.surfaceB, world.wetRoads) * adhesion;
    }
    if (bike.wheelStatus[1] == 1) {
        adhesion = adhesion * 0.4f;
    }
    world.bikeWheelStates[1] = bike.wheelStates[1];
    const Vector3 speed = GetSpeed(bike, w.rearOffset);
    ProcessBikeWheel(c, fwd, right, speed, w.rearOffset, 2, world.bikeWheelThrust, brake * w.rearBrakeBias,
                     adhesion * w.rearTraction, destab, 1, bike.wheelSpeed[1], world.bikeWheelStates[1], 1,
                     bike.wheelStatus[1]);
    if ((extraFlags & 4) != 0 && (world.bikeWheelStates[1] == 1 || world.bikeWheelStates[1] == 2)) {
        world.bikeWheelStates[1] = 0;
    }
}

// The roll and pitch damping of a ridden bike (0x6B93DA): the turn speed in the bike's axes is
// damped, harder about the roll axis on one wheel (wheelies and stoppies).
void DampRollAndPitch(Context& c, const VehicleFrameInput& input) {
    auto& bike = c.car;
    const BikeHandling& bh = bike.bike.handling;
    const Matrix& m = bike.matrix;
    const Vector3 local = VectorTimesMatrix(bike.turnSpeed, m);
    float roll = std::bit_cast<float>(0x3F7FDF3Bu); // 0.9995 (0x8D3238)
    float rollWeight = 1.0f;
    if (bike.status == kStatusPlayer) {
        const auto& ratio = bike.wheelsSuspensionCompression;
        if (!(ratio[0] < 1.0f) && !(ratio[1] < 1.0f)) {
            rollWeight = 100.0f;
            const float skill = Stat(input, 13) * 0.2f;
            if ((ratio[2] < 1.0f || ratio[3] < 1.0f) && m.forward.z > 0.0f) {
                const float d = std::fabs(bh.wheelieAngle - m.forward.z) * skill;
                roll = d > 0.05f ? roll - 0.05f : roll - d;
            } else {
                roll = std::bit_cast<float>(0x3F7AE148u); // 0.98
            }
        } else if (!(bike.wheelCounts[2] > 0.0f) && !(bike.wheelCounts[3] > 0.0f)) {
            rollWeight = 100.0f;
            const float limit = Stat(input, 13) * std::bit_cast<float>(0x3D99999Au); // 0.075
            const float skill = Stat(input, 13) * 0.25f;
            if (m.forward.z < 0.0f) {
                const float d = std::fabs(bh.stoppieAngle - m.forward.z) * skill;
                roll = ((d > limit ? limit : d) + 0.9f) * roll;
            }
        }
    }
    const float rollDamp = roll / (local.x * local.x * rollWeight + 1.0f);
    const float pitchDamp = std::bit_cast<float>(0x3F666666u) / (1000.0f * local.y * local.y + 1.0f); // 0.9
    const float rollPow = pedphys::Pow(rollDamp, c.ts());
    const double pitchPow = PowDouble(pitchDamp, c.ts());
    const float dRoll = local.x * rollPow - local.x;
    const float dPitch = MulPow(pitchPow, local.y) - local.y;
    const float tm = bike.turnMass;
    const Vector3 a{-1.0f * m.up.x * dPitch, -1.0f * m.up.y * dPitch, -1.0f * m.up.z * dPitch};
    ApplyTurnForce(bike, {a.x * tm, a.y * tm, a.z * tm}, Add(Multiply3x3(m, bike.centreOfMass), m.right));
    const Vector3 b{dRoll * m.up.x, dRoll * m.up.y, dRoll * m.up.z};
    ApplyTurnForce(bike, {b.x * tm, b.y * tm, b.z * tm}, Add(Multiply3x3(m, bike.centreOfMass), m.forward));
}

// The wheelie (0x6BC357) and stoppie (0x6BC68C) balance of the player's bike.
void WheelieAndStoppie(Context& c, const VehicleFrameInput& input, const Vector3& comWorld) {
    auto& bike = c.car;
    const BikeHandling& bh = bike.bike.handling;
    const Matrix& m = bike.matrix;
    const float ts = c.ts();
    const float tm = bike.turnMass;
    const auto& counts = bike.wheelCounts;
    const Vector3 point = Add(comWorld, m.forward);
    if (!(counts[0] > 0.0f) && !(counts[1] > 0.0f) && m.forward.z > 0.0f && (counts[2] > 0.0f || counts[3] > 0.0f)) {
        float x = bh.wheelieAngle - m.forward.z;
        if (x > 0.15f) {
            x = 0.3f - x;
            if (!(0.0f <= x)) {
                x = 0.0f;
            }
        } else if (x < std::bit_cast<float>(0xBDA3D70Au)) { // -0.08
            x = std::bit_cast<float>(0xBE0F5C29u) - x;       // -0.14
            if (0.0f < x) {
                x = 0.0f;
            }
        }
        const float speed = Magnitude(bike.moveSpeed);
        const float limited = speed > 0.1f ? 0.1f : speed;
        const float g = Stat(input, 12) * (x * bh.wheelieStability * limited);
        const float t = g * tm * ts * 0.5f;
        ApplyTurnForce(bike, {t * m.up.x, t * m.up.y, t * m.up.z}, point);
        const float steer = bh.wheelieSteer * bike.bike.barSteerAngle * tm * ts * 0.5f;
        ApplyTurnForce(bike, {steer * m.right.x, steer * m.right.y, steer * m.right.z}, point);
        const float k = Magnitude(bike.moveSpeed) * bike.mass * bh.wheelieSteer * bike.bike.barSteerAngle * ts * 0.01f;
        const float s = Magnitude(bike.moveSpeed);
        ApplyMoveForce(bike, {k * m.right.x * s, k * m.right.y * s, k * m.right.z * s});
        bike.bike.leanAngle = ts * bike.bike.barSteerAngle * -0.1f + bike.bike.leanAngle;
        return;
    }
    if (!(counts[2] > 0.0f) && !(counts[3] > 0.0f) && m.forward.z < 0.0f && (counts[0] > 0.0f || counts[1] > 0.0f)) {
        float x = bh.stoppieAngle - m.forward.z;
        if (x > 0.15f) {
            x = 0.3f - x;
            if (!(0.0f <= x)) {
                x = 0.0f;
            }
        } else if (x < -0.15f) {
            x = -0.3f - x;
            if (0.0f < x) {
                x = 0.0f;
            }
        }
        const float speed = Magnitude(bike.moveSpeed);
        const float limited = 0.1f >= speed ? speed : 0.1f;
        const float g = Stat(input, 12) * (x * bh.stoppieStability * limited);
        const float t = g * tm * ts * 0.5f;
        ApplyTurnForce(bike, {t * m.up.x, t * m.up.y, t * m.up.z}, point);
        const Vector3& v = bike.moveSpeed;
        const float k = ((v.z * m.right.z + v.y * m.right.y) + m.right.x * v.x) * tm * ts * 0.05f;
        Vector3 out = CrossProduct({0.0f, 0.0f, 1.0f}, m.right);
        Normalise(out);
        const float f = -k;
        ApplyTurnForce(bike, {f * m.right.x, f * m.right.y, f * m.right.z}, {-out.x, -out.y, -out.z});
    }
}

constexpr std::int32_t kAnimBikeBack = 198;
constexpr std::int32_t kAnimDriveByLeft = 202;
constexpr std::int32_t kAnimDriveByRight = 203;
constexpr std::int32_t kAnimDriveByFront = 204;
constexpr std::int32_t kAnimBunnyHop = 206;
constexpr std::int32_t kAnimPedal = 207;
constexpr std::int32_t kAnimSprint = 208;
constexpr std::uint16_t kAnimPlaying = 1;
constexpr std::uint16_t kAnimAutoRemove = 4;
constexpr std::int32_t kModelMountainBike = 0x1FE;

// CBmx::ProcessBunnyHop (0x6C0590): holding the jump button crouches the rider through the
// first fifth of BIKE_BUNNYHOP; letting go plays the rest, whose end launches the bike.
void BmxBunnyHop(Context& c, const VehicleFrameInput& input) {
    auto& bmx = c.car;
    auto& b = bmx.bike;
    PlayerMoveAnims* anims = b.hasRider ? input.rider : nullptr;
    AnimAssociationState* hop = anims ? anims->GetAssociation(kAnimBunnyHop) : nullptr;
    const auto fadeOut = [&] {
        hop->flags = static_cast<std::uint16_t>(hop->flags | kAnimPlaying | kAnimAutoRemove);
        hop->blendDelta = -8.0f;
    };
    if (bmx.status != kStatusPlayer || !anims) {
        if (hop) {
            fadeOut();
        }
        return;
    }
    const VehiclePadInput& pad = input.pad;
    const float ts = c.ts();
    if (pad.leftShoulder1 && !pad.leftShoulder1Before && !pad.disablePlayerControls && b.controlJump == 0.0f) {
        b.controlJump = ts + b.controlJump;
        hop = anims->BlendAnimation(b.animGroup, kAnimBunnyHop, 8.0f);
        anims->SetCurrentTime(*hop, 0.0f);
        hop->flags = static_cast<std::uint16_t>(hop->flags & ~kAnimPlaying);
    }
    bool held = false;
    if (b.controlJump > 0.0f) {
        if (!pad.disablePlayerControls) {
            if (!hop) {
                b.controlJump = 0.0f;
                return;
            }
            held = true;
            if (pad.leftShoulder1) {
                if ((hop->flags & kAnimPlaying) == 0) {
                    const float jump = ts + b.controlJump;
                    b.controlJump = jump > 25.0f ? 25.0f : jump;
                    anims->SetCurrentTime(*hop, b.controlJump / 25.0f * 0.2f);
                }
            } else if ((hop->flags & kAnimPlaying) == 0) {
                if (hop->currentTime < 0.2f) {
                    anims->SetCurrentTime(*hop, (0.2f - hop->currentTime) / 0.2f * (hop->totalTime - 0.2f) + 0.2f);
                }
                hop->flags = static_cast<std::uint16_t>(hop->flags | kAnimPlaying);
                hop->speed = 1.5f;
                b.bunnyHopCallbackSet = true;
            }
        } else {
            b.controlJump = 0.0f;
        }
    }
    if (!hop) {
        return;
    }
    if (!held) {
        fadeOut();
    }
    if (hop->blendAmount > 0.5f) {
        bmx.gasPedal = 0.0f;
        if (input.bmxRider) {
            input.bmxRider->SetMoveSpeed(0.0f);
        }
        const auto& ratio = bmx.wheelsSuspensionCompression;
        if (!bmx.IsHandbrakeOn() &&
            (ratio[0] < 1.0f || ratio[1] < 1.0f || ratio[2] < 1.0f || ratio[3] < 1.0f)) {
            b.freewheeling = true;
        }
    }
}

// The pedals of CBmx::ProcessAI (0x6C184E): sprint taps through the player's sprint energy.
void BmxPedals(Context& c, const VehicleFrameInput& input, BmxRider& rider) {
    auto& bmx = c.car;
    auto& b = bmx.bike;
    const AnimAssociationState* sprint = input.rider ? input.rider->GetAssociation(kAnimSprint) : nullptr;
    bool sprinting = rider.ControlButtonSprint() > 1.2f;
    if (!sprinting && rider.GetButtonSprintResults() > 1.0f && sprint && sprint->blendAmount > 0.5f) {
        sprinting = true;
    }
    if (sprinting) {
        b.flags |= kBikePlayerBoost;
        b.controlPedaling = rider.MoveSpeed();
        return;
    }
    float rate = 1.0f - static_cast<float>(input.pad.accelerate) * kOneOver255 * 0.5f;
    rate = 0.5f > rate ? 0.5f : rate;
    rider.HandleSprintEnergy(false, rate);
    if (rider.GetButtonSprintResults() > 0.0f) {
        b.controlPedaling = std::bit_cast<float>(0x409CCCCDu); // 4.9
        if (bmx.gasPedal == 0.0f && bmx.brakePedal == 0.0f) {
            bmx.gasPedal = 1.0f;
        }
    } else if (!(rider.TimeCanRun() < 0.0f)) {
        b.controlPedaling = 0.0f;
    } else if (input.pad.sprint) {
        b.controlPedaling = std::bit_cast<float>(0x409CCCCDu);
    } else {
        const float slower = b.controlPedaling - 0.4f;
        b.controlPedaling = 0.0f > slower ? 0.0f : slower;
    }
}

// CBmx::ProcessAI (0x6C1470), STATUS_PLAYER: the rider's weight, steering in the air, the bunny
// hop and pedalling (sprint taps through the player's sprint energy).
void BmxProcessAI(Context& c, const VehicleFrameInput& input, std::uint32_t& extraFlags) {
    auto& bmx = c.car;
    auto& b = bmx.bike;
    const BikeHandling& bh = b.handling;
    const Matrix& m = bmx.matrix;
    const float ts = c.ts();
    b.freewheeling = false;
    if (RiderlessAI(c, extraFlags)) {
        return; // 0x6C19FE: with no rider and no pedalling the tail does nothing
    }
    const auto& ratio = bmx.wheelsSuspensionCompression;
    if (PhysicsAI(c, input, extraFlags)) {
        // 0x6C1CBB: the pedalling the AI started (SteerAICarWithPhysicsHeadingForTarget) dies
        // away, twice as fast below 5 for a car with +0x42F bit 1; then the tail at 0x6C19FE.
        if (b.controlPedaling > 0.0f) {
            float fade = b.controlPedaling > 5.0f ? ts * 0.02f : ts * 0.01f;
            if (!(b.controlPedaling > 5.0f) && (bmx.vehicleLowerFlags & 0x2000000u) != 0) {
                fade = fade + fade;
            }
            b.controlPedaling = b.controlPedaling - fade;
            if (b.controlPedaling < 0.0f) {
                b.controlPedaling = 0.0f;
            }
        }
    } else {
        extraFlags += 2;
        b.flags &= static_cast<std::uint8_t>(~kBikePickedUp);
        if (!b.hasRider) {
            return;
        }
        ProcessControlInputs(c, input);
        const auto lean = [&](float value) {
            ApplyTurnForce(bmx, ScaleBy(-(ts * value), m.up), Add(bmx.centreOfMass, m.forward));
        };
        if (b.leanForward < 0.0f) {
            bmx.centreOfMass.y = bh.leanBackCOM * b.leanForward + bmx.handling.centreOfMass.y;
            if ((bmx.brakePedal == 0.0f && !bmx.IsHandbrakeOn()) || bmx.numContactWheels == 0) {
                const float speed = Magnitude(bmx.moveSpeed);
                const float limited = speed > 0.1f ? 0.1f : speed;
                const float pedal = bmx.modelId == 0x1D4 ? bmx.gasPedal * 0.7f + 0.3f : (bmx.gasPedal + 1.0f) * 0.5f;
                lean(pedal * bh.leanBackForce * bmx.turnMass * b.leanForward * limited);
            }
        } else {
            bmx.centreOfMass.y = bh.leanForwardCOM * b.leanForward + bmx.handling.centreOfMass.y;
            if (bmx.brakePedal < 0.0f || bmx.numContactWheels == 0) {
                const float speed = Magnitude(bmx.moveSpeed);
                const float limited = speed > 0.1f ? 0.1f : speed;
                lean(bh.leanForwardForce * bmx.turnMass * limited * b.leanForward);
            }
        }
        BikeDoSoftGroundResistance(c, extraFlags);
        if (ratio[0] == 1.0f && ratio[1] == 1.0f && ratio[2] == 1.0f && ratio[3] == 1.0f) {
            // 0x6C175B: in the air the steering spins the bike about its up axis.
            const float spin = DotZYX(bmx.turnSpeed, m.up);
            const std::int16_t steer = input.pad.steerLeftRight;
            if ((spin < 0.04f && steer < 0) || (-0.04f < spin && steer > 0)) {
                const float f = static_cast<float>(steer) * 0.0078125f * bmx.turnMass * ts * 0.002f;
                ApplyTurnForce(bmx, ScaleBy(f, m.right), m.forward);
            }
        }
        BmxBunnyHop(c, input);
        if (BmxRider* rider = input.bmxRider) {
            BmxPedals(c, input, *rider);
        }
    }
    // 0x6C1A04: leaning forward or back or shooting from the saddle stops the pedals.
    if (input.rider) {
        PlayerMoveAnims& anims = *input.rider;
        const AnimAssociationState* leaning = anims.GetAssociation(kAnimBikeFwd);
        if (!leaning || !(leaning->blendAmount >= 0.5f)) {
            leaning = anims.GetAssociation(kAnimBikeBack);
        }
        const AnimAssociationState* shoot = anims.GetAssociation(kAnimDriveByLeft);
        if (!shoot || !(shoot->blendAmount >= 0.5f)) {
            shoot = anims.GetAssociation(kAnimDriveByRight);
        }
        if (!shoot || !(shoot->blendAmount >= 0.5f)) {
            shoot = anims.GetAssociation(kAnimDriveByFront);
        }
        if ((leaning && leaning->blendAmount > 0.5f) || (shoot && shoot->blendAmount > 0.5f)) {
            bmx.gasPedal = 0.0f;
            const auto& r = bmx.wheelsSuspensionCompression;
            if (!bmx.IsHandbrakeOn() && (r[0] < 1.0f || r[1] < 1.0f || r[2] < 1.0f || r[3] < 1.0f)) {
                b.freewheeling = true;
            }
            return;
        }
    }
    // 0x6C1ED7: pedalling hard pushes the bike on while the rear wheel is down.
    if (!(b.controlPedaling > 5.0f) || (!(ratio[2] < 1.0f) && !(ratio[3] < 1.0f))) {
        return;
    }
    static_assert(offsetof(VehicleHandling, transmission) + offsetof(Transmission, maxFlatVelocity) == 0x88);
    float push = 2.4f - DotZYX(bmx.moveSpeed, m.forward) / bmx.handling.transmission.maxFlatVelocity * 1.5f;
    if (!(push <= 2.0f)) {
        push = 2.0f;
    } else if (push < 0.0f) {
        push = 0.0f;
    }
    if (bmx.status == kStatusPlayer) {
        push = Stat(input, 5) * push;
    } else if ((bmx.vehicleLowerFlags & 0x2000000u) != 0) {
        push = push * 1.25f;
    }
    const float f = ts * bmx.mass * 0.3f * push * 0.008f;
    ApplyMoveForce(bmx, {f * m.forward.x, f * m.forward.y, f * m.forward.z});
}

// The tail of CBmx::ProcessControl (0x6BFA30): the rider's pedalling rocks the bike.
void BmxPedalLean(Context& c, const VehicleFrameInput& input) {
    auto& bmx = c.car;
    auto& b = bmx.bike;
    if ((bmx.entityFlags & VehicleEntityFlag::kWasPostponed) != 0 || bmx.status != kStatusPlayer || !b.hasRider ||
        !input.rider) {
        return;
    }
    const bool mountainBike = bmx.modelId == kModelMountainBike;
    const auto rock = [](const AnimAssociationState& a, float start) {
        const float x = a.currentTime / a.totalTime * std::bit_cast<float>(0x40C90FDBu) + start; // 2 pi
        return static_cast<float>(Mul24(std::sin(static_cast<double>(x)), a.blendAmount));
    };
    const AnimAssociationState* sprint = input.rider->GetAssociation(kAnimSprint);
    if (sprint && sprint->blendAmount > 0.01f) {
        const float mult = mountainBike ? std::bit_cast<float>(0x3DB22D0Eu) : std::bit_cast<float>(0x3E99999Au);
        b.sprintLeanAngle = rock(*sprint, std::bit_cast<float>(0x3FC90FDBu)) * mult; // pi / 2
        return;
    }
    const float mult = mountainBike ? std::bit_cast<float>(0x3CA3D70Au) : std::bit_cast<float>(0x3D8F5C29u);
    const AnimAssociationState* pedal = input.rider->GetAssociation(kAnimPedal);
    if (pedal && pedal->blendAmount > 0.01f) {
        // The pedal phase starts at the zero-initialised static 0xC1C820.
        b.leanAngle = rock(*pedal, 0.0f) * mult + b.leanAngle;
    }
    b.sprintLeanAngle = b.sprintLeanAngle * c.rate().Decay(0.95f); // sim-rate: HighFpsFixes bmxSprintLean
}

// 0x6B97C9..0x6B9A3D: an abandoned or wrecked bike that has stopped falls asleep. Its averaged
// speeds (CPhysical +0x74 and +0x80, m_vecForce and m_vecTorque here) and the moving speed
// (+0xD4) stay under the status's limits for more than ten frames (m_nFakePhysics +0xB8), or it
// sits wedged (no speed at all, not collided, the last rear ratio short of 1): speeds go to
// zero and the physics are skipped. FUN_00424100, which could keep it awake, returns 0.
bool BikeSleep(Context& c) {
    auto& bike = c.car;
    auto& b = bike.bike;
    if ((bike.entityFlags & VehicleEntityFlag::kIsStuck) != 0 ||
        (bike.status != kStatusAbandoned && bike.status != kStatusWrecked) || (b.flags & kBikePickedUp) != 0) {
        return false;
    }
    bool wedged = false;
    if ((bike.vehicleFlags & VehicleFlag::kVehicleColProcessed) == 0 && bike.moveSpeed.x == 0.0f &&
        bike.moveSpeed.y == 0.0f && bike.moveSpeed.z == 0.0f &&
        std::bit_cast<std::uint32_t>(bike.wheelsSuspensionCompressionPrev[3]) != 0x3F800000u) {
        wedged = true;
    }
    const bool wrecked = bike.status == kStatusWrecked;
    const float moveLimit = std::bit_cast<float>(wrecked ? 0x3BC49BA6u : 0x3B449BA6u);   // 0.006, 0.003
    const float turnLimit = std::bit_cast<float>(wrecked ? 0x3AC49BA6u : 0x3A6BEDFBu);   // 0.0015, 0.0009
    const float movingLimit = std::bit_cast<float>(wrecked ? 0x3C75C28Fu : 0x3BA3D70Au); // 0.015, 0.005
    bike.force = {(bike.force.x + bike.moveSpeed.x) / 2.0f, (bike.force.y + bike.moveSpeed.y) / 2.0f,
                  (bike.force.z + bike.moveSpeed.z) / 2.0f};
    bike.torque = {(bike.torque.x + bike.turnSpeed.x) / 2.0f, (bike.torque.y + bike.turnSpeed.y) / 2.0f,
                   (bike.torque.z + bike.turnSpeed.z) / 2.0f};
    const float ts = c.ts();
    const float move = moveLimit * ts;
    const float turn = turnLimit * ts;
    const bool still = SquaredXYZ(bike.force) <= move * move && SquaredXYZ(bike.torque) <= turn * turn &&
                       bike.movingSpeed < movingLimit;
    if (!still && !wedged) {
        bike.fakePhysics = 0;
        return false;
    }
    bike.fakePhysics = static_cast<std::uint8_t>(bike.fakePhysics + 1);
    if (bike.fakePhysics <= 10 && !wedged) {
        return false;
    }
    if (!wedged || bike.fakePhysics > 10) {
        bike.fakePhysics = 10;
    }
    bike.moveSpeed = {};
    bike.turnSpeed = {};
    return true;
}

// 0x6B9B3B..0x6B9C35: the sleeping bike's frame. On the side stand the handlebars turn to 20
// degrees and the lean settles towards the frame's tilt plus 15 degrees.
void BikeSkipPhysics(Context& c) {
    auto& bike = c.car;
    auto& b = bike.bike;
    SkipPhysics(bike);
    bike.vehicleFlags &= ~(VehicleFlag::kVehicleColProcessed | VehicleFlag::kAudioChangingGear);
    if ((b.flags & kBikeOnSideStand) == 0) {
        return;
    }
    const float ts = c.ts();
    if (b.barSteerAngle < std::bit_cast<float>(0x3EB2B8C3u)) { // 0x8631B4, 20 degrees
        b.barSteerAngle = ts * std::bit_cast<float>(0x3C8EFA35u) + b.barSteerAngle; // 0x8595EC, 1 degree
    }
    const float keep = pedphys::Pow(std::bit_cast<float>(0x3F7851ECu), ts); // 0x866FD0, 0.97
    float tilt = bike.matrix.right.z;
    if (tilt > 1.0f) {
        tilt = 1.0f;
    } else if (-1.0f > tilt) {
        tilt = -1.0f;
    }
    const float kept = keep * b.desiredLeanAngle;
    const float target = static_cast<float>(Add24(follow_camera::Asin(tilt), static_cast<double>(kSideStandLean)));
    b.desiredLeanAngle = kept - (1.0f - keep) * target;
    b.leanAngle = b.desiredLeanAngle;
}

// CBike::ProcessControl (0x6B9250) for the player's bike.
void BikeControl(Context& c, const VehicleFrameInput& input) {
    auto& bike = c.car;
    auto& b = bike.bike;
    auto& world = c.world;
    const VehicleHandling& h = bike.handling;
    const BikeHandling& bh = b.handling;
    const ColModel& col = bike.collision;
    auto& ratio = bike.wheelsSuspensionCompression;
    const float ts = c.ts();
    bike.vehicleFlags &= ~VehicleFlag::kWarnedPeds;
    b.brakesOn = 0;
    b.flags &= static_cast<std::uint8_t>(~kBikePlayerBoost);
    bike.vehicleLowerFlags &= ~VehicleFlag::kRestingOnPhysical;
    if (b.hasRider) {
        if (b.testPedCollision == 1) {
            b.testPedCollision = 2;
        } else if (b.testPedCollision < 1) {
            b.testPedCollision = 1;
        }
    } else {
        b.testPedCollision = 0;
    }
    std::uint32_t extraFlags = 0;
    if (bike.kind == VehicleKind::Bmx) {
        BmxProcessAI(c, input, extraFlags);
    } else {
        ProcessAI(c, input, extraFlags);
    }
    if (bike.status == kStatusSimple) {
        return;
    }
    if ((b.flags & kBikeOnSideStand) != 0 &&
        (std::fabs(bike.matrix.right.z) > 0.35f || std::fabs(bike.matrix.forward.z) > 0.5f)) {
        b.flags &= static_cast<std::uint8_t>(~kBikeOnSideStand);
    }
    if ((extraFlags & 2) == 0 && (b.flags & (kBikePickedUp | kBikeOnSideStand)) == 0) {
        bike.centreOfMass = {h.centreOfMass.x, h.centreOfMass.y, bh.noPlayerCOMZ};
    } else {
        DampRollAndPitch(c, input);
        if (bike.status != kStatusPlayer) {
            bike.centreOfMass = h.centreOfMass;
        }
    }
    // The objects the bike rests on (m_aGroundPhysicalPtrs, 0x6B9A44) are not ported (no ground
    // physicals here).
    // 0x6B9A95: CBike::VehicleDamage(0, ..., WEAPON_RAMMEDBYCAR) through the vtable
    // (KnockOffBike.h, BikeVehicleDamage); null leaves the bike undamaged.
    if (c.world.vehicleDamage) {
        c.world.vehicleDamage(bike);
    }
    bool knockedOver = (b.flags & kBikePickedUp) != 0;
    if (bike.damageIntensity > 0.0f &&
        std::fabs(DotZYX(bike.lastCollisionImpactVelocity, bike.matrix.right)) > 0.5f &&
        SquaredXYZ(bike.moveSpeed) < 0.1f) {
        knockedOver = true;
    }
    // 0x6B9B2D: a sleeping abandoned or wrecked bike skips its physics (BikeSleep).
    const auto physics = [&]() {
        if ((bike.vehicleFlags & VehicleFlag::kVehicleColProcessed) == 0) {
            ProcessControlCollisionCheck(c, true);
        }
        if ((extraFlags & 2) == 0 && (b.flags & (kBikePickedUp | kBikeOnSideStand)) == 0) {
            // 0x6B9C5C: a riderless bike's front wheel turns half a degree a step towards the side
            // it leans to, up to 25 degrees.
            const float turn = ts * std::bit_cast<float>(0x3C0EFA35u); // 0x8631D4
            if (bike.matrix.right.z < 0.0f) {
                if (bike.steerAngle > std::bit_cast<float>(0xBEDF66F3u)) { // 0x8714A4, -25 degrees
                    bike.steerAngle = bike.steerAngle - turn;
                }
            } else if (bike.steerAngle < std::bit_cast<float>(0x3EDF66F3u)) { // 0x8714A0
                bike.steerAngle = turn + bike.steerAngle;
            }
        }
        const float savedAirResistance = bike.airResistance;
        if (bike.status == kStatusPlayer && b.hasRider && input.rider) {
            // Pedalling hard (BIKE_FWD): less drag, and a push forward at speed (0x6B9CDD).
            const AnimAssociationState* push = input.rider->GetAssociation(kAnimBikeFwd);
            if (push && push->blendAmount > 0.5f && push->currentTime > std::bit_cast<float>(0x3D75C28Fu) &&
                push->currentTime < std::bit_cast<float>(0x3E0F5C29u)) { // 0.06, 0.14
                bike.airResistance = bike.airResistance * (input.extraAirResistance ? std::bit_cast<float>(0x3F59999Au)
                                                                                   : std::bit_cast<float>(0x3F19999Au));
                if (bike.gasPedal > 0.5f && DotZYX(bike.moveSpeed, bike.matrix.forward) > 0.25f) {
                    ApplyMoveForce(bike, ScaleBy(ts * bike.mass * kBoostForce, bike.matrix.forward));
                    b.flags |= kBikePlayerBoost;
                }
            }
        }
        PhysicalProcessControl(c, input.extraAirResistance);
        bike.airResistance = savedAirResistance;
        // CBike::ProcessBuoyancy (0x6B5FB0) out of water.
        bike.vehicleFlags &= ~VehicleFlag::kIsDrowning;
        bike.physicalFlags &= ~(VehiclePhysicalFlag::kSubmergedInWater | VehiclePhysicalFlag::kTouchingWater);
        // 0x6B9E55: the line ratios measured from the top of the spring.
        for (int i = 0; i < 4; ++i) {
            const auto l = static_cast<std::size_t>(i);
            const float rest = 1.0f - bike.suspensionSpringLength[l] / bike.suspensionLineLength[l];
            ratio[l] = (ratio[l] - rest) / (1.0f - rest);
        }
        WheelSetup w;
        w.knockedOver = knockedOver;
        for (int i = 0; i < 4; ++i) {
            const auto l = static_cast<std::size_t>(i);
            if (!(ratio[l] < 1.0f)) {
                continue;
            }
            const Vector3& p = bike.wheelColPoint[l].point;
            w.contactPoint[l] = {p.x - bike.matrix.position.x, p.y - bike.matrix.position.y, p.z - bike.matrix.position.z};
            const ColLine& line = col.lines[l];
            w.springDir[l] = Multiply3x3(bike.matrix, Sub(line.end, line.start));
            Normalise(w.springDir[l]);
        }
        bike.wheelSkidmarkType[0] = 0;
        bike.wheelSkidmarkType[1] = 0;
        bike.wheelSkidmarkMuddy[0] = 0;
        bike.wheelSkidmarkMuddy[1] = 0;
        for (int i = 0; i < 4; ++i) {
            const auto l = static_cast<std::size_t>(i);
            if (!(ratio[l] < 1.0f)) {
                w.contactPoint[l] = Multiply3x3(bike.matrix, col.lines[l].end);
                continue;
            }
            float bias = h.suspensionBias;
            if (i >= 2) {
                bias = 1.0f - bias;
            }
            ColPoint& point = bike.wheelColPoint[l];
            if (point.normal.z > 0.35f) {
                ApplySpringCollisionAlt(c, h.suspensionForceLevel, w.springDir[l], w.contactPoint[l], ratio[l], bias,
                                        point.normal, w.springLimit[l]);
            } else {
                ApplySpringCollision(c, h.suspensionForceLevel, w.springDir[l], w.contactPoint[l], ratio[l], bias,
                                     w.springLimit[l]);
            }
            const auto wheel = static_cast<std::size_t>(i >= 2 ? 1 : 0);
            bike.wheelSkidmarkType[wheel] = world.Surfaces().GetSkidmarkType(point.surfaceB);
            if (bike.wheelSkidmarkType[wheel] == 2) {
                bike.wheelSkidmarkMuddy[wheel] = 1;
            }
        }
        for (std::size_t l = 0; l < 4; ++l) {
            w.contactSpeed[l] = GetSpeed(bike, w.contactPoint[l]);
        }
        // 0x6BA1E0: a line on ground flatter than 0.35 pushes along the ground normal.
        const auto alongNormal = [&](int first, int second) {
            const auto a = static_cast<std::size_t>(first);
            const auto b2 = static_cast<std::size_t>(second);
            if (!(ratio[a] < 1.0f) && !(ratio[b2] < 1.0f)) {
                return;
            }
            const Vector3 n1 = ratio[a] < 1.0f ? bike.wheelColPoint[a].normal : bike.wheelColPoint[b2].normal;
            if (n1.z > 0.35f) {
                w.springDir[a] = Neg(n1);
            }
            const Vector3 n2 = ratio[b2] < 1.0f ? bike.wheelColPoint[b2].normal : bike.wheelColPoint[a].normal;
            if (n2.z > 0.35f) {
                w.springDir[b2] = Neg(n2);
            }
        };
        alongNormal(0, 1);
        alongNormal(2, 3);
        for (std::size_t l = 0; l < 4; ++l) {
            if (ratio[l] < 1.0f) {
                ApplySpringDampening(c, h.suspensionDampingLevel, w.springLimit[l], w.springDir[l], w.contactPoint[l],
                                     w.contactSpeed[l]);
            }
        }
        for (std::size_t l = 0; l < 4; ++l) {
            w.contactSpeed[l] = GetSpeed(bike, w.contactPoint[l]);
        }
        float forwardSpeed = DotZYX(bike.moveSpeed, bike.matrix.forward);
        w.driveAcceleration = CalculateDriveAcceleration(bike, ts, bike.gasPedal, bike.currentGear, forwardSpeed, nullptr,
                                                         nullptr, bike.numDriveWheelsOnGround,
                                                         input.perfectHandling ? 1 : 0) / // 0x6BA5EC
            bike.velocityFrequency;
        w.brake = h.brakeDeceleration * bike.brakePedal * ts;
        w.frontBrakeBias = h.brakeBias + h.brakeBias;
        w.rearBrakeBias = (1.0f - h.brakeBias) + (1.0f - h.brakeBias);
        w.frontTraction = h.tractionBias + h.tractionBias;
        w.rearTraction = 2.0f - w.frontTraction;
        bike.numDriveWheelsOnGroundLastFrame = bike.numDriveWheelsOnGround;
        bike.numContactWheels = 0;
        bike.numDriveWheelsOnGround = 0;
        for (int i = 0; i < 4; ++i) {
            const auto l = static_cast<std::size_t>(i);
            if (ratio[l] < 1.0f) {
                bike.wheelCounts[l] = 4.0f;
            } else {
                float count = bike.wheelCounts[l] - ts;
                if (!(count > 0.0f)) {
                    count = 0.0f;
                }
                bike.wheelCounts[l] = count;
                if (!(count > 0.0f)) {
                    continue;
                }
            }
            ++bike.numContactWheels;
            if (i >= 2) {
                bike.numDriveWheelsOnGround = 1;
            }
            const Vector3& n = bike.wheelColPoint[l].normal;
            if (bike.numContactWheels == 1) {
                b.averageGroundNormal = n;
            } else {
                b.averageGroundNormal = Add(b.averageGroundNormal, n);
            }
        }
        if (bike.numContactWheels > 0) {
            const float inverse = 1.0f / static_cast<float>(bike.numContactWheels);
            b.averageGroundNormal = ScaleBy(inverse, b.averageGroundNormal);
            const Vector3& a = b.averageGroundNormal;
            const Vector3& up = bike.matrix.up;
            if ((up.z * a.z + up.y * a.y) + up.x * a.x < -0.5f) {
                b.averageGroundNormal = {a.x * -1.0f, a.y * -1.0f, a.z * -1.0f};
            }
        } else {
            b.averageGroundNormal = {0.0f, 0.0f, 1.0f};
        }
        w.frontLine = ratio[0] < ratio[1] ? 0 : 1;
        w.frontOffset = Multiply3x3(bike.matrix,
            {0.0f, col.lines[0].start.y,
             (col.lines[0].start.z - ratio[static_cast<std::size_t>(w.frontLine)] * bike.suspensionSpringLength[0]) -
                 bike.wheelSizeFront * 0.5f});
        w.rearLine = ratio[2] < ratio[3] ? 2 : 3;
        w.rearOffset = Multiply3x3(bike.matrix,
            {0.0f, col.lines[3].start.y,
             (col.lines[2].start.z - ratio[static_cast<std::size_t>(w.rearLine)] * bike.suspensionSpringLength[2]) -
                 bike.wheelSizeRear * 0.5f});
        w.traction = h.tractionMultiplier * b.extraTractionMultiplier * kTractionScale * 0.25f;
        // The steering the front wheel gets: limited by the grip at speed (0x6BAA88).
        if (bike.status != kStatusPlayer && (b.flags & kBikeOnSideStand) != 0 && (b.flags & kBikePickedUp) == 0) {
            // 0x6BA9F9: a bike standing on its side stand turns its bars to 20 degrees.
            if (b.barSteerAngle < std::bit_cast<float>(0x3EB2B8C3u)) { // 0x8631B4
                b.barSteerAngle = ts * std::bit_cast<float>(0x3CD67750u) + b.barSteerAngle; // 0x8631A8
            }
        } else if (std::fabs(bike.moveSpeed.x) < 0.01f && std::fabs(bike.moveSpeed.y) < 0.01f && bike.steerAngle == 0.0f) {
            b.barSteerAngle = MulPow(PowDouble(std::bit_cast<float>(0x3F75C28Fu), ts), b.barSteerAngle); // 0.96
        } else {
            float limit = 1.0f;
            if (forwardSpeed > 0.01f && (bike.wheelCounts[0] > 0.0f || bike.wheelCounts[1] > 0.0f) &&
                bike.status == kStatusPlayer) {
                float x = world.Surfaces().GetAdhesiveLimit(kSurfaceWheelBase, kSurfaceTarmac) * bh.speedSteer *
                    w.traction * 4.0f;
                const auto group = static_cast<int>(world.Surfaces().GetAdhesionGroup(
                    bike.wheelColPoint[static_cast<std::size_t>(w.rearLine)].surfaceB));
                if (group == 3 || group == 4) {
                    x = x * bh.slipSteer;
                }
                x = x / (forwardSpeed * forwardSpeed);
                if (1.0f < x) {
                    x = 1.0f;
                }
                const float cosine = std::sqrt((1.0f + x) * (1.0f - x));
                const double angle = std::atan2(static_cast<double>(x), static_cast<double>(cosine));
                limit = DivRound24(angle, h.steeringLock * kDegToRad);
                if ((bike.steerAngle < 0.0f && b.leanAngle < 0.0f) || (bike.steerAngle > 0.0f && b.leanAngle > 0.0f)) {
                    limit = limit + limit;
                }
                if (1.0f < limit) {
                    limit = 1.0f;
                }
            }
            if (bike.status != kStatusPlayer) {
                limit = 1.0f;
            }
            b.barSteerAngle = limit * bike.steerAngle;
        }
        const Vector3 previousSpeed = bike.moveSpeed;
        const bool rearFirst = (h.handlingFlags & kHandlingProcRearFirst) != 0;
        if (!rearFirst) {
            FrontWheel(c, w, false);
            if ((extraFlags & 4) != 0 && (world.bikeWheelStates[0] == 1 || world.bikeWheelStates[0] == 2)) {
                world.bikeWheelStates[0] = 0;
            }
        }
        RearWheel(c, w, extraFlags);
        if (b.brakesOn != 0 && bike.wheelStates[1] == 1) {
            const float t = bike.tireTemperature - ts * 0.002f;
            bike.tireTemperature = t;
            if (t < 0.0f) {
                bike.tireTemperature = 0.0f;
            }
        } else if (bike.tireTemperature < 1.0f) {
            bike.tireTemperature = ts * 0.005f + bike.tireTemperature;
        }
        if (rearFirst) {
            FrontWheel(c, w, true);
            if ((extraFlags & 4) != 0 && (world.bikeWheelStates[0] == 1 || world.bikeWheelStates[0] == 2)) {
                world.bikeWheelStates[0] = 0;
            }
        }
        // The lean the bike takes into the turn (0x6BB87A).
        float still = 0.0f;
        if (b.hasRider && input.rider) {
            if (const AnimAssociationState* rest = input.rider->GetAssociation(kAnimBikeStill)) {
                still = rest->blendAmount * kStillLean;
            }
        }
        if (knockedOver) {
            b.averageGroundNormal = {0.0f, 0.0f, 1.0f};
            Vector3 side = CrossProduct(bike.matrix.forward, b.averageGroundNormal);
            Normalise(side);
            b.averageGroundNormal = CrossProduct(side, bike.matrix.forward);
            Normalise(b.averageGroundNormal);
        }
        if ((extraFlags & 2) != 0 || (b.flags & kBikePickedUp) != 0) {
            b.groundRight = CrossProduct(bike.matrix.forward, b.averageGroundNormal);
            Normalise(b.groundRight);
            float lateral;
            if (bike.numContactWheels == 0) {
                lateral = bike.steerAngle / (h.steeringLock * kDegToRad) * ts * std::bit_cast<float>(0xBB83126Fu); // -0.004
            } else {
                Vector3 delta;
                if ((bike.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0) {
                    delta = Sub(previousSpeed, b.oldSpeedForPlayback);
                    b.oldSpeedForPlayback = previousSpeed;
                } else {
                    delta = Sub(bike.moveSpeed, previousSpeed);
                }
                const Vector3& g = b.groundRight;
                lateral = (delta.y * g.y + delta.z * g.z) + delta.x * g.x;
            }
            const float step = 0.01f <= ts ? ts : 0.01f;
            lateral = lateral / (step * 0.008f);
            float limit = bh.maxLean;
            if (bike.wheelStatus[0] == 1) {
                limit = 0.4f * bh.maxLean;
            }
            if (lateral > limit) {
                lateral = limit;
            } else if (lateral < -limit) {
                lateral = -limit;
            }
            const float keep = pedphys::Pow(bh.desiredLean, ts);
            const float cosine = std::sqrt((1.0f + lateral) * (1.0f - lateral));
            const double angle = std::atan2(static_cast<double>(lateral), static_cast<double>(cosine));
            const float lean = static_cast<float>(Add24(angle, -static_cast<double>(still)));
            b.desiredLeanAngle = lean * (1.0f - keep) + keep * b.desiredLeanAngle;
            b.leanAngle = b.desiredLeanAngle;
        } else if ((b.flags & kBikeOnSideStand) != 0) {
            // 0x6BB96E: on the side stand the lean settles towards the frame's tilt plus 15 degrees.
            const float keep = pedphys::Pow(std::bit_cast<float>(0x3F7851ECu), ts); // 0x866FD0, 0.97
            const double tilt = follow_camera::Asin(bike.matrix.right.z);
            const float kept = keep * b.desiredLeanAngle;
            const float target = static_cast<float>(Add24(tilt, static_cast<double>(still))) + kSideStandLean;
            b.desiredLeanAngle = kept - (1.0f - keep) * target;
            b.leanAngle = b.desiredLeanAngle;
        } else {
            // 0x6BB9CD: a riderless bike's lean decays.
            b.desiredLeanAngle = MulPow(PowDouble(std::bit_cast<float>(0x3F733333u), ts), b.desiredLeanAngle); // 0x86C3C8, 0.95
            b.leanAngle = b.desiredLeanAngle;
        }
        bike.wheelStates[0] = world.bikeWheelStates[0];
        bike.wheelStates[1] = world.bikeWheelStates[1];
        if (bike.gasPedal < 0.0f && bike.wheelStates[1] == 1) {
            bike.wheelStates[1] = 0;
        }
    };
    if (BikeSleep(c)) {
        BikeSkipPhysics(c);
    } else {
        physics();
    }
    if (bike.health < 250.0f && bike.status != kStatusWrecked) {
        // The fire and blow-up timer of a burning bike: no damage model here.
        ++world.unportedPaths;
    } else {
        b.blowUpTimer = 0.0f;
    }
    for (std::size_t l = 0; l < 4; ++l) {
        bike.wheelsSuspensionCompressionPrev[l] = ratio[l];
        ratio[l] = 1.0f;
    }
    bike.vehicleFlags &= ~(VehicleFlag::kVehicleColProcessed | VehicleFlag::kAudioChangingGear);
    if ((bike.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0 &&
        (bike.physicalFlags & VehiclePhysicalFlag::kCollidable) != 0) {
        bike.moveSpeed = {};
        bike.turnSpeed = {};
        bike.frictionMoveSpeed = {};
        bike.frictionTurnSpeed = {};
    } else if ((bike.gasPedal == 0.0f || bike.status == kStatusWrecked) && std::fabs(bike.moveSpeed.x) < 0.005f &&
               std::fabs(bike.moveSpeed.y) < 0.005f && std::fabs(bike.moveSpeed.z) < 0.005f) {
        // 0x6BC136: a stopped bike rests unless the player ped just hit it; the damage entity
        // here is a building or none.
        bike.turnSpeed.z = 0.0f;
        bike.moveSpeed = {};
    }
    if ((extraFlags & 2) == 0 && (b.flags & (kBikePickedUp | kBikeOnSideStand)) == 0) {
        return;
    }
    // Upright the bike against the ground normal (0x6BC1A6).
    const Matrix& m = bike.matrix;
    const Vector3& a = b.averageGroundNormal;
    float tilt = (a.z * m.right.z + a.y * m.right.y) + m.right.x * a.x;
    if (!(tilt <= 1.0f)) {
        tilt = 1.0f;
    } else if (tilt < -1.0f) {
        tilt = -1.0f;
    }
    const Vector3 comWorld = Multiply3x3(m, bike.centreOfMass);
    const float upright = tilt * bike.turnMass * ((extraFlags & 2) != 0 ? std::bit_cast<float>(0xBD8F5C29u)  // -0.07
                                                                        : std::bit_cast<float>(0xBDCCCCCDu)); // -0.1
    ApplyTurnForce(bike, {upright * m.up.x * ts, upright * m.up.y * ts, upright * m.up.z * ts}, Add(comWorld, m.right));
    if ((extraFlags & 2) != 0) {
        b.flags &= static_cast<std::uint8_t>(~kBikeOnSideStand);
    }
    if (bike.status != kStatusPlayer) {
        return;
    }
    WheelieAndStoppie(c, input, comWorld);
}
}

// CBike::ProcessControl (0x6B9250), and for a BMX CBmx::ProcessControl (0x6BFA30) around it.
void BikeProcessControl(Context& c, const VehicleFrameInput& input) {
    BikeControl(c, input);
    if (c.car.kind == VehicleKind::Bmx) {
        BmxPedalLean(c, input);
    }
}

}

namespace sa {

using namespace vehphys;

// CBmx::LaunchBunnyHopCB (0x6C0390): with both wheels on the ground the bike jumps by how long
// the rider crouched.
void VehiclePhysicsWorld::LaunchBunnyHop(VehiclePhysicsState& bmx, const VehicleFrameInput& input) {
    const auto& counts = bmx.wheelCounts;
    bmx.bike.bunnyHopCallbackSet = false;
    if (!(counts[0] > 0.0f || counts[1] > 0.0f) || !(counts[2] > 0.0f || counts[3] > 0.0f)) {
        return;
    }
    float power = bmx.bike.controlJump / 25.0f;
    if (!(1.0f >= power)) {
        power = 1.0f;
    }
    power = power + 1.0f;
    if (bmx.status == kStatusPlayer) {
        power = input.statModifiers[6] * power;
    }
    if (input.hugeBunnyHop) {
        power = power * 5.0f;
    }
    const Matrix& m = bmx.matrix;
    const float lift = std::bit_cast<float>(0x3D75C28Fu) * bmx.mass * power;         // 0.06
    ApplyMoveForce(bmx, {lift * m.up.x, lift * m.up.y, lift * m.up.z});
    const float pitch = std::bit_cast<float>(0x3C23D70Au) * bmx.turnMass * power;    // 0.01
    ApplyTurnForce(bmx, {pitch * m.up.x, pitch * m.up.y, pitch * m.up.z}, m.forward);
}

}

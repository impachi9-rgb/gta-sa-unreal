// CBoat physics, ported from the gta_sa.exe 1.0 US disassembly (gta-reversed served as the map of
// names): CBoat::ProcessControl (0x6F1770, the physics part), CBoat::ProcessControlInputs
// (0x6F0A10, keyboard steering), CVehicle::ProcessBoatControl (0x6DBCE0),
// CVehicle::ApplyBoatWaterResistance (0x6D2740) and cBuoyancy::ProcessBuoyancyBoat (0x6C3030)
// with PreCalcSetup (0x6C2B90), FindWaterLevelNorm (0x6C28C0) and SimpleSumBuoyancyData
// (0x6C2970); CPhysical::ProcessEntityCollision (0x546D00), which a boat uses instead of the
// automobile's. docs/notes/vehicles-other.ru.md lists the divergences and what is left out.
#include "VehiclePhysicsInternal.h"
#include "PlanePhysics.h"

#include <bit>
#include <cmath>

namespace sa::vehphys {
namespace {

constexpr std::int32_t kModelSqualo = 446;
constexpr std::int32_t kModelSpeeder = 452;
constexpr std::int32_t kModelReefer = 453;
constexpr std::int32_t kModelTropic = 454;
constexpr std::int32_t kModelCoastguard = 472;
constexpr std::int32_t kModelDinghy = 473;
constexpr std::int32_t kModelMarquis = 484;
constexpr std::int32_t kModelJetmax = 493;
constexpr std::int32_t kModelLaunch = 595;
constexpr std::int32_t kModelSkimmer = 460;

// -10000 as the exe writes it (0xC61C3FF6, -9999.99).
constexpr float kNoLockedHeading = std::bit_cast<float>(0xC61C3FF6u);

constexpr std::uint8_t kBoatInWater = 1;
constexpr std::uint8_t kBoatEngineInWater = 2;
constexpr std::uint8_t kBoatLockedToXY = 4;

// cBuoyancy's boat volume distributions (0x8D32CC, 0x8D3314, 0x8D3338, 0x8D335C), [y][x].
constexpr float kVolumeDefault[3][3] = {{0.75f, 0.9f, 0.75f}, {0.95f, 1.0f, 0.95f}, {0.4f, 0.7f, 0.4f}};
constexpr float kVolumeSail[3][3] = {{0.55f, 0.95f, 0.55f}, {0.75f, 1.1f, 0.75f}, {0.3f, 0.8f, 0.3f}};
constexpr float kVolumeDinghy[3][3] = {{0.65f, 0.85f, 0.65f}, {0.85f, 1.1f, 0.85f}, {0.65f, 0.95f, 0.65f}};
constexpr float kVolumeSpeed[3][3] = {{0.7f, 0.9f, 0.7f}, {0.95f, 1.0f, 0.95f}, {0.6f, 0.7f, 0.6f}};

// CPlane's propeller speeds (0x8D33CC..0x8D33D8): minimum, standard, maximum, rate of change.
constexpr float kPropMin = 0.05f;
constexpr float kPropStd = 0.18f;
constexpr float kPropMax = 0.34f;
constexpr float kPropRate = 0.01f;

// Multiply3x3(CVector, CMatrix) (0x59C810): the vector in the matrix's axes.
Vector3 MultiplyTransposed(const Matrix& m, const Vector3& v) {
    return {(m.right.y * v.y + m.right.z * v.z) + v.x * m.right.x,
            (m.forward.y * v.y + m.forward.x * v.x) + m.forward.z * v.z,
            (m.up.y * v.y + m.up.x * v.x) + m.up.z * v.z};
}

// The CRT pow of a float base and exponent (0x822130), rounded to a float.
float PowFloat(float base, float exponent) {
    return static_cast<float>(PowDouble(base, exponent));
}

// cBuoyancy (0xC1C890) for one ProcessBuoyancyBoat call. m_bFlipUnknVector and m_fUnkn2 are
// never set by the game (false, 0).
struct Buoyancy {
    Vector3 position;
    Matrix matrix;
    float initialZ{};
    float buoyancy{};
    Vector3 max, min;
    float numCheckedPoints{1.0f};
    bool inWater{};
    Vector3 centreOffset, normalisedCentreOffset;
    float immersion{};
    Vector3 turnPoint;
    float volumeMultiplier{1.0f}; // cBuoyancy::fPointVolMultiplier (0x8D32C8)
};

// PreCalcSetup (0x6C2B90), the boat branch.
void PreCalcSetup(Buoyancy& b, const VehiclePhysicsState& boat, float buoyancy) {
    b.min = boat.collision.boxMin;
    b.max = boat.collision.boxMax;
    switch (boat.modelId) {
    case kModelSqualo:
        b.max.y = b.max.y * 0.9f;
        b.min.y = b.min.y * 0.9f;
        break;
    case kModelSpeeder:
        b.max.y = b.max.y * 1.25f;
        b.min.y = b.min.y * 0.83f;
        break;
    case kModelReefer:
    case kModelJetmax:
        b.min.y = b.min.y * 0.9f;
        break;
    case kModelTropic:
        b.max.y = b.max.y * 1.3f;
        b.min.y = b.min.y * 0.82f;
        b.min.z = b.min.z - 0.2f;
        break;
    case kModelCoastguard:
        b.max.y = b.max.y * 1.1f;
        b.min.y = b.min.y * 0.9f;
        b.min.z = b.min.z - 0.3f;
        break;
    case kModelDinghy:
        b.max.y = b.max.y * 1.3f;
        b.min.y = b.min.y * 0.9f;
        b.min.z = b.min.z - 0.2f;
        break;
    case kModelMarquis:
        b.max.y = b.max.y * 1.1f;
        b.min.y = b.min.y * 0.9f;
        break;
    case kModelLaunch:
        b.max.y = b.max.y * 1.25f;
        b.min.y = b.min.y * 0.8f;
        b.min.z = b.min.z - 0.1f;
        break;
    default:
        b.max.y = b.max.y * 1.05f;
        b.min.y = b.min.y * 0.9f;
        break;
    }
    const float cx = (b.max.x - b.min.x) * 0.5f;
    const float cy = (b.max.y - b.min.y) * 0.5f;
    const float cz = (b.max.z - b.min.z) * 0.5f;
    b.centreOffset = {cx, cy, cz};
    // The longest half extent is set to exactly 1, the others scaled by its reciprocal.
    if (cz > cx && cz > cy) {
        const float scale = 1.0f / cz;
        b.normalisedCentreOffset = {cx * scale, scale * cy, 1.0f};
    } else if (cy > cx && cy > cz) {
        const float scale = 1.0f / cy;
        b.normalisedCentreOffset = {cx * scale, 1.0f, scale * cz};
    } else {
        const float scale = 1.0f / cx;
        b.normalisedCentreOffset = {1.0f, scale * cy, scale * cz};
    }
    b.numCheckedPoints = 1.0f;
    b.turnPoint = {};
    b.inWater = false;
    b.immersion = 0.0f;
    b.position = boat.matrix.position;
    b.initialZ = b.position.z;
    b.buoyancy = buoyancy;
}

// FindWaterLevelNorm (0x6C28C0): the water height at a point of the body, relative to the body
// and clamped to its bounds; state 0 above the water, 1 crossing it, 2 under it.
int FindWaterLevelNorm(const Buoyancy& b, const VehiclePhysicsWorld& world, Vector3& offset, Vector3& normal) {
    const Vector3 transformed = Multiply3x3(b.matrix, offset);
    const Vector3 point{transformed.x + b.position.x, transformed.y + b.position.y, b.position.z};
    world.water->GetWaterLevel(point, offset.z, true, world.waves, &normal);
    offset.z = offset.z - (transformed.z + b.initialZ);
    if (offset.z > b.max.z) {
        offset.z = b.max.z;
        return 2;
    }
    if (offset.z < b.min.z) {
        offset.z = b.min.z;
        return 0;
    }
    return 1;
}

// SimpleSumBuoyancyData (0x6C2970) for a boat.
float SimpleSumBuoyancyData(Buoyancy& b, const Vector3& offset) {
    float added = std::fabs(offset.z - b.min.z) - (1.0f - b.volumeMultiplier);
    if (added < 0.0f) {
        return 0.0f;
    }
    const float scaled = b.volumeMultiplier * added;
    added = scaled * scaled;
    b.immersion = added + b.immersion;
    const Vector3 turn{b.normalisedCentreOffset.x * offset.x, b.normalisedCentreOffset.y * offset.y,
                       (offset.z + b.min.z) * b.normalisedCentreOffset.z * 0.5f};
    const float newContribution = 1.0f / b.numCheckedPoints;
    const float averageContribution = 1.0f - newContribution;
    const Vector3 point{added * (newContribution * turn.x), newContribution * turn.y * added,
                        newContribution * turn.z * added};
    b.turnPoint = {averageContribution * b.turnPoint.x + point.x, averageContribution * b.turnPoint.y + point.y,
                   averageContribution * b.turnPoint.z + point.z};
    b.numCheckedPoints = b.numCheckedPoints + 1.0f;
    b.inWater = true;
    return added;
}

// cBuoyancy::ProcessBuoyancyBoat (0x6C3030). False without water at the boat's position.
bool ProcessBuoyancyBoat(Context& c, float buoyancy, Vector3& turnPoint, Vector3& force, bool collided) {
    auto& boat = c.car;
    auto& world = c.world;
    if (!world.water->GetWaterLevel(boat.matrix.position, world.buoyancyWaterLevel,
                                    (boat.physicalFlags & VehiclePhysicalFlag::kTouchingWater) != 0, world.waves)) {
        return false;
    }
    Buoyancy b;
    b.matrix = boat.matrix;
    PreCalcSetup(b, boat, buoyancy);
    const float heightRatio = 1.0f / ((b.max.z - b.min.z) * 9.0f);
    const float (*volume)[3] = kVolumeDefault;
    switch (boat.modelId) {
    case kModelSqualo:
    case kModelSpeeder:
    case kModelJetmax:
    case kModelLaunch:
        volume = kVolumeSpeed;
        break;
    case kModelCoastguard:
    case kModelDinghy:
        volume = kVolumeDinghy;
        break;
    case kModelMarquis:
        volume = kVolumeSail;
        break;
    default:
        break;
    }
    // The sample points step from the minimum corner by repeated additions.
    float x = b.min.x;
    for (int ix = 0; ix < 3; ++ix) {
        float y = b.min.y;
        for (int iy = 0; iy < 3; ++iy) {
            Vector3 offset{x, y, 0.0f};
            Vector3 normal{0.0f, 0.0f, 1.0f};
            const int state = FindWaterLevelNorm(b, world, offset, normal);
            // (normal + 2 * (0, 0, 1)) / 3.
            const float third = 1.0f / (2.0f + 1.0f);
            const Vector3 waveNormal{(0.0f + normal.x) * third, (0.0f + normal.y) * third, (2.0f + normal.z) * third};
            b.volumeMultiplier = volume[iy][ix];
            if (state != 0) {
                const float added = SimpleSumBuoyancyData(b, offset);
                const float contribution = c.ts() * b.buoyancy * (added * heightRatio);
                const Vector3 lever = Multiply3x3(boat.matrix, {x, y, 0.0f});
                const Vector3 speed = GetSpeed(boat, lever);
                float power = 1.0f - DotZYX(speed, waveNormal) * boat.handling.suspensionDampingLevel;
                if (power < 0.0f) {
                    power = 0.0f;
                }
                power = power * contribution;
                force.z = power + force.z;
                if (!collided) {
                    const Vector3 turnForce{waveNormal.x * power, waveNormal.y * power, waveNormal.z * power};
                    ApplyTurnForce(boat, turnForce, Multiply3x3(b.matrix, offset));
                }
            }
            y = y + b.centreOffset.y;
        }
        x = x + b.centreOffset.x;
    }
    b.immersion = heightRatio * b.immersion;
    world.buoyancyImmersion = b.immersion;
    turnPoint = Multiply3x3(b.matrix, b.turnPoint);
    return true;
}

// CVehicle::ApplyBoatWaterResistance (0x6D2740).
void ApplyBoatWaterResistance(Context& c, float immersion) {
    auto& boat = c.car;
    const BoatHandling& h = boat.boat.handling;
    float scale = immersion * boat.handling.suspensionForceLevel * immersion * boat.mass * 0.001f;
    if (boat.modelId == kModelSkimmer) {
        scale = scale * 30.0f;
    }
    const float along = DotZYX(boat.moveSpeed, boat.matrix.forward);
    scale = (along * along + 0.05f) * scale + 1.0f;
    if (scale < 0.0f) {
        scale = -scale;
    }
    const float factor = 1.0f / scale;
    const float exponent = c.ts() * 0.5f;
    const float rx = PowFloat(factor * h.moveResistance.x, exponent);
    const float ry = PowFloat(factor * h.moveResistance.y, exponent);
    const float rz = PowFloat(factor * h.moveResistance.z, exponent);
    Vector3 local = MultiplyTransposed(boat.matrix, boat.moveSpeed);
    local = {rx * local.x, ry * local.y, rz * local.z};
    const float pull = (ry - 1.0f) * local.y;
    boat.moveSpeed = Multiply3x3(boat.matrix, local);
    const Vector3& up = boat.matrix.up;
    const Vector3 down{up.x * -1.0f, up.y * -1.0f, up.z * -1.0f};
    const float push = pull * boat.mass;
    const Vector3& f = boat.matrix.forward;
    ApplyTurnForce(boat, {push * f.x, push * f.y, push * f.z}, down);
    if (boat.moveSpeed.z > 0.0f) {
        boat.moveSpeed.z = rz * boat.moveSpeed.z;
    } else {
        boat.moveSpeed.z = ((1.0f - rz) * 0.5f + rz) * boat.moveSpeed.z;
    }
}

Vector3 Times(const Vector3& v, float f) { return {v.x * f, v.y * f, v.z * f}; }

// CVehicle::ProcessBoatControl (0x6DBCE0) for a boat (not the Skimmer's plane branches).
void ProcessBoatControl(Context& c, const VehicleFrameInput& input, bool collided, bool postCollision) {
    auto& boat = c.car;
    auto& world = c.world;
    const BoatHandling& h = boat.boat.handling;
    const float ts = c.ts();
    Vector3 turnPoint{};
    Vector3 force{};
    if (!ProcessBuoyancyBoat(c, boat.buoyancyConstant, turnPoint, force, collided)) {
        boat.physicalFlags &= ~VehiclePhysicalFlag::kSubmergedInWater;
        boat.boat.flags &= static_cast<std::uint8_t>(~kBoatInWater);
        return;
    }
    const float immersion = world.buoyancyImmersion;
    bool onWater = false;
    if (ts * boat.mass * 0.0008f < force.z) {
        boat.physicalFlags |= VehiclePhysicalFlag::kSubmergedInWater;
        onWater = true;
        if (!(boat.matrix.up.z < -0.6f) || !(std::fabs(boat.moveSpeed.x) < 0.05) ||
            !(std::fabs(boat.moveSpeed.y) < 0.05)) {
            boat.vehicleFlags &= ~VehicleFlag::kIsDrowning;
        } else {
            // Capsized and still: the driver touches the water and the player loses breath.
            boat.vehicleFlags |= VehicleFlag::kIsDrowning;
            boat.boat.driverDrowning = true;
        }
    } else {
        boat.physicalFlags &= ~VehiclePhysicalFlag::kSubmergedInWater;
        boat.vehicleFlags &= ~VehicleFlag::kIsDrowning;
    }
    ApplyMoveForce(boat, force);
    if (collided) {
        ApplyTurnForce(boat, {force.x * 0.4f, force.y * 0.4f, 0.4f * force.z}, turnPoint);
    }
    // 0x6DC1E2: aquaplaning lifts the hull along its up axis.
    if (!postCollision && onWater && boat.matrix.up.z > 0.0f) {
        const Vector3& v = boat.moveSpeed;
        float lift = (v.x * v.x + v.y * v.y + v.z * v.z) * h.aquaplaneForce * ts * force.z * 0.5f;
        if (boat.modelId == kModelSkimmer) {
            lift = lift * (boat.gasPedal + 1.0f);
        } else if (boat.gasPedal <= 0.05f) {
            lift = 0.0f;
        } else {
            lift = lift * boat.gasPedal;
        }
        const float limit = ts * h.aquaplaneLimit * boat.mass * 0.008f;
        if (lift > limit) {
            lift = limit;
        }
        const Vector3& up = boat.matrix.up;
        const Vector3 liftForce{lift * up.x, lift * up.y, lift * up.z};
        ApplyMoveForce(boat, liftForce);
        const Vector3& f = boat.matrix.forward;
        const float offset = h.aquaplaneOffset;
        ApplyTurnForce(boat, liftForce,
                       {turnPoint.x - offset * f.x, turnPoint.y - offset * f.y, turnPoint.z - offset * f.z});
    }
    const bool player = boat.status == kStatusPlayer;
    if (boat.matrix.up.z > -0.6f) {
        float speed = 1.0f;
        const bool throttle = !(std::fabs(boat.gasPedal) <= 0.05f);
        if (!throttle) {
            speed = std::sqrt(boat.moveSpeed.x * boat.moveSpeed.x + boat.moveSpeed.y * boat.moveSpeed.y);
        }
        if (throttle || !(speed <= 0.01f)) {
            if (onWater && !(speed <= 0.05)) {
                boat.boat.addWakePoint = true;
            }
            float traction = 1.0f;
            if (player) {
                float loss = DotZYX(boat.moveSpeed, boat.matrix.forward) * boat.handling.tractionBias;
                if (input.pad.handbrake) {
                    loss = loss * 0.5f;
                }
                traction = 1.0f - loss;
                if (traction < 0.0f) {
                    traction = 0.0f;
                } else if (!(traction <= 1.0f)) {
                    traction = 1.0f;
                }
            }
            // fsin and fcos of the float angle (x87, rounded to a float).
            const float angle = -(traction * boat.steerAngle);
            const float sine = static_cast<float>(std::sin(static_cast<double>(angle)));
            const float cosine = static_cast<float>(std::cos(static_cast<double>(angle)));
            const Vector3& min = boat.collision.boxMin;
            const Vector3 thrustLocal{0.0f, min.y * h.thrustY, min.z * h.thrustZ};
            const Vector3 thrust = Multiply3x3(boat.matrix, thrustLocal);
            const Vector3& p = boat.matrix.position;
            const Vector3 thrustWorld{thrust.x + p.x, thrust.y + p.y, thrust.z + p.z};
            float level = 0.0f;
            world.water->GetWaterLevel(thrustWorld, level, true, world.waves);
            if (thrustWorld.z - 0.5f < level) {
                float depth = level - thrustWorld.z + 0.5f;
                depth = depth > 1.0f ? 1.0f : depth * depth;
                boat.boat.flags |= kBoatEngineInWater;
                const float gas = std::fabs(boat.gasPedal);
                bool slowing = false;
                if (gas <= 0.01f || boat.modelId == kModelSkimmer) {
                    slowing = true;
                } else {
                    slowing = gas < 0.5f;
                    float steer = boat.steerAngle;
                    if (steer < 0.0f) {
                        steer = -steer;
                    }
                    const Vector3 rudder{-sine, cosine, -steer};
                    Vector3 push = Multiply3x3(boat.matrix, rudder);
                    push = Times(Times(Times(Times(Times(push, depth), boat.gasPedal), 40.0f),
                                       boat.handling.transmission.engineAcceleration), boat.mass);
                    if (push.z > 0.2f) {
                        const float d = 1.2f - push.z;
                        push.z = d * d + 0.2f;
                    }
                    if (!postCollision) {
                        ApplyMoveForce(boat, Times(push, ts));
                        const Vector3& up = boat.matrix.up;
                        const float z = h.thrustApplicationZ;
                        const Vector3 point{thrust.x - z * up.x, thrust.y - z * up.y, thrust.z - z * up.z};
                        ApplyTurnForce(boat, Times(push, ts), point);
                        const Vector3& r = boat.matrix.right;
                        const float side = -(DotYZX(push, r) * boat.handling.tractionMultiplier);
                        ApplyTurnForce(boat, Times({side * r.x, side * r.y, side * r.z}, ts), boat.matrix.up);
                    } else {
                        if (boat.gasPedal < 0.0f) {
                            push.x = push.x * 5.0f;
                            push.y = push.y * 5.0f;
                        }
                        if (push.z < 0.0f) {
                            push.z = 0.0f;
                        }
                        ApplyMoveForce(boat, Times(push, ts));
                    }
                }
                if (!postCollision && slowing) {
                    float loss = DotZYX(boat.moveSpeed, boat.matrix.forward) * boat.handling.tractionLoss;
                    const float cap = boat.turnMass * 0.01f;
                    if (loss > cap) {
                        loss = cap;
                    }
                    if (!(gas <= 0.01f)) {
                        loss = (0.55f - gas) * loss * (player ? 2.6f : 5.0f);
                    }
                    if (boat.gasPedal < 0.0f) {
                        if (loss > 0.0f) {
                            loss = loss * -1.0f;
                        }
                    } else if (boat.gasPedal > 0.0f && loss < 0.0f) {
                        loss = loss * -1.0f;
                    }
                    const Vector3 local = Times({-sine, 0.0f, 0.0f}, loss);
                    const Vector3 drag = Times(Times(Multiply3x3(boat.matrix, local), depth), ts);
                    ApplyMoveForce(boat, drag);
                    ApplyTurnForce(boat, drag, thrust);
                    const float step = 0.01f <= ts ? ts : 0.01f;
                    const float turn = step / traction * loss * sine * -0.75f;
                    const Vector3& r = boat.matrix.right;
                    ApplyTurnForce(boat, {turn * r.x, turn * r.y, turn * r.z}, boat.matrix.up);
                }
            } else {
                boat.boat.flags &= static_cast<std::uint8_t>(~kBoatEngineInWater);
            }
        }
    }
    // 0x6DCB9A: the sideways keel force of handling's suspension bias.
    if (boat.handling.suspensionBias != 0.0f) {
        Vector3 side = CrossProduct(boat.matrix.forward, {0.0f, 0.0f, 1.0f});
        const Vector3& v = boat.moveSpeed;
        const float amount = -((side.y * v.y + side.z * v.z) + side.x * v.x) * boat.handling.suspensionBias * ts *
                             immersion * boat.mass * 0.1f;
        const float x = side.x + -side.y * 0.3f;
        const float y = side.y + side.x * 0.3f;
        side.x = x;
        side.y = y;
        ApplyMoveForce(boat, {side.x * amount, side.y * amount, side.z * amount});
    }
    if (player && input.pad.handbrake) {
        const float along = DotZYX(boat.moveSpeed, boat.matrix.forward);
        if (along > 0.0f) {
            const float brake = along * boat.handling.suspensionLowerLimit * ts * immersion * boat.mass * -0.1f;
            const Vector3& f = boat.matrix.forward;
            ApplyMoveForce(boat, {brake * f.x, brake * f.y, brake * f.z});
        }
    }
    if (onWater && !postCollision && !collided) {
        ApplyBoatWaterResistance(c, immersion);
    }
    if ((boat.modelId != kModelSkimmer || boat.secondSteerAngle == 0.0f) && !collided) {
        const float rx = PowFloat(h.turnResistance.x, ts);
        const float ry = PowFloat(h.turnResistance.y, ts);
        const float rz = PowFloat(h.turnResistance.z, ts);
        Vector3 local = MultiplyTransposed(boat.matrix, boat.turnSpeed);
        const float spin = rx / (local.x * local.x * 1000.0f + 1.0f) * local.x - local.x;
        local.y = ry * local.y;
        local.z = rz * local.z;
        boat.turnSpeed = Multiply3x3(boat.matrix, local);
        const float twist = spin * boat.turnMass;
        const Vector3& up = boat.matrix.up;
        const Vector3 com = Multiply3x3(boat.matrix, boat.centreOfMass);
        const Vector3& f = boat.matrix.forward;
        ApplyTurnForce(boat, {twist * up.x, twist * up.y, twist * up.z}, {f.x + com.x, f.y + com.y, f.z + com.z});
    }
    // 0x6DCED0: hitting a wave. _ftol, kept as the exe's 16 bits.
    const auto wave = static_cast<std::int16_t>(static_cast<std::int32_t>((immersion - boat.boat.prevVolume) * 10000.0f));
    if (!postCollision && onWater && boat.matrix.up.z > 0.0f) {
        const float waveFloat = static_cast<float>(wave);
        const float volume = waveFloat * h.waveAudioMultiplier;
        if (volume > 200.0f) {
            boat.boat.hitWaveVolume = volume;
        }
        if (wave > 200) {
            float lift = SquaredXYZ(boat.moveSpeed) * waveFloat * 0.001f;
            if (lift + boat.moveSpeed.z > boat.handling.brakeDeceleration) {
                lift = boat.handling.brakeDeceleration - boat.moveSpeed.z;
            }
            if (lift < 0.0f) {
                lift = 0.0f;
            }
            const float along = DotZYX(boat.moveSpeed, boat.matrix.forward);
            const float back = waveFloat * boat.handling.brakeBias * -0.01f;
            const Vector3& f = boat.matrix.forward;
            Vector3 hit = Times({back * f.x, back * f.y, back * f.z}, along);
            hit = {0.0f + hit.x, 0.0f + hit.y, lift + hit.z};
            hit = Times(hit, boat.mass);
            ApplyMoveForce(boat, hit);
            ApplyTurnForce(boat, hit, turnPoint);
        }
    }
    boat.boat.buoyancyForce = force;
    boat.boat.prevVolume = immersion;
    boat.boat.flags = static_cast<std::uint8_t>((boat.boat.flags & ~kBoatInWater) | (onWater ? kBoatInWater : 0));
}

// CBoat::ProcessControlInputs (0x6F0A10), keyboard steering.
void BoatProcessControlInputs(Context& c, const VehicleFrameInput& input) {
    auto& boat = c.car;
    float brake = (static_cast<float>(input.pad.brake) * (1.0f / 255.0f) - boat.brakePedal) * 0.1f + boat.brakePedal;
    if (brake > 1.0f) {
        brake = 1.0f;
    } else if (brake < 0.0f) {
        brake = 0.0f;
    }
    boat.brakePedal = brake;
    if (brake < 0.05f) {
        boat.brakePedal = 0.0f;
        boat.gasPedal = static_cast<float>(input.pad.accelerate) * (1.0f / 255.0f);
    } else {
        boat.gasPedal = brake * -0.3f;
    }
    const float steer = static_cast<float>(-input.pad.steerLeftRight) * 0.0078125f;
    if (c.rate().scaled) {
        // Sim-rate: the 30 FPS frame's share of the gap, taken to this step.
        boat.rawSteerAngle = (steer - boat.rawSteerAngle) * c.rate().Share(0.2f * (c.ts() / c.rate().frames)) + boat.rawSteerAngle;
    } else {
        boat.rawSteerAngle = (steer - boat.rawSteerAngle) * 0.2f * c.ts() + boat.rawSteerAngle;
    }
    float raw = boat.rawSteerAngle;
    if (1.0f < raw) {
        raw = 1.0f;
    } else if (raw < -1.0f) {
        raw = -1.0f;
    }
    boat.rawSteerAngle = raw;
    const float squared = raw < 0.0f ? -(raw * raw) : raw * raw;
    boat.steerAngle = boat.handling.steeringLock * 0.0174532924f * squared;
}

} // namespace

// CBoat::ProcessControl (0x6F1770), the physics part, for the player's boat.
void BoatProcessControl(Context& c, const VehicleFrameInput& input) {
    auto& boat = c.car;
    boat.boat.hitWaveVolume = 0.0f;
    boat.boat.addWakePoint = false;
    boat.boat.driverDrowning = false;
    if ((boat.physicalFlags & 0x20000000u) != 0 && boat.mass * 0.0064f < boat.buoyancyConstant) {
        // bRenderScorched: a burnt-out boat sinks.
        boat.buoyancyConstant = boat.buoyancyConstant - boat.mass * 0.000008f;
    }
    if (boat.status == kStatusPlayer) {
        boat.boat.flags &= static_cast<std::uint8_t>(~kBoatLockedToXY);
        boat.boat.lockedHeading = kNoLockedHeading;
        BoatProcessControlInputs(c, input);
    }
    // The propeller speed (CPlane's propeller constants).
    float rate = kPropRate;
    float idle = 0.0f;
    if (boat.modelId == kModelSkimmer) {
        idle = kPropStd;
    } else if (boat.gasPedal != 0.0f) {
        rate = kPropRate * 5.0f;
    }
    float target = idle;
    if (boat.gasPedal > 0.0f) {
        target = (kPropMax - kPropStd) * boat.gasPedal + kPropStd;
    } else if (boat.gasPedal < 0.0f) {
        target = (kPropStd - kPropMin) * boat.gasPedal + kPropStd;
    }
    boat.boat.engineSpeed = (target - boat.boat.engineSpeed) * c.ts() * rate + boat.boat.engineSpeed;
    // Collision damage (the player's boat).
    const float damage = boat.damageIntensity * boat.handling.collisionDamageMultiplier;
    if (damage > 25.0f && boat.health >= 250.0f) {
        const float saved = boat.health;
        float taken = damage;
        if (input.percentageProgress >= 100.0f) {
            taken = taken * 0.5f;
        }
        taken = (taken - 25.0f) * ((boat.vehicleFlags & VehicleFlag::kTakeLessDamage) != 0 ? 0.1666666716f : 0.5f);
        boat.health = boat.health - taken;
        if (boat.health <= 0.0f && saved > 0.0f) {
            boat.health = 1.0f;
        }
    }
    const bool postCollision = boat.damageIntensity > 0.0f && boat.lastCollisionImpactVelocity.z > 0.1f;
    const bool collided = (boat.entityFlags & VehicleEntityFlag::kHasHitWall) != 0;
    PhysicalProcessControl(c, input.extraAirResistance);
    ProcessBoatControl(c, input, collided, postCollision);
    // 0x6F1F5B: the Skimmer's FlyingControl(PLANE) is not ported; any other boat flies with BoatsFly.
    BoatFlyingControl(boat, input);
}

}

namespace sa {

using namespace vehphys;

VehiclePhysicsState MakeBoat(const VehicleModelSetup& model, const VehicleHandling& handling,
                             const BoatHandling& boatHandling, const Vector3& position, float heading) {
    VehiclePhysicsState boat;
    boat.kind = VehicleKind::Boat;
    boat.modelId = model.modelId;
    boat.handling = handling;
    boat.boat.handling = boatHandling;
    boat.collision = model.collision;
    boat.collision.lines.clear();
    boat.collisionWithoutLines = boat.collision;
    SetRotateZOnly(boat.matrix, heading);
    boat.matrix.position = position;
    boat.handlingFlags = handling.handlingFlags;
    boat.mass = handling.mass;
    boat.turnMass = handling.turnMass * 0.5f;
    boat.centreOfMass = handling.centreOfMass;
    boat.elasticity = 0.1f;
    boat.buoyancyConstant = handling.buoyancyConstant;
    boat.airResistance = handling.dragMultiplier > 0.01f ? handling.dragMultiplier / 1000.0f * 0.5f
                                                         : handling.dragMultiplier;
    // bTouchingWater and bSubmergedInWater; bBoatInWater, bBoatEngineInWater, bLockedToXY.
    boat.physicalFlags |= VehiclePhysicalFlag::kTouchingWater | VehiclePhysicalFlag::kSubmergedInWater;
    boat.boat.flags = 0x07;
    boat.boat.prevVolume = 7.0f;
    boat.boat.lockedHeading = kNoLockedHeading;
    return boat;
}

}

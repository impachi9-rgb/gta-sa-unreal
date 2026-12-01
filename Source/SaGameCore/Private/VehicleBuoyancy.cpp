// An automobile in water, ported from the gta_sa.exe 1.0 US disassembly (gta-reversed served as
// the map of names): CAutomobile::ProcessBuoyancy (0x6A8C00) with the vehicle branch of
// cBuoyancy::ProcessBuoyancy (0x6C3EF0): PreCalcSetup (0x6C2B90), SimpleCalcBuoyancy (0x6C3B00),
// FindWaterLevel (0x6C2810), SimpleSumBuoyancyData (0x6C2970), CalcBuoyancyForce (0x6C2750) and
// AddSplashParticles (0x6C34E0). The boat branch is BoatPhysics.cpp, the ped's PedBuoyancy.cpp.
// docs/notes/vehicle-water.ru.md lists what is left out.
#include "VehiclePhysicsInternal.h"
#include "Weather.h"

#include <bit>
#include <cmath>

namespace sa {

VehicleWaterOccupantAction VehicleWaterOccupant(const VehicleWaterOccupants& water, bool player, bool waterTight) {
    // 0x6A90DE: bTouchingWater first; a non-player in a water-tight car is left at that.
    if (!water.inWater || (!player && waterTight)) {
        return VehicleWaterOccupantAction::None;
    }
    if (water.knockOff) {
        return player ? VehicleWaterOccupantAction::KnockOffAndBreath : VehicleWaterOccupantAction::KnockOff;
    }
    return player ? VehicleWaterOccupantAction::Breath : VehicleWaterOccupantAction::Damage;
}

namespace vehphys {
namespace {

constexpr std::int32_t kModelLeviathan = 417;
constexpr std::int32_t kModelSeaSparrow = 447;
constexpr std::int32_t kModelSkimmer = 460;
constexpr std::int32_t kModelVortex = 539;
constexpr std::uint32_t kModelFlagIsHeli = 0x2000000; // handling m_bIsHeli (+0xCC)

// cBuoyancy (0xC1C890) for one ProcessBuoyancy call of a vehicle that is not a boat
// (m_bProcessingBoat false, m_bFlipUnknVector false, m_fUnkn2 0).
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
};

// PreCalcSetup (0x6C2B90), the branch of vehicles that are not boats.
void PreCalcSetup(Buoyancy& b, const VehiclePhysicsState& car, float buoyancy) {
    b.min = car.collision.boxMin;
    b.max = car.collision.boxMax;
    if (car.modelId == kModelLeviathan) {
        b.max.y = b.max.y * 1.15f;
        b.min.y = b.min.y * 0.4f;
    } else if (car.modelId == kModelSkimmer) {
        b.min.y = b.max.y * -0.6f;
        b.max.y = b.max.y * 1.4f;
        b.max.x = b.max.x * 0.3f;
        b.min.x = b.min.x * 0.3f;
        b.min.z = b.min.z - 0.1f;
    } else if (car.kind == VehicleKind::Heli) { // m_nVehicleSubType 3
        b.min.y = -b.max.y;
        b.max.z = b.min.z * -1.1f;
        b.min.z = b.min.z * 0.85f;
    }
    const float cx = (b.max.x - b.min.x) * 0.5f;
    const float cy = (b.max.y - b.min.y) * 0.5f;
    const float cz = (b.max.z - b.min.z) * 0.5f;
    b.centreOffset = {cx, cy, cz};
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
    b.position = car.matrix.position;
    b.initialZ = b.position.z;
    b.buoyancy = buoyancy;
}

// FindWaterLevel (0x6C2810): the water at a point of the box, relative to the body and clamped
// to it; 0 above the water, 1 crossing it, 2 under it.
int FindWaterLevel(const Buoyancy& b, const VehiclePhysicsWorld& world, Vector3& offset) {
    const Vector3 transformed = Multiply3x3(b.matrix, offset);
    const Vector3 point{transformed.x + b.position.x, transformed.y + b.position.y, b.position.z};
    world.water->GetWaterLevel(point, offset.z, true, world.waves);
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

// SimpleSumBuoyancyData (0x6C2970) with fPointVolMultiplier 1 and no boat.
void SimpleSumBuoyancyData(Buoyancy& b, const Vector3& offset) {
    const float added = std::fabs(offset.z - b.min.z) - (1.0f - 1.0f);
    if (added < 0.0f) {
        return;
    }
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
}

// AddSplashParticles (0x6C34E0) for a vehicle: particles along from..to in the body's space,
// thrown out from the vehicle's centre. bReduceParticleSize is false for vehicles.
void AddSplashParticles(Context& c, const Vector3& from, const Vector3& to) {
    auto& car = c.car;
    auto& world = c.world;
    const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
    Vector3 used = car.moveSpeed;
    float speed = std::sqrt(used.z * used.z + used.y * used.y + used.x * used.x);
    if (speed > 0.1f) {
        const float inverse = 1.0f / speed;
        used = {used.x * inverse * 0.1f, used.y * inverse * 0.1f, used.z * inverse * 0.1f};
        speed = 0.1f;
    }
    if (!(speed > 0.05f)) {
        return;
    }
    // _ftol(distance + distance), at least one.
    std::int32_t count = static_cast<std::int32_t>(distance + distance);
    if (count < 1) {
        count = 1;
    }
    // speed * (0, 0, -1) * 120, then the original speed times (0, 0, 0): the signs of the zeros kept.
    const Vector3 down{used.x * 0.0f * 120.0f, used.y * 0.0f * 120.0f, used.z * -1.0f * 120.0f};
    const Vector3 zero{car.moveSpeed.x * 0.0f, car.moveSpeed.y * 0.0f, car.moveSpeed.z * 0.0f};
    const float total = static_cast<float>(count);
    for (std::int32_t i = 0; i < count; ++i) {
        const float t = static_cast<float>(i) / total;
        const Vector3 local{dx * t + from.x, dy * t + from.y, dz * t + from.z};
        const Vector3 point = TransformPoint(car.matrix, local);
        Vector3 dir{point.x - car.matrix.position.x, point.y - car.matrix.position.y, 0.0f};
        Normalise(dir);
        const Vector3 fling{dir.x * speed * 60.0f, dir.y * speed * 60.0f, dir.z * speed * 60.0f};
        const Vector3 velocity{(fling.x + down.x) + zero.x, (fling.y + down.y) + zero.y, (fling.z + down.z) + zero.z};
        // CGeneral::GetRandomNumberInRange(0, 0.5): rand() * (1 / 32768) * 0.5; no CRT rand, 0.
        const std::int32_t drawn = world.random ? world.random->Next() : 0;
        const float r = static_cast<float>(drawn) * std::bit_cast<float>(0x38000100u) * 0.5f;
        world.waterSplashes.push_back({{dir.x * r + point.x, dir.y * r + point.y, dir.z * r + point.z}, velocity});
    }
    ++world.waterSplashReports; // AudioEngine.ReportWaterSplash(vehicle, -100, false)
}

// SimpleCalcBuoyancy (0x6C3B00): the 3x3 points of the box against the water, then splashes
// along the edges whose ends both sit between the box's middle and its top.
void SimpleCalcBuoyancy(Context& c, Buoyancy& b) {
    Vector3 points[3][3]{};
    float x = b.min.x;
    for (int ix = 0; ix < 3; ++ix) {
        float y = b.min.y;
        for (int iy = 0; iy < 3; ++iy) {
            Vector3 offset{x, y, 0.0f};
            points[ix][iy] = {};
            if (FindWaterLevel(b, c.world, offset) != 0) {
                SimpleSumBuoyancyData(b, offset);
                points[ix][iy] = offset;
            } else {
                points[ix][iy].z = b.min.z;
            }
            y = y + b.centreOffset.y;
        }
        x = x + b.centreOffset.x;
    }
    const float height = b.max.z - b.min.z;
    b.immersion = b.immersion / (9.0f * height);
    const float middle = height * 0.5f + b.min.z;
    const auto between = [&](const Vector3& p) { return p.z > middle && p.z < b.max.z; };
    for (int i = 0; i < 2; ++i) {
        if (between(points[i][0]) && between(points[i + 1][0])) {
            AddSplashParticles(c, points[i][0], points[i + 1][0]);
        }
        if (between(points[i][2]) && between(points[i + 1][2])) {
            AddSplashParticles(c, points[i][2], points[i + 1][2]);
        }
    }
    for (int i = 0; i < 2; ++i) {
        if (between(points[0][i]) && between(points[0][i + 1])) {
            AddSplashParticles(c, points[0][i], points[0][i + 1]);
        }
        if (between(points[2][i]) && between(points[2][i + 1])) {
            AddSplashParticles(c, points[2][i], points[2][i + 1]);
        }
    }
}

// cBuoyancy::ProcessBuoyancy (0x6C3EF0) for a vehicle that is not a boat, with
// CalcBuoyancyForce (0x6C2750). False out of the water.
bool ProcessBuoyancy(Context& c, float buoyancy, Vector3& turnPoint, Vector3& force) {
    auto& car = c.car;
    auto& world = c.world;
    if (!world.water->GetWaterLevel(car.matrix.position, world.buoyancyWaterLevel,
                                    (car.physicalFlags & VehiclePhysicalFlag::kTouchingWater) != 0, world.waves)) {
        return false;
    }
    Buoyancy b;
    b.matrix = car.matrix;
    PreCalcSetup(b, car, buoyancy);
    SimpleCalcBuoyancy(c, b);
    world.buoyancyImmersion = b.immersion;
    if (!b.inWater) {
        return false;
    }
    turnPoint = Multiply3x3(b.matrix, b.turnPoint);
    const float current = b.immersion * b.buoyancy * c.ts();
    force = {0.0f, 0.0f, current};
    const float moveForce = car.mass * car.moveSpeed.z;
    if (!c.rate().scaled) {
        if (moveForce > current * 4.0f) {
            force.z = std::max(0.0f, current - moveForce);
        }
    } else {
        // Sim-rate: a momentum against four frames' impulse, in 30 FPS frame units, as the ped's
        // (HighFpsFixes waterBuoyancy, PedBuoyancy.cpp).
        const float frameCurrent = current / c.rate().frames;
        if (moveForce > frameCurrent * 4.0f) {
            force.z = std::max(0.0f, frameCurrent - moveForce) * c.rate().frames;
        }
    }
    return true;
}

bool AnyWheelOff(const VehiclePhysicsState& car) {
    for (const float ratio : car.wheelsSuspensionCompression) {
        if (ratio == 1.0f) {
            return true;
        }
    }
    return false;
}

void Dry(VehiclePhysicsState& car) {
    car.vehicleFlags &= ~VehicleFlag::kIsDrowning;
    car.physicalFlags &= ~VehiclePhysicalFlag::kSubmergedInWater;
}

}

// CAutomobile::ProcessBuoyancy (0x6A8C00).
void AutomobileProcessBuoyancy(Context& c, const VehicleFrameInput& input) {
    auto& car = c.car;
    auto& world = c.world;
    // The ambient colour getters and a rand() whose results are dropped (0x6A8C21..0x6A8C36).
    if (world.random) {
        world.random->Next();
    }
    Vector3 turnPoint{};
    Vector3 force{};
    if (!world.water || !ProcessBuoyancy(c, car.buoyancyConstant, turnPoint, force)) {
        car.vehicleFlags &= ~VehicleFlag::kIsDrowning;
        car.physicalFlags &= ~(VehiclePhysicalFlag::kSubmergedInWater | VehiclePhysicalFlag::kTouchingWater);
        car.buoyancyConstant = car.handling.buoyancyConstant;
        // The speeds at the wheels on water surfaces it then computes are thrown away.
        return;
    }
    if (car.kind == VehicleKind::Plane && car.moveSpeed.z < -1.0f) {
        car.water.blowUp = true; // BlowUpCar(this, false)
    }
    car.physicalFlags |= VehiclePhysicalFlag::kTouchingWater;
    const float ts = c.ts();
    const float step = 0.01f > ts ? 0.01f : ts;
    float lift = force.z / (step * car.mass * 0.008f);
    const float massShare = car.mass * 0.008f;
    if (massShare > car.buoyancyConstant) {
        lift = massShare / car.buoyancyConstant * lift * 1.05f;
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kMakeMassTwiceAsBig) != 0) {
        lift = lift * 1.5f;
    }
    float keep = 1.0f - lift * 0.05f;
    if (0.5f > keep) {
        keep = 0.5f;
    }
    keep = pedphys::Pow(keep, ts);
    if (car.modelId != kModelVortex || !(car.matrix.up.z > 0.3f) || (car.vehicleFlags & VehicleFlag::kIsDrowning) != 0) {
        car.moveSpeed = {keep * car.moveSpeed.x, keep * car.moveSpeed.y, keep * car.moveSpeed.z};
        car.turnSpeed = {keep * car.turnSpeed.x, keep * car.turnSpeed.y, keep * car.turnSpeed.z};
    }
    bool rotorKilled = false;
    // m_fHeliRotorSpeed (+0x84C, the second wheel speed's slot): the heli state's rotor.
    float& rotor = car.kind == VehicleKind::Heli ? car.heli.rotorSpeed : car.wheelSpeed[1];
    if ((car.handling.modelFlags & kModelFlagIsHeli) != 0 && rotor > 0.15f) {
        if (car.modelId != kModelSeaSparrow && car.modelId != kModelLeviathan) {
            float share = lift * 8.0f;
            if (1.0f > share) {
                share = 1.0f;
            }
            ApplyMoveForce(car, DivideByReciprocal({force.x * -2.0f, force.y * -2.0f, force.z * -2.0f}, share));
            car.turnSpeed = {keep * car.turnSpeed.x, keep * car.turnSpeed.y, keep * car.turnSpeed.z};
            if (!(lift > 0.9f)) {
                return;
            }
            rotor = 0.0f;
            rotorKilled = true;
        } else if (lift > 3.0f) {
            rotor = 0.0f;
            rotorKilled = true;
        }
    }
    car.physicalFlags |= VehiclePhysicalFlag::kTouchingWater;
    ApplyMoveForce(car, force);
    ApplyTurnForce(car, force, turnPoint);
    if ((car.modelId == kModelSeaSparrow || car.modelId == kModelLeviathan) && lift < 3.0f &&
        (car.matrix.up.z > -0.5f || lift < 0.6f)) {
        Dry(car);
        return;
    }
    // CHEAT_CARS_ON_WATER (0x969152) or the Vortex, driven by the player and upright.
    if ((input.carsOnWater || car.modelId == kModelVortex) && car.status == kStatusPlayer &&
        car.matrix.up.z > 0.3f && (car.vehicleFlags & VehicleFlag::kIsDrowning) == 0) {
        Dry(car);
        return;
    }
    if (!rotorKilled && !(lift >= 1.0f) && !(lift > 0.6f && AnyWheelOff(car))) {
        Dry(car);
        return;
    }
    car.vehicleFlags |= VehicleFlag::kIsDrowning;
    car.physicalFlags |= VehiclePhysicalFlag::kSubmergedInWater;
    if (car.moveSpeed.z < -0.1f) {
        car.moveSpeed.z = -0.1f;
    }
    // The car fills with water: its buoyancy falls by mass * 8e-6 a frame down to 0.0064 * mass,
    // and the engine dies below 0.008 * mass (sim-rate: the per-frame loss, HighFpsFixes vehicleSinking).
    if (car.mass * 0.0064f < car.buoyancyConstant) {
        car.buoyancyConstant = car.buoyancyConstant - c.rate().PerFrame(car.mass * std::bit_cast<float>(0x370637BEu));
    }
    if (car.buoyancyConstant < car.mass * 0.008f) {
        car.vehicleFlags &= ~VehicleFlag::kEngineOn;
    }
    car.water.inWater = true;
    // A quad with all four wheels off the ground throws its riders off.
    car.water.knockOff = car.subTypeOverride == 2 && car.wheelsSuspensionCompression[0] == 1.0f &&
                         car.wheelsSuspensionCompression[1] == 1.0f && car.wheelsSuspensionCompression[2] == 1.0f &&
                         car.wheelsSuspensionCompression[3] == 1.0f;
}

}

}

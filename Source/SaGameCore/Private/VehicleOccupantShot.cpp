// A shot at a ped in a vehicle and that ped's death in it, from the gta_sa.exe 1.0 US
// disassembly (docs/notes/vehicle-occupant-shot.ru.md).
#include "VehicleOccupantShot.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr std::int32_t kWeaponExplosion = 0x33;
constexpr std::uint8_t kPedStateDie = 0x36;

// The ground speed's length, x and y squared in this order (0x6D1F87).
float GroundSpeed(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y); }

// 0x6D1FA4: the squared turn speed against 0.0004.
bool TurnSlow(const Vector3& t) { return !(t.x * t.x + t.y * t.y + t.z * t.z > B(0x39D1B717u)); }

}

std::int32_t CheckForShootingVehicleOccupant(const LineSegment& line, const std::array<ShotOccupant, 9>& seats,
                                             ColPoint& point) {
    const ColPoint saved = point; // 0x73F4C3: CColPoint copy
    float depth = 1.0f;           // 0x73F4DF
    std::int32_t hit = -1;
    for (std::int32_t seat = 0; seat < 9; ++seat) {
        const ShotOccupant& o = seats[static_cast<std::size_t>(seat)];
        // 0x73F504 / 0x73F5F3: a ped in the seat with bCanBeShotInVehicle.
        if (!o.present || !o.canBeShotInVehicle) {
            continue;
        }
        ColSphere sphere;
        sphere.centre = {o.head.x, o.head.y, o.head.z + B(0x3DCCCCCDu)}; // 0x73F57C: + 0.1
        sphere.radius = B(0x3E4CCCCDu);                                   // 0.2
        sphere.surface.material = 0;
        sphere.surface.flag = 9;          // PED_PIECE_HEAD
        sphere.surface.brightness = 0xFF;
        if (ProcessLineSphere(line, sphere, point, depth)) { // 0x73F5C1
            hit = seat;
        }
    }
    if (hit < 0) {
        point = saved; // 0x73F8E9
    }
    return hit;
}

bool CanPedStepOutCar(const StepOutVehicle& v, bool ignoreSpeedUpright) {
    const float upZ = v.upZ;
    // 0x6D1F4D (jp: greater or unordered), 0x6D1F62.
    const bool upright = !(upZ <= B(0x3DCCCCCDu)) || upZ < B(0xBDCCCCCDu);
    if (upright) {
        if (v.boat) { // 0x6D1FD8
            return true;
        }
        if (!ignoreSpeedUpright) {
            if (GroundSpeed(v.moveSpeed) > B(0x3C23D70Au)) { // 0x6D1FFF: 0.01
                return false;
            }
            if (std::fabs(v.moveSpeed.z) > B(0x3D4CCCCDu)) { // 0x6D2011: 0.05
                return false;
            }
        }
        return TurnSlow(v.turnSpeed);
    }
    if (std::fabs(v.moveSpeed.z) > B(0x3D4CCCCDu)) { // 0x6D1F74
        return false;
    }
    if (GroundSpeed(v.moveSpeed) > B(0x3C23D70Au)) { // 0x6D1F97
        return false;
    }
    return TurnSlow(v.turnSpeed);
}

bool PreparePedVehicleForPedDeath(AutoPilot& pilot, bool onRails, std::uint32_t timeInMilliseconds) {
    if (onRails) {
        CarAI::SwitchVehicleToRealPhysics(pilot, timeInMilliseconds); // 0x62FD0F
    }
    pilot.cruiseSpeed = 0;                         // +0x3D0
    pilot.mission = 0;                             // +0x3BA MISSION_NONE
    pilot.tempAction = 6;                          // +0x3BB TEMPACT_HANDBRAKESTRAIGHT
    pilot.tempActionTime = timeInMilliseconds + 2000u; // +0x3BC
    return onRails;
}

std::int32_t DieInCarFirstSubTask(DieInCarTask& task, PedPhysicsState& ped, const DieInCarPed& who,
                                  const DieInCarVehicle& vehicle, AutoPilot& pilot, std::uint32_t timeInMilliseconds,
                                  bool* preparedCar, bool* leftRails) {
    ped.pedState = kPedStateDie; // 0x637600
    if (preparedCar) {
        *preparedCar = false;
    }
    std::int32_t sub = die_in_car_task::DieInCar;
    if (!who.forceDieInCar && task.weapon != kWeaponExplosion && !vehicle.planeOrHeli) {
        if (CanPedStepOutCar(vehicle.stepOut, false)) {
            sub = die_in_car_task::LeaveCarAndDie;
        } else if (vehicle.automobileAppearance && who.isDriver) {
            const bool off = PreparePedVehicleForPedDeath(pilot, vehicle.onRails, timeInMilliseconds);
            if (preparedCar) {
                *preparedCar = true;
            }
            if (leftRails) {
                *leftRails = off;
            }
            task.time = timeInMilliseconds;
            task.offset = 2000;
            task.preparedForDeath = true;
            sub = die_in_car_task::CarDrive;
        }
    }
    task.subTask = sub;
    return sub;
}

std::int32_t DieInCarControlSubTask(DieInCarTask& task, const DieInCarPed& who, const DieInCarVehicle& vehicle,
                                    std::uint32_t timeInMilliseconds) {
    if (task.subTask != die_in_car_task::CarDrive || !task.preparedForDeath) {
        return task.subTask;
    }
    if (task.updateTime) {
        task.time = timeInMilliseconds;
        task.updateTime = false;
    }
    if (task.offset + task.time > timeInMilliseconds) { // 0x6377EA: unsigned
        return task.subTask;
    }
    if (!who.createdByMission && !CanPedStepOutCar(vehicle.stepOut, false)) {
        task.subTask = die_in_car_task::DieInCar;
    } else {
        task.subTask = die_in_car_task::LeaveCarAndDie;
    }
    return task.subTask;
}

std::int32_t DieInCarNextSubTask(DieInCarTask& task, const DieInCarPed& who) {
    std::int32_t next = die_in_car_task::None;
    if (task.subTask == die_in_car_task::DieInCar) {
        next = die_in_car_task::Finished;
    } else if (task.subTask == die_in_car_task::LeaveCarAndDie) {
        next = who.inVehicle ? die_in_car_task::DieInCar : die_in_car_task::Finished;
    }
    task.subTask = next;
    return next;
}

}

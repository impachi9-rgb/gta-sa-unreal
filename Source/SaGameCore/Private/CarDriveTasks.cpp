// CTaskComplexCarDrive (0x63C940), CTaskComplexDriveToPoint (0x63CE00) and
// CTaskComplexCarDriveMission (0x63CC30) read in the gta_sa.exe 1.0 US disassembly.
#include "CarDriveTasks.h"

#include <cmath>

namespace sa {
namespace {

// _ftol (0x821B40) of the cruise speed, of which the low byte is stored.
std::uint8_t CruiseByte(float speed) {
    if (!(speed > -9.2233720e18f && speed < 9.2233720e18f)) {
        return 0;
    }
    return static_cast<std::uint8_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(speed)));
}

void RecordCar(CarDriveTask& task, const AutoPilot& pilot) {
    task.originalStyle = pilot.drivingStyle;
    task.originalMission = pilot.mission;
    task.originalCruiseSpeed = pilot.cruiseSpeed;
    task.carSetUp = true;
}

}

CarDriveTask MakeCarDriveToPoint(std::int32_t car, const Vector3& point, float speed, std::int32_t mode,
                                 DrivingStyle style) {
    CarDriveTask task;
    task.kind = CarDriveTaskKind::DriveToPoint;
    task.car = car;
    task.point = point;
    task.cruiseSpeed = speed;
    task.mode = mode;
    task.radius = -1.0f;
    task.style = style;
    return task;
}

CarDriveTask MakeCarDriveMission(std::int32_t car, std::int32_t target, std::uint8_t mission, DrivingStyle style,
                                 float speed) {
    CarDriveTask task;
    task.kind = CarDriveTaskKind::Mission;
    task.car = car;
    task.target = target;
    task.mission = mission;
    task.style = style;
    task.cruiseSpeed = speed;
    return task;
}

void CarDriveTasks::SetUpCar(CarDriveTask& task, const CarDriveContext& c) {
    AutoPilot& pilot = *c.pilot;
    RecordCar(task, pilot);
    if (task.kind == CarDriveTaskKind::DriveToPoint) {
        if (task.cruiseSpeed > 0.0f) {
            pilot.cruiseSpeed = CruiseByte(task.cruiseSpeed);
        }
        pilot.drivingStyle = task.style;
        pilot.timeToStartMission = c.timeInMs;
        return;
    }
    // 0x63CD47: on the roads, STATUS_PHYSICS (the host's), the mission after the target.
    CarAIMission::JoinCarWithRoadSystem(*c.paths, *c.car, pilot, *c.random);
    pilot.mission = task.mission;
    pilot.cruiseSpeed = CruiseByte(task.cruiseSpeed);
    pilot.speed = static_cast<float>(pilot.cruiseSpeed);
    pilot.drivingStyle = task.style;
    pilot.targetCar = task.target;
    pilot.timeToStartMission = c.timeInMs;
    // bEngineOn unless the engine is broken: the host's.
}

bool CarDriveTasks::IsTargetBlocked(const CarDriveTask& task, const CarDriveContext& c) {
    // 0x6452D4 sums the squares z, x, y; 0x6432FB z, y, x.
    const auto squared = [&task](const Vector3& at) {
        const float dx = at.x - task.point.x, dy = at.y - task.point.y, dz = at.z - task.point.z;
        return dz * dz + dy * dy + dx * dx;
    };
    const float dx = c.driverPosition.x - task.point.x, dy = c.driverPosition.y - task.point.y;
    const float dz = c.driverPosition.z - task.point.z;
    if (dz * dz + dx * dx + dy * dy > 6.0f * 6.0f) {
        return false;
    }
    const float car = squared(c.car->position);
    for (const CarDriveNearbyEntity& entity : c.nearby) {
        const float radius = entity.boundRadius;
        if (!(radius * radius > squared(entity.position))) {
            continue; // not standing on the point
        }
        const float both = radius + c.carBoundRadius;
        if (static_cast<float>(static_cast<double>(both * both) * 1.5) > car) {
            return true;
        }
    }
    return false;
}

void CarDriveTasks::Drive(CarDriveTask& task, const CarDriveContext& c) {
    if (task.kind != CarDriveTaskKind::DriveToPoint) {
        return; // CTaskComplexCarDrive::Drive: the mission drives the car
    }
    AutoPilot& pilot = *c.pilot;
    const Vector3& at = c.car->position;
    const float dx = task.point.x - at.x, dy = task.point.y - at.y, dz = task.point.z - at.z;
    const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
    if (distance < task.radius) {
        pilot.mission = 0;
        task.finished = true;
        return;
    }
    if (distance < 3.0f && pilot.mission == 0) {
        task.finished = true;
        return;
    }
    if (pilot.cruiseSpeed == 0) {
        pilot.cruiseSpeed = CruiseByte(task.cruiseSpeed);
    }
    if (IsTargetBlocked(task, c)) {
        task.finished = true;
        return;
    }
    switch (task.mode) {
    case 0:
        CarAIMission::GetCarToGoToCoors(*c.paths, *c.car, pilot, task.point, task.style, false, c.timeInMs, *c.random);
        break;
    case 1:
        CarAIMission::GetCarToGoToCoorsAccurate(*c.paths, *c.car, pilot, task.point, task.style, false, c.timeInMs,
                                                *c.random);
        break;
    case 2:
        CarAIMission::GetCarToGoToCoorsStraightLine(*c.car, pilot, task.point, task.style, false, c.timeInMs);
        break;
    default:
        // 3: CCarAI::GetCarToGoToCoorsRacing (0x41D210) is not ported; the road route stands in
        // (the host logs it).
        CarAIMission::GetCarToGoToCoors(*c.paths, *c.car, pilot, task.point, task.style, false, c.timeInMs, *c.random);
        break;
    }
}

void CarDriveTasks::Restore(const CarDriveTask& task, AutoPilot& pilot) {
    if (!task.carSetUp) {
        return;
    }
    pilot.drivingStyle = task.originalStyle;
    pilot.mission = task.originalMission;
    pilot.cruiseSpeed = task.originalCruiseSpeed;
}

}

#pragma once

// The driving tasks the script gives a ped in a car (TASK_CAR_DRIVE_TO_COORD 0x05D1, TASK_CAR_MISSION
// 0x06E1), as CTaskComplexCarDrive and its subclasses run them in gta_sa.exe 1.0 US once the ped
// sits in the car (TASK_SIMPLE_CAR_DRIVE): SetUpCar when the subtask is created, Drive on every
// ControlSubTask, the car's CAutoPilot restored when the task goes. docs/notes/car-ai-missions.ru.md.

#include "CarAIMission.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <span>

namespace sa {

enum class CarDriveTaskKind : std::uint8_t {
    DriveToPoint, // CTaskComplexDriveToPoint (0x63CE00)
    Mission,      // CTaskComplexCarDriveMission (0x63CC30)
};

// Another entity near the driver (CPedIntelligence's vehicle and ped scan lists, 16 each), as
// CTaskComplexDriveToPoint::IsTargetBlocked reads it: its position and its bounding sphere radius.
struct CarDriveNearbyEntity {
    Vector3 position{};
    float boundRadius{};
};

struct CarDriveTask {
    CarDriveTaskKind kind{CarDriveTaskKind::DriveToPoint};
    std::int32_t car{-1};          // m_Veh, the host's vehicle handle
    float cruiseSpeed{};           // m_CruiseSpeed
    DrivingStyle style{};          // m_CarDrivingStyle
    // CTaskComplexDriveToPoint.
    Vector3 point{};
    std::int32_t mode{};           // 0 roads, 1 accurate, 2 straight line, 3 racing
    float radius{-1.0f};           // the script's task passes -1: it ends within 3 m with no mission
    // CTaskComplexCarDriveMission.
    std::uint8_t mission{};
    std::int32_t target{-1};
    // CTaskComplexCarDrive's record of the car before the task (+0x1D..+0x20).
    bool carSetUp{};
    DrivingStyle originalStyle{};
    std::uint8_t originalMission{};
    std::uint8_t originalCruiseSpeed{};
    bool finished{};
};

// TASK_CAR_DRIVE_TO_COORD's case (0x490649): CTaskComplexDriveToPoint(car, point, speed, mode,
// model, -1.0f, style). A z of -100 or less is the ground (the host's), a model of 0 is none.
SA_CORE_API CarDriveTask MakeCarDriveToPoint(std::int32_t car, const Vector3& point, float speed, std::int32_t mode,
                                             DrivingStyle style);
// TASK_CAR_MISSION's case (0x498101): CTaskComplexCarDriveMission(car, target, mission, style, speed).
SA_CORE_API CarDriveTask MakeCarDriveMission(std::int32_t car, std::int32_t target, std::uint8_t mission,
                                             DrivingStyle style, float speed);

struct CarDriveContext {
    const PathFind* paths{};
    const CarAIState* car{};
    AutoPilot* pilot{};
    std::uint32_t timeInMs{};
    CrtRandom* random{};
    Vector3 driverPosition{};               // the ped (in the car: the car)
    std::span<const CarDriveNearbyEntity> nearby;
    float carBoundRadius{};
};

class SA_CORE_API CarDriveTasks {
public:
    // CTaskComplexDriveToPoint::SetUpCar (0x63CF00) and CTaskComplexCarDriveMission::SetUpCar
    // (0x63CD20, which joins the car to the roads with CCarCtrl::JoinCarWithRoadSystem).
    static void SetUpCar(CarDriveTask& task, const CarDriveContext& context);
    // CTaskComplexDriveToPoint::Drive (0x645420) each step; a mission task's Drive (0x63CAD0)
    // does nothing. Sets `finished` when the task ends.
    static void Drive(CarDriveTask& task, const CarDriveContext& context);
    // CTaskComplexCarDrive's destructor (0x63CA40): the style, mission and cruise speed back.
    static void Restore(const CarDriveTask& task, AutoPilot& pilot);
    // CTaskComplexDriveToPoint::IsTargetBlocked (0x6452C0, 0x6432A0): within 6 m of the point,
    // something stands on it (within its own radius) and the car is within sqrt(1.5) x the two
    // radii of the point.
    static bool IsTargetBlocked(const CarDriveTask& task, const CarDriveContext& context);
};

}

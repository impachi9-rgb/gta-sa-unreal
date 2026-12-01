#include "CarDriveTasks.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

// The script's driving tasks and the mission changes of CCarAI::UpdateCarAI (CarDriveTasks.h,
// CarAIMission.h) on an empty road system: a car driven by TASK_CAR_DRIVE_TO_COORD heads straight
// for the point (no route), stops there and the task ends, the car's CAutoPilot comes back; the
// straight-line switches; the escorts' far-away forms; the blocked target.
namespace {

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

// The car moves along its heading at its gas minus its brake, turning by its steering angle, as a
// rough stand-in for the vehicle physics.
void Move(sa::CarAIState& car, const sa::CarAIControls& controls) {
    const float heading = std::atan2(-car.forward.x, car.forward.y) + controls.steerAngle * 0.1f;
    car.forward = {-std::sin(heading), std::cos(heading), 0.0f};
    float speed = std::sqrt(car.moveSpeed.x * car.moveSpeed.x + car.moveSpeed.y * car.moveSpeed.y);
    speed = speed + (controls.gasPedal - controls.brakePedal * 2.0f) * 0.01f;
    speed = speed < 0.0f ? 0.0f : speed;
    car.moveSpeed = {car.forward.x * speed, car.forward.y * speed, 0.0f};
    car.position = {car.position.x + car.moveSpeed.x, car.position.y + car.moveSpeed.y, car.position.z};
}

}

int main() {
    sa::PathFind paths; // no area loaded: no route anywhere
    sa::CrtRandom random(7);

    // A fresh script car.
    sa::AutoPilot pilot = sa::CarAIMission::NewAutoPilot(1000);
    Check(pilot.mission == 0 && pilot.cruiseSpeed == 10 && pilot.straightLineDistance == 20 &&
              pilot.carFollowDistance == 10 && pilot.speed == 10.0f,
          "CAutoPilot::CAutoPilot defaults");

    // TASK_CAR_DRIVE_TO_COORD 60 m ahead at 15 m/s, style 2.
    sa::CarAIState car;
    car.position = {0.0f, 0.0f, 10.0f};
    car.forward = {0.0f, 1.0f, 0.0f};
    car.boxMax = {1.0f, 2.5f, 1.0f};
    sa::CarDriveTask task =
        sa::MakeCarDriveToPoint(1, {0.0f, 60.0f, 10.0f}, 15.0f, 0, sa::DrivingStyle::AvoidCars);
    sa::CarDriveContext context;
    context.paths = &paths;
    context.car = &car;
    context.pilot = &pilot;
    context.random = &random;
    context.timeInMs = 2000;
    context.driverPosition = car.position;
    sa::CarDriveTasks::SetUpCar(task, context);
    Check(pilot.cruiseSpeed == 15 && pilot.drivingStyle == sa::DrivingStyle::AvoidCars && pilot.timeToStartMission == 2000,
          "SetUpCar: cruise from the speed, the style, the mission time");
    Check(task.originalCruiseSpeed == 10 && task.originalMission == 0, "SetUpCar records the car");
    sa::CarDriveTasks::Drive(task, context);
    // No route: JoinCarWithRoadSystemGotoCoors answers true: straight line.
    Check(pilot.mission == 9 && pilot.destination.y == 60.0f, "GetCarToGoToCoors without a route: mission 9");
    sa::CarMissionInputs mission;
    sa::CarAIInputs inputs;
    inputs.mission = &mission;
    int steps = 0;
    for (; steps < 3000 && !task.finished; ++steps) {
        inputs.timeInMs = 2000 + static_cast<std::uint32_t>(steps) * 33;
        inputs.frameCounter = static_cast<std::uint32_t>(steps);
        context.timeInMs = inputs.timeInMs;
        context.driverPosition = car.position;
        sa::CarAIMission::UpdateCarAIMission(paths, car, pilot, inputs, 3, random);
        sa::CarDriveTasks::Drive(task, context);
        if (task.finished) {
            break;
        }
        const sa::CarAIControls controls = sa::CarAI::SteerAICarWithPhysics(paths, car, pilot, inputs, random);
        Move(car, controls);
    }
    const float left = std::hypot(car.position.x - 0.0f, car.position.y - 60.0f);
    std::printf("drove to the point in %d steps, %.2f m from it\n", steps, left);
    Check(task.finished && left < 3.0f && pilot.mission == 0, "the task ends within 3 m with the mission over");
    sa::CarDriveTasks::Restore(task, pilot);
    Check(pilot.cruiseSpeed == 10 && pilot.mission == 0 && pilot.drivingStyle == sa::DrivingStyle::StopForCars,
          "the car's CAutoPilot comes back");

    // UpdateCarAI's switches: 8 within the straight-line distance becomes 9; 9 beyond it + 5 m
    // rejoins the roads on every 8th frame only.
    sa::AutoPilot p = sa::CarAIMission::NewAutoPilot(0);
    sa::CarAIState c;
    p.mission = 8;
    p.destination = {0.0f, 19.0f, 0.0f};
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 3, random);
    Check(p.mission == 9, "8 -> 9 within the straight-line distance");
    p.destination = {0.0f, 26.0f, 0.0f};
    inputs.frameCounter = 3;
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 3, random);
    Check(p.mission == 9, "9 stays between frames");
    inputs.frameCounter = 8;
    p.tempAction = 1;
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 3, random);
    Check(p.mission == 9 && p.tempAction == 0, "9 rejoins on the 8th frame (no route: 9 again), temporary action cleared");
    p.mission = 13;
    p.destination = {0.0f, 0.9f, 0.0f};
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 3, random);
    Check(p.mission == 0, "13 stops within 1 m");
    p.mission = 8;
    p.cruiseSpeed = 30;
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 4, random);
    Check(p.mission == 0 && p.cruiseSpeed == 0, "an abandoned car loses its mission and cruise speed");

    // The escorts: far from the player the road form, back within the straight-line distance.
    p = sa::CarAIMission::NewAutoPilot(0);
    p.mission = 29;
    mission.playerPosition = {0.0f, 40.0f, 0.0f};
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 3, random);
    Check(p.mission == 29, "escort: no route to the player, it stays close-range");
    mission.playerPosition = {0.0f, 10.0f, 0.0f};
    p.mission = 65;
    sa::CarAIMission::UpdateCarAIMission(paths, c, p, inputs, 3, random);
    Check(p.mission == 29, "65 -> 29 within the straight-line distance of the player");

    // A target gone: the mission ends (SteerAICarWithPhysics, 0x437C68).
    p.mission = 29;
    p.targetCar = 5;
    sa::CarAIMission::ClearMissionWithoutTarget(p, inputs);
    Check(p.mission == 0, "escort without its target: MISSION_NONE");

    // IsTargetBlocked: a car standing on the point while ours is close.
    sa::CarDriveTask blocked = sa::MakeCarDriveToPoint(1, {0.0f, 5.0f, 0.0f}, 10.0f, 0, sa::DrivingStyle::StopForCars);
    sa::CarAIState near;
    near.position = {0.0f, 1.0f, 0.0f};
    const sa::CarDriveNearbyEntity other{{0.0f, 5.5f, 0.0f}, 2.5f};
    sa::CarDriveContext bc;
    bc.car = &near;
    bc.driverPosition = near.position;
    bc.nearby = {&other, 1};
    bc.carBoundRadius = 2.5f;
    Check(sa::CarDriveTasks::IsTargetBlocked(blocked, bc), "a car on the point blocks it");
    near.position = {0.0f, -10.0f, 0.0f};
    bc.driverPosition = near.position;
    Check(!sa::CarDriveTasks::IsTargetBlocked(blocked, bc), "farther than 6 m it does not");

    // TASK_CAR_MISSION 29 after a target: the mission, the target, the cruise speed and m_speed.
    sa::AutoPilot escort = sa::CarAIMission::NewAutoPilot(0);
    sa::CarDriveTask carMission = sa::MakeCarDriveMission(1, 9, 29, sa::DrivingStyle::AvoidCars, 25.9f);
    sa::CarDriveContext mc = context;
    mc.pilot = &escort;
    sa::CarDriveTasks::SetUpCar(carMission, mc);
    Check(escort.mission == 29 && escort.targetCar == 9 && escort.cruiseSpeed == 25 && escort.speed == 25.0f,
          "CTaskComplexCarDriveMission::SetUpCar");
    sa::CarDriveTasks::Drive(carMission, mc);
    Check(!carMission.finished, "a mission task does not end by itself");

    if (failures) {
        std::printf("%d failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("car drive tasks: all checks passed\n");
    return EXIT_SUCCESS;
}

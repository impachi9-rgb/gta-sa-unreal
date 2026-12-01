// Behaviour of bloody footprints and of a driver shot dead (docs/notes/blood.ru.md,
// docs/notes/vehicle-occupant-shot.ru.md): the feet stay bloody for a few steps, a head on the line
// is hit, a killed driver's car rolls with the handbrake on for 2 s, then he dies in the seat.
#include "Blood.h"
#include "CarAI.h"
#include "PedJump.h"
#include "VehicleOccupantShot.h"

#include <cstdio>
#include <cstdlib>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

using namespace sa;

void Footprints() {
    DeadPedBlood task;
    task.deathTime = 1000;
    PedPhysicsState player;
    player.matrix.position = {0.3f, 0.0f, 0.0f};
    PedPhysicsState* scanned[] = {nullptr, &player};
    MarkBloodyFootprints(task, {}, 2900, true, scanned); // radius 0 for two seconds
    Check((player.pedFlags[0] & PedFlag::kDoBloodyFootprints) == 0, "no bloody feet before the pool");
    MarkBloodyFootprints(task, {}, 6000, true, scanned); // 0.45 m
    Check((player.pedFlags[0] & PedFlag::kDoBloodyFootprints) != 0 && player.deathTime == 200, "bloody feet in the pool");
    PermanentShadows shadows;
    int steps = 0;
    while ((player.pedFlags[0] & PedFlag::kDoBloodyFootprints) != 0 && steps < 100) {
        BloodyFootprint(player, {0.0f, 0.0f, 0.1f}, true, true, shadows, 7000);
        ++steps;
    }
    Check(steps == 10, "ten footprints from a count of 200");
    int used = 0;
    for (const PermanentShadow& s : shadows.shadows) {
        used += s.type != 0;
    }
    Check(used == 10, "each footprint a permanent shadow");
    player.pedFlags[0] |= PedFlag::kDoBloodyFootprints;
    player.deathTime = 2;
    TickBloodyFootprints(player);
    TickBloodyFootprints(player);
    Check((player.pedFlags[0] & PedFlag::kDoBloodyFootprints) == 0, "the count runs out frame by frame");
    MarkBloodyFootprints(task, {}, 6000, false, scanned);
    Check((player.pedFlags[0] & PedFlag::kDoBloodyFootprints) == 0, "no blood, no footprints");
}

void HeadShot() {
    std::array<ShotOccupant, 9> seats{};
    seats[0].present = true;
    seats[0].head = {0.0f, 5.0f, 1.0f};
    seats[1].present = true;
    seats[1].head = {0.0f, 3.0f, 1.0f};
    ColPoint point;
    point.pieceA = 7;
    const LineSegment line{{0.0f, 0.0f, 1.1f}, {0.0f, 20.0f, 1.1f}};
    Check(CheckForShootingVehicleOccupant(line, seats, point) == 1, "the nearer head is hit");
    Check(point.pieceB == 9, "the head piece");
    seats[1].canBeShotInVehicle = false;
    Check(CheckForShootingVehicleOccupant(line, seats, point) == 0, "a ped that cannot be shot is skipped");
    ColPoint missed;
    missed.depth = 0.25f;
    const LineSegment low{{0.0f, 0.0f, 0.0f}, {0.0f, 20.0f, 0.0f}};
    Check(CheckForShootingVehicleOccupant(low, seats, missed) == -1 && missed.depth == 0.25f, "a miss keeps the colpoint");
}

void DriverDies() {
    DieInCarVehicle car;
    car.automobileAppearance = true;
    car.stepOut.moveSpeed = {0.0f, 0.3f, 0.0f};
    DieInCarPed driver;
    driver.isDriver = true;
    DieInCarTask task;
    task.weapon = 22;
    PedPhysicsState ped;
    AutoPilot pilot;
    pilot.cruiseSpeed = 15;
    Check(DieInCarFirstSubTask(task, ped, driver, car, pilot, 10000) == die_in_car_task::CarDrive, "the driver drives on");
    Check(ped.pedState == 0x36 && pilot.tempAction == 6 && pilot.cruiseSpeed == 0 && pilot.mission == 0,
          "handbrake straight, no cruise, no mission");
    CarAIState state;
    CarAIInputs in;
    in.timeInMs = 11000;
    PathFind paths;
    CrtRandom random(1);
    const CarAIControls c = CarAI::SteerAICarWithPhysics(paths, state, pilot, in, random);
    Check(c.handbrake && c.gasPedal == 0.0f && c.brakePedal == 0.0f && c.steerAngle == 0.0f, "the car rolls on the handbrake");
    Check(DieInCarControlSubTask(task, driver, car, 11999) == die_in_car_task::CarDrive, "two seconds of driving");
    Check(DieInCarControlSubTask(task, driver, car, 12000) == die_in_car_task::DieInCar, "then he dies in the seat");
    in.timeInMs = 12001;
    CarAI::SteerAICarWithPhysics(paths, state, pilot, in, random);
    Check(pilot.tempAction == 0, "the handbrake action ends");
    Check(DieInCarNextSubTask(task, driver) == die_in_car_task::Finished, "the task finishes");

    DieInCarTask parked;
    car.stepOut.moveSpeed = {};
    Check(DieInCarFirstSubTask(parked, ped, driver, car, pilot, 0) == die_in_car_task::LeaveCarAndDie,
          "a still car: the driver falls out");
    DieInCarPed passenger;
    car.stepOut.moveSpeed = {0.0f, 0.3f, 0.0f};
    DieInCarTask p;
    Check(DieInCarFirstSubTask(p, ped, passenger, car, pilot, 0) == die_in_car_task::DieInCar, "a passenger dies in the seat");
}

}

int main() {
    Footprints();
    HeadShot();
    DriverDies();
    if (failures) {
        return EXIT_FAILURE;
    }
    std::printf("bodies behaviour: all checks passed\n");
    return EXIT_SUCCESS;
}

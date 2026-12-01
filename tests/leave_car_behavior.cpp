// The player's exit button in a car and the leave-car choices (LeaveCar.h, docs/notes/leave-car.ru.md):
// the thresholds in m/s, the held button that keeps trying, the automatic handbrake.
#include "LeaveCar.h"

#include <cmath>
#include <cstdio>

namespace {

using namespace sa;

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

// An upright automobile driving forward at metres per second (the speed is per 1/50 s step).
JumpOutVehicle Car(float metresPerSecond) {
    JumpOutVehicle v;
    v.stepOut.moveSpeed = {0.0f, metresPerSecond / 50.0f, 0.0f};
    return v;
}

}

int main() {
    // The decision at the speeds the bug report names.
    {
        JumpOutVehicle slow = Car(5.0f), mid = Car(15.0f), fast = Car(30.0f), faster = Car(50.0f);
        Check(!CanPedStepOutCar(slow.stepOut, false), "5 m/s: no step-out");
        Check(!CanPedJumpOutCar(slow, 0, 1.0f), "5 m/s: no jump");
        Check(!CanPedJumpOutCar(mid, 0, 1.0f), "15 m/s: no jump (below 15.81)");
        Check(CanPedJumpOutCar(fast, 0, 1.0f), "30 m/s: jump");
        Check(!CanPedJumpOutCar(faster, 0, 1.0f), "50 m/s: no jump (above 35.36)");
        JumpOutVehicle edge = Car(0.0f);
        edge.stepOut.moveSpeed = {0.0f, 0.5f, 0.0f}; // squared 0.25
        Check(CanPedJumpOutCar(edge, 0, 1.0f), "squared ground speed 0.25 jumps");
        JumpOutVehicle still = Car(0.4f);
        Check(CanPedStepOutCar(still.stepOut, false), "0.4 m/s: step-out");
        Check(LeaveCarAfterWait(still.stepOut) == kTaskCarGetOut, "slow: get out");
        Check(LeaveCarAfterWait(fast.stepOut) == kTaskCarJumpOut, "fast: jump out");
    }
    // A bike: from 0.07 squared (13.2 m/s) up, no upper limit.
    {
        JumpOutVehicle bike = Car(50.0f);
        bike.vehicleType = 9;
        Check(CanPedJumpOutCar(bike, 0, 1.0f), "bike at 50 m/s jumps");
        bike.bikePassengerIsSomeoneElse = true;
        Check(!CanPedJumpOutCar(bike, 0, 1.0f), "bike with a passenger: the driver cannot jump");
    }
    // A car on its side that just crashed is slowed towards a stop and never jumped out of below 0.1.
    {
        JumpOutVehicle crashed = Car(5.0f);
        crashed.stepOut.upZ = 0.0f;
        crashed.lastCollisionTime = 5000;
        const float before = crashed.stepOut.moveSpeed.y;
        Check(!CanPedJumpOutCar(crashed, 5500, 1.0f), "crashed car below 0.1: no jump");
        Check(crashed.stepOut.moveSpeed.y < before, "crashed car: slowed");
        JumpOutVehicle old = Car(5.0f);
        old.stepOut.upZ = 0.0f;
        old.lastCollisionTime = 5000;
        Check(!CanPedJumpOutCar(old, 6000, 1.0f) && old.stepOut.moveSpeed.y == before,
              "crash a second ago: normal rules, speed kept");
    }
    // CPlayerInfo::Process: the held button keeps trying while the car is too fast.
    {
        PlayerExitInputs in;
        in.exitJustDown = true;
        in.exitHeld = true;
        JumpOutVehicle car = Car(10.0f);
        PlayerExitDecision d = DecidePlayerExit(in, car);
        Check(!d.leave && d.trying && d.askedJump, "too fast: keeps trying");
        in.exitJustDown = false;
        in.trying = d.trying;
        JumpOutVehicle stopped = Car(0.2f);
        d = DecidePlayerExit(in, stopped);
        Check(d.leave && !d.askedJump, "held until slow: leaves");
        in.exitHeld = false;
        in.trying = true;
        d = DecidePlayerExit(in, stopped);
        Check(!d.leave && d.trying, "released: nothing happens, the flag stays");
        in.exitJustDown = true;
        in.exitHeld = true;
        in.target = true;
        Check(!DecidePlayerExit(in, stopped).leave, "target held: ignored");
        in.target = false;
        JumpOutVehicle fast = Car(30.0f);
        Check(DecidePlayerExit(in, fast).leave, "jump speed: leaves");
        in.statusPlayer = false;
        Check(!DecidePlayerExit(in, car).trying, "not the player's status: no trying");
        in.statusPlayer = true;
        in.taskAbortable = false;
        d = DecidePlayerExit(in, stopped);
        Check(!d.leave && d.trying, "task not abortable: tries again");
    }
    // The wait types and the handbrake.
    {
        Check(LeaveCarWaitType(false, false, true, true) == WaitToSlowDownType::StepOrJump, "player waits to step or jump");
        Check(LeaveCarWaitType(false, false, true, false) == WaitToSlowDownType::Step, "AI waits to step");
        Check(LeaveCarWaitType(true, false, true, true) == WaitToSlowDownType::DontWait, "dying: no wait");
        Check(LeaveCarWaitType(false, true, false, true) == WaitToSlowDownType::DontWait, "forced: no wait");
        Check(LeaveCarAutomaticHandbrake(true, false, true, false, false), "held exit: handbrake");
        Check(!LeaveCarAutomaticHandbrake(true, true, true, false, true), "jumping out: no handbrake");
        Check(LeaveCarAutomaticHandbrake(true, false, false, false, true), "waiting: handbrake");
    }
    // CTaskSimpleCarJumpOut.
    {
        Check(JumpOutAnim(10) == car_jump_out::RollOutLhs && JumpOutAnim(8) == car_jump_out::RollOutRhs, "rollout anims");
        Check(JumpOutLeaveTime(0, 0) == 0.07f && JumpOutLeaveTime(9, 9) == 0.35f && JumpOutLeaveTime(0, 4) == 0.15f,
              "leave times");
        Check(JumpOutPulledZ(10.0f, 9.0f, 0.03f, 0, 0) == 10.0f, "lower ground: z kept");
        Check(std::fabs(JumpOutPulledZ(10.0f, 10.7f, 0.035f, 0, 0) - 10.35f) < 1e-5f, "higher z: half way at half time");
        Check(std::fabs(JumpOutHeading(1.0f, -0.5f) - (1.0f + 3.14159265f - 6.28318531f)) < 1e-5f, "upside down: turned");
        Check(JumpOutHeading(1.0f, 0.5f) == 1.0f, "upright: car's heading");
        Check(JumpOutSpeedDecays(true, 0.44f, 0, 0) && !JumpOutSpeedDecays(true, 0.45f, 0, 0), "car roll: 0.45 s");
        Check(JumpOutSpeedDecays(true, 0.7f, 9, 9) && !JumpOutSpeedDecays(true, 0.74f, 9, 9), "bike roll: 0.733 s");
        Check(JumpOutSpeedDecays(false, 5.0f, 0, 0), "no anim: decays");
        float speed = 1.0f, shift = 0.0f;
        JumpOutRollStep(speed, shift, 1.0f);
        Check(std::fabs(speed - 0.96f) < 1e-6f && std::fabs(shift - 0.96f) < 1e-6f, "roll step");
        Check(RollOutDoorRatio(0.005f, 0.5f) == 0.0f && RollOutDoorRatio(0.2f, 0.0f) == 1.0f, "rollout door ends");
        Check(std::fabs(RollOutDoorRatio(0.055f, 0.0f) - 0.5f) < 1e-5f && RollOutDoorRatio(0.055f, 0.7f) < 0.0f,
              "rollout door opens only further");
    }
    if (failures == 0) {
        std::printf("leave car behavior: ok\n");
    }
    return failures == 0 ? 0 : 1;
}

// The player getting out of a car by its speed, from the gta_sa.exe 1.0 US disassembly
// (docs/notes/leave-car.ru.md).
#include "LeaveCar.h"

#include "PlayerControl.h"

#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// x*x + y*y in the order the exe loads them (0x6D2052, 0x6D2079).
float GroundSpeedSquared(const Vector3& v) { return v.x * v.x + v.y * v.y; }

}

bool CanPedJumpOutCar(JumpOutVehicle& v, std::uint32_t timeMs, float timeStep) {
    Vector3& move = v.stepOut.moveSpeed;
    Vector3& turn = v.stepOut.turnSpeed;
    if (v.vehicleType == 9) { // 0x6D2039: a bike
        if (v.bikePassengerIsSomeoneElse) {
            return false;
        }
        return !(GroundSpeedSquared(move) < B(0x3D8F5C29u)); // 0x6D2062: 0.07
    }
    const float ground = GroundSpeedSquared(move);
    // 0x6D2096..0x6D20C5: a plane or a heli, or an automobile lying over (up.z < 0.3) that has hit
    // something in the last second (m_nLastCollisionTime > time - 1000, unsigned).
    const bool crashed = v.vehicleSubType == 4 || v.vehicleSubType == 3 ||
        (v.vehicleType == 0 && v.stepOut.upZ < B(0x3E99999Au) && v.lastCollisionTime > timeMs - 1000u);
    if (!crashed) {
        // 0x6D20C7: at least 0.1, at most 0.5.
        return !(ground < B(0x3DCCCCCDu)) && !(ground > 0.5f);
    }
    if (!(ground < B(0x3DCCCCCDu))) { // 0x6D20EF
        return true;
    }
    if (CanPedStepOutCar(v.stepOut, false)) { // 0x6D2102, through the vtable
        return false;
    }
    const float slow = B(0x3F666666u); // 0.9
    turn = {turn.x * slow, turn.y * slow, turn.z * slow}; // 0x6D2110
    const float speed = move.x * move.x + move.y * move.y + move.z * move.z;
    // 0x6D2153: 0.01 * speed against timeStep * timeStep * 6.4e-5.
    if (timeStep * timeStep * B(0x388637BEu) < B(0x3C23D70Au) * speed) {
        move = {move.x * slow, move.y * slow, move.z * slow};
        return false;
    }
    // 0x6D21A2: 1 - timeStep / sqrt(speed) * 0.016, not below 0.
    float scale = 1.0f - timeStep / std::sqrt(speed) * B(0x3C83126Fu);
    if (0.0f > scale) {
        scale = 0.0f;
    }
    move = {scale * move.x, scale * move.y, scale * move.z};
    return false;
}

WaitToSlowDownType LeaveCarWaitType(bool die, bool forceGetOut, bool sensible, bool player) {
    if (die) { // 0x641696: m_bDie
        return WaitToSlowDownType::DontWait;
    }
    if (!sensible) { // 0x6416DA
        return WaitToSlowDownType::DontWait;
    }
    (void)forceGetOut; // CreateNextSubTask goes straight to the get-out when it is set
    return player ? WaitToSlowDownType::StepOrJump : WaitToSlowDownType::Step;
}

bool WaitToSlowDownDone(WaitToSlowDownType type, JumpOutVehicle& v, std::uint32_t timeMs, float timeStep,
                        bool noVehicle) {
    if (noVehicle || type == WaitToSlowDownType::DontWait) { // 0x646AD6
        return true;
    }
    if (type == WaitToSlowDownType::StepOrJump) { // 0x646B3E
        return CanPedStepOutCar(v.stepOut, false) || CanPedJumpOutCar(v, timeMs, timeStep);
    }
    if (type == WaitToSlowDownType::Step) { // 0x646B26, CanPedStepOutCar(0) as a tail call
        return CanPedStepOutCar(v.stepOut, false);
    }
    return false;
}

std::int32_t LeaveCarAfterWait(const StepOutVehicle& vehicle) {
    // 0x641B6E: CanPedStepOutCar(false) through the vtable.
    return CanPedStepOutCar(vehicle, false) ? kTaskCarGetOut : kTaskCarJumpOut;
}

PlayerExitDecision DecidePlayerExit(const PlayerExitInputs& in, JumpOutVehicle& vehicle) {
    PlayerExitDecision out;
    out.trying = in.trying;
    // 0x5702B6..0x570312.
    if (in.target || !in.canExitCar || in.blocked) {
        return out;
    }
    if (!in.exitJustDown && !(in.trying && in.exitHeld && in.inVehicle)) {
        return out;
    }
    out.trying = false; // 0x57031A
    if (!in.inVehicle || in.busy) {
        return out; // on foot the button is the enter task's (0x5704D5); not here
    }
    if (!in.taskAbortable) { // 0x5703AB
        out.trying = true;
        return out;
    }
    if (in.boat) { // 0x5703C1
        out.leave = true;
        return out;
    }
    if (CanPedStepOutCar(vehicle.stepOut, false)) { // 0x570432
        out.leave = true;
        out.trying = true; // 0x5704C4
        return out;
    }
    out.askedJump = true; // 0x570447
    if (CanPedJumpOutCar(vehicle, in.timeMs, in.timeStep)) {
        out.leave = true;
        out.trying = true;
        return out;
    }
    if (in.statusPlayer) { // 0x570459
        out.trying = true;
    }
    return out;
}

bool LeaveCarAutomaticHandbrake(bool hasDriver, bool jumpingOut, bool exitHeld, bool arrested,
                                bool draggedOutOrWaiting) {
    if (!hasDriver || jumpingOut) {
        return false;
    }
    return exitHeld || arrested || draggedOutOrWaiting;
}

std::int32_t JumpOutAnim(std::int32_t door) {
    return door == 8 || door == 9 ? car_jump_out::RollOutRhs : car_jump_out::RollOutLhs;
}

float JumpOutLeaveTime(std::int32_t vehicleType, std::int32_t vehicleSubType) {
    if (vehicleType == 9 || vehicleSubType == 2) {
        return B(0x3EB33333u); // 0.35
    }
    return vehicleSubType == 4 ? B(0x3E19999Au) : B(0x3D8F5C29u); // 0.15, 0.07
}

float JumpOutPulledZ(float pedZ, float groundZ, float animTime, std::int32_t vehicleType,
                     std::int32_t vehicleSubType) {
    const float span = vehicleType == 9 || vehicleSubType == 2 ? B(0x3E8A3D71u) : B(0x3D8F5C29u); // 0.27, 0.07
    if (groundZ < pedZ || groundZ == pedZ) {
        return pedZ;
    }
    return (groundZ - pedZ) * (animTime / span) + pedZ;
}

float JumpOutHeading(float vehicleHeading, float vehicleUpZ) {
    if (0.0f <= vehicleUpZ) {
        return vehicleHeading;
    }
    return LimitRadianAngle(vehicleHeading + B(0x40490FDBu));
}

bool JumpOutSpeedDecays(bool hasAnim, float animTime, std::int32_t vehicleType, std::int32_t vehicleSubType) {
    if (!hasAnim) { // 0x64DD9C
        return true;
    }
    // 0x64DD9E: before 0.7333 for a bike or a quad; 0x64DDC0: before 0.45 for an automobile.
    if (animTime < B(0x3F3BBBBCu) && (vehicleType == 9 || vehicleSubType == 2)) {
        return true;
    }
    return animTime < B(0x3EE66666u) && vehicleType == 0;
}

float JumpOutSpeedDecay(float timeStep) {
    return static_cast<float>(std::pow(0.9599999785423279, static_cast<double>(timeStep)));
}

void JumpOutRollStep(float& speed, float& animShiftY, float timeStep) {
    speed = JumpOutSpeedDecay(timeStep) * speed; // FMUL, FST
    animShiftY = speed * timeStep + animShiftY;  // FMUL ms_fTimeStep, FADD, FSTP
}

bool FindZCoorForPed(CollisionWorld& world, Vector3& position) {
    // ProcessVerticalLine(..., buildings, vehicles, no peds, no objects, dummies, no see-through,
    // no camera check).
    CollisionWorld::Query query;
    query.buildings = true;
    query.vehicles = true;
    query.dummies = true;
    const float top = position.z + 0.5f;     // 0x616938
    const float bottom = position.z - 100.0f; // 0x61695C
    ColPoint point;
    std::int32_t entity = -1;
    float first = -100.0f, second = -100.0f;
    if (world.ProcessVerticalLine({position.x, position.y, top}, bottom, point, entity, query)) {
        first = point.point.z;
    }
    entity = -1;
    if (world.ProcessVerticalLine({position.x + 0.1f, position.y + 0.1f, top}, bottom, point, entity, query)) {
        second = point.point.z;
    }
    float found = second;
    if (found < first) {
        found = first;
    }
    if (found < -99.0f || found == -99.0f) { // 0x6169F2
        return false;
    }
    position.z = found + 1.0f;
    return true;
}

float RollOutDoorRatio(float animTime, float currentRatio) {
    const float start = B(0x3C23D70Au), end = B(0x3DCCCCCDu); // 0.01, 0.1
    if (start < animTime && animTime < end) {
        const float ratio = (animTime - start) / (end - start);
        return currentRatio < ratio ? ratio : -1.0f;
    }
    if (end < animTime) {
        return 1.0f;
    }
    return animTime < start ? 0.0f : -1.0f;
}

}

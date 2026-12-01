// The police chase missions of CCarCtrl::SteerAICarWithPhysics_OnlyMission (0x436A90) in
// gta_sa.exe 1.0 US: RAMPLAYER_CLOSE (3), BLOCKPLAYER_CLOSE (5) and BLOCKPLAYER_HANDBRAKESTOP (6).
// Read from the instructions; gta-reversed has not decompiled them. docs/notes/police.ru.md.
#include "CarAIMission.h"

#include <cmath>

namespace sa {
namespace {

constexpr std::uint8_t kTempActionSwerveLeft = 7, kTempActionSwerveRight = 8;

// _ftol (0x821B40) of an in-range value: truncation.
std::int32_t Ftol(float value)
{
    if (!(value > -2147483648.0f && value < 2147483648.0f))
        return static_cast<std::int32_t>(0x80000000u);
    return static_cast<std::int32_t>(value);
}

// The speed of the player's car as 0x428AD6 and 0x436D74 read it.
float Speed3(const Vector3& v) { return std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z); }

}  // namespace

// 0x436ABF..0x436E07
CarAIControls CarAIMission::SteerRamPlayerClose(const CarAIState& car, AutoPilot& pilot, const CarAIInputs& in)
{
    const CarMissionInputs* m = in.mission;
    if (!m)
        return {};
    float x = m->playerPosition.x, y = m->playerPosition.y;
    if (const CarMissionTarget* player = m->playerVehicle) {
        // CVector::DotProduct (0x40FDB0): (z z' + y y') + x x'.
        const Vector3& a = player->matrix.forward;
        const Vector3& b = car.forward;
        const float dot = (a.z * b.z + a.y * b.y) + a.x * b.x;
        const std::uint8_t seed = m->randomSeed;
        if ((seed & 1) != 0 && dot > 0.5f) {  // 0x858B8C
            // Alongside: the two half-widths less 0.2 (0x858CC4) out along the player's right.
            const float side = (car.boxMax.x + player->boxMax.x) - 0.2f;
            if ((seed & 2) != 0) {
                x = side * player->matrix.right.x + x;
                y = side * player->matrix.right.y + y;
            } else {
                x = x - side * player->matrix.right.x;
                y = y - side * player->matrix.right.y;
            }
            // 0x436C05: within |relative speed| * 12 + 2 of that point, swerve into the player.
            const Vector3 relative{player->moveSpeed.x - car.moveSpeed.x, player->moveSpeed.y - car.moveSpeed.y,
                                   player->moveSpeed.z - car.moveSpeed.z};
            const float reach = Speed3(relative) * 12.0f + 2.0f;  // 0x858CCC, 0x858CA0
            const float dy = car.position.y - y, dx = car.position.x - x;
            const float distance = std::sqrt(dy * dy + dx * dx);
            if (distance < reach && pilot.tempAction == 0) {
                pilot.tempAction = (seed & 2) != 0 ? kTempActionSwerveLeft : kTempActionSwerveRight;
                pilot.tempActionTime = in.timeInMs + 250u;
            }
        } else {
            // 0x436CAC: (seed - 128) * 0.00625 m along the player's right.
            const float offset = static_cast<float>(static_cast<std::int32_t>(seed) - 0x80);
            x = offset * player->matrix.right.x * 0.00625f + x;  // 0x859050
            y = offset * player->matrix.right.y * 0.00625f + y;
        }
        if (dot < 0.0f) {
            // 0x436D2B: head-on, aim where the player will be.
            const float ahead = dot * -0.02f;  // 0x85904C
            x = ahead * m->playerSpeed.x + x;
            y = ahead * m->playerSpeed.y + y;
        }
        if (m->lawEnforcer) {
            const Vector3& v = player->moveSpeed;
            if (std::sqrt(v.x * v.x + v.y * v.y) > 0.4f && m->sayChaseLine)  // 0x858EE8
                *m->sayChaseLine = true;
        }
    }
    return SteerAICarWithPhysicsHeadingForTarget(car, pilot, x, y, m->weave, m->bmxControlPedaling);
}

// 0x4335E0
CarAIControls CarAIMission::SteerAICarWithPhysicsTryingToBlockTarget(const CarAIState& car, AutoPilot& pilot,
                                                                     float targetX, float targetY, float speedX,
                                                                     float speedY, const WeaveThroughTraffic& weave)
{
    const float speed = std::sqrt(speedX * speedX + speedY * speedY);
    if (speed > 0.13f) {  // 0x859020
        const float scale = 0.13f / speed;
        speedX = scale * speedX;
        speedY = scale * speedY;
    }
    const float x = speedX * 60.0f + targetX;  // 0x858B34
    const float y = speedY * 60.0f + targetY;
    pilot.drivingStyle = static_cast<DrivingStyle>(2);
    const CarAIControls out = SteerAICarWithPhysicsHeadingForTarget(car, pilot, x, y, weave);
    const float dy = y - car.position.y, dx = x - car.position.x;
    if (dy * dy + dx * dx < 25.0f)  // 0x858FE8
        pilot.mission = pilot.mission == 18 ? 19 : 6;
    return out;
}

// 0x428990
CarAIControls CarAIMission::SteerAICarWithPhysicsTryingToBlockTargetStop(const CarAIState& car, AutoPilot& pilot,
                                                                         float targetX, float targetY, float speedX,
                                                                         float speedY, const CarAIInputs& in)
{
    CarAIControls out;
    out.steerAngle = 0.0f;
    out.gasPedal = 0.0f;
    out.brakePedal = 1.0f;
    out.handbrake = true;
    const CarMissionInputs* m = in.mission;
    const float dy = car.position.y - targetY, dx = car.position.x - targetX;
    const float distance2 = dy * dy + dx * dx;
    if (distance2 > 100.0f) {  // 0x858628
        pilot.mission = pilot.mission == 19 ? 18 : 5;
        return out;
    }
    const bool lawEnforcer = m && m->lawEnforcer;
    if (pilot.mission == 19) {
        if (m && m->driverOnTask0x451)
            return out;
        if (!(car.moveSpeed.x * car.moveSpeed.x + car.moveSpeed.y * car.moveSpeed.y < 0.0001f))  // 0x858FC4
            return out;
        if (!(speedX * speedX + speedY * speedY < 0.0004f))  // 0x858FC0
            return out;
        if (!lawEnforcer)
            return out;
    } else {
        const CarMissionTarget* player = m ? m->playerVehicle : nullptr;
        std::uint16_t timer = m && m->blockStopTimer ? *m->blockStopTimer : 0;
        if (player && Speed3(player->moveSpeed) < 0.05f) {  // 0x858C28
            // 0x428B10: ms_fTimeStep * 16.666666 (0x858CF0) + the timer, each step to float.
            timer = static_cast<std::uint16_t>(Ftol(in.timeStep * 16.666666f + static_cast<float>(timer)));
        } else {
            timer = 0;
        }
        if (m && m->blockStopTimer)
            *m->blockStopTimer = timer;
        // CVehicle::IsUpsideDown (0x6D1D90): up.z < -0.9 (0x858CAC).
        if (player && !(player->matrix.up.z < -0.9f)) {
            if (!(Speed3(player->moveSpeed) < 0.05f))
                return out;
            if (timer <= 2500)
                return out;
        }
        if (!lawEnforcer)
            return out;
        if (!(distance2 < 100.0f))
            return out;
    }
    if (m && m->tellOccupantsToLeave)
        *m->tellOccupantsToLeave = true;  // CCarAI::TellOccupantsToLeaveCar (0x41C760)
    pilot.cruiseSpeed = 0;
    pilot.mission = 0;
    return out;
}

}  // namespace sa

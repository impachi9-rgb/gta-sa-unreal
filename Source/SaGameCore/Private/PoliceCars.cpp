// The police car half of CCarAI and CCarCtrl::GenerateOneRandomCar, read from gta_sa.exe 1.0 US
// (addresses below). gta-reversed (CarAI.cpp, CarCtrl.cpp) is a name map only.
#include "PoliceCars.h"

#include "CarAI.h"
#include "Weather.h"  // CrtRandom

#include <cmath>

namespace sa::police {
namespace {

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90): (rand() * (1 / 32767)) * (b - a) + a,
// each x87 step rounded to float (PC24).
float RandomFloat(CrtRandom& random, float a, float b)
{
    const float unit = static_cast<float>(random.Next()) * 3.0518509447574615e-05f;  // 0x858C7C
    return unit * (b - a) + a;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandomInt(CrtRandom& random, std::int32_t low, std::int32_t high)
{
    const float roll = static_cast<float>(random.Next()) * 3.0517578e-05f;  // 1 / 32768
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

// _ftol (0x821B40) of an in-range value: truncation.
std::int32_t Ftol(float value)
{
    if (!(value > -2147483648.0f && value < 2147483648.0f))
        return static_cast<std::int32_t>(0x80000000u);
    return static_cast<std::int32_t>(value);
}

// The distances of MellowOutChaseSpeed: sqrt((dz2 + dy2) + dx2), each step rounded to float.
float Distance(const Vector3& a, const Vector3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt((dz * dz + dy * dy) + dx * dx);
}

void SetUpChase(AutoPilot& pilot, std::int32_t target, std::uint8_t missionId, bool sirenDisabled, bool& siren)
{
    pilot.targetCar = target;
    pilot.mission = missionId;
    siren = !sirenDisabled;
    if (pilot.cruiseSpeed < 7)  // 0x41C8DB: at least 6
        pilot.cruiseSpeed = 6;
}

}  // namespace

// 0x41C9D0. (rand & 3) is compared as a signed byte; the result is 2 + 2 * (it < n).
std::uint8_t FindPoliceCarMissionForWantedLevel(std::int32_t wantedLevel, CrtRandom& random)
{
    int below;
    switch (wantedLevel) {
    case 2: below = 3; break;
    case 3: below = 2; break;
    case 4: case 5: case 6: below = 1; break;
    default: return mission::kBlockPlayerFarAway;
    }
    const int roll = random.Next() & 3;
    return static_cast<std::uint8_t>(roll < below ? mission::kBlockPlayerFarAway : mission::kRamPlayerFarAway);
}

// 0x41CAA0 (jump table 0x41CB50).
std::int32_t FindPoliceCarSpeedForWantedLevel(std::int32_t wantedLevel, float maxVelocity, CrtRandom& random)
{
    switch (wantedLevel) {
    case 0: return Ftol(RandomFloat(random, 12.0f, 16.0f));
    case 1: return 25;
    case 2: return 34;
    case 3: return Ftol(maxVelocity * 54.0f);  // 0x858C94
    case 4: return Ftol(maxVelocity * 72.0f);  // 0x858C90
    case 5: return Ftol(maxVelocity * 75.0f);  // 0x858C8C
    case 6: return Ftol(maxVelocity * 78.0f);  // 0x858C88
    default: return 0;
    }
}

// 0x41CB70 (jump table 0x41CBE0).
void MellowOutChaseSpeedBoat(std::int32_t wantedLevel, std::uint8_t& cruiseSpeed)
{
    static constexpr std::uint8_t speeds[] = {8, 10, 15, 20, 25, 30, 40};
    if (wantedLevel >= 0 && wantedLevel <= 6)
        cruiseSpeed = speeds[wantedLevel];
}

// 0x41D3D0
void MellowOutChaseSpeed(const MellowInputs& in, std::uint8_t& cruiseSpeed)
{
    if (in.wantedLevel == 1 || in.wantedLevel == 2) {
        const bool two = in.wantedLevel == 2;
        const float d = Distance(in.carPosition, in.playerPosition);
        if (!in.playerInVehicle) {
            if (d < 20.0f)
                cruiseSpeed = 5;
            else if (d < 40.0f)
                cruiseSpeed = two ? 18 : 13;
            else
                cruiseSpeed = two ? 34 : 25;
        } else {
            if (d < 10.0f)
                cruiseSpeed = two ? 27 : 15;
            else if (d < 20.0f)
                cruiseSpeed = two ? 30 : 22;
            else
                cruiseSpeed = two ? 34 : 25;
        }
    }
    if (!in.playerInVehicle) {
        // 0x41D5B1: (vx2 + vy2) + vz2.
        const Vector3& v = in.playerPedMoveSpeed;
        const float speed = std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
        if (speed < 0.07f && Distance(in.playerPosition, in.carPosition) < 30.0f) {  // 0x858CA8, 0x858CA4
            if (cruiseSpeed > 9)
                cruiseSpeed = 10;
        }
    }
}

void TellCarToRamOtherCar(AutoPilot& pilot, std::int32_t target, bool sirenDisabled, bool& siren)
{
    SetUpChase(pilot, target, mission::kRamCarFarAway, sirenDisabled, siren);
}

void TellCarToBlockOtherCar(AutoPilot& pilot, std::int32_t target, bool sirenDisabled, bool& siren)
{
    SetUpChase(pilot, target, mission::kBlockCarFarAway, sirenDisabled, siren);
}

// 0x41C9B5: the follow distance is _ftol of the argument, kept in a byte.
void TellCarToFollowOtherCar(AutoPilot& pilot, std::int32_t target, bool sirenDisabled, bool& siren,
                             float followDistance)
{
    SetUpChase(pilot, target, mission::kFollowCar, sirenDisabled, siren);
    pilot.carFollowDistance = static_cast<std::uint8_t>(Ftol(followDistance));
}

// 0x41C070 (switch 0x41C3F0 on model - 427).
PoliceCarOccupants AddPoliceCarOccupants(std::int32_t model, std::int32_t wantedLevel, bool alwaysCreatePassenger,
                                         bool alreadyHasOccupants, CrtRandom& random)
{
    PoliceCarOccupants out;
    if (alreadyHasOccupants)
        return out;
    switch (model) {
    case 427: case 490:  // Enforcer, FBI Rancher: a driver and three passengers
        out.driver = true;
        out.passengers = 3;
        break;
    case 430:            // Predator: a gunner from two stars on
        out.driver = true;
        out.boatGunner = wantedLevel > 1;
        break;
    case 432: case 523:  // Rhino, police bike
        out.driver = true;
        break;
    case 433: case 596: case 597: case 598: case 599:  // Barracks, police cars and ranger
        out.driver = true;
        if (wantedLevel > 1) {
            out.passengers = 1;
            if (wantedLevel > 2) {
                if (RandomFloat(random, 0.0f, 1.0f) < 0.25f)       // 0x858C84
                    out.driverShotgun = true;
                else if (RandomFloat(random, 0.0f, 1.0f) < 0.25f)
                    out.passengerShotgun = true;
            }
            out.copInCarTasks = true;
        } else if (alwaysCreatePassenger || RandomInt(random, 0, 100) < 50) {
            out.passengers = 1;
        }
        break;
    default:
        break;
    }
    return out;
}

// 0x43016A..0x43020C
bool GeneratePoliceCarNow(const PoliceCarGeneration& in)
{
    if (in.wantedLevel <= 1 || in.numLawEnforcerCars >= in.maxCopCarsInPursuit ||
        in.numCopsInPursuit >= in.maxCopsInPursuit || in.currentArea != 0 || in.gangWarFighting)
        return false;
    if (in.wantedLevel > 3)
        return true;
    if (in.wantedLevel > 2 && in.timeInMs > in.lastTimePoliceCarCreated + 5000u)
        return true;
    return in.timeInMs > in.lastTimePoliceCarCreated + 8000u;
}

// 0x430263
bool RiotPoliceCar(bool laRiotsActiveHere, bool noRiotCops, CrtRandom& random)
{
    if (!laRiotsActiveHere || noRiotCops)
        return false;
    return static_cast<std::int8_t>(random.Next() & 0x7F) < 0x37;
}

}  // namespace sa::police

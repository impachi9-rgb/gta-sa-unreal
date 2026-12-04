// CHeli::UpdateHelis of gta_sa.exe 1.0 US (0x6C79A0), read from the executable; gta-reversed
// (Heli.cpp) is a name map only.
#include "PoliceHelis.h"

#include "ScriptWorldOddJobs.h"  // GetATanOfXY (0x53CC70)
#include "Weather.h"             // CrtRandom

#include <cmath>

namespace sa {

PoliceHeliActions PoliceHelis::Update(std::array<PoliceHeliSlot, 2>& slots, const PoliceHeliInputs& in)
{
    PoliceHeliActions a;
    int count = 0;
    bool policeHeliUp = false;
    for (const PoliceHeliSlot& s : slots) {
        if (!s.exists)
            continue;
        ++count;
        if (s.modelIndex == 497 && !s.wrecked && !s.flag42bBit6)
            policeHeliUp = true;
    }
    std::int32_t required = in.helisRequired;
    if (in.playerNoRain || in.currentArea != 0)
        required = 0;
    if (!in.policeHelisSwitchedOn)
        required = 0;
    if (in.oldWeather == 19 || in.newWeather == 19)
        required = 0;
    for (const PoliceHeliSlot& s : slots)
        if (s.exists && s.modelIndex == 488)
            policeHeliUp = false;  // a news chopper is up already
    // 0x6C7A80: with the news flag a second helicopter beside a police one is a news chopper.
    bool news = in.newsHeliFlag && policeHeliUp;
    const bool loaded = news ? in.newsChopperLoaded : in.policeMaverickLoaded;
    if (loaded && in.timeInMs > nextGenerationTime) {
        nextGenerationTime = in.timeInMs + 15000u;
        if (count < required) {
            const int slot = !slots[0].exists ? 0 : !slots[1].exists ? 1 : -1;
            if (in.generateHeli) {
                // GenerateHeli runs even when both slots are taken; that one is not kept (0x6C7AE6).
                const PoliceHeliSlot heli = in.generateHeli(news);
                a.generated = true;
                a.generatedNews = news;
                a.generatedSlot = slot;
                if (slot >= 0 && heli.exists)
                    slots[static_cast<std::size_t>(slot)] = heli;
            }
        }
    }
    for (int i = 0; i < 2; ++i) {
        PoliceHeliSlot& s = slots[static_cast<std::size_t>(i)];
        if (!s.exists)
            continue;
        if (s.wrecked || s.flag42bBit6) {
            s.mission = kMissionFlyAway;
            a.drop[static_cast<std::size_t>(i)] = true;
            continue;
        }
        if (s.mission == kMissionFlyAway) {
            const float dx = in.playerCoors.x - s.position.x, dy = in.playerCoors.y - s.position.y,
                        dz = in.playerCoors.z - s.position.z;
            if (std::fabs(std::sqrt((dx * dx + dy * dy) + dz * dz)) > 170.0f) {  // 0x858F98
                a.remove[static_cast<std::size_t>(i)] = true;
                a.drop[static_cast<std::size_t>(i)] = true;
            }
        }
    }
    // 0x6C7BCB: helicopters beyond the number required fly away, the first slot keeps one.
    PoliceHeliSlot& first = slots[0];
    if (first.exists && !a.drop[0] && first.mission != kMissionFlyAway) {
        if (required > 0) {
            --required;
        } else {
            first.mission = kMissionFlyAway;
            first.field9A8 = first.field9B0 = 100.0f;
        }
    }
    PoliceHeliSlot& second = slots[1];
    if (second.exists && !a.drop[1] && second.mission != kMissionFlyAway && required <= 0) {
        second.mission = kMissionFlyAway;
        second.field9A8 = second.field9B0 = 100.0f;
    }
    return a;
}

// The AI of the police heli: CHeli::GenerateHeli and CCarCtrl's heli steering, ported from the
// instructions of gta_sa.exe 1.0 US with gtasa-pc-matching (src/Game/Vehicles/Heli.cpp,
// src/Game/Control/carctrl.cpp) for names. The game runs x87 at 24-bit precision: every product and
// sum is rounded to float, FSIN/FCOS results are not until they are multiplied or stored.
namespace {

constexpr float kPi = 3.14159274f;       // 0x858CB8
constexpr float kTwoPi = 6.28318548f;    // 0x858CBC
constexpr float kHalfPi = 1.57079637f;   // 0x858FE4

float CosF(float a) { return static_cast<float>(std::cos(static_cast<double>(a))); }
float SinF(float a) { return static_cast<float>(std::sin(static_cast<double>(a))); }

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v)
{
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

// (a - b).Magnitude() as 0x429EBF computes it: (dz*dz + dy*dy) + dx*dx.
float Distance3(const Vector3& a, const Vector3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt((dz * dz + dy * dy) + dx * dx);
}

}  // namespace

// CHeli::GenerateHeli (0x6C6520).
HeliAi PoliceHeliAI::GenerateHeli(const Vector3& target, bool news, CrtRandom& random,
                                  const std::function<float(float, float)>& groundZ)
{
    HeliAi heli;
    // (rand & 255) * 0.0245313 (6.28 / 256, 0x859C44), stored as a float; FCOS * 250 rounds once.
    float angle = static_cast<float>(random.Next() & 255) * 0.0245312508f;  // 0x3CC8F5C3
    Vector3 coors = target;
    coors.x = static_cast<float>(std::cos(static_cast<double>(angle)) * 250.0) + coors.x;
    coors.y = static_cast<float>(std::sin(static_cast<double>(angle)) * 250.0) + coors.y;
    if (coors.x < -3000.0f || coors.x > 3000.0f || coors.y < -3000.0f || coors.y > 3000.0f) {
        angle = angle + kPi;
        coors = target;
        coors.x = static_cast<float>(std::cos(static_cast<double>(angle)) * 250.0) + coors.x;
        coors.y = static_cast<float>(std::sin(static_cast<double>(angle)) * 250.0) + coors.y;
    }
    coors.z = coors.z + 50.0f;
    // Mount Chiliad (0x8717C0, 0x8717BC): straight above the target, at least at 560.
    const float cx = coors.x - -2322.0f, cy = coors.y - -1653.0f;
    if (std::sqrt(cy * cy + cx * cx) < 350.0f) {
        coors.x = target.x;
        coors.y = target.y;
        const float z = target.z + 200.0f;
        coors.z = z > 560.0f ? z : 560.0f;
    }
    const float ground = (groundZ ? groundZ(coors.x, coors.y) : 0.0f) + 20.0f;
    if (!(coors.z > ground))
        coors.z = ground;
    heli.matrix.position = coors;
    heli.mission = news ? kMissionNews : kMissionPolice;
    heli.cruiseSpeed = news ? 35 : 70;
    heli.lowestFlightHeight = news ? 30.0f : 20.0f;
    heli.minHeightAboveTerrain = news ? 27.0f : 12.0f;
    heli.rotorSpeed = 0.165f;
    // SetMatrixForOrientation(Angle + PI), inlined.
    const float orientation = angle + kPi;
    const float s = SinF(orientation), c = CosF(orientation);
    heli.matrix.right = {s, -c, 0.0f};
    heli.matrix.forward = {c, s, 0.0f};
    heli.matrix.up = {0.0f, 0.0f, 1.0f};
    return heli;
}

// CCarCtrl::FlyAIHeliInCertainDirection (0x429A70).
void PoliceHeliAI::FlyAIHeliInCertainDirection(HeliAi& heli, float orientation, float distance, bool slowDownAtTarget,
                                               const HeliAiWorld& world, CrtRandom& random)
{
    const Vector3& position = heli.matrix.position;
    const Vector3& speed = heli.moveSpeed;
    bool newsHeliIsClose = false;
    if (heli.mission == kMissionNews && static_cast<float>(heli.targetReachedDist) > distance &&
        std::sqrt(speed.x * speed.x + speed.y * speed.y) < 0.01f) {
        orientation = orientation + kHalfPi;
        newsHeliIsClose = true;
    }

    // Twice a second, from the heli's random seed (0x429AE2).
    const std::uint32_t timeOld = (world.previousTimeInMs + heli.randomSeed) % 500u;
    const std::uint32_t timeNew = (world.timeInMs + heli.randomSeed) % 500u;
    if (timeNew < timeOld) {
        heli.desiredHeight = heli.lowestFlightHeight;
        Vector3 pos{speed.x * 50.0f + position.x, speed.y * 50.0f + position.y, speed.z * 50.0f + position.z};
        const float cosO = CosF(orientation), sinO = SinF(orientation);
        Vector3 forward{cosO, sinO, -1.0f};
        Normalise(forward);
        Vector3 targetPos{forward.x * 60.0f + pos.x, forward.y * 60.0f + pos.y, forward.z * 60.0f + pos.z};
        Vector3 hit{};
        if (world.lineOfSight && world.lineOfSight(pos, targetPos, hit)) {
            const float height = newsHeliIsClose ? heli.minHeightAboveTerrain * 0.5f + hit.z
                                                 : hit.z + heli.minHeightAboveTerrain;
            if (!(heli.desiredHeight > height))
                heli.desiredHeight = height;
        }
        const Vector3 flat{cosO, sinO, 0.0f};
        float scanLength = std::sqrt(speed.y * speed.y + speed.x * speed.x) * 100.0f;
        scanLength = scanLength + (heli.isRCVehicle ? 5.0f : 30.0f);
        heli.stopFlyingForAWhile = true;
        targetPos = {flat.x * scanLength + pos.x, flat.y * scanLength + pos.y, flat.z * scanLength + pos.z};
        if (world.lineOfSight && world.lineOfSight(pos, targetPos, hit)) {
            Vector3 right = heli.matrix.right;
            right.z = 0.0f;
            Normalise(right);
            float rightDist = 1000.0f, leftDist = 1000.0f;
            const Vector3 side{right.x * 10.0f, right.y * 10.0f, right.z * 10.0f};
            pos = {side.x + position.x, side.y + position.y, side.z + position.z};
            targetPos = {flat.x * scanLength + pos.x, flat.y * scanLength + pos.y, flat.z * scanLength + pos.z};
            if (world.lineOfSight(position, pos, hit))
                rightDist = 0.0f;
            else if (world.lineOfSight(pos, targetPos, hit))
                rightDist = Distance3(hit, pos);
            pos = {position.x - side.x, position.y - side.y, position.z - side.z};
            targetPos = {flat.x * scanLength + pos.x, flat.y * scanLength + pos.y, flat.z * scanLength + pos.z};
            if (world.lineOfSight(position, pos, hit))
                leftDist = 0.0f;
            else if (world.lineOfSight(pos, targetPos, hit))
                leftDist = Distance3(hit, pos);
            heli.rollControl = leftDist > rightDist ? 0.5f : -0.5f;
        } else {
            heli.stopFlyingForAWhile = false;
            heli.rollControl = 0.0f;
        }
    }
    if (heli.mission == kMissionLandTouchingDown) {
        heli.stopFlyingForAWhile = false;
        heli.rollControl = 0.0f;
    }

    const float heliOrientation = scm::GetATanOfXY(heli.matrix.forward.x, heli.matrix.forward.y);
    const float predictedHeight = speed.z * 100.0f + position.z;
    const float heightDiff = heli.desiredHeight - predictedHeight;
    heli.throttleControl = heightDiff > 0.0f ? heightDiff * 0.1f : heightDiff * 0.2f;
    heli.throttleControl = (static_cast<float>(random.Next() & 15) - 7.0f) * 0.002f + heli.throttleControl;
    const float throttleExtra = heli.throttleControl - 0.5f;
    if (!(heli.throttleControl < 1.0f))
        heli.throttleControl = 1.0f;
    else if (!(-0.3f <= heli.throttleControl))
        heli.throttleControl = -0.3f;

    float diff = orientation - heliOrientation;
    while (diff > kPi)
        diff = diff - kTwoPi;
    while (diff < -kPi)
        diff = diff + kTwoPi;
    heli.yawControl = diff * -2.0f;
    if (!(heli.yawControl < 1.0f))
        heli.yawControl = 1.0f;
    else if (!(-1.0f <= heli.yawControl))
        heli.yawControl = -1.0f;

    if (distance > 60.0f || !slowDownAtTarget) {
        heli.pitchControl = -0.8f;
    } else {
        const float fx = speed.x * 50.0f + position.x - heli.targetCoors.x;
        const float fy = speed.y * 50.0f + position.y - heli.targetCoors.y;
        const float reached = static_cast<float>(heli.targetReachedDist);
        const float dist2 = std::sqrt(fy * fy + fx * fx) - reached;
        if (!(dist2 < 0.0f))
            heli.pitchControl = dist2 * -0.8f / (30.0f - reached);
    }

    if (heli.pitchControl < 0.0f) {
        float angleDiff = heliOrientation - orientation;
        while (angleDiff < -kPi)
            angleDiff = angleDiff + kTwoPi;
        while (angleDiff > kPi)
            angleDiff = angleDiff - kTwoPi;
        if (angleDiff < 0.0f)
            angleDiff = -angleDiff;
        float scale = 1.0f - 2.12206578f * angleDiff;  // 1 / (PI * 0.15), 0x858FE0
        if (!(0.0f <= scale))
            scale = 0.0f;
        heli.pitchControl = scale * heli.pitchControl;
        const Vector3& f = heli.matrix.forward;
        if (angleDiff > kHalfPi && (speed.z * f.z + speed.y * f.y) + f.x * speed.x > 0.0f)
            heli.pitchControl = 0.3f;
    }
    if (throttleExtra > 0.0f)
        heli.pitchControl = (1.0f - (throttleExtra < 1.0f ? throttleExtra : 1.0f)) * heli.pitchControl;

    if (heli.pitchControl < 0.0f) {
        const Vector3& f = heli.matrix.forward;
        const float ourSpeed = ((speed.z * f.z + speed.y * f.y) + speed.x * f.x) * 60.0f;
        float maxPitch = (static_cast<float>(heli.cruiseSpeed) - ourSpeed) * 0.1f;
        if (1.0f < maxPitch)
            maxPitch = 1.0f;
        else if (!(0.0f <= maxPitch))
            maxPitch = 0.0f;
        const float lowest = -maxPitch;
        if (!(lowest < heli.pitchControl))
            heli.pitchControl = lowest;
        if (heli.speedCheat != 0 && heli.pitchControl < -0.2f && !heli.stopFlyingForAWhile) {
            const float k = static_cast<float>(heli.speedCheat) * world.timeStep * 0.001f;
            heli.moveSpeed = {f.x * k + heli.moveSpeed.x, f.y * k + heli.moveSpeed.y, 0.0f * k + heli.moveSpeed.z};
        }
    }
    if (heli.stopFlyingForAWhile) {
        Vector3 f = heli.matrix.forward;
        f.z = 0.0f;
        Normalise(f);
        const float vel = (f.y * heli.moveSpeed.y + f.z * heli.moveSpeed.z) + f.x * heli.moveSpeed.x;
        heli.pitchControl = vel + vel;
    }
    if (!(heli.pitchControl < 1.0f))
        heli.pitchControl = 1.0f;
    else if (!(-1.0f <= heli.pitchControl))
        heli.pitchControl = -1.0f;
}

// CCarCtrl::SteerAIHeliAsPoliceHeli (0x42AAD0).
void PoliceHeliAI::SteerAIHeliAsPoliceHeli(HeliAi& heli, const Vector3& target, const HeliAiWorld& world,
                                           CrtRandom& random)
{
    const Vector3& p = heli.matrix.position;
    const float direction = scm::GetATanOfXY(target.x - p.x, target.y - p.y);
    const float dy = target.y - p.y, dx = target.x - p.x;
    const float distance = std::sqrt(dy * dy + dx * dx);
    heli.lowestFlightHeight = target.z > 6.0f ? target.z : 6.0f;
    if (distance > 50.0f && !(heli.lowestFlightHeight > 25.0f))
        heli.lowestFlightHeight = 25.0f;
    heli.targetCoors = target;
    FlyAIHeliInCertainDirection(heli, direction, distance, true, world, random);
    if (heli.health < 230.0f)
        heli.mission = kMissionFlyAway;
}

// CCarCtrl::SteerAIHeliFlyingAwayFromPlayer (0x42ACB0).
void PoliceHeliAI::SteerAIHeliFlyingAwayFromPlayer(HeliAi& heli, const HeliAiWorld& world, CrtRandom& random)
{
    const Vector3& p = heli.matrix.position;
    const float direction = scm::GetATanOfXY(world.playerCoors.x - p.x, world.playerCoors.y - p.y) + kPi;
    FlyAIHeliInCertainDirection(heli, direction, 1000.0f, false, world, random);
}

}  // namespace sa

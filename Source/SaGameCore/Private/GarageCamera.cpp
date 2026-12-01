#include "GarageCamera.h"

#include "FollowCameraMath.h"

#include <cmath>

// CCamera::CamControl's garage camera and CGarage::FindDoorsWithGarage from the gta_sa.exe 1.0 US
// disassembly. The x87 runs at 24-bit precision there, so every operation rounds to float as here.
namespace sa::garages {

namespace {

constexpr float kHalf = 0.5f;               // 0x858B8C
constexpr float kDoorSearchStart = 99999.8984375f; // 0x85999C
constexpr float kBehindDoor = -10.f;        // 0x8CCF1C
constexpr float kAboveDoor = 2.f;           // 0x8CCF18
constexpr std::int16_t kModeFixed = 15, kModeCamOnAString = 18;

}

std::array<std::int32_t, 2> FindDoorsWithGarage(const Garage& g, std::span<const Vector3> doorPositions) {
    // 0x449FF0: the garage's centre is position + A * width / 2 + B * height / 2 (x and y only).
    const float ax = g.width * kHalf;
    const float bx = g.height * kHalf;
    std::int32_t first = -1, second = -1;
    float best = kDoorSearchStart;
    float secondBest = 99999.9f;
    for (std::int32_t i = static_cast<std::int32_t>(doorPositions.size()) - 1; i >= 0; --i) {
        const Vector3& p = doorPositions[static_cast<std::size_t>(i)];
        const float dx = (g.dirBx * bx + g.dirAx * ax + g.position.x) - p.x;
        const float dy = (g.dirBy * bx + g.dirAy * ax + g.position.y) - p.y;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (first >= 0) {
            if (best <= d) {
                if (second < 0 || d < secondBest) {
                    second = i;
                    secondBest = d;
                }
                continue;
            }
            second = first;
            secondBest = best;
        }
        first = i;
        best = d;
    }
    return {first, second};
}

Vector3 GarageFixedCameraSource(const Garage& g, const GarageCameraDoor* door1, const GarageCameraDoor* door2,
                                const Vector3& target) {
    // 0x5286A0: the centre of the garage's bounding rectangle, z 0.
    const float centreX = (g.right + g.left) * kHalf;
    const float centreY = (g.back + g.front) * kHalf;
    // 0x528741..0x5287FB: (first door or target) - centre, flattened and normalised, and
    // CWorld::FindGroundZFor3DCoord at the target: both results are never read (not ported).
    Vector3 base{};
    Vector3 right{};
    if (door1) {
        right = door1->dummyRight;
    }
    if (door2) {
        right = door2->dummyRight;
    }
    if (door1 && door2) {
        // 0x5288D8: half way between the two closed doors.
        const float hx = (door2->dummyPosition.x - door1->dummyPosition.x) * kHalf;
        const float hy = (door2->dummyPosition.y - door1->dummyPosition.y) * kHalf;
        const float hz = (door2->dummyPosition.z - door1->dummyPosition.z) * kHalf;
        base = {hx + door1->dummyPosition.x, hy + door1->dummyPosition.y, hz + door1->dummyPosition.z};
    } else if (door1) {
        base = door1->dummyPosition;
    } else if (door2) {
        base = door2->dummyPosition;
    } else {
        // 0x528986: no door: from the centre through the target.
        base = target;
        right = {target.x - centreX, target.y - centreY, 0.f};
        follow_camera::Normalise(right);
    }
    // 0x5289E8: ten metres against the door's right vector, two metres up.
    Vector3 source{right.x * kBehindDoor + base.x, right.y * kBehindDoor + base.y, right.z * kBehindDoor + base.z};
    source.z = source.z + kAboveDoor;
    return source;
}

GarageCameraResult ProcessGarageCamera(GarageCameraState& s, const GarageCameraInputs& in) {
    GarageCameraResult r;
    s.justCameOutOfGarage = false;
    if (!in.inCameraZone) {
        // 0x528320
        if (s.playerIsInGarage) {
            s.justCameOutOfGarage = true;
            s.playerIsInGarage = false;
        }
        s.garageFixedCamPositionSet = false;
        r.mode = kModeCamOnAString;
        return r;
    }
    // 0x528338: the position is taken once per visit (every frame while the cinematic camera
    // is in control).
    if (((!s.garageFixedCamPositionSet && in.lookingAtPlayer) || in.whoIsInControl == 2) && in.garageWeAreIn) {
        s.fixedModeSource = GarageFixedCameraSource(*in.garageWeAreIn, in.door1, in.door2, in.targetPosition);
        s.fixedModeUpOffset = {};
        s.garageFixedCamPositionSet = true;
        r.positionSet = true;
    }
    // 0x528A6E
    if (in.camShouldBeOutside && s.garageFixedCamPositionSet && (in.lookingAtPlayer || in.whoIsInControl == 2)) {
        // Without a garage CamControl leaves the mode it had; CGarage::Update sets the flag and
        // the garage together, so the port keeps the car camera there.
        if (in.garageWeAreIn) {
            r.mode = kModeFixed;
            s.playerIsInGarage = true;
        }
        return r;
    }
    if (s.playerIsInGarage) {
        s.justCameOutOfGarage = true;
        s.playerIsInGarage = false;
    }
    r.mode = kModeCamOnAString;
    return r;
}

}

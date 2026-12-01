#include "CameraZoom.h"

#include "FollowCamera.h"
#include "FollowCameraMath.h"

// CCamera::CamControl's zoom (0x527FA0), ported from the gta_sa.exe 1.0 US disassembly
// (gta-reversed has CamControl unreversed). docs/notes/follow-camera.ru.md.
namespace sa {
using namespace follow_camera;

namespace {

// The car zoom distances by array position: 0x8CC3E0 (zoom 1), 0x8CC3F4 (2), 0x8CC408 (3).
constexpr float kCarZoomDistance[3][5] = {
    {Bits(0xBF800000), Bits(0xBE4CCCCD), Bits(0xC04CCCCD), Bits(0x3D4CCCCD), Bits(0xC01A3D71)},
    {Bits(0x3F800000), Bits(0x3FB33333), Bits(0x3F266666), Bits(0x3FF33333), Bits(0x40CFAE14)},
    {Bits(0x40C00000), Bits(0x40C00000), Bits(0x417E6666), Bits(0x417E6666), Bits(0x41700000)},
};

// The cull zone close-in zooms: 0x8CCF14 (ped), 0x863274 (car).
constexpr float kPedCloseInZoom = Bits(0x3F000000);
constexpr float kCarCloseInZoom = Bits(0xBF266666);
constexpr float kZoomRate = Bits(0x3DF5C28F); // 0x85A6F0, 0.12 a step

// 0x528B7F / 0x528F8B: the smoothed zoom approaches its aim by 0.12 a step without passing it.
float Approach(float smoothed, float aim, float timeStep) {
    const float step = timeStep * kZoomRate;
    if (aim <= smoothed) {
        const float lowered = smoothed - step;
        return lowered < aim ? aim : lowered;
    }
    const float raised = step + smoothed;
    return aim < raised ? aim : raised;
}

// The tests both cycles share (0x52818E, 0x528D43), less the first-person flag of the ped.
bool MayCycle(const CameraZoomConditions& c) {
    return !c.replayPlayback && !c.wideScreenOn && !c.failedCullZoneTest
        && (c.lookingAtPlayer || c.whoIsInControlOfTheCamera == 2) && !c.coopGame;
}

}

void CameraCullZoneCheck::Update(bool camCloseInForPlayer) {
    // 0x52802D: the counter compares signed.
    zoneCullFrameNumWereAt = zoneCullFrameNumWereAt + 1;
    if (static_cast<std::int32_t>(zoneCullFrameNumWereAt) > static_cast<std::int32_t>(checkCullZoneThisNumFrames)) {
        zoneCullFrameNumWereAt = 1;
    }
    cullZoneChecksOn = zoneCullFrameNumWereAt == checkCullZoneThisNumFrames;
    if (cullZoneChecksOn) {
        failedCullZoneTestPreviously = camCloseInForPlayer;
    }
}

void CameraCycleLatch::Step(const ControllerState& current, std::int16_t mode, std::int16_t disablePlayerControls) {
    PadInput pad;
    pad.oldState = previous;
    pad.newState = current;
    pad.mode = mode;
    pad.disablePlayerControls = disablePlayerControls;
    previous = current;
    if (pad.CycleCameraModeUpJustDown() || pad.CycleCameraModeDownJustDown() || pad.CycleCameraModeJustDown()) {
        pending = pad;
        hasPending = true;
    }
}

PadInput CameraCycleLatch::Take() {
    PadInput pad;
    if (hasPending) {
        pad = pending;
        hasPending = false;
    }
    return pad;
}

std::int32_t CycleCarZoom(const PadInput& pad, std::int32_t carZoom, const CameraZoomConditions& c) {
    const bool up = pad.CycleCameraModeUpJustDown();
    if (!up && !pad.CycleCameraModeDownJustDown()) {
        return carZoom;
    }
    if (!MayCycle(c)) {
        return carZoom;
    }
    std::int32_t zoom = up ? carZoom - 1 : carZoom + 1;
    if (zoom > 5) {
        zoom = 0;
    } else if (zoom < 0) {
        zoom = 5;
    }
    if (zoom == 4) {
        // 0x52821F: four is not a view; the cycle jumps over it.
        zoom = up ? 3 : 5;
    } else if (zoom == 0 && c.disableFirstPersonInCar) {
        // 0x528240: no first-person view: on to 5 going up, back to 1 going down.
        zoom = up ? 5 : 1;
    }
    return zoom;
}

std::uint32_t CyclePedZoom(const PadInput& pad, std::uint32_t pedZoom, const CameraZoomConditions& c) {
    const bool up = pad.CycleCameraModeUpJustDown();
    if (!up && !pad.CycleCameraModeDownJustDown()) {
        return pedZoom;
    }
    if (!MayCycle(c) || c.firstPersonBeingUsed) {
        return pedZoom;
    }
    std::int32_t zoom = static_cast<std::int32_t>(pedZoom);
    zoom = up ? zoom - 1 : zoom + 1;
    if (zoom > 3) {
        zoom = 1;
    } else if (zoom < 1) {
        zoom = 3;
    }
    return static_cast<std::uint32_t>(zoom);
}

bool GetArrPosForVehicleType(std::int32_t appearance, std::int32_t& arrPos) {
    switch (appearance) {
    case vehicle_appearance::Automobile: arrPos = 0; return true;
    case vehicle_appearance::Bike: arrPos = 1; return true;
    case vehicle_appearance::Heli: arrPos = 2; return true;
    case vehicle_appearance::Boat: arrPos = 4; return true;
    case vehicle_appearance::Plane: arrPos = 3; return true;
    default: return false;
    }
}

float CarZoomDistance(std::int32_t carZoom, std::int32_t arrPos) {
    return kCarZoomDistance[carZoom - 1][arrPos];
}

void FollowCamera::UpdatePedZoom(int cycle, float timeStep, bool failedCullZoneTest) {
    auto& s = state_;
    // CCamera::CamControl 0x528D84: the up button lowers the zoom, the down button raises it
    // (CyclePedZoom applies the conditions; this entry point is kept for the follow camera's
    // oracle, which enters at 0x528D89).
    if (cycle != 0) {
        std::int32_t zoom = static_cast<std::int32_t>(s.pedZoom);
        zoom = cycle < 0 ? zoom - 1 : zoom + 1;
        if (zoom > 3) {
            zoom = 1;
        } else if (zoom < 1) {
            zoom = 3;
        }
        s.pedZoom = static_cast<std::uint32_t>(zoom);
    }
    // 0x528F8B .. 0x529136 without the script zoom: zoom 1 uses ground one, 3 ground three,
    // anything else ground two.
    if (s.pedZoom == 1) {
        s.pedZoomBase = s.zoomGroundOne;
    } else if (s.pedZoom == 3) {
        s.pedZoomBase = s.zoomGroundThree;
    } else {
        s.pedZoomBase = s.zoomGroundTwo;
    }
    if (failedCullZoneTest) {
        // 0x528F8B..0x529136: a "camera close in" cull zone pulls the camera to 0.5.
        s.pedZoomSmoothed = Approach(s.pedZoomSmoothed, kPedCloseInZoom, timeStep);
        return;
    }
    s.pedZoomSmoothed = Approach(s.pedZoomSmoothed, s.pedZoomBase, timeStep);
    if (s.pedZoom == 3 && s.pedZoomBase == 0.f) {
        s.pedZoomSmoothed = s.pedZoomBase;
    }
}

bool FollowCamera::UpdateCarZoom(std::int32_t arrPos, bool playerIsInGarage, bool failedCullZoneTest, float timeStep) {
    auto& s = state_;
    // 0x528AE6: car zoom 0 is the first-person view (MODE_1STPERSON) unless in a garage.
    bool firstPerson = false;
    const std::int32_t zoom = s.carZoom;
    if (zoom == 0 && !playerIsInGarage) {
        s.carZoomBase = 0.f;
        firstPerson = true;
    } else if (zoom >= 1 && zoom <= 3) {
        s.carZoomBase = CarZoomDistance(zoom, arrPos);
    }
    if (zoom == 4 && !playerIsInGarage) {
        s.carZoomBase = 1.f;
    }
    if (s.carZoomTotal == 0.f) {
        s.carZoomTotal = s.carZoomBase;
    }
    if (failedCullZoneTest) {
        // 0x528BF1: a "camera close in" cull zone pulls the camera to -0.65.
        s.carZoomSmoothed = Approach(s.carZoomSmoothed, kCarCloseInZoom, timeStep);
        return firstPerson;
    }
    s.carZoomSmoothed = Approach(s.carZoomSmoothed, s.carZoomBase, timeStep);
    if (zoom == 3 && s.carZoomBase == 0.f) {
        s.carZoomSmoothed = s.carZoomBase;
    }
    return firstPerson;
}

}

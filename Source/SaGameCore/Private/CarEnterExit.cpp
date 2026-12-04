#include "CarEnterExit.h"

#include <cmath>

namespace sa {

std::int32_t CarDoorAnimTimingIndex(CarDoorAnim anim) {
    // GetInOutTimings: mode 0 OPEN_START, 1 OPEN_STOP, 2 CLOSE_START, 3 CLOSE_STOP.
    return anim == CarDoorAnim::Open ? 0 : anim == CarDoorAnim::CloseDoorFromInside ? 1
        : anim == CarDoorAnim::GetOut ? 2 : 3;
}

float ProcessOpenDoorRatio(VehicleInOutTiming timing, CarDoorAnim anim, float time, float currentRatio) {
    const float start = timing.start;
    const float end = timing.end;
    const bool opens = anim == CarDoorAnim::Open || anim == CarDoorAnim::GetOut;
    if (time < start) {
        return opens ? 0.0f : 1.0f;
    }
    if (time > end) {
        return opens ? 1.0f : 0.0f;
    }
    if (!(time > start && time < end)) {
        return -1.0f;
    }
    const float t = (time - start) / (end - start);
    if (opens) {
        return currentRatio < t ? t : -1.0f;
    }
    const float closing = 1.0f - t;
    if (anim == CarDoorAnim::CloseDoorFromInside) {
        return closing;  // CAR_closedoor sets the ratio unconditionally
    }
    return currentRatio > closing ? closing : -1.0f;
}

float ProcessOpenDoorRatio(const VehicleAnimationGroup& group, CarDoorAnim anim, float time, float currentRatio) {
    const auto mode = static_cast<std::size_t>(CarDoorAnimTimingIndex(anim));
    return ProcessOpenDoorRatio(VehicleInOutTiming{group.startTiming[mode], group.endTiming[mode]}, anim, time,
        currentRatio);
}

float FinishedDoorAnimRatio(VehicleInOutTiming timing, CarDoorAnim anim, float currentRatio) {
    if (anim != CarDoorAnim::Open && anim != CarDoorAnim::CloseDoorFromInside) {
        return -1.0f;
    }
    return ProcessOpenDoorRatio(timing, anim, 1.0f, currentRatio);
}

float FinishedDoorAnimRatio(const VehicleAnimationGroup& group, CarDoorAnim anim, float currentRatio) {
    const auto mode = static_cast<std::size_t>(CarDoorAnimTimingIndex(anim));
    return FinishedDoorAnimRatio(VehicleInOutTiming{group.startTiming[mode], group.endTiming[mode]}, anim,
        currentRatio);
}

float LineUpSeatOffsetShare(std::int32_t animId, float progress, bool hasAnim) {
    if (!hasAnim) {
        return 0.0f;
    }
    switch (animId) {
    case 0x6C: case 0x6D:
        return progress;
    case 0x15F: case 0x160: case 0x161: case 0x162: case 0x163: case 0x164: case 0x165: case 0x166:
    case 0x16C: case 0x16D: case 0x16E: case 0x17C: case 0x17D: case 0x17E: case 0x17F: case 0x185: case 0x186:
        return 1.0f;
    case 0x167: case 0x168: case 0x169: case 0x16A: case 0x16B:
        return 1.0f - progress;
    case 0x175: case 0x176: case 0x177: case 0x178:
    case 0x17A: case 0x17B: case 0x180: case 0x181: case 0x183: case 0x184:
        return progress;
    default: // 0x16F..0x174, 0x182 and the rest
        return 0.0f;
    }
}

float CarDoorAngle(float ratio, bool rightSide) {
    // m_doors[].Init: open angle 0.4 pi, closed 0, the left doors' sign negative.
    const float open = 1.2566371f;  // 0.4 * pi
    return ratio * (rightSide ? open : -open);
}

bool CarHasDoorToOpen(float doorAngle, float openAngle, bool doorMissing) {
    if (doorMissing) {
        return false;
    }
    // FLD |angle|, FLD |open|, FSUB double 0.5, FCOMPP: |open| - 0.5 is exact in a double.
    const bool fullyOpen = static_cast<double>(std::fabs(openAngle)) - 0.5 <= static_cast<double>(std::fabs(doorAngle));
    return !fullyOpen;
}

Vector3 GetPositionToOpenCarDoor(const Matrix& vehicle, const Vector3& frontSeat, float seatOffsetDistance,
                                 const Vector3& doorOffset, bool rightSide) {
    // 0x64E81E (door 10) / 0x64E851 (door 8): the seat pushed out by the seat offset, then
    // the door offset taken off (its x mirrored on the right side).
    Vector3 local;
    if (rightSide) {
        local = {frontSeat.x + seatOffsetDistance + doorOffset.x, frontSeat.y - doorOffset.y, frontSeat.z - doorOffset.z};
    } else {
        local = {-(frontSeat.x + seatOffsetDistance) - doorOffset.x, frontSeat.y - doorOffset.y, frontSeat.z - doorOffset.z};
    }
    const Vector3 world = Multiply3x3(vehicle, local);
    return {vehicle.position.x + world.x, vehicle.position.y + world.y, vehicle.position.z + world.z};
}

}

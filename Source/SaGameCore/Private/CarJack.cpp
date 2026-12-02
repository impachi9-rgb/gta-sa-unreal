#include "CarJack.h"
#include "BikeRiderAnims.h"
#include "CollisionTests.h"
#include "PlayerControl.h"

#include <bit>
#include <cmath>

namespace sa {

namespace {

bool BikeOrTandem(const CarDoorVehicle& v) {
    return v.vehicleType == 9 || (v.modelFlags & 0x200) != 0;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandomInt(CrtRandom& random, std::int32_t low, std::int32_t high) {
    const float roll = static_cast<float>(random.Next()) * 3.0517578e-05f; // 1 / 32768
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

const CarSeatOccupant& Passenger(const CarDoorVehicle& v, std::size_t seat) {
    return v.passengers[seat];
}

}

bool IsPathToDoorBlockedByVehicleCollisionModel(const Vector3& pedPosition, const Matrix& vehicle,
                                                std::int32_t modelIndex, std::span<const ColSphere> spheres,
                                                const Vector3& door) {
    if (modelIndex == 577) { // 0x651233
        return false;
    }
    const Matrix inverse = Invert(vehicle);                  // CMatrix::Invert (0x59B920)
    const Vector3 from = TransformPoint(inverse, pedPosition); // CVector::FromMultiply (0x59C670)
    const Vector3 to = TransformPoint(inverse, door);
    const LineSegment line{from, {to.x, to.y, from.z}};
    for (const ColSphere& sphere : spheres) {
        ColSphere flat = sphere;
        flat.centre.z = from.z;
        if (TestLineSphere(line, flat)) { // 0x417470
            return true;
        }
    }
    return false;
}

bool IsVehicleInRange(const Vector3& vehicle, const Vector3& ped, float maxSeekDistance) {
    const float dx = vehicle.x - ped.x, dy = vehicle.y - ped.y, dz = vehicle.z - ped.z;
    return dy * dy + dx * dx + dz * dz < maxSeekDistance * maxSeekDistance;
}

Vector3 GetPositionToOpenCarDoor(const CarDoorVehicle& v, std::int32_t door) {
    if (v.vehicleType == 9) {
        // The front seat dummy (+0x30 of the model's vehicle struct; a bike is no boat model).
        const Vector3& front = v.frontSeat;
        if (door == car_door::JumpOn) {
            // ComputeAnimDoorOffsets(2), then the matrix times (seat.x - o.x, o.y + seat.y,
            // seat.z - o.z) (0x59C890 with the translation).
            const Vector3& o = v.doorOffsets[2];
            return TransformPoint(v.matrix, {front.x - o.x, o.y + front.y, front.z - o.z});
        }
        // ComputeAnimDoorOffsets(0); the rear doors take the back seat; the right doors (8, 9)
        // mirror the offset's x (0x858C1C, -1.0); CBike::GetCorrectedWorldDoorPosition.
        Vector3 offset = v.doorOffsets[0];
        const bool rear = door == car_door::LeftRear || door == car_door::RightRear;
        const Vector3 seat = rear ? v.backSeat : front;
        if (door == car_door::RightRear || door == car_door::RightFront) {
            offset.x = offset.x * -1.0f;
        }
        return CorrectedBikeDoorPosition(v.matrix, v.boxMax, offset, seat);
    }
    if ((v.modelFlags & 0x200) != 0 && door != car_door::JumpOn) {
        // 0x64EAEF: tandem seats take the front doors' offset for every door, the rear seat for
        // the rear doors, and no side is mirrored: the seat offset moves the right doors out and
        // the left ones in.
        const Vector3& offset = v.doorOffsets[0];
        Vector3 seat = door == car_door::LeftRear || door == car_door::RightRear ? v.backSeat : v.frontSeat;
        float offsetX = offset.x;
        if (door == car_door::RightRear || door == car_door::RightFront) {
            offsetX = offset.x * -1.0f;
            seat.x = seat.x + v.seatOffsetDistance;
        } else {
            seat.x = seat.x - v.seatOffsetDistance;
        }
        return TransformPoint(v.matrix, {seat.x - offsetX, seat.y - offset.y, seat.z - offset.z});
    }
    // 0x64E77B: anim group 'e' (101, which no handling line has) has no seat offset at the rear.
    float seatOffset = v.seatOffsetDistance;
    if (v.animGroup == 0x65 && (door == car_door::LeftRear || door == car_door::RightRear)) {
        seatOffset = 0.0f;
    }
    // ComputeAnimDoorOffsets: 0 the front doors, 1 the rear doors, 2 the jump-in. Another door
    // passes the seat offset's bits as the index; its offset is then not used (0x64E8EB).
    const std::size_t kind = door == car_door::LeftFront || door == car_door::RightFront ? 0
        : door == car_door::LeftRear || door == car_door::RightRear ? 1 : 2;
    Vector3 offset = door == car_door::JumpOn || kind < 2 ? v.doorOffsets[kind] : Vector3{};
    Vector3 seat;
    float offsetX;
    switch (door) {
    case car_door::LeftFront: // 0x64E81E
        seat = v.frontSeat;
        seat.x = -(seat.x + seatOffset);
        offsetX = offset.x;
        break;
    case car_door::RightFront: // 0x64E851
        seat = v.frontSeat;
        seat.x = seat.x + seatOffset;
        offsetX = -offset.x;
        break;
    case car_door::LeftRear: // 0x64E873
        seat = v.backSeat;
        seat.x = -(seat.x + seatOffset);
        offsetX = offset.x;
        break;
    case car_door::RightRear: // 0x64E89D
        seat = v.backSeat;
        seat.x = seat.x + seatOffset;
        offsetX = -offset.x;
        break;
    default: // 0x64E8CB: the front seat itself
        seat = v.frontSeat;
        offset = {};
        offsetX = 0.0f;
        break;
    }
    Vector3 local{seat.x - offsetX, seat.y - offset.y, seat.z - offset.z};
    // 0x64E94F: a monster truck, or a big vehicle that is no plane, stands its doors at the
    // height above the road.
    if (v.vehicleSubType == 1 || ((v.modelFlags & 8) != 0 && v.vehicleSubType != 4)) {
        local.z = 0.95f - v.heightAboveRoad;
    }
    const Vector3 turned = Multiply3x3(v.matrix, local);
    return {v.matrix.position.x + turned.x, v.matrix.position.y + turned.y, v.matrix.position.z + turned.z};
}

Vector3 PedQuickDraggedOutCarAnimOffset() {
    // 0xBFEBC001, 0xBEA70001, 0xBC4FFFFD.
    return {-1.84179699f, -0.32617190f, -0.01269531f};
}

bool IsRoomForPedToLeaveCar(const CarDoorVehicle& v, std::int32_t door, const Vector3* offset, const CarDoorWorld& world) {
    // The seat behind the door, its x mirrored on the left.
    Vector3 seat;
    if (BikeOrTandem(v)) { // 0x6505D3
        seat = door == car_door::LeftRear || door == car_door::RightRear ? v.backSeat : v.frontSeat;
        if (door == car_door::LeftFront || door == car_door::LeftRear) {
            seat.x = -seat.x;
        }
    } else {
        switch (door) {
        case car_door::RightFront: seat = v.frontSeat; break;
        case car_door::RightRear: seat = v.backSeat; break;
        case car_door::LeftFront: seat = v.frontSeat; seat.x = -seat.x; break;
        case car_door::LeftRear: seat = v.backSeat; seat.x = -seat.x; break;
        default: return false;
        }
    }
    Vector3 from = TransformPoint(v.matrix, seat);
    Vector3 door3 = GetPositionToOpenCarDoor(v, door);
    if (offset) { // 0x650689: the pulled-out ped's landing, mirrored on the right
        Vector3 o = *offset;
        if (door == car_door::RightFront || door == car_door::RightRear) {
            o.x = -o.x;
        }
        const Vector3 turned = Multiply3x3(v.matrix, o);
        door3 = {turned.x + door3.x, turned.y + door3.y, turned.z + door3.z};
    }
    if (v.matrix.up.z < 0.0f) { // 0x6506FF: upside down
        from.z = from.z + 0.5f;
        door3.z = door3.z + 0.5f;
    }
    const float dx = door3.x - from.x;
    const float dy = door3.y - from.y;
    Vector3 to;
    if (v.vehicleType == 9) { // 0x65074D
        door3.z = door3.z + 0.2f;
        to = {door3.x, door3.y, door3.z};
        door3.z = door3.z + 0.35f;
    } else { // 0x650781: the line goes 0.35 m past the door
        const float length = std::sqrt(dy * dy + dx * dx);
        const float scale = (0.35f + length) / length;
        to = {dx * scale + from.x, dy * scale + from.y, door3.z};
    }
    if (!world.lineOfSightClear(from, to)) {
        return false;
    }
    // 0x65081B: a train's doors test no buildings.
    const CarDoorSphereHit hit = world.testSphere(door3, 0.35f, v.vehicleType != 6);
    if (hit.hit && !(hit.modelIndex == 0x260 && v.modelIndex == 0x241) && !hit.isVehiclesAttachedEntity) {
        return false;
    }
    float colZ = 0.0f;
    if (world.verticalLine(door3, 1000.0f, colZ) && colZ > door3.z && door3.z + 0.6f > colZ) {
        return false; // 0x6508C0: a ceiling less than 0.6 m above
    }
    const float above = colZ;
    float ground;
    if (v.vehicleType == 5 || v.modelIndex == 0x1CC || v.modelIndex == 0x21B || v.modelIndex == 0x1BF ||
        v.modelIndex == 0x1A1) {
        ground = colZ - 1.0f; // 0x650952: boats and the seaplanes
    } else {
        if (!world.verticalLine(door3, -1000.0f, colZ)) {
            return false;
        }
        ground = colZ;
    }
    // 0x65095C: nothing above, or what is above is not below the ground.
    if (above == 0.0f) {
        return true;
    }
    return !(above < ground);
}

bool GetNearestCarDoor(const CarDoorPed& ped, const CarDoorVehicle& v, const CarDoorWorld& world, Vector3& position,
                       std::int32_t& door, bool* jumpOnSkipped) {
    const Vector3 quick = PedQuickDraggedOutCarAnimOffset();
    // 0x652900: the offset of a ped pulled out of the driver's seat, and of passenger 0's.
    const Vector3* driverOffset = v.driver.present ? &quick : nullptr;
    const Vector3* passengerOffset = Passenger(v, 0).present ? &quick : nullptr;
    const Vector3 left = GetPositionToOpenCarDoor(v, car_door::LeftFront);
    const Vector3 right = GetPositionToOpenCarDoor(v, car_door::RightFront);
    if (jumpOnSkipped) {
        *jumpOnSkipped = false;
    }
    if ((v.vehicleType == 9 && v.vehicleSubType != 10) || v.vehicleSubType == 2) {
        // 0x652955: a motorbike or a quad. No offsets; the jump-on (18) for a running ped
        // behind it is not ported (see the header).
        driverOffset = nullptr;
        passengerOffset = nullptr;
        if (jumpOnSkipped) {
            *jumpOnSkipped = true;
        }
    } else if (v.isBus || v.isLowVehicle) { // 0x652AC8
        driverOffset = nullptr;
        passengerOffset = nullptr;
    }
    float leftX = left.x - ped.position.x, leftY = left.y - ped.position.y;
    float rightX = right.x - ped.position.x, rightY = right.y - ped.position.y;
    if (v.towing) { // 0x652B4B
        if (rightX * rightX + rightY * rightY <= leftX * leftX + leftY * leftY) {
            if (world.pathToDoorBlocked(right)) {
                rightX = rightY = 999.9f;
            }
        } else if (world.pathToDoorBlocked(left)) {
            leftX = leftY = 999.9f;
        }
    }
    const auto pick = [&](std::int32_t id, const Vector3& at) {
        door = id;
        position = at;
        return true;
    };
    // 0x652BB4: a forced door check on an automobile goes by the door nodes it has.
    const bool forced = (v.modelFlags & 0x8000) != 0 && v.vehicleType == 0;
    if (forced && !(v.hasLeftFrontDoorNode && v.hasRightFrontDoorNode)) {
        if (v.hasLeftFrontDoorNode && IsRoomForPedToLeaveCar(v, car_door::LeftFront, driverOffset, world)) {
            return pick(car_door::LeftFront, left);
        }
        if (v.hasRightFrontDoorNode && IsRoomForPedToLeaveCar(v, car_door::RightFront, driverOffset, world)) {
            return pick(car_door::RightFront, left); // 0x652C5D: the left door's position
        }
        return false;
    }
    // 0x652C73: the door already chosen, while there is room at it.
    if (door != car_door::None && IsRoomForPedToLeaveCar(v, door, driverOffset, world)) {
        if (door == car_door::LeftFront) {
            return pick(door, left);
        }
        if (door == car_door::RightFront) {
            return pick(door, right);
        }
        return false;
    }
    if (v.driver.present && (v.driver.inSameGroupAsPed || v.driver.dontDragMeOutCar)) {
        return false;
    }
    const float leftSq = leftX * leftX + leftY * leftY;
    const float rightSq = rightX * rightX + rightY * rightY;
    if (v.isBus || leftSq < rightSq) {
        if (IsRoomForPedToLeaveCar(v, car_door::LeftFront, driverOffset, world)) {
            return pick(car_door::LeftFront, left);
        }
        if (IsRoomForPedToLeaveCar(v, car_door::RightFront, passengerOffset, world)) {
            return pick(car_door::RightFront, right);
        }
        return false;
    }
    if (IsRoomForPedToLeaveCar(v, car_door::RightFront, passengerOffset, world)) {
        // 0x652D3A: the left door after all when passenger 0 may not be pulled out (and the left
        // door has room), or when somebody is getting in on the right.
        const CarSeatOccupant& front = Passenger(v, 0);
        const bool keepPassenger = front.present && v.vehicleType != 9 && (v.modelFlags & 0x200) == 0 &&
                                   (front.inSameGroupAsPed || front.dontDragMeOutCar || v.createdBy == 2);
        if (keepPassenger && IsRoomForPedToLeaveCar(v, car_door::LeftFront, driverOffset, world)) {
            return pick(car_door::LeftFront, left);
        }
        if ((v.gettingInFlags & 4) != 0 && IsRoomForPedToLeaveCar(v, car_door::LeftFront, driverOffset, world)) {
            return pick(car_door::LeftFront, left);
        }
        return pick(car_door::RightFront, right);
    }
    if (IsRoomForPedToLeaveCar(v, car_door::LeftFront, driverOffset, world)) {
        return pick(car_door::LeftFront, left);
    }
    return false;
}

bool IsCarDoorInUse(std::uint8_t gettingInFlags, std::uint8_t gettingOutFlags, std::int32_t door, std::int32_t otherDoor) {
    const auto inUse = [&](std::int32_t d) {
        if (d == car_door::None) {
            return false;
        }
        std::uint8_t bit = 0;
        switch (d) {
        case car_door::RightFront: bit = 4; break;
        case car_door::RightRear: bit = 8; break;
        case car_door::LeftFront: case car_door::JumpOn: bit = 1; break;
        case car_door::LeftRear: bit = 2; break;
        default: break;
        }
        return (gettingInFlags & bit) != 0 || (gettingOutFlags & bit) != 0;
    };
    const bool first = inUse(door);
    const bool second = inUse(otherDoor);
    return first || second;
}

std::int32_t ComputeSlowJackedSeat(const CarDoorVehicle& v, std::int32_t door) {
    if (BikeOrTandem(v)) {
        switch (door) {
        case car_door::RightFront: case car_door::LeftFront: case car_door::JumpOn: return -1;
        case car_door::RightRear: case car_door::LeftRear: return 0;
        default: return kNoSeat;
        }
    }
    switch (door) {
    case car_door::RightFront: return 0;
    case car_door::RightRear: return 2;
    case car_door::LeftFront: return -1;
    case car_door::LeftRear: return 1;
    default: return kNoSeat;
    }
}

bool IsCarSlowJackRequired(const CarDoorVehicle& v, std::int32_t door) {
    std::int32_t seat;
    if (BikeOrTandem(v)) {
        seat = ComputeSlowJackedSeat(v, door);
    } else if (v.animGroup == 0x0F || v.animGroup == 0x10) {
        // 0x64EFC6: these groups pull out only through the driver's door.
        seat = door == car_door::LeftFront ? -1 : kNoSeat;
    } else {
        seat = ComputeSlowJackedSeat(v, door);
        if (door == car_door::JumpOn) {
            seat = kNoSeat;
        }
    }
    if (seat == kNoSeat) {
        return false;
    }
    return seat < 0 ? v.driver.present : Passenger(v, static_cast<std::size_t>(seat)).present;
}

std::int32_t ComputePassengerIndexFromCarDoor(const CarDoorVehicle& v, std::int32_t door) {
    if (BikeOrTandem(v)) {
        return door == car_door::RightRear || door == car_door::LeftRear ? 0 : -1;
    }
    switch (door) {
    case car_door::RightFront: return 0;
    case car_door::RightRear: return 2;
    case car_door::LeftRear: return 1;
    default: return -1;
    }
}

std::int32_t ComputeTargetDoorToExit(const CarDoorVehicle& v, std::int32_t seat) {
    const bool present = seat == -1 ? v.driver.present : seat >= 0 && seat < 8 && Passenger(v, static_cast<std::size_t>(seat)).present;
    if (present && seat == -1) {
        return car_door::LeftFront;
    }
    if (v.animGroup == 0x0F || v.animGroup == 0x10) {
        return car_door::RightFront;
    }
    if (present && seat == 0) {
        return BikeOrTandem(v) ? car_door::LeftRear : car_door::RightFront;
    }
    if (present && seat == 1) {
        return car_door::LeftRear;
    }
    if (present && seat == 2) {
        return car_door::RightRear;
    }
    return -1;
}

std::vector<CarLeavingPassenger> MakeUndraggedPassengerPedsLeaveCar(const CarDoorVehicle& v, std::int32_t draggedSeat) {
    std::vector<CarLeavingPassenger> out;
    for (std::int32_t seat = 0; seat < static_cast<std::int32_t>(v.passengerSeats) && seat < 8; ++seat) {
        const CarSeatOccupant& p = Passenger(v, static_cast<std::size_t>(seat));
        if (p.present && seat != draggedSeat && !p.getOutOfCarAnimFlag) {
            out.push_back({seat, ComputeTargetDoorToExit(v, seat)});
        }
    }
    return out;
}

std::int32_t VehicleAnimGroupForAnim(const VehicleAnimationGroup& group, std::int32_t animId) {
    // The bit of m_animFlags each car anim reads (the byte table 0x6E3C58, jump table 0x6E3C0C).
    static constexpr std::uint8_t kBits[0x28] = {0,  0,  0,  0,  1,  1,  2,  2,  3,  3,  4,  4,  3,  5,
                                                 5,  5,  6,  6,  7,  7,  8,  8,  9,  9,  10, 10, 0xFF, 11,
                                                 11, 12, 12, 13, 13, 14, 14, 15, 16, 16, 17, 17};
    const std::int32_t index = animId - 0x15F;
    std::uint32_t mask;
    if (index < 0 || index >= 0x28 || kBits[index] == 0xFF) {
        // The default case keeps the anim id as the power of two: _ftol (0x821B40) stores
        // pow(2, id) as 64 bits, whose low half is 0 for every id from 32 on (all the ids that
        // get here), so those read the first group.
        mask = animId >= 0 && animId < 32 ? (1u << animId) : 0u;
    } else {
        mask = 1u << kBits[index];
    }
    const auto selected = (group.animationFlags & mask) != 0 ? group.secondGroup : group.firstGroup;
    // Both original return paths use MOVSX, even though the stored IDs are bytes.
    return selected < 128 ? selected : static_cast<std::int32_t>(selected) - 256;
}

std::int32_t SlowDragPedOutAnim(std::int32_t door) {
    switch (door) {
    case car_door::RightFront: case car_door::RightRear: return car_jack_anim::PullOutRhs;
    case car_door::LeftFront: case car_door::LeftRear: return car_jack_anim::PullOutLhs;
    case car_door::JumpOn: return car_jack_anim::PullOutBike;
    default: return -1;
    }
}

std::int32_t SlowBeDraggedOutAnim(std::int32_t door) {
    switch (door) {
    case car_door::RightFront: case car_door::RightRear: return car_jack_anim::JackedRhs;
    case car_door::LeftFront: case car_door::LeftRear: return car_jack_anim::JackedLhs;
    default: return -1;
    }
}

Vector3 SlowDraggedOutPosition(const Matrix& ped, const Vector3& jackedOffset, const Vector3& getUpOffset) {
    const Vector3 local{jackedOffset.x - getUpOffset.x, jackedOffset.y - getUpOffset.y, 0.0f};
    const Vector3 turned = Multiply3x3(ped, local);
    return {turned.x + ped.position.x, turned.y + ped.position.y, turned.z + ped.position.z};
}

std::int32_t SlowBeDraggedOutFloorAnim(std::uint16_t jackedAnimFlags) {
    return (jackedAnimFlags & 0x800u) != 0 ? 0x27 : 0x24; // ANIM_ID_FLOOR_HIT_F : ANIM_ID_FLOOR_HIT
}

SlowBeDraggedOutNext CarSlowBeDraggedOutNext(std::uint8_t pedState, float health) {
    const bool alive = pedState != 0x36 && pedState != 0x37; // CPed::IsAlive (0x5E0170)
    // 0x648979: FLD health, FCOMP 0.0 (0x858B50), TEST AH,0x41, JNP -> death when C0 or C3 alone
    // is set (health < 0 or == 0); unordered sets both, so a NaN health gets up.
    const bool notAboveZero = health < 0.0f || health == 0.0f;
    return alive && !notAboveZero ? SlowBeDraggedOutNext::GetUpAndStandStill : SlowBeDraggedOutNext::Death;
}

DraggedOutCarResponse ComputeDraggedOutCarResponse(const PedReactionEvent& event, const DraggedOutCarInputs& in,
                                                   CrtRandom& random) {
    DraggedOutCarResponse out;
    if (!in.vehicleExists) {
        return out;
    }
    const auto flee = [&] {
        out.task = ped_task::SmartFleeEntity;
        out.response.kind = PedResponse::Kind::SmartFleeEntity;
        out.response.task = ped_task::SmartFleeEntity;
        out.response.source = event.source;
        out.response.scream = false;               // 0x4BCCC5: PUSH EBX (0)
        out.response.safeDistance = 60.0f;         // CTaskComplexSmartFleeEntity's globals 0xC18CEC
        out.response.time = 1000000;               // 0x86F674
        out.response.positionCheckPeriod = 1000;   // 0x86F678
        out.response.positionChangeTolerance = 1.0f; // 0xC18CF0
    };
    if (in.vehicleAnimGroup == 0x0F) { // 0x4BCC8B
        flee();
        return out;
    }
    out.leaveCarFirst = in.pedIsDriverOrFrontPassenger; // 0x4BCCE8
    const auto standOrFist = [&] {
        if ((random.Next() & 0x3FF) < 0x201) {
            out.standStillFirst = true;
            RandomInt(random, 500, 1500);
        } else {
            out.shakeFistFirst = true;
        }
    };
    switch (event.taskId) {
    case 200:
        out.task = 200;
        break;
    case 700: // CTaskComplexEnterCarAsDriver / AsPassenger
        out.task = 700;
        out.thenGetBackIn = true;
        break;
    case 0x2BE: // a sequence: stand or shake a fist, say, steal the car back
        out.task = 0x2BE;
        standOrFist();
        out.says = true;
        out.thenGetBackIn = true;
        break;
    case ped_task::SmartFleeEntity: // 0x38F
        if (!in.carjackerExists) {
            out.task = 200; // CTaskComplexStealCar when the car has no driver; not ported
            break;
        }
        flee();
        break;
    case ped_task::KillPedOnFoot: // 1000
        if (in.carjackerExists && !in.killTaskAppropriate) {
            flee();
            break;
        }
        out.task = ped_task::KillPedOnFoot;
        standOrFist();
        out.says = in.carjackerExists;
        out.thenGetBackIn = true;
        break;
    case 0x3EB: // CTaskComplexDestroyCar
        out.task = 0x3EB;
        break;
    case 0x451: // CTaskComplexKillCriminal of a carjacker that is no player
        out.task = in.carjackerExists && !in.carjackerIsPlayer ? 0x451 : 200;
        break;
    default:
        out.task = 200;
        break;
    }
    if (out.task != ped_task::SmartFleeEntity && out.task != 200) {
        out.response.kind = PedResponse::Kind::NotPorted;
        out.response.task = out.task;
    }
    return out;
}

PedEnteredVehicleResponse ComputePedEnteredVehicleResponse(const PedReactionEvent& event,
                                                           const PedEnteredVehicleInputs& in, CrtRandom& random) {
    PedEnteredVehicleResponse out;
    if (in.vehicleAnimGroup == 0x0F) { // 0x4C15DC
        out.kind = PedEnteredVehicleResponse::Kind::Flee;
        out.task = ped_task::SmartFleeEntity;
        out.flee.kind = PedResponse::Kind::SmartFleeEntity;
        out.flee.task = ped_task::SmartFleeEntity;
        out.flee.source = event.source;
        return out;
    }
    // CInterestingEvents::Add(0x14) is not ported; the delay takes its rand() before the switch.
    out.delay = RandomInt(random, 300, 600);
    out.task = event.taskId;
    using K = PedEnteredVehicleResponse::Kind;
    switch (event.taskId) {
    case 0x2C0: out.kind = K::LeaveCar; break;
    case 0x2C2: out.kind = K::LeaveCarAndFlee; break;
    case 0x2C3: out.kind = K::LeaveCarAndWander; break;
    case 0x2C4:
        out.kind = !in.carjackerIsPlayer || !in.playerWantedCheck ? K::ScreamInCarThenLeave : K::LeaveCarAndFlee;
        break;
    case ped_task::KillPedOnFoot:
        out.kind = in.killTaskAppropriate ? K::KillPedOnFoot : K::LeaveCarAndFlee;
        break;
    case 0x3EB: out.kind = K::DestroyCar; break;
    case 0x451: out.kind = in.carjackerIsPlayer ? K::None : K::KillCriminal; break;
    default: out.kind = K::None; out.task = 200; break;
    }
    if (out.kind == K::None) {
        out.task = 200;
    }
    return out;
}

std::int32_t DecideEditableEventTask(const PedDecisionMakers& decisions, const PedReactionProfile& ped,
                                     std::int32_t pedType, std::int32_t eventType, bool sourceIsPed,
                                     std::int32_t sourcePedType, bool inVehicle, CrtRandom& random) {
    const PedEventSource source = ComputeEventSourceType(ped, pedType, sourceIsPed, sourcePedType);
    const auto decide = [&](std::int32_t avoid1, std::int32_t avoid2, std::int32_t avoid3, std::int32_t seek) {
        return decisions.MakeDecision(ped.decisionMakerType, ped.createdByMission, eventType, source, inVehicle, avoid1,
                                      avoid2, avoid3, seek, random);
    };
    decide(-1, -1, -1, ped_task::InformGroup);
    decide(-1, -1, -1, ped_task::InformRespectedFriends);
    decide(-1, -1, -1, ped_task::LookAtEntityOrCoord);
    return decide(ped_task::InformRespectedFriends, ped_task::InformGroup, ped_task::LookAtEntityOrCoord, -1);
}

bool PlayerQuitCarEnterReadsMelee(std::int32_t type) {
    // The switch at 0x64F275 (jump table 0x64F51C / 0x64F528 for 0x32C..0x33D).
    return type == 0x2C0 || type == 0x322 || type == 0x323 || type == 0x324 || type == 0x331 || type == 0x334;
}

bool IsPlayerToQuitCarEnter(const PlayerQuitCarEnterInputs& in) {
    constexpr float kPi = std::bit_cast<float>(0x40490FDBu);      // 0x858CB8
    constexpr float kTwoPi = std::bit_cast<float>(0x40C90FDBu);   // 0x858CBC
    constexpr float kHalfPi = std::bit_cast<float>(0x3FC90FDBu);  // 0x858FE4
    constexpr float kQuarterPi = std::bit_cast<float>(0x3F490FDBu); // 0x859AB0
    const std::int32_t t = in.subTaskType;
    bool readsMelee = false;
    // Without a task, or for a subtask outside the switch, the angle is the ped's own heading.
    float angle = in.pedCurrentRotation;
    const bool carSide = t == 0x2C0 || t == 0xCB || t == 0xD0 || (t >= 0x321 && t <= 0x325) || t == 0x327 ||
                         t == 0x328 || t == 0x32C || t == 0x330 || t == 0x331 || t == 0x334 || t == 0x33D;
    if (carSide) {
        readsMelee = PlayerQuitCarEnterReadsMelee(t);
        // 0x64F2FB: which side of the car the ped is on, then the car's heading turned a quarter
        // towards it (FPATAN is not rounded by the precision control; the add is).
        const Matrix& m = in.vehicle;
        const float dx = in.pedPosition.x - m.position.x;
        const float dy = in.pedPosition.y - m.position.y;
        const float dz = in.pedPosition.z - m.position.z;
        const float side = dx * m.right.x + (dz * m.right.z + dy * m.right.y);
        const double heading = std::atan2(-static_cast<double>(m.forward.x), static_cast<double>(m.forward.y));
        angle = side <= 0.0f ? static_cast<float>(heading - static_cast<double>(kHalfPi))
                             : static_cast<float>(heading + static_cast<double>(kHalfPi));
        // 0x64F366: upside down, the other way; then into (-pi, pi].
        if (m.up.z < 0.0f) {
            angle = angle + kPi;
            if (angle > kPi) {
                angle = angle - kTwoPi;
            }
        }
        if (angle > kPi) {
            angle = angle - kTwoPi;
        } else if (angle < -kPi) {
            angle = angle + kTwoPi;
        }
    }
    if (in.vehicleOnFire) {
        return true; // 0x64F3DB
    }
    if (in.disablePlayerControls != 0) {
        return false;
    }
    if (readsMelee) {
        if (in.meleeAttackJustDown != 0) {
            return true;
        }
    } else if (!(static_cast<std::uint32_t>(in.timeInMs - in.enterStartMs) > 500u)) {
        return false; // 0x64F412: FILD of the difference, +2^32 when negative, against 500 (0x8D2ED8)
    }
    // 0x64F43F: the stick, turned by the camera, against the angle.
    const float upDown = static_cast<float>(in.walkUpDown);
    const float leftRight = static_cast<float>(in.walkLeftRight);
    float stick = GetRadianAngleBetweenPoints(0.0f, 0.0f, -leftRight, upDown) - in.cameraOrientation;
    const float length = std::sqrt(upDown * upDown + leftRight * leftRight) * 0.0078125f;
    if (stick > angle + kPi) {
        stick = stick - kTwoPi;
    } else if (stick < angle - kPi) {
        stick = stick + kTwoPi;
    }
    if (!(length > 0.75f)) {
        return false;
    }
    return std::fabs(stick - angle) > kQuarterPi;
}


pedgeometry::PointRoute ComputeRouteToDoor(const Vector3& pedPosition, const pedgeometry::Entity& vehicle,
                                           const Vector3& door, const pedgeometry::LineOfSight& lineOfSight) {
    using namespace pedgeometry;
    const std::int32_t fromSide = HitSide(pedPosition, vehicle);
    const std::int32_t toSide = HitSide(door, vehicle);
    const Planes planes = BoundingBoxPlanes(BoundingBoxCorners(pedPosition.z, vehicle));
    // 0x6459B3: the point moved along the side's normal onto its plane.
    const auto onto = [&](const Vector3& p, std::int32_t side) {
        const Vector3& n = planes.normals[static_cast<std::size_t>(side)];
        const float d = -(((n.z * p.z + n.y * p.y) + n.x * p.x) + planes.d[static_cast<std::size_t>(side)]);
        return Vector3{d * n.x + p.x, d * n.y + p.y, d * n.z + p.z};
    };
    const Vector3 from = onto(pedPosition, fromSide);
    const Vector3 to = onto(door, toSide);
    PointRoute corners;
    RouteRoundEntityBoundingBox(pedPosition, from, vehicle, to, corners, 0, lineOfSight);
    PointRoute route;
    route.Add(from);
    for (std::int32_t i = 0; i < corners.count; ++i) {
        route.Add(corners.points[static_cast<std::size_t>(i)]);
    }
    route.Add(to);
    return route;
}

}

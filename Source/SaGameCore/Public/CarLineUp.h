#pragma once

#include "Collision.h"
#include "HandlingData.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>

// Where a ped stands while it gets into or out of a car, from the gta_sa.exe 1.0 US disassembly
// (gta-reversed as the map of names only): CTaskUtilityLineUpPedWithCar (0x64FBB0, 0x64FC10,
// 0x650A80, 0x6513A0), which every car enter and exit subtask runs through its SetPedPosition, and
// the crawl out of an upside-down car (CUpsideDownCarCheck::IsCarUpsideDown 0x463830,
// CTaskSimpleCarGetOut::ComputeAnimID 0x647330). docs/notes/car-line-up.ru.md.
namespace sa {

// The anims the line-up reads (ids of the ped's car anim groups, eAnimID).
namespace line_up_anim {
inline constexpr std::int32_t CrawlOutLhs = 0x6C, CrawlOutRhs = 0x6D; // CAR_crawloutRHS / CAR_crawloutRHS2 of group 0
inline constexpr std::int32_t AlignFirst = 0x15F, OpenFirst = 0x163, GetInFirst = 0x167, JumpIn = 0x16B,
    GetOutFirst = 0x175, GetOutLast = 0x178;
}

// CVehicle::IsUpsideDown (0x6D1D90): up.z below -0.9.
SA_CORE_API bool IsVehicleUpsideDown(float upZ);

// CUpsideDownCarCheck::IsCarUpsideDown (0x463830): an automobile (type 0) or bike (9) with up.z
// under 0.3 and fewer than four wheels on the ground (only those two types count wheels; any
// other has none), or with up.z under 0, and that can be stepped out of
// (CVehicle::CanPedStepOutCar(false) through the vtable). gta-reversed has the last test
// inverted; the executable requires the car to stand still.
SA_CORE_API bool IsCarUpsideDown(std::int32_t vehicleType, float upZ, std::uint8_t contactWheels,
                                 bool canPedStepOutCar);

// CTaskSimpleCarGetOut::ComputeAnimID (0x647330). upsideDown is the task's flag (+0x10): an
// automobile sets it from IsCarUpsideDown; a car lying on the side of the door (right.z under
// -0.5 for the left doors 10 and 11, over 0.5 for the right doors 8 and 9) clears it. With it the
// ped crawls out: CAR_crawloutRHS (0x6C) at the left doors, CAR_crawloutRHS2 (0x6D) at the right,
// both of anim group 0, and CTaskSimpleCarGetOut::ProcessPed (0x64DC70) opens no door. Without
// it, CAR_getout_LHS / _RHS of the door (0x175 door 10, 0x176 door 8, 0x177 door 11, 0x178 door 9)
// in the group CVehicleAnimGroup::GetGroup gives (VehicleAnimGroupForAnim).
struct CarGetOutAnim {
    std::int32_t anim{-1};   // -1: a crawl out at another door leaves the id unset in the exe
    bool groupZero{};        // the crawl anims are of group 0, the others of the vehicle's group
    bool upsideDown{};       // the task's flag after the call
};
SA_CORE_API CarGetOutAnim ComputeCarGetOutAnim(bool upsideDownFlag, std::int32_t vehicleType, bool carUpsideDown,
                                               float rightZ, std::int32_t door);

// What CTaskUtilityLineUpPedWithCar reads of the vehicle.
struct LineUpVehicle {
    Matrix matrix;                       // CPlaceable::m_matrix
    std::int32_t vehicleType{};          // +0x590: 0 automobile, 5 boat, 9 bike (bikes are not ported)
    std::int32_t vehicleSubType{};       // +0x594: 2 quad
    std::int32_t modelIndex{};           // +0x22: the AT-400 (0x241) always takes the door's height
    bool isVan{};                        // +0x429 bit 0: a van's rear doors stand no seat offset out
    bool submergedInWater{};             // CPhysical +0x40 bit 8: no CPedPlacement::FindZCoorForPed
    // CVehicleModelInfo::m_pVehicleStruct: the seat the front doors read (+0x30, +0 for a boat
    // model) and the back seat (+0x3C).
    Vector3 frontSeat{}, backSeat{};
    float seatOffsetDistance{};          // handling +0xD4
    VehicleAnimationGroup animGroup;     // CVehicleAnimGroupData::m_vehAnimGroups[handling +0xDE]
    // CVehicleAnimGroup::ComputeAnimDoorOffsets (0x6E3D10): 0 the front doors, 1 the rear, 2 the jump-in.
    std::array<Vector3, 3> doorOffsets{};
    float heightAboveRoad{};             // the vtable +0xD4 call (GetHeightAboveRoad)
};

// The anim association the line-up is given (the subtask's anim), or none.
struct LineUpAnim {
    std::int32_t id{-1};                 // +0x2C
    float currentTime{};                 // +0x20
    float totalTime{1.0f};               // the hierarchy's +0x10
    float blendAmount{1.0f};             // +0x18
};

// What it reads of the ped and changes.
struct LineUpPed {
    Matrix matrix;
    Vector3 moveSpeed{};                 // +0x44
    float currentRotation{};             // +0x558
    float aimingRotation{};              // +0x55C
};

// CTaskUtilityLineUpPedWithCar (0x1C bytes).
struct SA_CORE_API LineUpPedWithCar {
    // +0x00: the offset faded out by the end time (CTaskComplexEnterCar::
    // CreateTaskUtilityLineUpPedWithCar 0x63ACC0: the door less where the ped stands).
    Vector3 offset{};
    float z{-1000.0f};                   // +0x0C: the height the ped is lined up from
    std::uint32_t endTimeMs{};           // +0x10: CTimer::m_snTimeInMilliseconds + the duration
    // +0x14: 0 entering (the move speed is cleared), 1 and 2 falling to the line-up height (2 after
    // CTaskSimpleCarGetOut, where the ped's own position and heading are kept).
    std::int32_t mode{};
    std::int32_t door{};                 // +0x18
    // The constructor (0x64FBB0).
    static LineUpPedWithCar Make(const Vector3& offset, std::uint32_t nowMs, std::uint32_t durationMs,
                                 std::int32_t mode, std::int32_t door);
};

// The share of the seat offset and the height share the line-up takes from the anim (the switch at
// 0x6514D1): progress is current time over total time.
struct LineUpShares {
    float seatShare{};                   // local_26c
    float heightShare{};                 // local_294
};
SA_CORE_API LineUpShares ComputeLineUpShares(const LineUpVehicle& vehicle, const LineUpAnim* anim);

// GetLocalPositionToOpenCarDoor (0x64FC10) for an automobile, and GetPositionToOpenCarDoor
// (0x650A80): the door position in the car's frame with share of the seat offset, and in the world.
SA_CORE_API Vector3 LineUpLocalPositionToOpenCarDoor(const LineUpVehicle& vehicle, std::int32_t door, float share,
                                                     const LineUpAnim* anim);
SA_CORE_API Vector3 LineUpPositionToOpenCarDoor(const LineUpVehicle& vehicle, std::int32_t door, float share,
                                                const LineUpAnim* anim);

// Whether ProcessPed is ported for the anim: CAR_jumpin_LHS (0x16B, the car matrix turned by pi)
// the anims whose door offset index the exe takes from a pointer (0x179, 0x180..0x182 and ids
// outside the car anims) and 0x185 / 0x186 (blended with anim group 0's door offset) are not.
SA_CORE_API bool LineUpAnimPorted(std::int32_t animId);

// CTaskUtilityLineUpPedWithCar::ProcessPed (0x6513A0) for an automobile, boat or quad (not a bike:
// its door position goes through CBike::GetCorrectedWorldDoorPosition, which the host keeps).
// The heading the ped is turned to (+0x55C), the door position with the anim's share of the seat
// offset, its height between the ground under the door (findZCoorForPed, CPedPlacement::
// FindZCoorForPed 0x616920, given the door at the full seat offset) and the door's own height by
// the anim's height share, less the faded offset; the orientation slerped from the ped's to the
// car's over CAR_getin and from the car's to the heading over CAR_getout, else the car's matrix at
// the seat (share 0.2 and below) or the heading alone. rotationStep: the turn of the current
// rotation (+0x558) towards the heading, which the exe makes once a frame, is made (the host makes
// it at the original's 30 frames a second).
SA_CORE_API void ProcessLineUpPedWithCar(LineUpPedWithCar& task, LineUpPed& ped, const LineUpVehicle& vehicle,
                                         const LineUpAnim* anim, std::uint32_t timeInMs, float timeStep,
                                         const std::function<void(Vector3&)>& findZCoorForPed,
                                         bool rotationStep = true);

}

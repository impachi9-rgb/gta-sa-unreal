#pragma once

#include "Collision.h"
#include "HandlingData.h"
#include "SaCoreExport.h"
#include "VehicleAnimGroupData.h"

// The parts of getting into and out of a car that are data and geometry, from the gta_sa.exe
// 1.0 US disassembly (gta-reversed afbc26d7 as the map of names). docs/notes/vehicle-ingame.ru.md.
namespace sa {

// The anims of the standard car anim group (stdcaramims, ped.ifp) the driver's door uses.
namespace car_anim {
inline constexpr std::int32_t AlignLhs = 351, AlignRhs = 352, OpenLhs = 355, OpenRhs = 356, GetInLhs = 359,
    GetInRhs = 360, CloseDoorLhs = 367, CloseDoorRhs = 368, GetOutLhs = 373, GetOutRhs = 374, CloseLhs = 380,
    CloseRhs = 381;
}

// The door anims of CVehicle::ProcessOpenDoor (0x6DF3F0) and the in/out timing each reads
// (CVehicleAnimGroup timings, the handling.cfg '^' line: start, end pairs).
enum class CarDoorAnim {
    Open,                // CAR_open_*: OPEN_START, opens between the pair
    CloseDoorFromInside, // CAR_closedoor_*: OPEN_STOP, closes
    GetOut,              // CAR_getout_*: CLOSE_START, opens
    CloseFromOutside,    // CAR_close_*: CLOSE_STOP, closes
};

// CVehicle::ProcessOpenDoor's ratio for an anim at time (its current time, seconds): the door's
// new open ratio, or a negative value when it keeps the current one (the open anims only
// open a door further, the close anims from outside only close it further).
SA_CORE_API float ProcessOpenDoorRatio(const VehicleAnimationGroup& group, CarDoorAnim anim, float time,
                                       float currentRatio);

// The door ratio when a door anim finishes: CTaskSimpleCarOpenDoorFromOutside's and
// CTaskSimpleCarCloseDoorFromInside's finish callbacks (0x646020, 0x646490) call
// CVehicle::ProcessOpenDoor once more at time 1.0f, so a door the anim left short of its
// timing window (CAR_closedoor_RHS is 0.4 s, its window ends at 0.45 s) is put fully open or
// shut. CTaskSimpleCarGetOut's and CTaskSimpleCarCloseDoorFromOutside's callbacks (0x647480,
// 0x646680) leave the door alone: negative, as ProcessOpenDoorRatio's "keep".
SA_CORE_API float FinishedDoorAnimRatio(const VehicleAnimationGroup& group, CarDoorAnim anim, float currentRatio);

// The timing pair a door anim reads: CVehicleAnimGroupData::GetInOutTimings' (0x645630) index,
// CVehicleAnimGroup::DOOR_TIME_OPEN_OUTSIDE, _CLOSE_INSIDE, _OPEN_INSIDE, _CLOSE_OUTSIDE.
SA_CORE_API std::int32_t CarDoorAnimTimingIndex(CarDoorAnim anim);
// The two above from the start/end pair GetInOutTimings returned for the anim (the host reads
// it from CVehicleAnimGroupData, VehicleDataInOutTiming); the group forms read the group's own.
SA_CORE_API float ProcessOpenDoorRatio(VehicleInOutTiming timing, CarDoorAnim anim, float time, float currentRatio);
SA_CORE_API float FinishedDoorAnimRatio(VehicleInOutTiming timing, CarDoorAnim anim, float currentRatio);

// CTaskUtilityLineUpPedWithCar::ProcessPed (0x6513A0, the switch at 0x65173F): the share of the
// handling's seat offset (m_fSeatOffsetDistance) at which the ped stands while an enter or exit
// anim plays, from the anim id and its progress (current time over total time): 1 while
// aligning and opening (0x15F..0x166), 1 - progress over CAR_getin and CAR_jumpin
// (0x167..0x16B), 0 while closing from inside and shuffling (0x16F..0x174), progress over
// CAR_getout (0x175..0x178) and the others the switch names; 0 with no anim.
SA_CORE_API float LineUpSeatOffsetShare(std::int32_t animId, float progress, bool hasAnim = true);

// CDoor::Open (0x6F4790) for a car door set up by CAutomobile::SetupModelNodes: the angle of
// the door frame about its hinge (z) at an open ratio; left doors turn negative.
SA_CORE_API float CarDoorAngle(float ratio, bool rightSide);

// CCarEnterExit::CarHasDoorToOpen (0x64EDD0) for an automobile's door: false when the door is
// missing (CAutomobile::IsDoorMissingU32 0x6A6500) or fully open (IsDoorFullyOpenU32 0x6A63E0 ->
// IsDoorFullyOpen 0x6A22D0: CDoor::IsFullyOpen 0x6F4820, |angle| >= |open angle| - 0.5 in x87
// precision, a NaN never open). CTaskComplexEnterCar::CreateNextSubTask_AfterSimpleCarAlign
// (0x63F970) then skips CTaskSimpleCarOpenDoorFromOutside (bug 272).
SA_CORE_API bool CarHasDoorToOpen(float doorAngle, float openAngle, bool doorMissing);

// CCarEnterExit::GetPositionToOpenCarDoor (0x64E740) for a front door of an automobile:
// the front seat dummy pushed out by the handling's seat offset distance, less the anim
// group's door offset (CVehicleAnimGroup::GetDoorOffset 0x6E3D10, the last root translation
// of CAR_getin_*), in world space. rightSide picks the passenger door (8) over the driver's (10).
SA_CORE_API Vector3 GetPositionToOpenCarDoor(const Matrix& vehicle, const Vector3& frontSeat, float seatOffsetDistance,
                                             const Vector3& doorOffset, bool rightSide);

}

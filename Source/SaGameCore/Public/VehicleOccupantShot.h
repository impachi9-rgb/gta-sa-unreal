#pragma once

// A shot at a ped sitting in a vehicle and that ped's death in it (docs/notes/vehicle-occupant-shot.ru.md):
// CWeapon::CheckForShootingVehicleOccupant, CVehicle::CanPedStepOutCar and the decisions of
// CTaskComplexDieInCar. gta_sa.exe 1.0 US is the reference; gta-reversed only names things.

#include "CarAI.h"
#include "Collision.h"
#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>

namespace sa {

// A seat of the vehicle a shot hit: m_pDriver (+0x460) or one of m_apPassengers (+0x464, eight).
struct ShotOccupant {
    bool present{};
    bool canBeShotInVehicle{true}; // CPed::bCanBeShotInVehicle (+0x470 bit 26)
    Vector3 head{};                // the PED_NODE_HEAD bone's position (its matrix's origin)
};

// CWeapon::CheckForShootingVehicleOccupant (0x73F480), the occupants' part: a 0.2 m sphere 0.1 m
// above each occupant's head bone (surface 0, piece 9 PED_PIECE_HEAD, lighting 0xFF) against the
// whole shot line, the driver first; the nearest along the line wins. Returns the seat hit (0 the
// driver, 1..8 the passengers) with `point` from CCollision::ProcessLineSphere, or -1 with `point`
// as it came in. The caller checks that the entity is a vehicle. The automobile windscreen part
// that follows (0x73F6E3..0x73F8C2: a line from the front breaks the windscreen) is not ported.
SA_CORE_API std::int32_t CheckForShootingVehicleOccupant(const LineSegment& line, const std::array<ShotOccupant, 9>& seats,
                                                         ColPoint& point);

// What CVehicle::CanPedStepOutCar (0x6D1F30) reads of a vehicle.
struct StepOutVehicle {
    float upZ{1.0f};     // the matrix's up.z
    Vector3 moveSpeed{}; // m_vecMoveSpeed (+0x44)
    Vector3 turnSpeed{}; // m_vecTurnSpeed (+0x50)
    bool boat{};         // m_nVehicleSubClass == VEHICLE_BOAT (5)
};

// CVehicle::CanPedStepOutCar (0x6D1F30): a car standing still enough. Upright (up.z > 0.1) or
// upside down (< -0.1): a boat always; otherwise, unless ignoreSpeedUpright, the ground speed at
// most 0.01 and the vertical at most 0.05; then the squared turn speed at most 0.0004. On its side:
// the vertical and ground speeds, then the turn speed, whatever ignoreSpeedUpright says.
SA_CORE_API bool CanPedStepOutCar(const StepOutVehicle& vehicle, bool ignoreSpeedUpright);

// The subtasks of CTaskComplexDieInCar (eTaskType).
namespace die_in_car_task {
constexpr std::int32_t None = -1;
constexpr std::int32_t DieInCar = 0xD6;        // TASK_SIMPLE_DIE_IN_CAR: CAR_DEAD_LHS (0xBB) driver, RHS (0xBC)
constexpr std::int32_t LeaveCarAndDie = 0x2C1; // TASK_COMPLEX_LEAVE_CAR_AND_DIE
constexpr std::int32_t CarDrive = 0x2C5;       // TASK_SIMPLE_CAR_DRIVE
constexpr std::int32_t Finished = 0x516;       // TASK_FINISHED
}

// CTaskComplexDieInCar (0x62FC80): the weapon (+0xC), the drive timer (+0x10, +0x14) and its two
// flags (+0x18, +0x19), and the subtask it runs.
struct DieInCarTask {
    std::int32_t weapon{};
    std::uint32_t time{};
    std::uint32_t offset{};
    bool preparedForDeath{};
    bool updateTime{};
    std::int32_t subTask{die_in_car_task::None};
};

// What the task reads of the ped and its vehicle.
struct DieInCarPed {
    bool forceDieInCar{};    // CPed::bForceDieInCar
    bool isDriver{};         // m_pVehicle->m_pDriver == ped
    bool createdByMission{}; // m_nCreatedBy == PED_MISSION (+0x484 == 2)
    bool inVehicle{true};    // m_pVehicle set and bInVehicle (+0x46C & 0x100)
};
struct DieInCarVehicle {
    bool planeOrHeli{};          // m_nVehicleSubClass VEHICLE_PLANE or VEHICLE_HELI
    bool automobileAppearance{}; // CVehicle::GetVehicleAppearance == VEHICLE_APPEARANCE_AUTOMOBILE
    bool onRails{};              // m_nStatus == STATUS_SIMPLE
    StepOutVehicle stepOut;      // for CanPedStepOutCar(false)
};

// CTaskComplexDieInCar::PreparePedVehicleForPedDeath (0x62FD00): a car on rails is switched to
// real physics (CCarCtrl::SwitchVehicleToRealPhysics); cruise speed 0, MISSION_NONE, and
// TEMPACT_HANDBRAKESTRAIGHT for 2 s. Returns whether the car left the rails.
SA_CORE_API bool PreparePedVehicleForPedDeath(AutoPilot& pilot, bool onRails, std::uint32_t timeInMilliseconds);

// CTaskComplexDieInCar::CreateFirstSubTask (0x6375F0): PEDSTATE_DIE; the dead ped's damage event
// is copied to the other occupants (the host's, not ported); then TASK_SIMPLE_DIE_IN_CAR for a
// forced death, an explosion or a plane or helicopter; TASK_COMPLEX_LEAVE_CAR_AND_DIE when the
// ped can step out; the driver of an automobile drives on for 2 s (TASK_SIMPLE_CAR_DRIVE, its
// car prepared for the death: `preparedCar` says the autopilot was written, `leftRails` that the
// car left the rails); any other ped dies in its seat.
SA_CORE_API std::int32_t DieInCarFirstSubTask(DieInCarTask& task, PedPhysicsState& ped, const DieInCarPed& who,
                                              const DieInCarVehicle& vehicle, AutoPilot& pilot,
                                              std::uint32_t timeInMilliseconds, bool* preparedCar = nullptr,
                                              bool* leftRails = nullptr);

// CTaskComplexDieInCar::ControlSubTask (0x6377B0): once the 2 s drive is over, a mission ped or
// one that can step out leaves the car and dies, any other dies in its seat; otherwise the
// subtask goes on (the return value is task.subTask then).
SA_CORE_API std::int32_t DieInCarControlSubTask(DieInCarTask& task, const DieInCarPed& who, const DieInCarVehicle& vehicle,
                                                std::uint32_t timeInMilliseconds);

// CTaskComplexDieInCar::CreateNextSubTask (0x637850): after dying in the seat, TASK_FINISHED; after
// leaving the car, dying in it again if the ped is still in it; anything else, none.
SA_CORE_API std::int32_t DieInCarNextSubTask(DieInCarTask& task, const DieInCarPed& who);

}

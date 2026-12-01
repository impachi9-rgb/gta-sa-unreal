#pragma once

#include "PlayerControl.h"
#include "SaCoreExport.h"
#include "VehiclePhysics.h"

#include <cstdint>

// The CPad queries a driver reads, from the gta_sa.exe 1.0 US disassembly, and the keyboard
// layout the PC game gives a player in a vehicle. docs/notes/vehicle-ingame.ru.md.
namespace sa {

// CPad::GetSteeringLeftRight (0x53FB80): the left stick x through SteeringLeftRightBuffer
// (the drunk-driving delay is not ported: DrunkDrivingBufferUsed is 0, the buffer's first
// slot is the stick).
SA_CORE_API std::int16_t GetSteeringLeftRight(const PadInput& pad);
SA_CORE_API std::int16_t GetSteeringUpDown(const PadInput& pad);   // 0x53FBD0
SA_CORE_API std::int16_t GetAccelerate(const PadInput& pad);       // 0x5403F0
SA_CORE_API bool GetAccelerateJustDown(const PadInput& pad);     // 0x540440
SA_CORE_API std::int16_t GetBrake(const PadInput& pad);            // 0x540080
SA_CORE_API std::int16_t GetHandBrake(const PadInput& pad);        // 0x540040
SA_CORE_API bool GetHorn(const PadInput& pad);                     // 0x53FEE0
SA_CORE_API bool GetLookLeft(const PadInput& pad);                 // 0x53FDD0
SA_CORE_API bool GetLookRight(const PadInput& pad);                // 0x53FE10
SA_CORE_API bool GetLookBehindForCar(const PadInput& pad);         // 0x53FE70
// CPad::ExitVehicleJustDown (0x540120); disablePlayerEnterCar is CPad +0x119.
SA_CORE_API bool ExitVehicleJustDown(const PadInput& pad, bool disablePlayerEnterCar = false);

// The pad getters ProcessControlInputs and ProcessAI read, as VehicleFrameInput takes them.
SA_CORE_API VehiclePadInput DriverPadInput(const PadInput& pad);

// The keys of the PC default layout (CControllerConfigManager::InitDefaultControlConfiguration,
// 0x531490) a player in a vehicle presses.
struct DrivingKeys {
    bool accelerate{};     // W: VEHICLE_ACCELERATE
    bool brake{};          // S: VEHICLE_BRAKE
    bool steerLeft{};      // A: VEHICLE_STEERLEFT
    bool steerRight{};     // D: VEHICLE_STEERRIGHT
    bool steerUp{};        // Num8 / Up: VEHICLE_STEERUP (lean back)
    bool steerDown{};      // Num2 / Down: VEHICLE_STEERDOWN
    bool handbrake{};      // Space: VEHICLE_HANDBRAKE
    bool enterExit{};      // F / Enter: VEHICLE_ENTER_EXIT
    bool lookLeft{};       // Q: VEHICLE_LOOKLEFT
    bool lookRight{};      // E: VEHICLE_LOOKRIGHT
    bool fireAlt{};        // Left Ctrl / Num0: VEHICLE_FIRE_WEAPON_ALT (BMX bunny hop)
    bool landingGear{};    // G: native right-thumb button (plane gear)
    bool horn{};           // H: VEHICLE_HORN
    bool radioStationUp{};   // Insert, 4, wheel up: VEHICLE_RADIO_STATION_UP
    bool radioStationDown{}; // Delete, R, wheel down: VEHICLE_RADIO_STATION_DOWN
};

// CControllerConfigManager::AffectControllerStateOn_ButtonDown_Driving and the common
// ButtonDown_AllStates part as the controller state they produce: steer left and right
// together cancel (0), the stick values are +-128, buttons 255.
SA_CORE_API ControllerState DrivingControllerState(const DrivingKeys& keys);

}

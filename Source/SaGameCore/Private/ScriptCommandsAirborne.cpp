// The commands of the parachute scripts player_parachute.scm and parachute.scm that the VM did
// not have (tools/scm_script_coverage.py over the two scripts): ped heading, speed, rotation,
// height and air state, the parachute object and the camera. Each case reads its parameters as
// gta_sa.exe 1.0 US does (case addresses from tools/scm_exe_commands.py) and does its own
// arithmetic; the world calls are ScriptAirborne's (ScriptWorldAirborne.h).
#include "ScriptCommandHelpers.h"
#include "ScriptWorldAirborne.h"

#include <bit>

namespace sa::scm {

float ScriptHeadingDegrees(float radians) {
    float degrees = radians * std::bit_cast<float>(0x42652EE0u); // 57.29578
    if (degrees < 0.0f) {
        degrees = degrees + 360.0f;
    }
    if (degrees > 360.0f) {
        degrees = degrees - 360.0f;
    }
    return degrees;
}

float ScriptAirborne::GetHeadingOfCharOrCar(std::int32_t) {
    Unimplemented("Airborne", "GetHeadingOfCharOrCar");
    return 0.0f;
}

Vec3 ScriptAirborne::GetMoveSpeed(std::int32_t) {
    Unimplemented("Airborne", "GetMoveSpeed");
    return {};
}

void ScriptAirborne::SetMoveSpeed(std::int32_t, Vec3) { Unimplemented("Airborne", "SetMoveSpeed"); }
void ScriptAirborne::SetOrientation(std::int32_t, Vec3) { Unimplemented("Airborne", "SetOrientation"); }

bool ScriptAirborne::IsInAir(std::int32_t) {
    Unimplemented("Airborne", "IsInAir");
    return false;
}

float ScriptAirborne::FindGroundZFor3DCoord(Vec3) {
    Unimplemented("Airborne", "FindGroundZFor3DCoord");
    return 0.0f;
}

Vec3 ScriptAirborne::GetDeadPedPickupCoords(std::int32_t) {
    Unimplemented("Airborne", "GetDeadPedPickupCoords");
    return {};
}

void ScriptAirborne::TaskPause(std::int32_t, int) { Unimplemented("Airborne", "TaskPause"); }

Vec3 ScriptAirborne::GetActiveCameraSource() {
    Unimplemented("Airborne", "GetActiveCameraSource");
    return {};
}

void ScriptAirborne::AttachObjectToChar(std::int32_t, std::int32_t, Vec3, Vec3) {
    Unimplemented("Airborne", "AttachObjectToChar");
}

// No second player in the port.
bool ScriptAirborne::Is2PlayerGameGoingOn() { return false; }

void ScriptAirborne::SetObjectCoordinatesAndVelocity(std::int32_t, Vec3) {
    Unimplemented("Airborne", "SetObjectCoordinatesAndVelocity");
}

void ScriptAirborne::SetObjectScale(std::int32_t, float) { Unimplemented("Airborne", "SetObjectScale"); }

void ScriptAirborne::SetObjectRecordsCollisions(std::int32_t, bool) {
    Unimplemented("Airborne", "SetObjectRecordsCollisions");
}

bool ScriptAirborne::HasObjectCollidedWithAnything(std::int32_t) {
    Unimplemented("Airborne", "HasObjectCollidedWithAnything");
    return false;
}

void ScriptAirborne::RemoveObjectElegantly(std::int32_t) { Unimplemented("Airborne", "RemoveObjectElegantly"); }

namespace {

using namespace commands;
#define CMD SCM_COMMAND

ScriptAirborne& Air(ScriptVm& vm) { return *vm.world.airborne; }

constexpr float kDegToRad = std::bit_cast<float>(0x3C8EFA35u); // 0x8595EC: pi / 180

// 0x0172 GET_CHAR_HEADING ped -> heading (C1 S1, case 0x47CAA9).
CMD(GetCharHeading) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Bits(ScriptHeadingDegrees(Air(vm).GetHeadingOfCharOrCar(I(vm, 0))))});
    return R::Continue;
}

// 0x04A5 GET_DEAD_CHAR_PICKUP_COORDS ped -> x y z (C1 S3, case 0x48B138).
CMD(GetDeadCharPickupCoords) {
    vm.CollectParameters(s, 1);
    const Vec3 at = Air(vm).GetDeadPedPickupCoords(I(vm, 0));
    Store(vm, s, {Bits(at.x), Bits(at.y), Bits(at.z)});
    return R::Continue;
}

// 0x04D9 SET_OBJECT_RECORDS_COLLISIONS object on (C2, case 0x48C07B).
CMD(SetObjectRecordsCollisions) {
    vm.CollectParameters(s, 2);
    Air(vm).SetObjectRecordsCollisions(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x04DA HAS_OBJECT_COLLIDED_WITH_ANYTHING object (C1, case 0x48C0C3).
CMD(HasObjectCollidedWithAnything) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, Air(vm).HasObjectCollidedWithAnything(I(vm, 0)));
    return R::Continue;
}

// 0x05B9 TASK_PAUSE ped ms (C2, case 0x48FB0E).
CMD(TaskPause) {
    vm.CollectParameters(s, 2);
    Air(vm).TaskPause(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x068D GET_ACTIVE_CAMERA_COORDINATES -> x y z (S3, case 0x495A7D).
CMD(GetActiveCameraCoordinates) {
    const Vec3 at = Air(vm).GetActiveCameraSource();
    Store(vm, s, {Bits(at.x), Bits(at.y), Bits(at.z)});
    return R::Continue;
}

// 0x069B ATTACH_OBJECT_TO_CHAR object ped dx dy dz rx ry rz (C8, case 0x495C6A): the rotation
// in degrees times pi / 180.
CMD(AttachObjectToChar) {
    vm.CollectParameters(s, 8);
    const Vec3 rotation{F(vm, 5) * kDegToRad, F(vm, 6) * kDegToRad, F(vm, 7) * kDegToRad};
    Air(vm).AttachObjectToChar(I(vm, 0), I(vm, 1), V3(vm, 2), rotation);
    return R::Continue;
}

// 0x0800 IS_2PLAYER_GAME_GOING_ON (case 0x4732FE).
CMD(Is2PlayerGameGoingOn) {
    vm.UpdateCompareFlag(s, Air(vm).Is2PlayerGameGoingOn());
    return R::Continue;
}

// 0x0815 SET_OBJECT_COORDINATES_AND_VELOCITY object x y z (C4, case 0x473A01).
CMD(SetObjectCoordinatesAndVelocity) {
    vm.CollectParameters(s, 4);
    Air(vm).SetObjectCoordinatesAndVelocity(I(vm, 0), V3(vm, 1));
    return R::Continue;
}

// 0x0818 IS_CHAR_IN_AIR ped (C1, case 0x473CB3).
CMD(IsCharInAir) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, Air(vm).IsInAir(I(vm, 0)));
    return R::Continue;
}

// 0x0819 GET_CHAR_HEIGHT_ABOVE_GROUND ped -> height (C1 S1, case 0x473D38): the ped's z minus
// CWorld::FindGroundZFor3DCoord at its position.
CMD(GetCharHeightAboveGround) {
    vm.CollectParameters(s, 1);
    const Vec3 at = vm.world.peds->GetCoordinates(I(vm, 0));
    const float ground = Air(vm).FindGroundZFor3DCoord(at);
    Store(vm, s, {Bits(at.z - ground)});
    return R::Continue;
}

// 0x083C SET_CHAR_VELOCITY ped x y z (C4, case 0x470CF4): metres a second times 0.02.
CMD(SetCharVelocity) {
    vm.CollectParameters(s, 4);
    Air(vm).SetMoveSpeed(I(vm, 0), {F(vm, 1) * 0.02f, F(vm, 2) * 0.02f, F(vm, 3) * 0.02f});
    return R::Continue;
}

// 0x083D GET_CHAR_VELOCITY ped -> x y z (C1 S3, case 0x470D4F): the move speed times 50.
CMD(GetCharVelocity) {
    vm.CollectParameters(s, 1);
    const Vec3 speed = Air(vm).GetMoveSpeed(I(vm, 0));
    Store(vm, s, {Bits(speed.x * 50.0f), Bits(speed.y * 50.0f), Bits(speed.z * 50.0f)});
    return R::Continue;
}

// 0x083E SET_CHAR_ROTATION ped x y z (C4, case 0x470DAA): degrees times pi / 180.
CMD(SetCharRotation) {
    vm.CollectParameters(s, 4);
    Air(vm).SetOrientation(I(vm, 0), {F(vm, 1) * kDegToRad, F(vm, 2) * kDegToRad, F(vm, 3) * kDegToRad});
    return R::Continue;
}

// 0x08D2 SET_OBJECT_SCALE object scale (C2, case 0x4754B8).
CMD(SetObjectScale) {
    vm.CollectParameters(s, 2);
    Air(vm).SetObjectScale(I(vm, 0), F(vm, 1));
    return R::Continue;
}

// 0x09A2 REMOVE_OBJECT_ELEGANTLY object (C1, case 0x479107).
CMD(RemoveObjectElegantly) {
    vm.CollectParameters(s, 1);
    Air(vm).RemoveObjectElegantly(I(vm, 0));
    return R::Continue;
}

#undef CMD

}

void RegisterAirborneCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x0172, GetCharHeading}, {0x04A5, GetDeadCharPickupCoords}, {0x04D9, SetObjectRecordsCollisions},
        {0x04DA, HasObjectCollidedWithAnything}, {0x05B9, TaskPause}, {0x068D, GetActiveCameraCoordinates},
        {0x069B, AttachObjectToChar}, {0x0800, Is2PlayerGameGoingOn}, {0x0815, SetObjectCoordinatesAndVelocity},
        {0x0818, IsCharInAir}, {0x0819, GetCharHeightAboveGround}, {0x083C, SetCharVelocity},
        {0x083D, GetCharVelocity}, {0x083E, SetCharRotation}, {0x08D2, SetObjectScale},
        {0x09A2, RemoveObjectElegantly},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

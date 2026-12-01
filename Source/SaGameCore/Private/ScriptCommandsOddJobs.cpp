// The commands of the vehicle odd jobs (TAXIODD, AMBULAN, FIRETRU, COPCAR) and of the trigger in
// MAIN that starts them: parameters in the order of gta_sa.exe 1.0 US, the work in ScriptOddJobs
// (ScriptWorldOddJobs.h), the onscreen timer and the script fires. The case addresses are those
// of tools/scm_exe_commands.py. Registered last: it takes over the onscreen counters (0x0151,
// 0x03C4, 0x04F7), which the shop-script family forwarded to a host that does not keep them.
// docs/notes/odd-jobs.ru.md.
#include "ScriptCommandHelpers.h"
#include "ScriptWorldOddJobs.h"
#include "TheZones.h"

#include <cmath>
#include <cstring>
#include <utility>

namespace sa::scm {
namespace {
// CGeneral::GetATanOfXY (0x53CC70). The ratios are FDIV/FMUL at the game's 24-bit precision
// control (floats here); FPATAN is not subject to the precision control, so the arctangent stays
// at extended precision until the add or subtract with the constant rounds once to 24 bits
// (double here, then one rounding to float). The executable forms (-1/y)*x and (-1/x)*y where
// gta-reversed writes -x/y and -y/x.
double ATanOf(float ratio) { return std::atan(static_cast<double>(ratio)); }
}

float GetATanOfXY(float x, float y)
{
    constexpr double kHalfPi = 1.5707964f, kThreeHalfPi = 4.712389f, kPi = 3.1415927f, kTwoPi = 6.2831855f;
    if (x == 0.0f && y == 0.0f)
    {
        return 0.0f;
    }
    const float ax = x < 0.0f ? -x : x;
    const float ay = y < 0.0f ? -y : y;
    double angle;
    if (ax < ay)
    {
        if (y > 0.0f)
        {
            angle = x > 0.0f ? kHalfPi - ATanOf(x / y) : ATanOf(-1.0f / y * x) + kHalfPi;
        }
        else
        {
            angle = x > 0.0f ? ATanOf(-1.0f / y * x) + kThreeHalfPi : kThreeHalfPi - ATanOf(x / y);
        }
    }
    else if (y > 0.0f)
    {
        angle = x > 0.0f ? ATanOf(y / x) : kPi - ATanOf(-1.0f / x * y);
    }
    else
    {
        angle = x > 0.0f ? kTwoPi - ATanOf(-1.0f / x * y) : ATanOf(y / x) + kPi;
    }
    return static_cast<float>(angle);
}

namespace {

using namespace commands;
#define CMD SCM_COMMAND

ScriptOddJobs& Jobs(ScriptVm& vm) { return *vm.world.oddJobs; }

OnscreenTimer::Vars TimerVars(ScriptVm& vm)
{
    return {[&vm](std::uint32_t var) { return vm.GetGlobal(var); },
            [&vm](std::uint32_t var, std::int32_t value) { vm.SetGlobal(var, value); }};
}

// A script ped's or car's model as IS_CHAR_IN_MODEL sees it (bInVehicle, m_pVehicle, model).
bool InAnyModel(ScriptVm& vm, std::int32_t ped, std::initializer_list<int> models)
{
    for (int model : models)
    {
        if (vm.world.peds->IsInModel(ped, model))
        {
            return true;
        }
    }
    return false;
}

// z <= -100 asks for the ground under (x, y): CWorld::FindGroundZForCoord (0x569660).
Vec3 GroundedIfLow(ScriptVm& vm, Vec3 p)
{
    if (p.z <= -100.0f)
    {
        p.z = Jobs(vm).GetGroundZForCoord(p.x, p.y);
    }
    return p;
}

// --- The onscreen timer and counters -----------------------------------------------------------

// 0x014F CLEAR_ONSCREEN_TIMER var (G, case 0x47C2D2): COnscreenTimer::ClearClock.
CMD(ClearOnscreenTimer) {
    Jobs(vm).timer.ClearClock(vm.GetIndexOfGlobalVariable(s));
    return R::Continue;
}

// 0x0151 CLEAR_ONSCREEN_COUNTER var (G, case 0x47C2F1): COnscreenTimer::ClearCounter.
CMD(ClearOnscreenCounter) {
    Jobs(vm).timer.ClearCounter(vm.GetIndexOfGlobalVariable(s));
    return R::Continue;
}

// 0x0396 FREEZE_ONSCREEN_TIMER on (C1, case 0x484370): COnscreenTimer +0x151.
CMD(FreezeOnscreenTimer) {
    vm.CollectParameters(s, 1);
    Jobs(vm).timer.paused = I(vm, 0) != 0;
    return R::Continue;
}

// 0x03C3 DISPLAY_ONSCREEN_TIMER_WITH_STRING var direction key (G C1 T, case 0x484C57): AddClock
// with the raw key (the handler looks the text up and drops it).
CMD(DisplayOnscreenTimerWithString) {
    const std::uint16_t var = vm.GetIndexOfGlobalVariable(s);
    vm.CollectParameters(s, 1);
    const std::string key = Label(vm, s);
    Jobs(vm).timer.AddClock(var, key.c_str(), I(vm, 0) != 0);
    return R::Continue;
}

// 0x03C4 DISPLAY_ONSCREEN_COUNTER_WITH_STRING var type key (G C1 T, case 0x484CB3): counter 0.
CMD(DisplayOnscreenCounterWithString) {
    const std::uint16_t var = vm.GetIndexOfGlobalVariable(s);
    vm.CollectParameters(s, 1);
    const std::string key = Label(vm, s);
    Jobs(vm).timer.AddCounter(var, static_cast<std::uint16_t>(I(vm, 0)), key.c_str(), 0);
    return R::Continue;
}

// 0x04F7 DISPLAY_NTH_ONSCREEN_COUNTER_WITH_STRING var type line key (G C2 T, case 0x48C52F):
// counter line - 1.
CMD(DisplayNthOnscreenCounterWithString) {
    const std::uint16_t var = vm.GetIndexOfGlobalVariable(s);
    vm.CollectParameters(s, 2);
    const std::string key = Label(vm, s);
    Jobs(vm).timer.AddCounter(var, static_cast<std::uint16_t>(I(vm, 0)), key.c_str(),
                              static_cast<std::uint16_t>(I(vm, 1) - 1));
    return R::Continue;
}

// --- Arithmetic --------------------------------------------------------------------------------

// 0x01FB SQRT value -> result (C1 S1, case 0x47E331): FSQRT, stored as a float.
CMD(Sqrt) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Bits(std::sqrt(F(vm, 0)))});
    return R::Continue;
}

// 0x0509 GET_DISTANCE_BETWEEN_COORDS_2D x1 y1 x2 y2 -> d (C4 S1, case 0x48CA44).
CMD(GetDistance2D) {
    vm.CollectParameters(s, 4);
    const float dx = F(vm, 0) - F(vm, 2);
    const float dy = F(vm, 1) - F(vm, 3);
    Store(vm, s, {Bits(std::sqrt(dy * dy + dx * dx))});
    return R::Continue;
}

// 0x050A GET_DISTANCE_BETWEEN_COORDS_3D (C6 S1, case 0x48CA89): CVector::Magnitude (0x4082C0).
CMD(GetDistance3D) {
    vm.CollectParameters(s, 6);
    const float dx = F(vm, 0) - F(vm, 3);
    const float dy = F(vm, 1) - F(vm, 4);
    const float dz = F(vm, 2) - F(vm, 5);
    Store(vm, s, {Bits(std::sqrt(dx * dx + dy * dy + dz * dz))});
    return R::Continue;
}

// 0x0604 GET_HEADING_FROM_VECTOR_2D x y -> degrees (C2 S1, case 0x49137C): GetATanOfXY * 180/pi
// - 90, 360 added while negative; no upper wrap.
CMD(GetHeadingFromVector2D) {
    vm.CollectParameters(s, 2);
    float heading = GetATanOfXY(F(vm, 0), F(vm, 1)) * 57.2957764f - 90.0f;
    while (heading < 0.0f)
    {
        heading += 360.0f;
    }
    Store(vm, s, {Bits(heading)});
    return R::Continue;
}

// --- Debug commands the release build skips ------------------------------------------------------

// 0x065D VIEW_INTEGER_VARIABLE var name (G T40, case 0x4947C9).
CMD(ViewIntegerVariable) {
    vm.GetIndexOfGlobalVariable(s);
    LabelOf<40>(vm, s);
    return R::Continue;
}

// 0x0663 WRITE_DEBUG_WITH_INT text value (T40 C1, case 0x49481D).
CMD(WriteDebugWithInt) {
    LabelOf<40>(vm, s);
    vm.CollectParameters(s, 1);
    return R::Continue;
}

// 0x086A CLEAR_ALL_VIEW_VARIABLES (case 0x472154); 0x03AA POLICE_RADIO_MESSAGE x y z (C3, case
// 0x4846FF) does nothing either.
CMD(NoOp) {
    if (command == 0x03AA)
    {
        vm.CollectParameters(s, 3);
    }
    return R::Continue;
}

// 0x0293 GET_CONTROLLER_MODE -> mode (S1, case 0x47F399): always 0.
CMD(GetControllerMode) {
    Store(vm, s, {0});
    return R::Continue;
}

// --- Peds ----------------------------------------------------------------------------------------

// 0x0154 IS_CHAR_IN_ZONE ped zone (C1 T, case 0x47C310): the ped's position (its vehicle's when
// in one) in the navigation zone of that name.
CMD(IsCharInZone) {
    vm.CollectParameters(s, 1);
    const std::int32_t ped = I(vm, 0);
    const std::string zone = Label(vm, s);
    vm.UpdateCompareFlag(s, Jobs(vm).PointInZone(vm.world.peds->GetCoordinates(ped), zone));
    return R::Continue;
}

// 0x02DD GET_RANDOM_CHAR_IN_ZONE zone civilian gang criminal -> ped (T C3 S1, case 0x4802C4).
CMD(GetRandomCharInZone) {
    const std::string zone = Label(vm, s);
    vm.CollectParameters(s, 3);
    ScriptOddJobs& jobs = Jobs(vm);
    const std::int32_t ped = jobs.GetRandomCharInZone(zone, I(vm, 0) != 0, I(vm, 1) != 0, I(vm, 2) != 0);
    if (ped != -1)
    {
        jobs.lastRandomPed = ped;
        if (s.usesMissionCleanup)
        {
            vm.AddToMissionCleanup(ped, 2);
        }
    }
    Store(vm, s, {ped});
    return R::Continue;
}

// 0x0602 IS_CHAR_IN_TAXI ped (C1, case 0x491298): in a TAXI (420) or a CABBIE (438).
CMD(IsCharInTaxi) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, InAnyModel(vm, I(vm, 0), {420, 438}));
    return R::Continue;
}

// 0x056C IS_CHAR_IN_ANY_POLICE_VEHICLE ped (C1, case 0x48DA4A): CVehicle::IsLawEnforcementVehicle
// (0x6D2370) and not the PREDATOR (430).
CMD(IsCharInAnyPoliceVehicle) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, InAnyModel(vm, I(vm, 0), {427, 432, 433, 490, 523, 528, 596, 597, 598, 599, 601}));
    return R::Continue;
}

// 0x03C0 STORE_CAR_CHAR_IS_IN_NO_SAVE ped -> car (C1 S1, case 0x484C06): no cleanup bookkeeping.
// For a ped in no car the executable stores CPool::GetRef(nullptr), a meaningless handle; the
// host's -1 is stored here.
CMD(StoreCarCharIsInNoSave) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.peds->GetCarCharIsIn(I(vm, 0))});
    return R::Continue;
}

// 0x0665 GET_CHAR_MODEL ped -> model (C1 S1, case 0x494844).
CMD(GetCharModel) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Jobs(vm).GetCharModel(I(vm, 0))});
    return R::Continue;
}

// 0x0449 IS_CHAR_SITTING_IN_ANY_CAR (case 0x48A102), 0x04AD IS_CHAR_IN_WATER (case 0x48B365) ped.
CMD(CharCondition) {
    vm.CollectParameters(s, 1);
    ScriptOddJobs& jobs = Jobs(vm);
    vm.UpdateCompareFlag(s, command == 0x0449 ? jobs.IsCharSittingInAnyCar(I(vm, 0)) : jobs.IsCharInWater(I(vm, 0)));
    return R::Continue;
}

// 0x0321 EXPLODE_CHAR_HEAD ped (C1, case 0x48135B): a CEventDamage of 1000 by weapon 34 to the head.
CMD(ExplodeCharHead) {
    vm.CollectParameters(s, 1);
    Jobs(vm).ExplodeCharHead(I(vm, 0));
    return R::Continue;
}

// Ped flags set from a second parameter: 0x0332 SET_CHAR_BLEEDING (case 0x4817BD), 0x0433
// SET_CHAR_IS_CHRIS_CRIMINAL (0x489F05), 0x0961 SET_CHAR_KEEP_TASK (0x478089), 0x0982
// SET_CHAR_FORCE_DIE_IN_CAR (0x478988, bit 0 of the value, not "non-zero"), 0x0588
// SET_LOAD_COLLISION_FOR_CHAR_FLAG (0x48EC8A).
CMD(CharFlag) {
    vm.CollectParameters(s, 2);
    ScriptOddJobs& jobs = Jobs(vm);
    const std::int32_t ped = I(vm, 0);
    const bool on = I(vm, 1) != 0;
    switch (command)
    {
    case 0x0332: jobs.SetCharBleeding(ped, on); break;
    case 0x0433: jobs.SetChrisCriminal(ped, on); break;
    case 0x0961: jobs.SetCharKeepTask(ped, on); break;
    case 0x0982: jobs.SetForceDieInCar(ped, (I(vm, 1) & 1) != 0); break;
    default: jobs.SetLoadCollisionForChar(ped, on, s.usesMissionCleanup); break;
    }
    return R::Continue;
}

// 0x035F ADD_ARMOUR_TO_CHAR ped amount (C2, case 0x482D52).
CMD(AddArmourToChar) {
    vm.CollectParameters(s, 2);
    Jobs(vm).AddArmour(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x055F INCREASE_PLAYER_MAX_ARMOUR player amount (C2, case 0x48D729), 0x055D
// MAKE_PLAYER_FIRE_PROOF player on (C2, case 0x48D6A7).
CMD(PlayerSetting) {
    vm.CollectParameters(s, 2);
    if (command == 0x055F)
    {
        Jobs(vm).IncreasePlayerMaxArmour(I(vm, 0), I(vm, 1));
    }
    else
    {
        Jobs(vm).MakePlayerFireProof(I(vm, 0), I(vm, 1) != 0);
    }
    return R::Continue;
}

// 0x05DA TASK_FLEE_POINT ped x y z safeDistance ms (C6, case 0x490AE6).
CMD(TaskFleePoint) {
    vm.CollectParameters(s, 6);
    Jobs(vm).TaskFleePoint(I(vm, 0), V3(vm, 1), F(vm, 4), I(vm, 5));
    return R::Continue;
}

// 0x0747 CLEAR_RELATIONSHIP relationship pedType otherPedType (C3, case 0x46E482), 0x07E8
// IS_RELATIONSHIP_SET (C3, case 0x472B88).
CMD(Relationship) {
    vm.CollectParameters(s, 3);
    if (command == 0x0747)
    {
        Jobs(vm).ClearRelationship(I(vm, 0), I(vm, 1), I(vm, 2));
    }
    else
    {
        vm.UpdateCompareFlag(s, Jobs(vm).IsRelationshipSet(I(vm, 0), I(vm, 1), I(vm, 2)));
    }
    return R::Continue;
}

// --- Vehicles ------------------------------------------------------------------------------------

// 0x01C1 IS_CAR_STOPPED (case 0x47D6CD), 0x01F4 IS_CAR_UPSIDEDOWN (0x47E0D1: up.z <= 0.3), 0x0495
// IS_CAR_ON_FIRE (0x48AF33) car.
CMD(CarCondition) {
    vm.CollectParameters(s, 1);
    ScriptOddJobs& jobs = Jobs(vm);
    const std::int32_t car = I(vm, 0);
    bool result = false;
    if (command == 0x01C1)
    {
        result = jobs.IsCarStopped(car);
    }
    else if (command == 0x0495)
    {
        result = jobs.IsCarOnFire(car);
    }
    else
    {
        Vec3 right, forward, up;
        result = jobs.GetCarAxes(car, right, forward, up) && up.z <= 0.3f;
    }
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// 0x01E9 GET_NUMBER_OF_PASSENGERS car -> count (C1 S1, case 0x47DD2F).
CMD(GetNumberOfPassengers) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Jobs(vm).GetNumberOfPassengers(I(vm, 0))});
    return R::Continue;
}

// 0x02F8 GET_CAR_FORWARD_X, 0x02F9 GET_CAR_FORWARD_Y car -> value (C1 S1, cases 0x4809B2 and
// 0x480A04): the forward axis normalised in the plane (no zero check: 0/0 is NaN).
CMD(GetCarForward) {
    vm.CollectParameters(s, 1);
    Vec3 right, forward, up;
    Jobs(vm).GetCarAxes(I(vm, 0), right, forward, up);
    const float length = std::sqrt(forward.y * forward.y + forward.x * forward.x);
    Store(vm, s, {Bits((command == 0x02F8 ? forward.x : forward.y) / length)});
    return R::Continue;
}

// Car settings from a second parameter: 0x00AD SET_CAR_CRUISE_SPEED (float, case 0x467E05),
// 0x00AE SET_CAR_DRIVING_STYLE (0x467E85), 0x00AF SET_CAR_MISSION (0x467EC1), 0x0216
// SET_TAXI_LIGHTS (0x47E6D9), 0x02AA SET_CAR_ONLY_DAMAGED_BY_PLAYER (0x47F85E), 0x0428
// SET_CAR_AVOID_LEVEL_TRANSITIONS (0x489C48), 0x048B SET_CAR_RANDOM_ROUTE_SEED (0x48AD58), 0x04BD
// MARK_CAR_AS_CONVOY_CAR (0x48B9B0).
CMD(CarSetting) {
    vm.CollectParameters(s, 2);
    ScriptOddJobs& jobs = Jobs(vm);
    const std::int32_t car = I(vm, 0);
    const std::int32_t value = I(vm, 1);
    switch (command)
    {
    case 0x00AD: jobs.SetCruiseSpeed(car, F(vm, 1)); break;
    case 0x00AE: jobs.SetDrivingStyle(car, static_cast<std::uint8_t>(value)); break;
    case 0x00AF: jobs.SetCarMission(car, static_cast<std::uint8_t>(value)); break;
    case 0x0216: jobs.SetTaxiLight(car, value != 0); break;
    case 0x02AA: jobs.SetOnlyDamagedByPlayer(car, value != 0); break;
    case 0x0428: jobs.SetAvoidLevelTransitions(car, value != 0); break;
    case 0x048B: jobs.SetRandomRouteSeed(car, static_cast<std::int16_t>(value)); break;
    default: jobs.MarkAsConvoyCar(car, value != 0); break;
    }
    return R::Continue;
}

// 0x00A8 CAR_WANDER_RANDOMLY (case 0x467C83), 0x020B EXPLODE_CAR (0x47E44F), 0x068B
// TASK_EVERYONE_LEAVE_CAR (0x49590E) car.
CMD(CarAction) {
    vm.CollectParameters(s, 1);
    ScriptOddJobs& jobs = Jobs(vm);
    if (command == 0x00A8)
    {
        jobs.CarWanderRandomly(I(vm, 0));
    }
    else if (command == 0x020B)
    {
        jobs.ExplodeCar(I(vm, 0));
    }
    else
    {
        jobs.TaskEveryoneLeaveCar(I(vm, 0));
    }
    return R::Continue;
}

// 0x0477 SET_CAR_TEMP_ACTION car action ms (C3, case 0x48AB30): until now + ms.
CMD(SetCarTempAction) {
    vm.CollectParameters(s, 3);
    const std::uint32_t until = vm.Host().timeInMilliseconds() + static_cast<std::uint32_t>(I(vm, 2));
    Jobs(vm).SetTempAction(I(vm, 0), static_cast<std::uint8_t>(I(vm, 1)), until);
    return R::Continue;
}

// 0x0327 GET_RANDOM_CAR_OF_TYPE_IN_AREA x1 y1 x2 y2 model -> car (C5 S1, case 0x48150A): a
// mission script puts the car on its cleanup list.
CMD(GetRandomCarOfTypeInArea) {
    vm.CollectParameters(s, 5);
    const std::int32_t car = Jobs(vm).GetRandomCarOfTypeInArea(F(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3), I(vm, 4));
    if (car != -1 && s.usesMissionCleanup)
    {
        vm.AddToMissionCleanup(car, 1);
    }
    Store(vm, s, {car});
    return R::Continue;
}

// 0x0431 IS_CAR_PASSENGER_SEAT_FREE car seat (C2, case 0x489E73), 0x0432
// GET_CHAR_IN_CAR_PASSENGER_SEAT car seat -> ped (C2 S1, case 0x489EBC; an empty seat gives the
// executable a meaningless handle, -1 here).
CMD(PassengerSeat) {
    vm.CollectParameters(s, 2);
    if (command == 0x0431)
    {
        vm.UpdateCompareFlag(s, Jobs(vm).IsPassengerSeatFree(I(vm, 0), I(vm, 1)));
    }
    else
    {
        Store(vm, s, {Jobs(vm).GetCharInPassengerSeat(I(vm, 0), I(vm, 1))});
    }
    return R::Continue;
}

// --- Objects -------------------------------------------------------------------------------------

// 0x0681 ATTACH_OBJECT_TO_CAR object car offset rotation (C8, case 0x495425): degrees times
// 0.0174532924f, each rounded to a float.
CMD(AttachObjectToCar) {
    vm.CollectParameters(s, 8);
    constexpr float kDegrees = 0.0174532924f;
    const Vec3 rotation{F(vm, 5) * kDegrees, F(vm, 6) * kDegrees, F(vm, 7) * kDegrees};
    Jobs(vm).AttachObjectToCar(I(vm, 0), I(vm, 1), V3(vm, 2), rotation);
    return R::Continue;
}

// --- World ---------------------------------------------------------------------------------------

// 0x00C2 IS_POINT_ON_SCREEN x y z radius (C4, case 0x4682B7): TheCamera.IsSphereVisible.
CMD(IsPointOnScreen) {
    vm.CollectParameters(s, 4);
    const Vec3 centre = GroundedIfLow(vm, V3(vm, 0));
    vm.UpdateCompareFlag(s, Jobs(vm).IsSphereVisible(centre, F(vm, 3)));
    return R::Continue;
}

// 0x02C0 GET_CLOSEST_CHAR_NODE x y z -> x y z (C3 S3, case 0x47FAE6): 0,0,0 for none.
CMD(GetClosestCharNode) {
    vm.CollectParameters(s, 3);
    Vec3 node{};
    const bool found = Jobs(vm).GetClosestCharNode(GroundedIfLow(vm, V3(vm, 0)), node);
    if (!found)
    {
        node = {};
    }
    Store(vm, s, {Bits(node.x), Bits(node.y), Bits(node.z)});
    vm.UpdateCompareFlag(s, found);
    return R::Continue;
}

// 0x03D3 GET_CLOSEST_CAR_NODE_WITH_HEADING x y z -> x y z heading (C3 S4, case 0x485261).
CMD(GetClosestCarNodeWithHeading) {
    vm.CollectParameters(s, 3);
    Vec3 node{};
    float heading{};
    const bool found = Jobs(vm).GetClosestCarNodeWithHeading(GroundedIfLow(vm, V3(vm, 0)), node, heading);
    if (!found)
    {
        node = {};
        heading = 0.0f;
    }
    Store(vm, s, {Bits(node.x), Bits(node.y), Bits(node.z), Bits(heading)});
    vm.UpdateCompareFlag(s, found);
    return R::Continue;
}

// 0x04B9 GET_CLOSEST_STRAIGHT_ROAD x y z min max -> a b heading (C5 S7, case 0x48B7B5): no
// ground correction; all zero for none.
CMD(GetClosestStraightRoad) {
    vm.CollectParameters(s, 5);
    Vec3 a{}, b{};
    float heading{};
    const bool found = Jobs(vm).GetClosestStraightRoad(V3(vm, 0), F(vm, 3), F(vm, 4), a, b, heading);
    if (!found)
    {
        a = {};
        b = {};
        heading = 0.0f;
    }
    Store(vm, s, {Bits(a.x), Bits(a.y), Bits(a.z), Bits(b.x), Bits(b.y), Bits(b.z), Bits(heading)});
    vm.UpdateCompareFlag(s, found);
    return R::Continue;
}

// 0x038A IS_POINT_OBSCURED_BY_A_MISSION_ENTITY x y z rx ry rz (C6, case 0x483C8C): the cube
// point -/+ radius with each axis ordered.
CMD(IsPointObscuredByAMissionEntity) {
    vm.CollectParameters(s, 6);
    const Vec3 p = V3(vm, 0);
    const Vec3 r = V3(vm, 3);
    Vec3 lo{p.x - r.x, p.y - r.y, p.z - r.z};
    Vec3 hi{p.x + r.x, p.y + r.y, p.z + r.z};
    if (lo.x > hi.x) std::swap(lo.x, hi.x);
    if (lo.y > hi.y) std::swap(lo.y, hi.y);
    if (lo.z > hi.z) std::swap(lo.z, hi.z);
    vm.UpdateCompareFlag(s, Jobs(vm).AnyMissionEntityInCube(lo, hi));
    return R::Continue;
}

// 0x07DE IS_MODEL_IN_CDIMAGE model (C1, case 0x472786): a negative model is a UsedObjectArray
// entry, resolved by the host.
CMD(IsModelInCdImage) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, Jobs(vm).IsModelInCdImage(I(vm, 0)));
    return R::Continue;
}

// 0x06D0 SWITCH_EMERGENCY_SERVICES (case 0x497DC8), 0x0572 SET_ALL_TAXIS_HAVE_NITRO (0x48DC04),
// 0x09EE FORCE_BIG_MESSAGE_AND_COUNTER (0x47B2BC: the low byte, not 0/1) on.
CMD(GameSwitch) {
    vm.CollectParameters(s, 1);
    ScriptOddJobs& jobs = Jobs(vm);
    if (command == 0x06D0)
    {
        jobs.SwitchEmergencyServices(I(vm, 0) != 0);
    }
    else if (command == 0x0572)
    {
        jobs.SetAllTaxisHaveNitro(I(vm, 0) != 0);
    }
    else
    {
        jobs.ForceBigMessageAndCounter(static_cast<std::uint8_t>(I(vm, 0)));
    }
    return R::Continue;
}

// 0x0843 GET_NAME_OF_ZONE x y z -> label (C3 V, case 0x470ED9): the text key of
// FindSmallestZoneForPosition(position, true), strncpy 8 bytes.
CMD(GetNameOfZone) {
    vm.CollectParameters(s, 3);
    const VarRef var = vm.GetPointerToScriptVariable(s);
    ScriptOddJobs& jobs = Jobs(vm);
    std::array<char, 8> label{};
    if (jobs.zones != nullptr)
    {
        const Vector3 p{F(vm, 0), F(vm, 1), F(vm, 2)};
        label = jobs.zones->NavigationZones()[jobs.zones->FindSmallestZoneForPosition(p, true)].textLabel;
    }
    else
    {
        jobs.Unimplemented("OddJobs", "zones (GET_NAME_OF_ZONE)");
    }
    if (var.ptr != nullptr)
    {
        // strncpy(var, label, 8): the bytes after a shorter label are zeroed.
        const std::size_t n = var.avail < 8 ? var.avail : 8;
        bool ended = false;
        for (std::size_t i = 0; i < n; ++i)
        {
            ended = ended || label[i] == '\0';
            var.ptr[i] = ended ? 0 : static_cast<std::uint8_t>(label[i]);
        }
    }
    return R::Continue;
}

// 0x07EF GET_CITY_FROM_COORDS x y z -> level (C3 S1, case 0x472C1B): CTheZones::GetLevelFromPosition.
CMD(GetCityFromCoords) {
    vm.CollectParameters(s, 3);
    ScriptOddJobs& jobs = Jobs(vm);
    std::int32_t level = 0;
    if (jobs.zones != nullptr)
    {
        level = static_cast<std::int32_t>(jobs.zones->GetLevelFromPosition({F(vm, 0), F(vm, 1), F(vm, 2)}));
    }
    else
    {
        jobs.Unimplemented("OddJobs", "zones (GET_CITY_FROM_COORDS)");
    }
    Store(vm, s, {level});
    return R::Continue;
}

// --- Groups and decision makers ------------------------------------------------------------------

// 0x046D GET_NUMBER_OF_FOLLOWERS ped -> count (C1 S1, case 0x48A9E3): the members other than the
// leader when the ped leads its group, else 0.
CMD(GetNumberOfFollowers) {
    vm.CollectParameters(s, 1);
    const PedGroups& groups = vm.world.missions->groups;
    const std::int32_t ped = I(vm, 0);
    const int group = groups.GroupOf(ped);
    const int count = group >= 0 && groups.IsLeader(group, ped) ? groups.CountMembersExcludingLeader(group) : 0;
    Store(vm, s, {static_cast<std::uint8_t>(count)});
    return R::Continue;
}

// 0x06EF IS_GROUP_LEADER ped group (C2, case 0x498796).
CMD(IsGroupLeader) {
    vm.CollectParameters(s, 2);
    const PedGroups& groups = vm.world.missions->groups;
    const int group = groups.IndexOfHandle(I(vm, 1));
    vm.UpdateCompareFlag(s, group >= 0 && groups.IsLeader(group, I(vm, 0)));
    return R::Continue;
}

// 0x07FD DOES_GROUP_EXIST group (C1, case 0x4731CE).
CMD(DoesGroupExist) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.missions->groups.IndexOfHandle(I(vm, 0)) >= 0);
    return R::Continue;
}

// 0x07B3 SET_GROUP_DEFAULT_TASK_ALLOCATOR group type (C2, case 0x46C4B7), 0x06AD
// SET_GROUP_DECISION_MAKER group maker (C2, case 0x497281); an unknown group does nothing.
CMD(GroupSetting) {
    vm.CollectParameters(s, 2);
    PedGroups& groups = vm.world.missions->groups;
    const int group = groups.IndexOfHandle(I(vm, 0));
    if (group < 0)
    {
        return R::Continue;
    }
    if (command == 0x07B3)
    {
        groups.groups[group].defaultTaskAllocatorType = I(vm, 1);
    }
    else
    {
        Jobs(vm).SetGroupDecisionMaker(group, I(vm, 1));
    }
    return R::Continue;
}

// 0x0749 CLEAR_GROUP_DECISION_MAKER_EVENT_RESPONSE maker event (C2, case 0x46E4B4): the tail of
// the char version, FlushDecisionMakerEventResponse.
CMD(ClearGroupDecisionMakerEventResponse) {
    vm.CollectParameters(s, 2);
    vm.world.game->ClearCharDecisionMakerEventResponse(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x07E6 COPY_GROUP_DECISION_MAKER maker -> copy (C1 P S1, case 0x472A32): the variable's old
// value is read and dropped; a mission script's copy goes on the cleanup list (type 9).
CMD(CopyGroupDecisionMaker) {
    vm.CollectParameters(s, 1);
    vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t copy = Jobs(vm).CopyGroupDecisionMaker(I(vm, 0), s.usesMissionCleanup);
    Store(vm, s, {copy});
    if (s.usesMissionCleanup)
    {
        vm.AddToMissionCleanup(copy, 9);
    }
    return R::Continue;
}

// --- Stats ---------------------------------------------------------------------------------------

// 0x0595 REGISTER_ODDJOB_MISSION_PASSED (case 0x48EDEF): MISSIONS_PASSED + 1, the kills since the
// last checkpoint moved to TOTAL_LEGITIMATE_KILLS, LastMissionPassedTime = now.
CMD(RegisterOddjobMissionPassed) {
    ScriptGame& game = *vm.world.game;
    game.IncrementStat(147, 1.0f);
    game.IncrementStat(177, static_cast<float>(game.GetIntStat(176)));
    game.SetIntStat(176, 0);
    Jobs(vm).lastMissionPassedTime = vm.Host().timeInMilliseconds();
    return R::Continue;
}

// 0x0A10 INCREMENT_INT_STAT_NO_MESSAGE stat value (C2, case 0x47B8CE): CStats::IncrementStat.
CMD(IncrementIntStatNoMessage) {
    vm.CollectParameters(s, 2);
    vm.world.game->IncrementStat(static_cast<std::uint16_t>(I(vm, 0)), static_cast<float>(I(vm, 1)));
    return R::Continue;
}

// 0x0627 REGISTER_INT_STAT stat value (C2, case 0x492142): CStats::SetNewRecordStat.
CMD(RegisterIntStat) {
    vm.CollectParameters(s, 2);
    Jobs(vm).SetNewRecordStat(static_cast<std::uint16_t>(I(vm, 0)), static_cast<float>(I(vm, 1)));
    return R::Continue;
}

// --- Text ----------------------------------------------------------------------------------------

// 0x036D PRINT_WITH_2_NUMBERS_BIG key n1 n2 ms style (T C4, case 0x4832BB): the script's style
// (CMessages gets style - 1, as PRINT_WITH_NUMBER_BIG).
CMD(PrintWith2NumbersBig) {
    const std::string key = Label(vm, s);
    vm.CollectParameters(s, 4);
    Jobs(vm).PrintWith2NumbersBig(key, I(vm, 0), I(vm, 1), I(vm, 2), I(vm, 3));
    return R::Continue;
}

// 0x01E5 PRINT_WITH_NUMBER_NOW key number ms flag (T C3, case 0x47DAEC), then the next message
// goes to the previous briefs.
CMD(PrintWithNumberNow) {
    const std::string key = Label(vm, s);
    vm.CollectParameters(s, 3);
    Jobs(vm).PrintWithNumberNow(key, I(vm, 0), I(vm, 1), static_cast<std::uint16_t>(I(vm, 2)),
                                vm.addNextMessageToPreviousBriefs);
    vm.addNextMessageToPreviousBriefs = true;
    return R::Continue;
}

// 0x0384 PRINT_STRING_IN_STRING_NOW key inner ms flag (T T C2, case 0x483C11).
CMD(PrintStringInStringNow) {
    const std::string key = Label(vm, s);
    const std::string inner = Label(vm, s);
    vm.CollectParameters(s, 2);
    Jobs(vm).PrintStringInStringNow(key, inner, I(vm, 0), static_cast<std::uint16_t>(I(vm, 1)),
                                    vm.addNextMessageToPreviousBriefs);
    vm.addNextMessageToPreviousBriefs = true;
    return R::Continue;
}

// 0x03EB CLEAR_SMALL_PRINTS (case 0x48953E), 0x076F IS_MESSAGE_BEING_DISPLAYED (case 0x46B571).
CMD(SmallPrints) {
    if (command == 0x03EB)
    {
        Jobs(vm).ClearSmallPrints();
    }
    else
    {
        vm.UpdateCompareFlag(s, Jobs(vm).IsMessageBeingDisplayed());
    }
    return R::Continue;
}

// --- Script fires --------------------------------------------------------------------------------

FireManager& Fires(ScriptVm& vm) { return *Jobs(vm).fires; }
FireWorld& FiresWorld(ScriptVm& vm) { return *Jobs(vm).fireWorld; }

// 0x02CF START_SCRIPT_FIRE x y z generations strength -> fire (C5 S1, case 0x47FEEC):
// StartScriptFire(position, no target, 0.8, 1, (uint8) generations, strength); -1 for no slot.
CMD(StartScriptFire) {
    vm.CollectParameters(s, 5);
    const Vec3 p = GroundedIfLow(vm, V3(vm, 0));
    FireManager& fires = Fires(vm);
    const std::int32_t slot = fires.StartScriptFire({p.x, p.y, p.z}, -1,
        static_cast<std::int8_t>(static_cast<std::uint8_t>(I(vm, 3))), I(vm, 4), FiresWorld(vm));
    Store(vm, s, {slot < 0 ? -1 : fires.NewScriptHandle(slot)});
    return R::Continue;
}

// 0x0325 START_CAR_FIRE car -> fire (C1 S1, case 0x481479), 0x0326 START_CHAR_FIRE ped -> fire
// (case 0x4814E4): at the entity's position, on it, generations 0, strength 1.
CMD(StartEntityFire) {
    vm.CollectParameters(s, 1);
    const bool car = command == 0x0325;
    const Vec3 p = car ? vm.world.vehicles->GetCoordinates(I(vm, 0)) : vm.world.peds->GetCoordinates(I(vm, 0));
    ScriptOddJobs& jobs = Jobs(vm);
    FireManager& fires = Fires(vm);
    const std::int32_t slot = fires.StartScriptFire({p.x, p.y, p.z}, jobs.FireEntity(I(vm, 0), car), 0, 1, FiresWorld(vm));
    Store(vm, s, {slot < 0 ? -1 : fires.NewScriptHandle(slot)});
    return R::Continue;
}

// 0x02D0 IS_SCRIPT_FIRE_EXTINGUISHED (case 0x47FF83), 0x02D1 REMOVE_SCRIPT_FIRE (0x47FFC3), 0x0973
// DOES_SCRIPT_FIRE_EXIST (0x4785C6) fire: a handle that does not resolve is false / ignored.
CMD(ScriptFire) {
    vm.CollectParameters(s, 1);
    FireManager& fires = Fires(vm);
    const std::int32_t fire = fires.IndexOfScriptHandle(I(vm, 0));
    if (command == 0x02D0)
    {
        vm.UpdateCompareFlag(s, fire >= 0 && fires.IsScriptFireExtinguished(fire));
    }
    else if (command == 0x0973)
    {
        vm.UpdateCompareFlag(s, fire >= 0);
    }
    else if (fire >= 0)
    {
        fires.RemoveScriptFire(fire, FiresWorld(vm));
    }
    return R::Continue;
}

// 0x031A REMOVE_ALL_SCRIPT_FIRES (case 0x480DFB), 0x0986 CLEAR_ALL_SCRIPT_FIRE_FLAGS (0x478BB7).
CMD(AllScriptFires) {
    if (command == 0x031A)
    {
        Fires(vm).RemoveAllScriptFires(FiresWorld(vm));
    }
    else
    {
        Fires(vm).ClearAllScriptFireFlags();
    }
    return R::Continue;
}

#undef CMD

} // namespace

bool IsVehicleStopped(float movingSpeed, float timeStep, float oldTimeStep)
{
    const float step = timeStep < oldTimeStep ? timeStep : oldTimeStep;
    return movingSpeed <= 0.01f * step;
}

bool ProcessOnscreenTimer(ScriptVm& vm, const OnscreenTimer::Step& step)
{
    OnscreenTimer& timer = vm.world.oddJobs->timer;
    const OnscreenTimer::Vars vars = TimerVars(vm);
    return timer.Process(vars, step);
}

void RegisterOddJobCommands()
{
    const std::pair<int, CommandHandler> table[] = {
        {0x00A8, CarAction}, {0x00AD, CarSetting}, {0x00AE, CarSetting}, {0x00AF, CarSetting},
        {0x00C2, IsPointOnScreen}, {0x014F, ClearOnscreenTimer}, {0x0151, ClearOnscreenCounter},
        {0x0154, IsCharInZone}, {0x01C1, CarCondition}, {0x01E5, PrintWithNumberNow},
        {0x01E9, GetNumberOfPassengers}, {0x01F4, CarCondition}, {0x01FB, Sqrt}, {0x020B, CarAction},
        {0x0216, CarSetting}, {0x0293, GetControllerMode}, {0x02AA, CarSetting}, {0x02C0, GetClosestCharNode},
        {0x02CF, StartScriptFire}, {0x02D0, ScriptFire}, {0x02D1, ScriptFire}, {0x02DD, GetRandomCharInZone},
        {0x02F8, GetCarForward}, {0x02F9, GetCarForward}, {0x031A, AllScriptFires}, {0x0321, ExplodeCharHead},
        {0x0325, StartEntityFire}, {0x0326, StartEntityFire}, {0x0327, GetRandomCarOfTypeInArea},
        {0x0332, CharFlag}, {0x035F, AddArmourToChar}, {0x036D, PrintWith2NumbersBig},
        {0x0384, PrintStringInStringNow}, {0x038A, IsPointObscuredByAMissionEntity}, {0x0396, FreezeOnscreenTimer},
        {0x03AA, NoOp}, {0x03C0, StoreCarCharIsInNoSave}, {0x03C3, DisplayOnscreenTimerWithString},
        {0x03C4, DisplayOnscreenCounterWithString}, {0x03D3, GetClosestCarNodeWithHeading}, {0x03EB, SmallPrints},
        {0x0428, CarSetting}, {0x0431, PassengerSeat}, {0x0432, PassengerSeat}, {0x0433, CharFlag},
        {0x0449, CharCondition}, {0x046D, GetNumberOfFollowers}, {0x0477, SetCarTempAction}, {0x048B, CarSetting},
        {0x0495, CarCondition}, {0x04AD, CharCondition}, {0x04B9, GetClosestStraightRoad}, {0x04BD, CarSetting},
        {0x04F7, DisplayNthOnscreenCounterWithString}, {0x0509, GetDistance2D}, {0x050A, GetDistance3D},
        {0x055D, PlayerSetting}, {0x055F, PlayerSetting}, {0x056C, IsCharInAnyPoliceVehicle},
        {0x0572, GameSwitch}, {0x0588, CharFlag}, {0x0595, RegisterOddjobMissionPassed}, {0x05DA, TaskFleePoint},
        {0x0602, IsCharInTaxi}, {0x0604, GetHeadingFromVector2D}, {0x0627, RegisterIntStat},
        {0x065D, ViewIntegerVariable}, {0x0663, WriteDebugWithInt}, {0x0665, GetCharModel},
        {0x0681, AttachObjectToCar}, {0x068B, CarAction}, {0x06AD, GroupSetting}, {0x06D0, GameSwitch},
        {0x06EF, IsGroupLeader}, {0x0747, Relationship}, {0x0749, ClearGroupDecisionMakerEventResponse},
        {0x076F, SmallPrints}, {0x07B3, GroupSetting}, {0x07DE, IsModelInCdImage}, {0x07E6, CopyGroupDecisionMaker},
        {0x07E8, Relationship}, {0x07EF, GetCityFromCoords}, {0x07FD, DoesGroupExist}, {0x0843, GetNameOfZone},
        {0x086A, NoOp}, {0x0961, CharFlag}, {0x0973, ScriptFire}, {0x0982, CharFlag}, {0x0986, AllScriptFires},
        {0x09EE, GameSwitch}, {0x0A10, IncrementIntStatNoMessage},
    };
    for (const auto& [command, handler] : table)
    {
        ScriptVm::Register(command, handler);
    }
}

} // namespace sa::scm

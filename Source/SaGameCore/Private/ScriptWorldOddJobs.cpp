// The neutral defaults of ScriptOddJobs (ScriptWorldOddJobs.h): nothing happens, queries answer
// "no", "none" or zero, and each one a command reaches is reported once.
#include "ScriptWorldOddJobs.h"

#include "TheZones.h"

namespace sa::scm {

namespace {
constexpr std::string_view kArea = "OddJobs";
}

ScriptOddJobs::ScriptOddJobs()
{
    ownFires_.Init();
    timer.Init();
    fires = &ownFires_;
    fireWorld = &ownFireWorld_;
}

bool ScriptOddJobs::PointInZone(Vec3 position, std::string_view label)
{
    if (zones == nullptr)
    {
        Unimplemented(kArea, "zones (CTheZones::FindZone)");
        return false;
    }
    return zones->FindZone({position.x, position.y, position.z}, label, ZoneType::Navigation);
}

std::int32_t ScriptOddJobs::FireEntity(std::int32_t handle, bool) { return handle; }

int ScriptOddJobs::GetCharModel(std::int32_t) { Unimplemented(kArea, "GetCharModel"); return 0; }
std::int32_t ScriptOddJobs::GetRandomCharInZone(std::string_view, bool, bool, bool)
{
    Unimplemented(kArea, "GetRandomCharInZone");
    return -1;
}
void ScriptOddJobs::SetChrisCriminal(std::int32_t, bool) { Unimplemented(kArea, "SetChrisCriminal"); }
void ScriptOddJobs::AddArmour(std::int32_t, std::int32_t) { Unimplemented(kArea, "AddArmour"); }
void ScriptOddJobs::IncreasePlayerMaxArmour(int, std::int32_t) { Unimplemented(kArea, "IncreasePlayerMaxArmour"); }
void ScriptOddJobs::SetForceDieInCar(std::int32_t, bool) { Unimplemented(kArea, "SetForceDieInCar"); }

int ScriptOddJobs::GetCarModel(std::int32_t) { Unimplemented(kArea, "GetCarModel"); return -1; }
bool ScriptOddJobs::IsCarStopped(std::int32_t) { Unimplemented(kArea, "IsCarStopped"); return false; }
int ScriptOddJobs::GetNumberOfPassengers(std::int32_t) { Unimplemented(kArea, "GetNumberOfPassengers"); return 0; }
void ScriptOddJobs::SetTaxiLight(std::int32_t, bool) { Unimplemented(kArea, "SetTaxiLight"); }
bool ScriptOddJobs::GetCarAxes(std::int32_t, Vec3&, Vec3&, Vec3&) { Unimplemented(kArea, "GetCarAxes"); return false; }
void ScriptOddJobs::CarWanderRandomly(std::int32_t) { Unimplemented(kArea, "CarWanderRandomly"); }
void ScriptOddJobs::SetCruiseSpeed(std::int32_t, float) { Unimplemented(kArea, "SetCruiseSpeed"); }
void ScriptOddJobs::SetDrivingStyle(std::int32_t, std::uint8_t) { Unimplemented(kArea, "SetDrivingStyle"); }
void ScriptOddJobs::SetAvoidLevelTransitions(std::int32_t, bool) { Unimplemented(kArea, "SetAvoidLevelTransitions"); }
void ScriptOddJobs::SetTempAction(std::int32_t, std::uint8_t, std::uint32_t) { Unimplemented(kArea, "SetTempAction"); }
void ScriptOddJobs::SetRandomRouteSeed(std::int32_t, std::int16_t) { Unimplemented(kArea, "SetRandomRouteSeed"); }
void ScriptOddJobs::MarkAsConvoyCar(std::int32_t, bool) { Unimplemented(kArea, "MarkAsConvoyCar"); }
std::int32_t ScriptOddJobs::GetRandomCarOfTypeInArea(float, float, float, float, int)
{
    Unimplemented(kArea, "GetRandomCarOfTypeInArea");
    return -1;
}
void ScriptOddJobs::SetCarMission(std::int32_t, std::uint8_t) { Unimplemented(kArea, "SetCarMission"); }
void ScriptOddJobs::ExplodeCar(std::int32_t) { Unimplemented(kArea, "ExplodeCar"); }
void ScriptOddJobs::SetOnlyDamagedByPlayer(std::int32_t, bool) { Unimplemented(kArea, "SetOnlyDamagedByPlayer"); }
bool ScriptOddJobs::IsCarOnFire(std::int32_t) { Unimplemented(kArea, "IsCarOnFire"); return false; }
bool ScriptOddJobs::IsPassengerSeatFree(std::int32_t, int) { Unimplemented(kArea, "IsPassengerSeatFree"); return false; }
std::int32_t ScriptOddJobs::GetCharInPassengerSeat(std::int32_t, int)
{
    Unimplemented(kArea, "GetCharInPassengerSeat");
    return -1;
}
void ScriptOddJobs::TaskEveryoneLeaveCar(std::int32_t) { Unimplemented(kArea, "TaskEveryoneLeaveCar"); }

void ScriptOddJobs::ExplodeCharHead(std::int32_t) { Unimplemented(kArea, "ExplodeCharHead"); }
void ScriptOddJobs::SetCharBleeding(std::int32_t, bool) { Unimplemented(kArea, "SetCharBleeding"); }
void ScriptOddJobs::SetLoadCollisionForChar(std::int32_t, bool, bool) { Unimplemented(kArea, "SetLoadCollisionForChar"); }
void ScriptOddJobs::MakePlayerFireProof(int, bool) { Unimplemented(kArea, "MakePlayerFireProof"); }
void ScriptOddJobs::SetCharKeepTask(std::int32_t, bool) { Unimplemented(kArea, "SetCharKeepTask"); }
void ScriptOddJobs::TaskFleePoint(std::int32_t, Vec3, float, int) { Unimplemented(kArea, "TaskFleePoint"); }
bool ScriptOddJobs::IsCharInWater(std::int32_t) { Unimplemented(kArea, "IsCharInWater"); return false; }
bool ScriptOddJobs::IsCharSittingInAnyCar(std::int32_t) { Unimplemented(kArea, "IsCharSittingInAnyCar"); return false; }
void ScriptOddJobs::ClearRelationship(int, int, int) { Unimplemented(kArea, "ClearRelationship"); }
bool ScriptOddJobs::IsRelationshipSet(int, int, int) { Unimplemented(kArea, "IsRelationshipSet"); return false; }

void ScriptOddJobs::AttachObjectToCar(std::int32_t, std::int32_t, Vec3, Vec3) { Unimplemented(kArea, "AttachObjectToCar"); }

float ScriptOddJobs::GetGroundZForCoord(float, float) { Unimplemented(kArea, "GetGroundZForCoord"); return 0.0f; }
bool ScriptOddJobs::IsSphereVisible(Vec3, float) { Unimplemented(kArea, "IsSphereVisible"); return false; }
bool ScriptOddJobs::GetClosestCarNodeWithHeading(Vec3, Vec3&, float&)
{
    Unimplemented(kArea, "GetClosestCarNodeWithHeading");
    return false;
}
bool ScriptOddJobs::GetClosestCharNode(Vec3, Vec3&) { Unimplemented(kArea, "GetClosestCharNode"); return false; }
bool ScriptOddJobs::GetClosestStraightRoad(Vec3, float, float, Vec3&, Vec3&, float&)
{
    Unimplemented(kArea, "GetClosestStraightRoad");
    return false;
}
bool ScriptOddJobs::AnyMissionEntityInCube(Vec3, Vec3) { Unimplemented(kArea, "AnyMissionEntityInCube"); return false; }
bool ScriptOddJobs::IsModelInCdImage(int) { Unimplemented(kArea, "IsModelInCdImage"); return false; }
void ScriptOddJobs::SwitchEmergencyServices(bool) { Unimplemented(kArea, "SwitchEmergencyServices"); }
void ScriptOddJobs::SetAllTaxisHaveNitro(bool) { Unimplemented(kArea, "SetAllTaxisHaveNitro"); }
void ScriptOddJobs::SetGroupDecisionMaker(int, std::int32_t) { Unimplemented(kArea, "SetGroupDecisionMaker"); }
std::int32_t ScriptOddJobs::CopyGroupDecisionMaker(std::int32_t, bool)
{
    Unimplemented(kArea, "CopyGroupDecisionMaker");
    return -1;
}
void ScriptOddJobs::SetNewRecordStat(int, float) { Unimplemented(kArea, "SetNewRecordStat"); }

void ScriptOddJobs::PrintWith2NumbersBig(std::string_view, std::int32_t, std::int32_t, int, int)
{
    Unimplemented(kArea, "PrintWith2NumbersBig");
}
void ScriptOddJobs::PrintWithNumberNow(std::string_view, std::int32_t, int, int, bool)
{
    Unimplemented(kArea, "PrintWithNumberNow");
}
void ScriptOddJobs::PrintStringInStringNow(std::string_view, std::string_view, int, int, bool)
{
    Unimplemented(kArea, "PrintStringInStringNow");
}
void ScriptOddJobs::ClearSmallPrints() { Unimplemented(kArea, "ClearSmallPrints"); }
bool ScriptOddJobs::IsMessageBeingDisplayed() { Unimplemented(kArea, "IsMessageBeingDisplayed"); return false; }
void ScriptOddJobs::ForceBigMessageAndCounter(std::uint8_t) { Unimplemented(kArea, "ForceBigMessageAndCounter"); }

} // namespace sa::scm

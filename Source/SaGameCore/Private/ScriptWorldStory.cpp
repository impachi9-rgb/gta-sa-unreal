// The neutral defaults of ScriptStory (ScriptWorldStory.h): nothing happens, queries answer
// "none", and each one a command reaches is reported once.
#include "ScriptWorldStory.h"

namespace sa::scm {

namespace {
constexpr std::string_view kArea = "Story";
}

void ScriptStory::MakePlayerGroupDisappear(bool) { Unimplemented(kArea, "MakePlayerGroupDisappear"); }
void ScriptStory::SetCanRespray(std::int32_t, bool) { Unimplemented(kArea, "SetCanRespray"); }
void ScriptStory::SetAlwaysCreateSkids(std::int32_t, bool) { Unimplemented(kArea, "SetAlwaysCreateSkids"); }
void ScriptStory::RemoveAllTrains() { Unimplemented(kArea, "RemoveAllTrains"); }
void ScriptStory::SetSenseRange(std::int32_t, float) { Unimplemented(kArea, "SetSenseRange"); }
void ScriptStory::DisableAllPedSpeech(bool) { Unimplemented(kArea, "DisableAllPedSpeech"); }
void ScriptStory::DrawSphere(std::uint32_t, Vec3, float) { Unimplemented(kArea, "DrawSphere"); }
void ScriptStory::SetCharMoney(std::int32_t, std::int16_t) { Unimplemented(kArea, "SetCharMoney"); }
void ScriptStory::SetGroupSequence(int, std::int32_t) { Unimplemented(kArea, "SetGroupSequence"); }
std::int32_t ScriptStory::LoadGroupDecisionMaker(int, std::int32_t, bool)
{
    Unimplemented(kArea, "LoadGroupDecisionMaker");
    return -1;
}
void ScriptStory::SetPoliceIgnorePlayer(int, bool) { Unimplemented(kArea, "SetPoliceIgnorePlayer"); }
void ScriptStory::EnsurePlayerHasDriveByWeapon(int, std::int32_t) { Unimplemented(kArea, "EnsurePlayerHasDriveByWeapon"); }
float ScriptStory::GetCharHeadingRadians(std::int32_t)
{
    Unimplemented(kArea, "GetCharHeadingRadians");
    return 0.0f;
}
void ScriptStory::ApplyBrakesToPlayersCar(int, bool) { Unimplemented(kArea, "ApplyBrakesToPlayersCar"); }
bool ScriptStory::IsCharOnScreen(std::int32_t)
{
    Unimplemented(kArea, "IsCharOnScreen");
    return false;
}
bool ScriptStory::HasCharSpottedChar(std::int32_t, std::int32_t)
{
    Unimplemented(kArea, "HasCharSpottedChar");
    return false;
}
bool ScriptStory::HasCarBeenDamagedByChar(std::int32_t, std::int32_t)
{
    Unimplemented(kArea, "HasCarBeenDamagedByChar");
    return false;
}
void ScriptStory::TaskPause(std::int32_t, std::int32_t) { Unimplemented(kArea, "TaskPause"); }
void ScriptStory::SetFollowNodeThresholdDistance(std::int32_t, float) { Unimplemented(kArea, "SetFollowNodeThresholdDistance"); }
void ScriptStory::TaskAimGunAtCoord(std::int32_t, Vec3, std::int32_t) { Unimplemented(kArea, "TaskAimGunAtCoord"); }
void ScriptStory::TaskWarpIntoCarAsPassenger(std::int32_t, std::int32_t, int) { Unimplemented(kArea, "TaskWarpIntoCarAsPassenger"); }
void ScriptStory::SetKindaStayInSamePlace(std::int32_t, bool) { Unimplemented(kArea, "SetKindaStayInSamePlace"); }
void ScriptStory::SwitchRoadsBackToOriginal(Vec3, Vec3) { Unimplemented(kArea, "SwitchRoadsBackToOriginal"); }
void ScriptStory::SetUpSkip(Vec3, float, bool, std::int32_t, bool) { Unimplemented(kArea, "SetUpSkip"); }
bool ScriptStory::IsSkipWaitingForScriptToFadeIn()
{
    Unimplemented(kArea, "IsSkipWaitingForScriptToFadeIn");
    return false;
}
void ScriptStory::IgnoreHeightDifferenceFollowingNodes(std::int32_t, bool) { Unimplemented(kArea, "IgnoreHeightDifferenceFollowingNodes"); }
float ScriptStory::GetCarHeadingRadians(std::int32_t)
{
    Unimplemented(kArea, "GetCarHeadingRadians");
    return 0.0f;
}
void ScriptStory::PrintWithNumber(std::string_view, std::int32_t, int, int, bool) { Unimplemented(kArea, "PrintWithNumber"); }
void ScriptStory::OpenGarage(std::string_view) { Unimplemented(kArea, "OpenGarage"); }
void ScriptStory::CloseGarage(std::string_view) { Unimplemented(kArea, "CloseGarage"); }
bool ScriptStory::IsGarageClosed(std::string_view)
{
    Unimplemented(kArea, "IsGarageClosed");
    return false;
}
void ScriptStory::SwitchCarSiren(std::int32_t, bool) { Unimplemented(kArea, "SwitchCarSiren"); }
bool ScriptStory::IsObjectInWater(std::int32_t)
{
    Unimplemented(kArea, "IsObjectInWater");
    return false;
}
void ScriptStory::TaskShakeFist(std::int32_t) { Unimplemented(kArea, "TaskShakeFist"); }
void ScriptStory::TaskScratchHead(std::int32_t) { Unimplemented(kArea, "TaskScratchHead"); }
void ScriptStory::TaskGotoChar(std::int32_t, std::int32_t, std::int32_t, float) { Unimplemented(kArea, "TaskGotoChar"); }
void ScriptStory::TaskAimGunAtChar(std::int32_t, std::int32_t, std::int32_t) { Unimplemented(kArea, "TaskAimGunAtChar"); }
bool ScriptStory::IsCharHoldingObject(std::int32_t, std::int32_t)
{
    Unimplemented(kArea, "IsCharHoldingObject");
    return false;
}
void ScriptStory::TaskDrivePointRouteAdvanced(std::int32_t, std::int32_t, float, std::int32_t, std::int32_t, std::int32_t)
{
    Unimplemented(kArea, "TaskDrivePointRouteAdvanced");
}
float ScriptStory::GetSoundLevelAtCoords(std::int32_t, Vec3)
{
    Unimplemented(kArea, "GetSoundLevelAtCoords");
    return 0.0f;
}
void ScriptStory::SetObjectAsStealable(std::int32_t, bool) { Unimplemented(kArea, "SetObjectAsStealable"); }
void ScriptStory::SetCharCoordinatesNoOffset(std::int32_t, Vec3) { Unimplemented(kArea, "SetCharCoordinatesNoOffset"); }
void ScriptStory::SetPlayerGroupToFollowNever(int, bool) { Unimplemented(kArea, "SetPlayerGroupToFollowNever"); }

} // namespace sa::scm

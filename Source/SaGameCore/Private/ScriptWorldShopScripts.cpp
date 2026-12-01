// Neutral defaults of ScriptWorldShopScripts.h (each reports itself once).
#include "ScriptWorldShopScripts.h"

namespace sa::scm {

std::int32_t ScriptShopScripts::GetMoney(int) {
    Unimplemented("ShopScripts", "GetMoney");
    return 0;
}

std::int32_t ScriptShopScripts::GetMaxArmour(int) {
    Unimplemented("ShopScripts", "GetMaxArmour");
    return 0;
}

bool ScriptShopScripts::IsTargettingChar(int, std::int32_t) {
    Unimplemented("ShopScripts", "IsTargettingChar");
    return false;
}

bool ScriptShopScripts::IsUsingJetpack(int) {
    Unimplemented("ShopScripts", "IsUsingJetpack");
    return false;
}

void ScriptShopScripts::SetEnterCarButton(int, bool) {
    Unimplemented("ShopScripts", "SetEnterCarButton");
}

void ScriptShopScripts::SetDuckButton(int, bool) {
    Unimplemented("ShopScripts", "SetDuckButton");
}

void ScriptShopScripts::SetCycleWeaponButton(int, bool) {
    Unimplemented("ShopScripts", "SetCycleWeaponButton");
}

void ScriptShopScripts::ShakePad(int, std::uint16_t, std::uint8_t) {
    Unimplemented("ShopScripts", "ShakePad");
}

ScriptShopScripts::Sticks ScriptShopScripts::GetAnalogueSticks(int) {
    Unimplemented("ShopScripts", "GetAnalogueSticks");
    return {};
}

float ScriptShopScripts::GetArmour(std::int32_t) {
    Unimplemented("ShopScripts", "GetArmour");
    return 0.0f;
}

bool ScriptShopScripts::IsShooting(std::int32_t) {
    Unimplemented("ShopScripts", "IsShooting");
    return false;
}

// A ped nothing has hurt: CPed::CPed (0x5E83F2) sets m_nLastWeaponDamage (+0x760) to -1. The
// default was 0 (unarmed), which HAS_CHAR_BEEN_DAMAGED_BY_WEAPON 57 took for a hit, so ammu.scm's
// salesman turned on the player at once (bug 205).
int ScriptShopScripts::GetLastWeaponDamage(std::int32_t) {
    Unimplemented("ShopScripts", "GetLastWeaponDamage");
    return -1;
}

ScriptShopScripts::WeaponInSlot ScriptShopScripts::GetWeaponInSlot(std::int32_t, int) {
    Unimplemented("ShopScripts", "GetWeaponInSlot");
    return {};
}

void ScriptShopScripts::DetachFromCar(std::int32_t) {
    Unimplemented("ShopScripts", "DetachFromCar");
}

void ScriptShopScripts::SetUsesCollision(std::int32_t, bool) {
    Unimplemented("ShopScripts", "SetUsesCollision");
}

void ScriptShopScripts::SetCoordinatesDontWarpGang(std::int32_t, Vec3, bool) {
    Unimplemented("ShopScripts", "SetCoordinatesDontWarpGang");
}

std::int16_t ScriptShopScripts::SayContext(std::int32_t, std::uint16_t, std::uint8_t, std::uint8_t, std::uint8_t) {
    Unimplemented("ShopScripts", "SayContext");
    return 0;
}

void ScriptShopScripts::SetAnimSpeed(std::int32_t, std::string_view, float) {
    Unimplemented("ShopScripts", "SetAnimSpeed");
}

void ScriptShopScripts::SetAnimPlayingFlag(std::int32_t, std::string_view, bool) {
    Unimplemented("ShopScripts", "SetAnimPlayingFlag");
}

void ScriptShopScripts::SetAnimProgress(std::int32_t, std::string_view, float) {
    Unimplemented("ShopScripts", "SetAnimProgress");
}

void ScriptShopScripts::AttachToObject(std::int32_t, std::int32_t, Vec3, int, float, int) {
    Unimplemented("ShopScripts", "AttachToObject");
}

void ScriptShopScripts::TaskHandsUp(std::int32_t, std::int32_t) {
    Unimplemented("ShopScripts", "TaskHandsUp");
}

void ScriptShopScripts::TaskStayInSamePlace(std::int32_t, bool) {
    Unimplemented("ShopScripts", "TaskStayInSamePlace");
}

void ScriptShopScripts::TaskSlideToCoordAndPlayAnim(std::int32_t, Vec3, float, float, std::string_view, std::string_view, float, bool, bool, bool, bool, std::int32_t) {
    Unimplemented("ShopScripts", "TaskSlideToCoordAndPlayAnim");
}

void ScriptShopScripts::TaskPickUpSecondObject(std::int32_t, std::int32_t, Vec3, int, int, std::string_view, std::string_view, int) {
    Unimplemented("ShopScripts", "TaskPickUpSecondObject");
}

void ScriptShopScripts::DropSecondObject(std::int32_t, bool) {
    Unimplemented("ShopScripts", "DropSecondObject");
}

void ScriptShopScripts::TaskPlayAnimSecondary(std::int32_t, std::string_view, std::string_view, float, bool, bool, bool, bool, std::int32_t) {
    Unimplemented("ShopScripts", "TaskPlayAnimSecondary");
}

void ScriptShopScripts::SetUsesCollisionClosestObjectOfType(Vec3, float, int, bool, std::int32_t) {
    Unimplemented("ShopScripts", "SetUsesCollisionClosestObjectOfType");
}

void ScriptShopScripts::MarkObjectAsNoLongerNeeded(std::int32_t) {
    Unimplemented("ShopScripts", "MarkObjectAsNoLongerNeeded");
}

void ScriptShopScripts::SetObjectCollision(std::int32_t, bool) {
    Unimplemented("ShopScripts", "SetObjectCollision");
}

std::int32_t ScriptShopScripts::GetObjectModel(std::int32_t) {
    Unimplemented("ShopScripts", "GetObjectModel");
    return 0;
}

bool ScriptShopScripts::PlayObjectAnim(std::int32_t, std::string_view, std::string_view, float, bool, bool) {
    Unimplemented("ShopScripts", "PlayObjectAnim");
    return false;
}

void ScriptShopScripts::SetObjectAnimSpeed(std::int32_t, std::string_view, float) {
    Unimplemented("ShopScripts", "SetObjectAnimSpeed");
}

bool ScriptShopScripts::IsObjectPlayingAnim(std::int32_t, std::string_view) {
    Unimplemented("ShopScripts", "IsObjectPlayingAnim");
    return false;
}

float ScriptShopScripts::GetObjectAnimCurrentTime(std::int32_t, std::string_view) {
    Unimplemented("ShopScripts", "GetObjectAnimCurrentTime");
    return 0.0f;
}

void ScriptShopScripts::DetachObject(std::int32_t, Vec3, bool) {
    Unimplemented("ShopScripts", "DetachObject");
}

void ScriptShopScripts::DisplayRadar(bool) {
    Unimplemented("ShopScripts", "DisplayRadar");
}

void ScriptShopScripts::ClearOnscreenCounter(std::uint16_t) {
    Unimplemented("ShopScripts", "ClearOnscreenCounter");
}

void ScriptShopScripts::AddOnscreenCounterWithString(std::uint16_t, std::uint16_t, std::string_view, std::int32_t) {
    Unimplemented("ShopScripts", "AddOnscreenCounterWithString");
}

void ScriptShopScripts::PointCameraAtChar(std::int32_t, std::uint16_t, std::uint16_t) {
    Unimplemented("ShopScripts", "PointCameraAtChar");
}

void ScriptShopScripts::KillFxSystem(std::int32_t) {
    Unimplemented("ShopScripts", "KillFxSystem");
}

bool ScriptShopScripts::GetModelDimensions(int, Vec3&, Vec3&) {
    Unimplemented("ShopScripts", "GetModelDimensions");
    return false;
}

void ScriptShopScripts::GetCurrentDate(std::int32_t&, std::int32_t&) {
    Unimplemented("ShopScripts", "GetCurrentDate");
}

bool ScriptShopScripts::HasLanguageChanged() {
    Unimplemented("ShopScripts", "HasLanguageChanged");
    return false;
}

}

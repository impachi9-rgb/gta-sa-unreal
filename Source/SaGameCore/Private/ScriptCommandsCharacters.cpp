// Commands the running game reaches once the player is playing (main.scm's threads up to the
// INTRO mission): player and ped queries, script text, pickups, cutscene loading and the
// VM-only bit and timer commands. Parameter layouts as in gta_sa.exe 1.0 US.
#include "ScriptCommandHelpers.h"

#include <bit>
#include <cmath>
#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

// 0x00A3 IS_CHAR_IN_AREA_2D ped x1 y1 x2 y2 highlight (C6).
CMD(IsCharInArea2D) {
    vm.CollectParameters(s, 6);
    vm.UpdateCompareFlag(s, vm.world.peds->IsInArea2D(I(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3), F(vm, 4), I(vm, 5) != 0));
    return R::Continue;
}

// 0x00DD IS_CHAR_IN_MODEL ped model (C2).
CMD(IsCharInModel) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, vm.world.peds->IsInModel(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x00DF IS_CHAR_IN_ANY_CAR, 0x04A7 ..._BOAT, 0x04C8 ..._FLYING_VEHICLE, 0x09AE ..._TRAIN ped (C1).
CMD(IsCharInVehicleKind) {
    vm.CollectParameters(s, 1);
    const int kind = command == 0x00DF ? 0 : command == 0x04A7 ? 1 : command == 0x04C8 ? 2 : 3;
    vm.UpdateCompareFlag(s, vm.world.peds->IsInVehicleKind(I(vm, 0), kind));
    return R::Continue;
}

// LOCATE_CHAR_* (CRunningScript::LocateCharCommand 0x486D80): 2D ped x y rx ry highlight (C6)
// for 0x00EC..0x00F1, 3D ped x y z rx ry rz highlight (C8) for 0x00FE..0x0103; any means, on
// foot, in a car, then the same three while stopped.
CMD(LocateChar) {
    const bool threeD = command >= 0x00FE;
    vm.CollectParameters(s, threeD ? 8 : 6);
    const int mode = command - (threeD ? 0x00FE : 0x00EC);
    const Vec3 at = threeD ? V3(vm, 1) : Vec3{F(vm, 1), F(vm, 2), 0.0f};
    const Vec3 radius = threeD ? V3(vm, 4) : Vec3{F(vm, 3), F(vm, 4), 0.0f};
    const bool highlight = I(vm, threeD ? 7 : 5) != 0;
    vm.UpdateCompareFlag(s, vm.world.peds->Locate(I(vm, 0), at, radius, threeD, mode, highlight));
    return R::Continue;
}

// 0x01B4 SET_PLAYER_CONTROL player on (C2).
CMD(SetPlayerControl) {
    vm.CollectParameters(s, 2);
    vm.world.players->SetPlayerControl(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x01B6 FORCE_WEATHER_NOW weather (C1); 0x01B7 RELEASE_WEATHER.
CMD(ForceWeatherNow) {
    vm.CollectParameters(s, 1);
    vm.world.game->ForceWeatherNow(I(vm, 0));
    return R::Continue;
}

CMD(ReleaseWeather) {
    vm.world.game->ReleaseWeather();
    return R::Continue;
}

// 0x01BD GET_GAME_TIMER -> CTimer::m_snTimeInMilliseconds (S1, case 0x47D69E).
CMD(GetGameTimer) {
    Store(vm, s, {static_cast<std::int32_t>(vm.Host().timeInMilliseconds())});
    return R::Continue;
}

// 0x0214 HAS_PICKUP_BEEN_COLLECTED pickup (C1); 0x0215 REMOVE_PICKUP pickup (C1).
CMD(HasPickupBeenCollected) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.game->HasPickupBeenCollected(I(vm, 0)));
    return R::Continue;
}

CMD(RemovePickup) {
    vm.CollectParameters(s, 1);
    vm.world.game->RemovePickup(I(vm, 0));
    return R::Continue;
}

// 0x02E4 LOAD_CUTSCENE name (T); 0x06B9 HAS_CUTSCENE_LOADED.
CMD(LoadCutscene) {
    vm.world.cutscenes->Load(Label(vm, s));
    return R::Continue;
}

CMD(HasCutsceneLoaded) {
    vm.UpdateCompareFlag(s, vm.world.cutscenes->HasLoaded());
    return R::Continue;
}

// 0x03B0 IS_GARAGE_OPEN name (T).
CMD(IsGarageOpen) {
    vm.UpdateCompareFlag(s, vm.world.game->IsGarageOpen(Label(vm, s)));
    return R::Continue;
}

// 0x03CA DOES_OBJECT_EXIST object (C1).
CMD(DoesObjectExist) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.objects->Exists(I(vm, 0)));
    return R::Continue;
}

// 0x03EE CAN_PLAYER_START_MISSION player (C1); 0x09E7 IS_PLAYER_CONTROL_ON player (C1).
CMD(PlayerQuery) {
    vm.CollectParameters(s, 1);
    const bool result = command == 0x03EE ? vm.world.players->CanPlayerStartMission(I(vm, 0))
                                          : vm.world.players->IsPlayerControlOn(I(vm, 0));
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// 0x03F0 USE_TEXT_COMMANDS flag (C1, case 0x48961B): UseTextCommands = (flag != 0) + 1.
CMD(UseTextCommands) {
    vm.CollectParameters(s, 1);
    vm.useTextCommands = static_cast<std::uint8_t>((I(vm, 0) != 0 ? 1 : 0) + 1);
    return R::Continue;
}

// 0x0445 ARE_ANY_CAR_CHEATS_ACTIVATED.
CMD(AreAnyCarCheatsActivated) {
    vm.UpdateCompareFlag(s, vm.world.game->AreAnyCarCheatsActivated());
    return R::Continue;
}

// 0x0491 HAS_CHAR_GOT_WEAPON ped weapon (C2).
CMD(HasCharGotWeapon) {
    vm.CollectParameters(s, 2);
    vm.UpdateCompareFlag(s, vm.world.peds->HasGotWeapon(I(vm, 0), I(vm, 1)));
    return R::Continue;
}

// 0x04A3 IS_INT_VAR_EQUAL_TO_CONSTANT, 0x04A4 IS_INT_LVAR_EQUAL_TO_CONSTANT var value (V C1,
// case 0x48B0DC).
CMD(IsIntVarEqualToConstant) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.GetInt(var) == I(vm, 0));
    return R::Continue;
}

// 0x04BB SET_AREA_VISIBLE area (C1); 0x077E GET_AREA_VISIBLE -> area (S1).
CMD(SetAreaVisible) {
    vm.CollectParameters(s, 1);
    vm.world.game->SetAreaVisible(I(vm, 0));
    return R::Continue;
}

CMD(GetAreaVisible) {
    Store(vm, s, {vm.world.game->GetAreaVisible()});
    return R::Continue;
}

// 0x054C LOAD_MISSION_TEXT table (T).
CMD(LoadMissionText) {
    vm.world.text->LoadMissionText(Label(vm, s));
    return R::Continue;
}

// 0x070D BUILD_PLAYER_MODEL player (C1); 0x0793 STORE_CLOTHES_STATE; 0x087B
// GIVE_PLAYER_CLOTHES_OUTSIDE_SHOP player texture model bodyPart (C1 T T C1).
CMD(BuildPlayerModel) {
    vm.CollectParameters(s, 1);
    vm.world.players->BuildPlayerModel(I(vm, 0));
    return R::Continue;
}

CMD(StoreClothesState) {
    vm.world.players->StoreClothesState();
    return R::Continue;
}

CMD(GivePlayerClothesOutsideShop) {
    vm.CollectParameters(s, 1);
    const std::int32_t player = I(vm, 0);
    const std::string texture = Label(vm, s);
    const std::string model = Label(vm, s);
    vm.CollectParameters(s, 1);
    vm.world.players->GivePlayerClothesOutsideShop(player, texture, model, I(vm, 0));
    return R::Continue;
}

// 0x075C DOES_BLIP_EXIST blip (C1).
CMD(DoesBlipExist) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.game->DoesBlipExist(I(vm, 0)));
    return R::Continue;
}

// 0x07D0 GET_CURRENT_DAY_OF_WEEK (S1); 0x09FB GET_CURRENT_LANGUAGE (S1).
CMD(GetGameValue) {
    Store(vm, s, {command == 0x07D0 ? vm.world.game->GetCurrentDayOfWeek() : vm.world.game->GetCurrentLanguage()});
    return R::Continue;
}

// 0x0842 GET_CITY_PLAYER_IS_IN player -> level (C1 S1, case 0x470EB4): the player is read but
// the value is the current level (0xBA6718).
CMD(GetCityPlayerIsIn) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.game->GetCurrentLevel()});
    return R::Continue;
}

// 0x08B5 IS_GLOBAL_VAR_BIT_SET_VAR value bit (C2, the case of 0x08B4).
CMD(IsBitSetVar) {
    vm.CollectParameters(s, 2);
    const auto mask = 1u << (static_cast<std::uint32_t>(I(vm, 1)) & 31u);
    vm.UpdateCompareFlag(s, (static_cast<std::uint32_t>(I(vm, 0)) & mask) != 0);
    return R::Continue;
}

// 0x08C0 CLEAR_GLOBAL_VAR_BIT_CONST, 0x08C1 CLEAR_GLOBAL_VAR_BIT_VAR var bit (V C1, case 0x4752CC).
CMD(ClearBit) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    vm.CollectParameters(s, 1);
    const auto mask = 1u << (static_cast<std::uint32_t>(I(vm, 0)) & 31u);
    vm.SetInt(var, static_cast<std::int32_t>(static_cast<std::uint32_t>(vm.GetInt(var)) & ~mask));
    return R::Continue;
}

// 0x04B5 IS_INT_LVAR_GREATER_OR_EQUAL_TO_CONSTANT var value (V C1, case 0x48B6D0): signed.
CMD(IsIntVarGreaterOrEqualToConstant) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.GetInt(var) >= I(vm, 0));
    return R::Continue;
}

// 0x07D6 IS_INT_LVAR_EQUAL_TO_INT_VAR var var (V V, case 0x472510).
CMD(IsIntVarEqualToIntVar) {
    const VarRef first = vm.GetPointerToScriptVariable(s);
    const VarRef second = vm.GetPointerToScriptVariable(s);
    vm.UpdateCompareFlag(s, vm.GetInt(second) == vm.GetInt(first));
    return R::Continue;
}

// An x87 result with precision control at 24 bits: the mantissa rounded to nearest even at 24
// bits, the exponent kept in the extended range (no overflow to infinity before the store).
double RoundX87Single(double value) {
    if (!std::isfinite(value) || value == 0.0) {
        return value;
    }
    int exponent = 0;
    const double mantissa = std::frexp(value, &exponent);
    return std::ldexp(std::nearbyint(std::ldexp(mantissa, 24)), exponent - 24);
}

// 0x0208 GENERATE_RANDOM_FLOAT_IN_RANGE min max -> value (C2 S1, case 0x47E385):
// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90): rand() * 3.0518509e-5 (the float at
// 0x858C7C) * (max - min) + min, each x87 step rounded to single precision, then stored. The
// operands are floats, so each exact double result rounded once is the x87 value.
CMD(GenerateRandomFloatInRange) {
    vm.CollectParameters(s, 2);
    const double min = F(vm, 0);
    const double max = F(vm, 1);
    const double unit = RoundX87Single(static_cast<double>(vm.Host().random()) *
        static_cast<double>(std::bit_cast<float>(0x38000100u)));
    const double range = RoundX87Single(max - min);
    const double value = RoundX87Single(RoundX87Single(unit * range) + min);
    Store(vm, s, {Bits(static_cast<float>(value))});
    return R::Continue;
}

// 0x0209 GENERATE_RANDOM_INT_IN_RANGE min max -> value (C2 S1, case 0x47E3C8):
// CGeneral::GetRandomNumberInRange(int, int) (0x407180): (rand() & 0xFFFF) * 2^-15 times the
// integer max - min (FIMUL, rounded to single precision), truncated by _ftol2, whose low 32
// bits are added to min. The product is exact in 64 bits, so one rounding is the x87 result.
CMD(GenerateRandomIntInRange) {
    vm.CollectParameters(s, 2);
    const auto min = static_cast<std::uint32_t>(I(vm, 0));
    const auto max = static_cast<std::uint32_t>(I(vm, 1));
    const auto r = static_cast<std::int64_t>(vm.Host().random() & 0xFFFF);
    const auto range = static_cast<std::int32_t>(max - min);
    const double product = RoundX87Single(static_cast<double>(r * range) / 32768.0);
    const auto truncated = static_cast<std::uint32_t>(static_cast<std::int64_t>(product));
    Store(vm, s, {static_cast<std::int32_t>(truncated + min)});
    return R::Continue;
}

// 0x090F MARK_STREAMED_SCRIPT_AS_NO_LONGER_NEEDED index (C1).
CMD(MarkStreamedScriptAsNoLongerNeeded) {
    vm.CollectParameters(s, 1);
    vm.world.game->MarkStreamedScriptAsNoLongerNeeded(I(vm, 0));
    return R::Continue;
}

// 0x09E8 GET_CHAR_AREA_VISIBLE ped -> area (C1 S1).
CMD(GetCharAreaVisible) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.peds->GetAreaVisible(I(vm, 0))});
    return R::Continue;
}

#undef CMD

}

void RegisterCharacterCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x00A3, IsCharInArea2D}, {0x00DD, IsCharInModel}, {0x00DF, IsCharInVehicleKind},
        {0x00EC, LocateChar}, {0x00ED, LocateChar}, {0x00EE, LocateChar}, {0x00EF, LocateChar},
        {0x00F0, LocateChar}, {0x00F1, LocateChar}, {0x00FE, LocateChar}, {0x0101, LocateChar},
        {0x0102, LocateChar}, {0x0103, LocateChar},
        {0x00FF, LocateChar}, {0x0100, LocateChar}, {0x01B4, SetPlayerControl}, {0x01B6, ForceWeatherNow},
        {0x01B7, ReleaseWeather}, {0x01BD, GetGameTimer}, {0x0214, HasPickupBeenCollected},
        {0x0215, RemovePickup}, {0x02E4, LoadCutscene}, 
        {0x03B0, IsGarageOpen}, {0x03CA, DoesObjectExist}, {0x03EE, PlayerQuery},
        {0x03F0, UseTextCommands}, {0x0445, AreAnyCarCheatsActivated}, {0x0491, HasCharGotWeapon},
        {0x04A3, IsIntVarEqualToConstant}, {0x04A4, IsIntVarEqualToConstant},
        {0x04B5, IsIntVarGreaterOrEqualToConstant}, {0x07D6, IsIntVarEqualToIntVar}, {0x0208, GenerateRandomFloatInRange},
        {0x0209, GenerateRandomIntInRange}, {0x08C1, ClearBit}, {0x04A7, IsCharInVehicleKind}, {0x04BB, SetAreaVisible},
        {0x04C8, IsCharInVehicleKind}, {0x054C, LoadMissionText},
        {0x06B9, HasCutsceneLoaded}, {0x070D, BuildPlayerModel}, {0x075C, DoesBlipExist},
        {0x077E, GetAreaVisible}, {0x0793, StoreClothesState}, {0x07D0, GetGameValue},
        {0x0842, GetCityPlayerIsIn}, {0x087B, GivePlayerClothesOutsideShop}, {0x08B5, IsBitSetVar},
        {0x08C0, ClearBit}, {0x090F, MarkStreamedScriptAsNoLongerNeeded}, {0x09AE, IsCharInVehicleKind},
        {0x09E7, PlayerQuery}, {0x09E8, GetCharAreaVisible}, {0x09FB, GetGameValue},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

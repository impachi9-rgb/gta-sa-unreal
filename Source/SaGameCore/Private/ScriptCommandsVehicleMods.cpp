// The vehicle mod commands of the mod garage scripts and the missions: available upgrades, mod
// types, adding and removing upgrades, their streaming, paint jobs, hydraulics and nitro, and the
// stored mod state of the player's car. Each case reads its parameters as gta_sa.exe 1.0 US does
// (case addresses from tools/scm_exe_commands.py; the sources are gtasa-pc-matching's
// script9/11/12/13.cpp); the world calls are ScriptVehicleMods' (ScriptWorldVehicleMods.h).
// 0x0720..0x0722 (the wheel upgrade classes) are empty cases in 1.0 that read no parameters, so
// they are not registered. docs/notes/garages.ru.md.
#include "ScriptCommandHelpers.h"
#include "ScriptWorldVehicleMods.h"
#include "VehicleUpgrades.h"

namespace sa::scm {

std::int32_t ScriptVehicleMods::GetAvailableVehicleMod(std::int32_t, std::int32_t) {
    Unimplemented("VehicleMods", "GetAvailableVehicleMod");
    return -1;
}
std::uint16_t ScriptVehicleMods::UpgradeModelFlags(std::int32_t) {
    Unimplemented("VehicleMods", "UpgradeModelFlags");
    return 0;
}
std::int32_t ScriptVehicleMods::AddVehicleUpgrade(std::int32_t, std::int32_t) {
    Unimplemented("VehicleMods", "AddVehicleUpgrade");
    return -1;
}
void ScriptVehicleMods::RemoveVehicleUpgrade(std::int32_t, std::int32_t) { Unimplemented("VehicleMods", "RemoveVehicleUpgrade"); }
void ScriptVehicleMods::RequestVehicleUpgrade(std::int32_t) { Unimplemented("VehicleMods", "RequestVehicleUpgrade"); }
bool ScriptVehicleMods::HasVehicleUpgradeLoaded(std::int32_t) {
    Unimplemented("VehicleMods", "HasVehicleUpgradeLoaded");
    return false;
}
void ScriptVehicleMods::SetMissionDoesntRequireModel(std::int32_t) {}
std::int32_t ScriptVehicleMods::FindOtherUpgrade(std::int32_t) {
    Unimplemented("VehicleMods", "FindOtherUpgrade");
    return -1;
}
std::int32_t ScriptVehicleMods::GetNumRemaps(std::int32_t) {
    Unimplemented("VehicleMods", "GetNumRemaps (paint jobs)");
    return 0;
}
void ScriptVehicleMods::SetRemap(std::int32_t, std::int32_t) { Unimplemented("VehicleMods", "SetRemap (paint jobs)"); }
std::int32_t ScriptVehicleMods::GetRemapIndex(std::int32_t) {
    Unimplemented("VehicleMods", "GetRemapIndex (paint jobs)");
    return -1;
}
bool ScriptVehicleMods::HasHydraulics(std::int32_t) {
    Unimplemented("VehicleMods", "HasHydraulics");
    return false;
}
void ScriptVehicleMods::StoreVehicleMods() { Unimplemented("VehicleMods", "StoreVehicleMods"); }
void ScriptVehicleMods::RestoreVehicleMods() { Unimplemented("VehicleMods", "RestoreVehicleMods"); }
std::int32_t ScriptVehicleMods::GetCurrentCarMod(std::int32_t, std::int32_t) {
    Unimplemented("VehicleMods", "GetCurrentCarMod");
    return -1;
}
void ScriptVehicleMods::NitrousControl(std::int32_t, std::int8_t) { Unimplemented("VehicleMods", "NitrousControl"); }
void ScriptVehicleMods::ResetHydraulics(std::int32_t) { Unimplemented("VehicleMods", "ResetHydraulics"); }

namespace {

using namespace commands;
#define CMD SCM_COMMAND

ScriptVehicleMods& World(ScriptVm& vm) { return *vm.world.vehicleMods; }

// 0x06E5 GET_AVAILABLE_VEHICLE_MOD car index -> model (C2 S1, case 0x498340).
CMD(GetAvailableVehicleMod) {
    vm.CollectParameters(s, 2);
    Store(vm, s, {World(vm).GetAvailableVehicleMod(I(vm, 0), I(vm, 1))});
    return R::Continue;
}

// 0x06E6 GET_VEHICLE_MOD_TYPE model -> slot (C1 S1, case 0x498388): a negative model names
// UsedObjectArray[-model]; the slot from the model's upgrade flags, or the parameter left as it
// was (the model as given) for a type no case names.
CMD(GetVehicleModType) {
    vm.CollectParameters(s, 1);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    vm.scriptParams[0] = upgrades::ScriptModType(World(vm).UpgradeModelFlags(model), I(vm, 0));
    vm.StoreParameters(s, 1);
    return R::Continue;
}

// 0x06E7 ADD_VEHICLE_MOD car model -> replaced (C2 S1, case 0x4985A6).
CMD(AddVehicleMod) {
    vm.CollectParameters(s, 2);
    const std::int32_t car = I(vm, 0);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 1));
    Store(vm, s, {World(vm).AddVehicleUpgrade(car, model)});
    return R::Continue;
}

// 0x06E8 REMOVE_VEHICLE_MOD car model (C2, case 0x4985E4).
CMD(RemoveVehicleMod) {
    vm.CollectParameters(s, 2);
    World(vm).RemoveVehicleUpgrade(I(vm, 0), vm.ModelFromParam(s, I(vm, 1)));
    return R::Continue;
}

// 0x06E9 REQUEST_VEHICLE_MOD model (C1, case 0x498624): RequestVehicleUpgrade(model,
// MISSION_REQUIRED | FORCE_LOAD).
CMD(RequestVehicleMod) {
    vm.CollectParameters(s, 1);
    World(vm).RequestVehicleUpgrade(vm.ModelFromParam(s, I(vm, 0)));
    return R::Continue;
}

// 0x06EA HAS_VEHICLE_MOD_LOADED model (C1, case 0x498654).
CMD(HasVehicleModLoaded) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, World(vm).HasVehicleUpgradeLoaded(vm.ModelFromParam(s, I(vm, 0))));
    return R::Continue;
}

// 0x06EB MARK_VEHICLE_MOD_AS_NO_LONGER_NEEDED model (C1, case 0x49868D): the model, then its
// linked upgrade when it has one.
CMD(MarkVehicleModAsNoLongerNeeded) {
    vm.CollectParameters(s, 1);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    World(vm).SetMissionDoesntRequireModel(model);
    const std::int32_t other = World(vm).FindOtherUpgrade(model);
    if (other != -1) {
        World(vm).SetMissionDoesntRequireModel(other);
    }
    return R::Continue;
}

// 0x06EC GET_NUM_AVAILABLE_PAINTJOBS car -> count (C1 S1, case 0x4986DC).
CMD(GetNumAvailablePaintjobs) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {World(vm).GetNumRemaps(I(vm, 0))});
    return R::Continue;
}

// 0x06ED GIVE_VEHICLE_PAINTJOB car remap (C2, case 0x49870C).
CMD(GiveVehiclePaintjob) {
    vm.CollectParameters(s, 2);
    World(vm).SetRemap(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0988 GET_CURRENT_VEHICLE_PAINTJOB car -> remap (C1 S1, case 0x478C1C).
CMD(GetCurrentVehiclePaintjob) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {World(vm).GetRemapIndex(I(vm, 0))});
    return R::Continue;
}

// 0x07FF SET_CAR_HYDRAULICS car on (C2, case 0x4732B1): AddVehicleUpgrade(MI_HYDRAULICS) or
// RemoveVehicleUpgrade(MI_HYDRAULICS).
CMD(SetCarHydraulics) {
    vm.CollectParameters(s, 2);
    const std::int32_t hydraulics = upgrades::UpgradeModels{}.hydraulics;
    if (I(vm, 1) != 0) {
        World(vm).AddVehicleUpgrade(I(vm, 0), hydraulics);
    } else {
        World(vm).RemoveVehicleUpgrade(I(vm, 0), hydraulics);
    }
    return R::Continue;
}

// 0x0803 DOES_CAR_HAVE_HYDRAULICS car (C1, case 0x473350).
CMD(DoesCarHaveHydraulics) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, World(vm).HasHydraulics(I(vm, 0)));
    return R::Continue;
}

// 0x096B STORE_CAR_MOD_STATE (case 0x4782FD) and 0x096C RESTORE_CAR_MOD_STATE (case 0x478309):
// no parameters.
CMD(StoreCarModState) {
    World(vm).StoreVehicleMods();
    return R::Continue;
}
CMD(RestoreCarModState) {
    World(vm).RestoreVehicleMods();
    return R::Continue;
}

// 0x096D GET_CURRENT_CAR_MOD car slot -> model (C2 S1, case 0x478315).
CMD(GetCurrentCarMod) {
    vm.CollectParameters(s, 2);
    Store(vm, s, {World(vm).GetCurrentCarMod(I(vm, 0), I(vm, 1))});
    return R::Continue;
}

// 0x09E9 GIVE_NON_PLAYER_CAR_NITRO car (C1, case 0x47B179): NitrousControl(1).
CMD(GiveNonPlayerCarNitro) {
    vm.CollectParameters(s, 1);
    World(vm).NitrousControl(I(vm, 0), 1);
    return R::Continue;
}

// 0x09FE RESET_VEHICLE_HYDRAULICS car (C1, case 0x47B587).
CMD(ResetVehicleHydraulics) {
    vm.CollectParameters(s, 1);
    World(vm).ResetHydraulics(I(vm, 0));
    return R::Continue;
}

} // namespace

void RegisterVehicleModCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x06E5, GetAvailableVehicleMod}, {0x06E6, GetVehicleModType}, {0x06E7, AddVehicleMod},
        {0x06E8, RemoveVehicleMod}, {0x06E9, RequestVehicleMod}, {0x06EA, HasVehicleModLoaded},
        {0x06EB, MarkVehicleModAsNoLongerNeeded}, {0x06EC, GetNumAvailablePaintjobs}, {0x06ED, GiveVehiclePaintjob},
        {0x07FF, SetCarHydraulics}, {0x0803, DoesCarHaveHydraulics}, {0x096B, StoreCarModState},
        {0x096C, RestoreCarModState}, {0x096D, GetCurrentCarMod}, {0x0988, GetCurrentVehiclePaintjob},
        {0x09E9, GiveNonPlayerCarNitro}, {0x09FE, ResetVehicleHydraulics},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}

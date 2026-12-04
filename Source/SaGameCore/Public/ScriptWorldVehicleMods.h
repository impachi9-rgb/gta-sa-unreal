#pragma once

// What the vehicle mod commands ask of the game (ScriptCommandsVehicleMods.cpp): the mod garage
// scripts (carmod1.scm and the TransFender, Loco Low Co and Wheel Arch Angels shops), the
// hydraulics and nitro commands of the missions. gta_sa.exe 1.0 US, script9/11/12/13 cases.
// Every method has a neutral default that reports itself once; the host overrides what it can.
// The upgrade logic itself is sa::upgrades (VehicleUpgrades.h). docs/notes/garages.ru.md.
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>

namespace sa::scm {

class SA_CORE_API ScriptVehicleMods : public ScriptWorldBase {
public:
    // CVehicleModelInfo::GetVehicleUpgrade (0x492E10): entry `index` of the car model's available
    // upgrades (carmods.dat, CVehicleModelInfo +0x2D6, int16), -1 past the list.
    virtual std::int32_t GetAvailableVehicleMod(std::int32_t car, std::int32_t index);
    // CBaseModelInfo +0x12 of a model (SetupVehicleUpgradeFlags' bits), 0 for an unknown one.
    virtual std::uint16_t UpgradeModelFlags(std::int32_t model);
    // CVehicle::AddVehicleUpgrade (0x6E3290): the upgrade it replaced, -1 none.
    virtual std::int32_t AddVehicleUpgrade(std::int32_t car, std::int32_t model);
    // CVehicle::RemoveVehicleUpgrade (0x6DF930).
    virtual void RemoveVehicleUpgrade(std::int32_t car, std::int32_t model);
    // CStreaming::RequestVehicleUpgrade (0x408C70, with the linked upgrade),
    // HasVehicleUpgradeLoaded (0x407820) and SetMissionDoesntRequireModel (0x409C90).
    virtual void RequestVehicleUpgrade(std::int32_t model);
    virtual bool HasVehicleUpgradeLoaded(std::int32_t model);
    virtual void SetMissionDoesntRequireModel(std::int32_t model);
    // CLinkedUpgradeList::FindOtherUpgrade (0x4C74D0), -1 none.
    virtual std::int32_t FindOtherUpgrade(std::int32_t model);
    // CVehicleModelInfo::GetNumRemaps (0x4C86B0), CVehicle::SetRemap (0x6D0C00) and
    // GetRemapIndex (0x6D0B70): the paint jobs.
    virtual std::int32_t GetNumRemaps(std::int32_t car);
    virtual void SetRemap(std::int32_t car, std::int32_t remap);
    virtual std::int32_t GetRemapIndex(std::int32_t car);
    // DOES_CAR_HAVE_HYDRAULICS (0x0803): an automobile (GetVehicleType() == VEHICLE_TYPE_CAR)
    // with HF_HYDRAULICS_INSTALLED in m_nHandlingFlags.
    virtual bool HasHydraulics(std::int32_t car);
    // CShopping::StoreVehicleMods (0x49B280) and RestoreVehicleMods (0x49B3C0) on the player's
    // vehicle (FindPlayerVehicle).
    virtual void StoreVehicleMods();
    virtual void RestoreVehicleMods();
    // GET_CURRENT_CAR_MOD (0x096D): sa::upgrades::CurrentCarMod on the car.
    virtual std::int32_t GetCurrentCarMod(std::int32_t car, std::int32_t slot);
    // CAutomobile::NitrousControl(count) (0x6A3EA0) on the car, read as an automobile.
    virtual void NitrousControl(std::int32_t car, std::int8_t count);
    // RESET_VEHICLE_HYDRAULICS (0x09FE): with HF_HYDRAULICS_INSTALLED on an automobile,
    // CAutomobile::m_nSuspensionHydraulics (+0x8B0) = 0.
    virtual void ResetHydraulics(std::int32_t car);
};

}

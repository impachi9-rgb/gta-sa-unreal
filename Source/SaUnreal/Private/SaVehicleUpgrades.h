#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "VehicleUpgrades.h"

#include <cstdint>
#include <functional>
#include <memory>

class ASaBootstrapGameMode;
class ASaVehicle;
namespace sa::scm { class ScriptVehicleMods; }

DECLARE_LOG_CATEGORY_EXTERN(LogSaVehicleUpgrades, Log, All);

// The vehicle upgrades of the game (sa::upgrades, docs/notes/garages.ru.md, "Мод-шопы"): the
// upgrade models of maps/veh_mods/veh_mods.IDE with the flags data/carmods.dat gives them
// (CVehicleModelInfo::LoadVehicleUpgrades 0x5B65A0), each vehicle's CVehicle upgrade state, and
// what gta_sa.exe 1.0 US does with them where it calls CVehicle::AddVehicleUpgrade (0x6E3290)
// and RemoveVehicleUpgrade (0x6DF930): the mod commands of the scripts, BuyCarMod (0x49B0E0),
// the CAutomobile constructor's hydraulics (0x6B0BD7) and the Funhouse cheat's in
// CCarCtrl::GenerateOneRandomCar (0x431998). The physics owns m_nHandlingFlags, the nitro boosts
// and m_fTyreTemp: they are read from the car before each call and written back after it.
// The upgrade atomics are not drawn yet (logged once, see the note).
class FSaVehicleUpgrades
{
public:
    explicit FSaVehicleUpgrades(ASaBootstrapGameMode& InMode);
    ~FSaVehicleUpgrades();

    bool IsLoaded() const { return bLoaded; }

    // CVehicle::AddVehicleUpgrade: the upgrade it replaced, -1 none. A model without upgrade
    // flags (no carmods.dat, or not an upgrade) is refused with a log line, as the exe would
    // misread it.
    int32 Add(ASaVehicle& Car, int32 Model);
    void Remove(ASaVehicle& Car, int32 Model);
    // CVehicle::SetupUpgradesAfterLoad (0x6E3400) with the given list (a stored car's).
    void SetupAfterLoad(ASaVehicle& Car, const std::array<std::int16_t, 15>& Upgrades);
    // CAutomobile::NitrousControl(count) for count != 0.
    void Nitro(ASaVehicle& Car, std::int8_t Count);
    std::int32_t CurrentCarMod(ASaVehicle& Car, std::int32_t Slot);
    bool HasHydraulics(ASaVehicle& Car);
    // CShopping::StoreVehicleMods / RestoreVehicleMods on the player's vehicle.
    void StorePlayerVehicleMods();
    void RestorePlayerVehicleMods();
    // BuyCarMod (0x49B0E0): AddVehicleUpgrade on the player's vehicle and the repair.
    void BuyCarMod(int32 Model);
    // The CAutomobile constructor (0x6B0A90): with HF_HYDRAULICS_GEOMETRY in the handling and
    // (rand() & 3) == 0 the car gets hydraulics. bFunhouse adds GenerateOneRandomCar's
    // Funhouse-cheat hydraulics after SetClumpAlpha (0x431998).
    void OnAutomobileCreated(ASaVehicle& Car);
    void OnRandomCarCreated(ASaVehicle& Car, bool bFunhouse);

    std::uint16_t ModelFlags(int32 Model) const;
    int32 AvailableMod(ASaVehicle& Car, int32 Index) const;
    int32 OtherUpgrade(int32 Model) const;
    const sa::upgrades::VehicleUpgradeState* StateOf(const ASaVehicle& Car) const;

private:
    struct FCarUpgrades
    {
        sa::upgrades::VehicleUpgradeState State;
        bool bNitroInstalled{}; // NOS_INST after the last call, to see the physics drop it
    };
    FCarUpgrades& Prepare(ASaVehicle& Car);
    void Finish(ASaVehicle& Car, FCarUpgrades& Upgrades);
    std::function<std::uint16_t(std::int32_t)> FlagsFn() const;
    sa::upgrades::UpgradeEffects Effects();
    bool CheckModel(int32 Model, const TCHAR* What);
    void Load();

    ASaBootstrapGameMode& Mode;
    bool bLoaded{};
    sa::upgrades::CarMods Mods;
    sa::upgrades::UpgradeModels Indices;
    TMap<int32, uint16> Flags;              // CBaseModelInfo +0x12 of the upgrade models
    TMap<FString, int32> ModelIds;          // veh_mods.IDE and vehicles.IDE names (lower case)
    TMap<FString, float> WheelScales;       // vehicles.IDE: CVehicleModelInfo::m_wheelScale by model name
    TMap<TWeakObjectPtr<ASaVehicle>, FCarUpgrades> Cars;
    sa::upgrades::StoredVehicleMods Stored; // gStoredVehicleMods
    TSet<FString> Logged;
    void LogOnce(const FString& What);
};

// The mod commands' world (ScriptWorldVehicleMods.h) over the service; CarOf resolves a script
// car handle.
std::unique_ptr<sa::scm::ScriptVehicleMods> SaMakeScriptVehicleMods(ASaBootstrapGameMode& Mode,
    TFunction<ASaVehicle*(std::int32_t)> CarOf);

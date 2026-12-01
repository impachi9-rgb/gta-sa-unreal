#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

// Vehicle upgrades (the TransFender, Loco Low Co and Wheel Arch Angels mod shops and the carmod
// scripts) as gta_sa.exe 1.0 US keeps them: the upgrade type of each upgrade model
// (CAtomicModelInfo::SetupVehicleUpgradeFlags 0x4C4570), data/carmods.dat
// (CVehicleModelInfo::LoadVehicleUpgrades 0x5B65A0: the links 0xB4E6D8, each vehicle's 18
// available upgrades at CVehicleModelInfo +0x2D6, the four wheel sets 0xB4E3F8), and what
// CVehicle::AddVehicleUpgrade (0x6E3290) and RemoveVehicleUpgrade (0x6DF930) do to a vehicle.
// The executable attaches the upgrade atomics to RW frames; here the attached model of each
// frame type is explicit state, and the host draws it. docs/notes/garages.ru.md.
namespace sa::upgrades {

// CBaseModelInfo +0x12 bits SetupVehicleUpgradeFlags sets: 0x8000 an upgrade, 0x100 one that
// replaces a part, bits 10..14 its type.
inline constexpr std::uint16_t kIsUpgrade = 0x8000, kReplacement = 0x100;
inline constexpr std::uint16_t TypeOf(std::uint16_t flags) { return static_cast<std::uint16_t>((flags >> 10) & 0x1F); }

// The prefixes of 0x4C4570 (bnt_ 0, bntl_ 1, bntr_ 2, spl_ 6, wg_l_ 8, wg_r_ 9, fbb_ 10, bbb_ 11,
// lgt_ 12, rf_ 14, nto_ 15, hydralics 16, stereo 17; replacing: chss_ 1, wheel_ 2, exh_ 19,
// fbmp_ 12, rbmp_ 13, misc_a_ 20, misc_b_ 21, misc_c_ 22). A model that already has 0x8000 keeps
// its flags; otherwise bits 8..15 are cleared first.
SA_CORE_API std::uint16_t SetupVehicleUpgradeFlags(std::string_view modelName, std::uint16_t flags);

// COMMAND_GET_VEHICLE_MOD_TYPE (06E6, 0x498388): the script's mod slot for an upgrade model's
// flags; an unknown type gives the model itself back (the handler stores its parameter).
SA_CORE_API std::int32_t ScriptModType(std::uint16_t flags, std::int32_t model);

// The model indices the upgrade code compares with (ModelIndices 0x8CD758..0x8CD768), stock ids.
struct UpgradeModels {
    std::int16_t offroadWheel{1025};      // MI_OFFROAD_WHEEL wheel_or1
    std::int16_t nitroSmall{1009};        // nto_b_s
    std::int16_t nitroLarge{1008};        // nto_b_l
    std::int16_t nitroDouble{1010};       // nto_b_tw
};

// data/carmods.dat (CFileLoader::LoadLine lines, strtok on " \t,").
class SA_CORE_API CarMods {
public:
    // Names resolve through modelIndex (CModelInfo::GetModelInfo by name; -1 unknown); each
    // named upgrade gets its flags through upgradeFlags (SetupVehicleUpgradeFlags on the model).
    void Load(std::string_view text, const std::function<std::int32_t(std::string_view)>& modelIndex,
              const std::function<void(std::int32_t model)>& setupFlags);
    std::int16_t FindOtherUpgrade(std::int16_t model) const;        // 0x4C74D0
    const std::array<std::int16_t, 18>* AvailableFor(std::int32_t vehicleModel) const;
    std::int16_t NumWheelUpgrades(std::int32_t set) const;          // 0x4C8740
    std::int16_t WheelUpgrade(std::int32_t set, std::int32_t i) const; // 0x4C8750

    struct Vehicle {
        std::int32_t model{};
        std::array<std::int16_t, 18> upgrades{};
    };
    std::array<std::int16_t, 30> linkA{}, linkB{};
    std::int32_t links{};
    std::vector<Vehicle> vehicles;
    std::array<std::int16_t, 4> wheelCounts{};
    std::array<std::array<std::int16_t, 15>, 4> wheels{};
};

// The vehicle fields the upgrade code reads and writes.
struct VehicleUpgradeState {
    std::array<std::int16_t, 15> upgrades{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}; // m_anUpgrades
    std::array<std::int16_t, 32> attached{};     // the upgrade atomic on each frame type, -1 none
    std::array<std::int16_t, 32> replaced{};     // the replacement of each part, -1 none
    std::uint32_t handlingFlags{};               // m_nHandlingFlags (+0x38C)
    std::uint32_t modelHandlingFlags{};          // the model's handling data flags
    std::int32_t vehicleType{};                  // +0x590 (0 automobile)
    std::int32_t subclass{};                     // +0x594 (0 automobile)
    std::uint8_t radioType{};                    // m_nRadioType (0 civilian)
    std::uint8_t bassSetting{};                  // m_nBassSetting
    bool upgradedStereo{};                       // +0x42E bit 0x10
    std::int8_t nitroBoosts{};                   // +0x48A
    float nitroValue{1.0f};
    float wheelScale{1.0f};                      // +0x458
    float modelWheelScale{1.0f};                 // CVehicleModelInfo +0x40
    bool hasNitroDummy{true};                    // the model's nitro dummy position is set (+0x2B0 >= 0)
    VehicleUpgradeState() { attached.fill(-1); replaced.fill(-1); }
};

// What the host does with the frames and sounds.
struct UpgradeEffects {
    std::function<void(std::int32_t bass)> setRadioBass;        // CAudioEngine::SetRadioBassSetting
    std::function<void()> hydraulicsReset;                      // ClearVehicleUpgradeFlags' audio slot, +0xB8, +0x4C
};

// CVehicle::AddVehicleUpgrade (0x6E3290): returns the upgrade it replaced, -1 none.
SA_CORE_API std::int32_t AddVehicleUpgrade(VehicleUpgradeState& v, std::int16_t model,
                                           const std::function<std::uint16_t(std::int32_t)>& modelFlags,
                                           const CarMods& mods, const UpgradeModels& mi, const UpgradeEffects& fx = {});
// CVehicle::RemoveVehicleUpgrade (0x6DF930).
SA_CORE_API void RemoveVehicleUpgrade(VehicleUpgradeState& v, std::int16_t model,
                                      const std::function<std::uint16_t(std::int32_t)>& modelFlags, const CarMods& mods,
                                      const UpgradeEffects& fx = {});
// CVehicle::GetUpgrade / GetReplacementUpgrade for a frame type, -1 none.
SA_CORE_API std::int16_t CurrentUpgrade(const VehicleUpgradeState& v, std::uint16_t flags);

} // namespace sa::upgrades

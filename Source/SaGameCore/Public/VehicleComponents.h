#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>

// The extra components of a vehicle model (the atomics "extra1".."extra6": a truck's advert
// panels, a bike's fairings, a taxi's sign) as gta_sa.exe 1.0 US picks them, ported from its
// disassembly (gta-reversed served as the map of names). CVehicleModelInfo::CreateInstance
// (0x4C9680) picks at most two of them once, when the vehicle's clump is created, and clones
// only those into it; the others are never drawn on that vehicle.
// docs/notes/vehicle-components.ru.md has the details.
namespace sa {

// The model's m_nCompRules (CVehicleModelInfo +0x54, vehicles.ide's comprules column): rule A in
// bits 12-15 with its three component nibbles in bits 0-11, rule B in bits 28-31 with its
// nibbles in bits 16-27; a nibble is a zero-based extra, 0xF none. Rules: 1 always, 2 only when
// raining, 3 maybe hide, 4 fully random.
namespace comp_rule {
inline constexpr std::int32_t Always = 1, OnlyWhenRaining = 2, MaybeHide = 3, FullRandom = 4;
}

// CWeather::OldWeatherType (0xC81320) and NewWeatherType (0xC8131C): rule 2 holds while either
// is WEATHER_RAINY_SF (16) or WEATHER_RAINY_COUNTRYSIDE (8).
struct VehicleComponentWeather {
    std::int16_t oldWeatherType{};
    std::int16_t newWeatherType{};
};

// CVehicleModelInfo::ms_compsToUse (0x8A6458, two signed bytes): a component a script asked
// for (-2 none). ChooseComponent / ChooseSecondComponent take it once and put -2 back.
struct VehicleComponentsToUse {
    std::int8_t first{-2};
    std::int8_t second{-2};
};

// The CRT rand() (0x821B1E) the choice calls: 15-bit results.
class SA_CORE_API VehicleComponentRandom {
public:
    virtual ~VehicleComponentRandom() = default;
    virtual std::int32_t Rand() = 0;
};

// CVehicleModelInfo::IsValidCompRule (0x4C7E10).
SA_CORE_API bool IsValidCompRule(std::int32_t rule, const VehicleComponentWeather& weather);
// CVehicleModelInfo::CountCompsInRule (0x4C7F80): the nibbles other than 0xF, low to high, while
// any bit is left.
SA_CORE_API std::int32_t CountCompsInRule(std::int32_t comps);
// ::ChooseComponent(rule, comps) (0x4C7FB0).
SA_CORE_API std::int32_t ChooseComponentOfRule(std::int32_t rule, std::int32_t comps, VehicleComponentRandom& random);
// CVehicleModelInfo::GetListOfComponentsNotUsedByRules (0x4C7E50): the extras below numExtras
// that no valid rule names, in order; returns how many.
SA_CORE_API std::int32_t GetListOfComponentsNotUsedByRules(std::uint32_t compRules, std::int32_t numExtras,
                                                         std::array<std::int32_t, 6>& list,
                                                         const VehicleComponentWeather& weather);
// CVehicleModelInfo::ChooseComponent (0x4C8040) and ChooseSecondComponent (0x4C8120): an index
// into the model's extras (m_apExtras, see VehicleExtraSlot) or -1.
SA_CORE_API std::int32_t ChooseComponent(std::uint32_t compRules, std::int32_t numExtras,
                                         const VehicleComponentWeather& weather, VehicleComponentsToUse& toUse,
                                         VehicleComponentRandom& random);
SA_CORE_API std::int32_t ChooseSecondComponent(std::uint32_t compRules, std::int32_t numExtras,
                                               const VehicleComponentWeather& weather, VehicleComponentsToUse& toUse,
                                               VehicleComponentRandom& random);

// What CreateInstance (0x4C9680) chose: CVehicleModelInfo::ms_compsUsed (0xB4E478, two signed
// bytes the vehicle's constructor copies). -1 is none. An index at or past numExtras names an
// empty slot of m_apExtras (rule 4 picks 0..4 whatever the model has): nothing is cloned for it.
struct VehicleComponents {
    std::int8_t first{-1};
    std::int8_t second{-1};
};
// The choice of CreateInstance: none without extras (no rand() is taken then), else
// ChooseComponent, then ChooseSecondComponent.
SA_CORE_API VehicleComponents ChooseVehicleComponents(std::uint32_t compRules, std::int32_t numExtras,
                                                      const VehicleComponentWeather& weather,
                                                      VehicleComponentsToUse& toUse, VehicleComponentRandom& random);

// CVehicleModelInfo::PreprocessHierarchy (0x4C8E60) walks the model's frame table, whose extras
// are "extra1".."extra6" in that order, and appends each one the model has to m_apExtras: the
// slot of an extra is the number of lower extras the model has. present[i] is extra i + 1.
// -1 for an extra the model does not have.
SA_CORE_API std::int32_t VehicleExtraSlot(const std::array<bool, 6>& present, std::int32_t extraNumber);

}

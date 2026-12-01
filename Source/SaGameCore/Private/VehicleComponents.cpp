#include "VehicleComponents.h"

// Ported from the gta_sa.exe 1.0 US disassembly; tools/prepare_vehicle_components_oracle.py runs
// the original functions. The game runs the x87 at single precision: every product below is
// exact (a 16-bit integer times a power of two times a small integer), and ftol (0x821B40)
// truncates towards zero.
namespace sa {
namespace {

constexpr float kRandTo32768 = 3.0517578125e-05f; // 0x858B14: 1 / 32768
constexpr float kThree = 3.0f;                     // 0x858B3C

// The rule test every function repeats inline: a rule other than 2, or rain in the old or the
// new weather (WEATHER_RAINY_SF 16, WEATHER_RAINY_COUNTRYSIDE 8).
bool RuleHolds(std::uint32_t rule, const VehicleComponentWeather& weather) {
    return rule != 2 || weather.oldWeatherType == 16 || weather.newWeatherType == 16 || weather.oldWeatherType == 8 ||
        weather.newWeatherType == 8;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandRange(VehicleComponentRandom& random, std::int32_t low, std::int32_t high) {
    const float r = static_cast<float>(random.Rand() & 0xFFFF) * kRandTo32768;
    return static_cast<std::int32_t>(r * static_cast<float>(high - low)) + low;
}

}

bool IsValidCompRule(std::int32_t rule, const VehicleComponentWeather& weather) {
    return RuleHolds(static_cast<std::uint32_t>(rule), weather);
}

std::int32_t CountCompsInRule(std::int32_t comps) {
    std::int32_t count = 0;
    for (; comps != 0; comps >>= 4) { // SAR: a negative value never reaches 0, as in the exe
        if ((comps & 0xF) != 0xF) {
            ++count;
        }
    }
    return count;
}

std::int32_t ChooseComponentOfRule(std::int32_t rule, std::int32_t comps, VehicleComponentRandom& random) {
    switch (rule) {
    case comp_rule::Always:
    case comp_rule::OnlyWhenRaining: {
        const std::int32_t pick = RandRange(random, 0, CountCompsInRule(comps));
        return (comps >> ((pick * 4) & 0x1F)) & 0xF; // SHL ECX, 2; SAR EAX, CL
    }
    case comp_rule::MaybeHide: {
        const std::int32_t pick = RandRange(random, -1, CountCompsInRule(comps));
        if (pick == -1) {
            return -1;
        }
        return (comps >> ((pick * 4) & 0x1F)) & 0xF;
    }
    case comp_rule::FullRandom:
        return RandRange(random, 0, 5);
    default:
        return -1;
    }
}

std::int32_t GetListOfComponentsNotUsedByRules(std::uint32_t compRules, std::int32_t numExtras,
                                               std::array<std::int32_t, 6>& list,
                                               const VehicleComponentWeather& weather) {
    // The exe's table is six ints on the stack; a nibble above 5 (no model's data has one)
    // writes past it. Sixteen entries take such a write without effect here.
    std::array<std::int32_t, 16> table{0, 1, 2, 3, 4, 5};
    const std::uint32_t ruleA = (compRules >> 12) & 0xF;
    if (ruleA != 0 && RuleHolds(ruleA, weather)) {
        if (ruleA == comp_rule::FullRandom) {
            return 0;
        }
        for (const std::uint32_t shift : {0u, 4u, 8u}) {
            const std::uint32_t extra = (compRules >> shift) & 0xF;
            if (extra != 0xF) {
                table[extra] = 0xF;
            }
        }
    }
    const std::uint32_t ruleB = compRules >> 28;
    if (ruleB != 0 && RuleHolds(ruleB, weather)) {
        for (const std::uint32_t shift : {16u, 20u, 24u}) {
            const std::uint32_t extra = (compRules >> shift) & 0xF;
            if (extra != 0xF) {
                table[extra] = 0xF;
            }
        }
    }
    std::int32_t count = 0;
    for (std::int32_t i = 0; i < numExtras && i < 16; ++i) {
        if (table[i] != 0xF) {
            if (count < 6) { // numExtras is at most 6 (m_apExtras[6])
                list[count] = i;
            }
            ++count;
        }
    }
    return count;
}

std::int32_t ChooseComponent(std::uint32_t compRules, std::int32_t numExtras, const VehicleComponentWeather& weather,
                             VehicleComponentsToUse& toUse, VehicleComponentRandom& random) {
    if (toUse.first != -2) {
        const std::int32_t forced = toUse.first;
        toUse.first = -2;
        return forced;
    }
    const std::uint32_t ruleA = (compRules >> 12) & 0xF;
    if (ruleA != 0 && RuleHolds(ruleA, weather)) {
        return ChooseComponentOfRule(static_cast<std::int32_t>(ruleA), static_cast<std::int32_t>(compRules & 0xFFF),
                                     random);
    }
    // Two times in three, one of the extras no rule names.
    const float r = static_cast<float>(random.Rand() & 0xFFFF) * kRandTo32768 * kThree;
    if (static_cast<std::int32_t>(r) >= 2) {
        return -1;
    }
    std::array<std::int32_t, 6> list{};
    const std::int32_t count = GetListOfComponentsNotUsedByRules(compRules, numExtras, list, weather);
    if (count == 0) {
        return -1;
    }
    return list[RandRange(random, 0, count)];
}

std::int32_t ChooseSecondComponent(std::uint32_t compRules, std::int32_t numExtras,
                                   const VehicleComponentWeather& weather, VehicleComponentsToUse& toUse,
                                   VehicleComponentRandom& random) {
    if (toUse.second != -2) {
        const std::int32_t forced = toUse.second;
        toUse.second = -2;
        return forced;
    }
    const std::uint32_t ruleB = compRules >> 28;
    if (ruleB != 0 && RuleHolds(ruleB, weather)) {
        return ChooseComponentOfRule(static_cast<std::int32_t>(ruleB),
                                     static_cast<std::int32_t>((compRules >> 16) & 0xFFF), random);
    }
    const std::uint32_t ruleA = (compRules >> 12) & 0xF;
    if (ruleA == 0 || !IsValidCompRule(static_cast<std::int32_t>(ruleA), weather)) {
        return -1;
    }
    if (RandRange(random, 0, 3) >= 2) {
        return -1;
    }
    std::array<std::int32_t, 6> list{};
    const std::int32_t count = GetListOfComponentsNotUsedByRules(compRules, numExtras, list, weather);
    if (count == 0) {
        return -1;
    }
    return list[RandRange(random, 0, count)];
}

VehicleComponents ChooseVehicleComponents(std::uint32_t compRules, std::int32_t numExtras,
                                          const VehicleComponentWeather& weather, VehicleComponentsToUse& toUse,
                                          VehicleComponentRandom& random) {
    VehicleComponents chosen;
    if (numExtras == 0) {
        return chosen;
    }
    chosen.first = static_cast<std::int8_t>(ChooseComponent(compRules, numExtras, weather, toUse, random));
    chosen.second = static_cast<std::int8_t>(ChooseSecondComponent(compRules, numExtras, weather, toUse, random));
    return chosen;
}

std::int32_t VehicleExtraSlot(const std::array<bool, 6>& present, std::int32_t extraNumber) {
    if (extraNumber < 1 || extraNumber > 6 || !present[extraNumber - 1]) {
        return -1;
    }
    std::int32_t slot = 0;
    for (std::int32_t i = 0; i < extraNumber - 1; ++i) {
        slot += present[i] ? 1 : 0;
    }
    return slot;
}

}

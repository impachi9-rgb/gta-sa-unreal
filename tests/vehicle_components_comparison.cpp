#include "VehicleComponents.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// sa::ChooseComponent / ChooseSecondComponent / GetListOfComponentsNotUsedByRules against
// gta_sa.exe 1.0 US run in Unicorn (tools/prepare_vehicle_components_oracle.py): the two choices,
// ms_compsToUse afterwards, the number of rand() calls and the list of free extras.
// Without an argument only the behaviour checks below run. Argument: fixture file.
namespace {

class Sequence final : public sa::VehicleComponentRandom {
public:
    std::vector<std::int32_t> values;
    std::size_t used{};
    bool overrun{};
    std::int32_t Rand() override {
        if (used >= values.size()) {
            overrun = true;
            return 0;
        }
        return values[used++];
    }
};

int Behaviour() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok) {
            std::cerr << "FAIL: " << what << "\n";
            ++failed;
        }
    };
    // A Mule: no rules, four extras. Two times in three one extra, never a second one.
    std::array<int, 5> seen{};
    for (std::int32_t r = 0; r < 0x8000; r += 7) {
        Sequence random;
        random.values = {r, (r * 31) & 0x7FFF};
        sa::VehicleComponentsToUse toUse;
        const sa::VehicleComponents chosen = sa::ChooseVehicleComponents(0, 4, {}, toUse, random);
        check(chosen.second == -1, "a model without rules takes no second extra");
        check(chosen.first >= -1 && chosen.first < 4, "the extra is one of the model's");
        ++seen[chosen.first + 1];
    }
    for (int i = 0; i < 5; ++i) {
        check(seen[i] > 0, "every extra and none occur");
    }
    // No extras: nothing is chosen and no rand() is taken.
    {
        Sequence random;
        sa::VehicleComponentsToUse toUse{3, 4};
        const sa::VehicleComponents chosen = sa::ChooseVehicleComponents(0x1F10, 0, {}, toUse, random);
        check(chosen.first == -1 && chosen.second == -1 && random.used == 0 && toUse.first == 3,
              "a model without extras chooses nothing");
    }
    // Rule 2 holds only in rain.
    check(!sa::IsValidCompRule(2, {0, 0}) && sa::IsValidCompRule(2, {8, 0}) && sa::IsValidCompRule(2, {0, 16}),
          "rule 2 needs rain");
    // The slots of m_apExtras.
    check(sa::VehicleExtraSlot({false, true, false, true, false, false}, 4) == 1, "extra4 after extra2 is slot 1");
    check(sa::VehicleExtraSlot({true, true, true, true, false, false}, 5) == -1, "a missing extra has no slot");
    return failed;
}

}

int main(int argc, char** argv) {
    int failed = Behaviour();
    if (argc < 2) {
        std::cout << (failed ? "FAILED" : "behaviour passed") << "\n";
        return failed ? 1 : 0;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, wrong = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, rulesText, separator;
        in >> kind;
        if (kind != "case") {
            continue;
        }
        std::int32_t extras = 0, oldWeather = 0, newWeather = 0, forced0 = 0, forced1 = 0;
        in >> rulesText >> extras >> oldWeather >> newWeather >> forced0 >> forced1;
        const auto rules = static_cast<std::uint32_t>(std::stoul(rulesText, nullptr, 16));
        Sequence random;
        for (int i = 0; i < 8; ++i) {
            std::int32_t value = 0;
            in >> value;
            random.values.push_back(value);
        }
        std::int32_t first = 0, second = 0, after0 = 0, after1 = 0, used = 0, count = 0;
        in >> separator >> first >> second >> after0 >> after1 >> used >> count;
        std::vector<std::int32_t> listed;
        for (std::int32_t value = 0; in >> value;) {
            listed.push_back(value);
        }
        const sa::VehicleComponentWeather weather{static_cast<std::int16_t>(oldWeather),
                                                  static_cast<std::int16_t>(newWeather)};
        sa::VehicleComponentsToUse toUse{static_cast<std::int8_t>(forced0), static_cast<std::int8_t>(forced1)};
        const std::int32_t portFirst = sa::ChooseComponent(rules, extras, weather, toUse, random);
        const std::int32_t portSecond = sa::ChooseSecondComponent(rules, extras, weather, toUse, random);
        std::array<std::int32_t, 6> list{};
        const std::int32_t portCount = sa::GetListOfComponentsNotUsedByRules(rules, extras, list, weather);
        bool ok = portFirst == first && portSecond == second && toUse.first == after0 && toUse.second == after1 &&
            static_cast<std::int32_t>(random.used) == used && !random.overrun && portCount == count;
        for (std::size_t i = 0; ok && i < listed.size(); ++i) {
            ok = list[i] == listed[i];
        }
        ++cases;
        if (!ok) {
            if (++wrong <= 10) {
                std::cerr << "differs: " << line << "\n  port " << portFirst << " " << portSecond << " "
                          << int(toUse.first) << " " << int(toUse.second) << " " << random.used << " " << portCount
                          << "\n";
            }
        }
    }
    std::cout << cases << " cases, " << wrong << " differ\n";
    return (failed || wrong || cases == 0) ? 1 : 0;
}

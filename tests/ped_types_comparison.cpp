#include "PedStats.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
std::string Decode(const std::string& hex) {
    if (hex == "-") { return {}; }
    if (hex.size() % 2) { throw std::runtime_error("Odd hex input"); }
    std::string bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        bytes.push_back(static_cast<char>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    }
    return bytes;
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Cannot open CPedType fixture"); }
        sa::PedTypes types;
        unsigned records{}, states{};
        char operation{};
        while (input >> operation) {
            ++records;
            bool matches = true;
            if (operation == 'F') {
                std::string hex;
                std::int32_t expected{};
                input >> hex >> expected;
                matches = types.FindPedType(Decode(hex)) == expected;
            } else if (operation == 'G') {
                std::int32_t type{};
                std::uint32_t expected{};
                input >> type >> expected;
                matches = types.GetPedFlag(type) == expected;
            } else if (operation == 'I' || operation == 'L') {
                std::string hex;
                input >> hex;
                const auto bytes = Decode(hex);
                matches = operation == 'I' ? types.Initialise(bytes) : types.LoadPedData(bytes);
            } else if (operation == 'A') {
                ++states;
                for (unsigned ped = 0; ped < 32; ++ped) {
                    const auto* row = types.GetPedTypeAcquaintances(ped);
                    if (row != &types.Types()[ped]) { matches = false; }
                    for (unsigned kind = 0; kind < 5; ++kind) {
                        std::uint32_t expected{};
                        input >> expected;
                        matches &= row && row->masks[kind] == expected &&
                            types.GetPedTypeAcquaintances(static_cast<sa::AcquaintanceKind>(kind), ped) == expected;
                    }
                }
            } else if (operation == 'S' || operation == 'T' || operation == 'C' || operation == 'X') {
                unsigned ped{}, kind{};
                std::uint32_t mask{};
                input >> ped >> kind >> mask;
                const auto category = static_cast<sa::AcquaintanceKind>(kind);
                if (operation == 'S') { matches = types.SetAcquaintances(category, ped, mask); }
                if (operation == 'T') { matches = types.SetPedTypeAsAcquaintance(category, ped, mask); }
                if (operation == 'C') { matches = types.ClearPedTypeAcquaintances(category, ped); }
                if (operation == 'X') { matches = types.ClearPedTypeAsAcquaintance(category, ped, mask); }
            } else {
                throw std::runtime_error("Unknown CPedType fixture operation");
            }
            if (!input || !matches) {
                std::cerr << "CPedType mismatch at record " << records << " (" << operation << ")\n";
                return 1;
            }
        }
        if (!input.eof() || records < 4800 || states < 2300) {
            throw std::runtime_error("Incomplete CPedType fixture");
        }
        std::cout << records << " CPedType records, " << states
                  << " complete states (all 160 masks and getters), 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

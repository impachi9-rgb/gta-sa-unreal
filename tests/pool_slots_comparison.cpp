#include "PoolSlots.h"

#include <cstdio>
#include <fstream>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    unsigned cases{};
    if (!(input >> cases) || cases != 49920) return 2;
    for (unsigned test = 0; test < cases; ++test) {
        unsigned size{};
        std::int32_t cursor{};
        input >> size >> cursor;
        if (!input || size < 1 || size > 32 || cursor < -1 || cursor >= static_cast<std::int32_t>(size)) return 2;
        std::vector<std::uint8_t> slots(size);
        for (auto& flag : slots) {
            unsigned value{};
            if (!(input >> value) || value > 255) return 2;
            flag = static_cast<std::uint8_t>(value);
        }
        const auto result = sa::AllocatePoolSlot(slots, cursor);
        std::int32_t expected{}, expectedCursor{};
        input >> expected >> expectedCursor;
        if (result.value_or(-1) != expected || cursor != expectedCursor) {
            std::printf("pool selection mismatch case %u\n", test);
            return 1;
        }
        for (auto flag : slots) {
            unsigned value{};
            if (!(input >> value)) return 2;
            if (flag != value) {
                std::printf("pool generation mismatch case %u\n", test);
                return 1;
            }
        }
    }
    unsigned extra{};
    if (input >> extra || !input.eof()) return 2;
    std::printf("Pool slots: %u allocations compared across five original functions\n", cases);
}

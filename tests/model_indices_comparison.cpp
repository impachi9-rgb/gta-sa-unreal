#include "ModelIndices.h"

#include <cstdio>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    unsigned fields{}, cases{};
    if (!(input >> fields >> cases) || fields != sa::ModelIndices::kCount || cases != 256) {
        std::puts("invalid model-index fixture header");
        return 2;
    }
    for (unsigned test = 0; test < cases; ++test) {
        sa::ModelIndices indices;
        for (auto& index : indices.values) {
            unsigned value{};
            if (!(input >> value) || value > 65535) return 2;
            index = static_cast<std::uint16_t>(value);
        }
        sa::InitModelIndices(indices);
        for (std::size_t field = 0; field < indices.values.size(); ++field) {
            unsigned expected{};
            if (!(input >> expected) || expected > 65535) return 2;
            if (indices.values[field] != expected) {
                std::printf("model-index mismatch: case %u, slot %zu, got %u, expected %u\n",
                    test, field, static_cast<unsigned>(indices.values[field]), expected);
                return 1;
            }
        }
    }
    std::string extra;
    if (input >> extra || !input.eof()) return 2;
    std::printf("model indices: %u states, %u named fields per state compared\n", cases, fields);
    return 0;
}

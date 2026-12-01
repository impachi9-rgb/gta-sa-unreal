#include "Curves.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// sa::Curves against gta_sa.exe 1.0 US run in Unicorn (tools/prepare_curves_oracle.py): the
// point and the speed of CCurves::CalcCurvePoint and CalcSpeedScaleFactor, bit for bit.
// Argument: fixture file.
namespace {

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in), y = F(in), z = F(in);
    return {x, y, z};
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: curves_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0;
    int wrong[7]{};
    float worst = 0.0f;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind != "curve") {
            continue;
        }
        const sa::Vector3 start = V(in), end = V(in), startDir = V(in), endDir = V(in);
        const float time = F(in);
        std::int32_t millis = 0;
        in >> millis >> separator;
        float expected[7];
        for (float& value : expected) {
            value = F(in);
        }
        sa::Vector3 position{}, speed{};
        sa::Curves::CalcCurvePoint(start, end, startDir, endDir, time, millis, position, speed);
        const float actual[7]{position.x, position.y, position.z, speed.x, speed.y, speed.z,
                              sa::Curves::CalcSpeedScaleFactor(start, end, startDir.x, startDir.y, endDir.x, endDir.y)};
        ++cases;
        bool same = true;
        for (int i = 0; i < 7; ++i) {
            if (std::bit_cast<std::uint32_t>(actual[i]) != std::bit_cast<std::uint32_t>(expected[i])) {
                same = false;
                ++wrong[i];
                const float d = std::fabs(actual[i] - expected[i]);
                worst = d > worst ? d : worst;
            }
        }
        if (!same && failed++ < 10) {
            std::fprintf(stderr, "curve %d:", cases - 1);
            for (int i = 0; i < 7; ++i) {
                std::fprintf(stderr, " %08x/%08x", std::bit_cast<std::uint32_t>(actual[i]),
                             std::bit_cast<std::uint32_t>(expected[i]));
            }
            std::fprintf(stderr, "\n");
        }
    }
    std::cout << cases << " curves, " << failed << " differ (point " << wrong[0] << ' ' << wrong[1] << ' ' << wrong[2]
              << ", speed " << wrong[3] << ' ' << wrong[4] << ' ' << wrong[5] << ", scale " << wrong[6] << "; worst " << worst
              << ")\n";
    return failed == 0 && cases > 0 ? 0 : 1;
}

#include "AudioWeather.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// sa::AudioPiecewiseLinear against CAEAudioUtility::GetPiecewiseLinear (0x4D9D90) of gta_sa.exe
// 1.0 US run in Unicorn (tools/prepare_piecewise_linear_oracle.py), bit for bit.
// Argument: fixture file.
namespace {

std::uint32_t Hex(std::istream& in) {
    std::string token;
    in >> token;
    return static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: piecewise_linear_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string tag, at, equals;
        int count = 0;
        in >> tag >> count;
        std::vector<float> flat(static_cast<std::size_t>(2 * count));
        for (float& v : flat) {
            v = std::bit_cast<float>(Hex(in));
        }
        in >> at;
        const std::uint32_t xBits = Hex(in);
        in >> equals;
        const std::uint32_t expected = Hex(in);
        if (tag != "curve" || at != "at" || equals != "=" || !in) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 1;
        }
        const auto* points = reinterpret_cast<const float(*)[2]>(flat.data());
        const float got = sa::AudioPiecewiseLinear(std::bit_cast<float>(xBits), static_cast<std::int16_t>(count), points);
        ++cases;
        if (std::bit_cast<std::uint32_t>(got) != expected) {
            if (++failed <= 10) {
                std::fprintf(stderr, "count %d x %08x: port %08x, exe %08x\n", count, xBits,
                             std::bit_cast<std::uint32_t>(got), expected);
            }
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " GetPiecewiseLinear cases match the executable\n";
    return failed == 0 ? 0 : 1;
}

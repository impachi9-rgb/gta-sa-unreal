// CarDirt.h against the arithmetic of CCarFXRenderer::InitialiseDirtTexture (0x5D5C9E..0x5D5CE0,
// read from the disassembly; the routine locks RenderWare rasters, so it is not run in Unicorn)
// and CVehicle::Render's level choice (0x6D0E63).
#include "CarDirt.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

}

int main() {
    using namespace sa::cardirt;
    // Level 0 is white whatever the source; level 15 keeps 15/16 of it plus 15.
    Check(DirtTexel(0, 0) == 255 && DirtTexel(100, 0) == 255, "level 0 is white");
    Check(DirtTexel(0, 15) == 15 && DirtTexel(255, 15) == 254 && DirtTexel(100, 15) == 93 + 15, "level 15");
    // Every level and texel against the formula written out with the loop's own counter
    // (0xFF0 decreasing by 0xFF, the source times the level, each shifted right by four).
    std::int32_t counter = 0xFF0;
    for (std::int32_t level = 0; counter > 0; ++level, counter -= 0xFF) {
        for (std::int32_t p = 0; p < 256; ++p) {
            const auto expected = static_cast<std::uint8_t>(((p * level) >> 4) + (counter >> 4));
            Check(DirtTexel(static_cast<std::uint8_t>(p), level) == expected,
                "level " + std::to_string(level) + " texel " + std::to_string(p));
        }
        Check(level < kDirtLevels, "sixteen levels");
    }
    std::array<std::uint8_t, 8> pixels{10, 20, 30, 40, 200, 100, 50, 77};
    MakeDirtTexture(pixels, 8);
    Check(pixels[0] == DirtTexel(10, 8) && pixels[2] == DirtTexel(30, 8) && pixels[3] == 40 && pixels[7] == 77,
        "three channels change, alpha stays");
    Check(DirtTextureIndex(14.9f) == 14 && DirtTextureIndex(15.0f) == 15 && DirtTextureIndex(0.5f) == 0, "level index");
    Check(InitialDirtLevel(32767) == 7.0f && InitialDirtLevel(14) == 14.0f, "rand() % 15");
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "car dirt: all checks passed\n";
    return 0;
}

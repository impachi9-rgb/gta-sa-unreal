#include "CarDirt.h"

namespace sa::cardirt {

std::uint8_t DirtTexel(std::uint8_t source, std::int32_t level) {
    const std::int32_t scaled = (static_cast<std::int32_t>(source) * level) >> 4;
    const std::int32_t white = (0xFF * (kDirtLevels - level)) >> 4;
    return static_cast<std::uint8_t>(scaled + white);
}

void MakeDirtTexture(std::span<std::uint8_t> pixels, std::int32_t level) {
    for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
        pixels[i] = DirtTexel(pixels[i], level);
        pixels[i + 1] = DirtTexel(pixels[i + 1], level);
        pixels[i + 2] = DirtTexel(pixels[i + 2], level);
    }
}

std::int32_t DirtTextureIndex(float dirtLevel) {
    // _ftol (0x821B40) truncates towards zero.
    return static_cast<std::int32_t>(dirtLevel) & 0xF;
}

float InitialDirtLevel(std::int32_t randomNumber) {
    return static_cast<float>(randomNumber % 15);
}

}

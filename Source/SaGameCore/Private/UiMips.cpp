#include "UiMips.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace sa::ui {

namespace {

float SrgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

std::uint8_t LinearToSrgb8(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    const float s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    return static_cast<std::uint8_t>(std::lround(s * 255.0f));
}

const std::array<float, 256>& DecodeTable() {
    static const std::array<float, 256> table = [] {
        std::array<float, 256> t{};
        for (int i = 0; i < 256; ++i) {
            t[static_cast<std::size_t>(i)] = SrgbToLinear(static_cast<float>(i) / 255.0f);
        }
        return t;
    }();
    return table;
}

} // namespace

std::vector<MipLevel> BuildMipChain(const std::uint8_t* bgra, std::int32_t width, std::int32_t height) {
    std::vector<MipLevel> levels;
    if (!bgra || width <= 0 || height <= 0) {
        return levels;
    }
    const auto& decode = DecodeTable();
    const std::uint8_t* src = bgra;
    std::int32_t w = width, h = height;
    while (w > 1 || h > 1) {
        MipLevel next;
        next.width = std::max(1, w / 2);
        next.height = std::max(1, h / 2);
        next.bgra.resize(static_cast<std::size_t>(next.width) * static_cast<std::size_t>(next.height) * 4u);
        for (std::int32_t y = 0; y < next.height; ++y) {
            for (std::int32_t x = 0; x < next.width; ++x) {
                float colour[3]{}, alpha = 0.0f, weight = 0.0f;
                for (std::int32_t dy = 0; dy < 2; ++dy) {
                    for (std::int32_t dx = 0; dx < 2; ++dx) {
                        const std::int32_t sx = std::min(w - 1, x * 2 + dx);
                        const std::int32_t sy = std::min(h - 1, y * 2 + dy);
                        const std::uint8_t* p = src + (static_cast<std::size_t>(sy) * static_cast<std::size_t>(w) +
                                                       static_cast<std::size_t>(sx)) * 4u;
                        const float a = static_cast<float>(p[3]) / 255.0f;
                        for (int c = 0; c < 3; ++c) {
                            colour[c] += decode[p[c]] * a;
                        }
                        alpha += a;
                        weight += 1.0f;
                    }
                }
                std::uint8_t* out = next.bgra.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(next.width) +
                                                         static_cast<std::size_t>(x)) * 4u;
                for (int c = 0; c < 3; ++c) {
                    out[c] = alpha > 0.0f ? LinearToSrgb8(colour[c] / alpha) : 0;
                }
                out[3] = static_cast<std::uint8_t>(std::lround(std::clamp(alpha / weight, 0.0f, 1.0f) * 255.0f));
            }
        }
        levels.push_back(std::move(next));
        src = levels.back().bgra.data();
        w = levels.back().width;
        h = levels.back().height;
    }
    return levels;
}

} // namespace sa::ui

#include "TextureMips.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace sa::texmips {

namespace {

const std::array<float, 256>& SrgbToLinearTable() {
    static const std::array<float, 256> table = [] {
        std::array<float, 256> values{};
        for (std::size_t code = 0; code < values.size(); ++code) {
            const double s = static_cast<double>(code) / 255.0;
            values[code] = static_cast<float>(s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4));
        }
        return values;
    }();
    return table;
}

std::uint8_t LinearToSrgbCode(double linear) {
    linear = std::clamp(linear, 0.0, 1.0);
    const double s = linear <= 0.0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
    return static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0, 1.0) * 255.0));
}

std::uint8_t RoundCode(double value) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 255.0)));
}

bool ValidSize(std::span<const std::uint8_t> bgra, std::int32_t width, std::int32_t height) {
    return width > 0 && height > 0 &&
           bgra.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
}

}

std::int32_t FullChainLevels(std::int32_t width, std::int32_t height) {
    if (width <= 0 || height <= 0) {
        return 0;
    }
    std::int32_t levels = 1;
    for (std::int32_t size = std::max(width, height); size > 1; size /= 2) {
        ++levels;
    }
    return levels;
}

Level Downsample(std::span<const std::uint8_t> bgra, std::int32_t width, std::int32_t height, bool srgb) {
    Level out;
    if (!ValidSize(bgra, width, height)) {
        return out;
    }
    out.width = std::max(1, width / 2);
    out.height = std::max(1, height / 2);
    out.bgra.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4u);
    const std::array<float, 256>& toLinear = SrgbToLinearTable();
    for (std::int32_t y = 0; y < out.height; ++y) {
        // The source rows of this texel: [y0, y1). The last texel of an odd size takes three.
        const std::int32_t y0 = y * height / out.height;
        const std::int32_t y1 = std::max(y0 + 1, (y + 1) * height / out.height);
        for (std::int32_t x = 0; x < out.width; ++x) {
            const std::int32_t x0 = x * width / out.width;
            const std::int32_t x1 = std::max(x0 + 1, (x + 1) * width / out.width);
            // Colour weighted by alpha (premultiplied, as sa-modding-hub's ResizeLinearPremultiplied):
            // the colour of clear texels does not bleed into the visible ones. A footprint with no
            // alpha at all keeps the plain mean of its colour.
            double weighted[3]{};
            double plain[3]{};
            double alpha = 0.0;
            for (std::int32_t sy = y0; sy < y1; ++sy) {
                for (std::int32_t sx = x0; sx < x1; ++sx) {
                    const std::uint8_t* texel = bgra.data() + (static_cast<std::size_t>(sy) * width + sx) * 4u;
                    const double a = texel[3] / 255.0;
                    for (int c = 0; c < 3; ++c) {
                        const double value = srgb ? toLinear[texel[c]] : texel[c];
                        weighted[c] += value * a;
                        plain[c] += value;
                    }
                    alpha += a;
                }
            }
            const double count = static_cast<double>((y1 - y0) * (x1 - x0));
            std::uint8_t* dest = out.bgra.data() + (static_cast<std::size_t>(y) * out.width + x) * 4u;
            for (int c = 0; c < 3; ++c) {
                const double mean = alpha > 0.0 ? weighted[c] / alpha : plain[c] / count;
                dest[c] = srgb ? LinearToSrgbCode(mean) : RoundCode(mean);
            }
            dest[3] = RoundCode(alpha * 255.0 / count);
        }
    }
    return out;
}

float AlphaCoverage(std::span<const std::uint8_t> bgra, std::uint8_t reference) {
    const std::size_t texels = bgra.size() / 4u;
    if (texels == 0) {
        return 0.f;
    }
    std::size_t passed = 0;
    for (std::size_t i = 0; i < texels; ++i) {
        passed += bgra[i * 4u + 3u] >= reference ? 1u : 0u;
    }
    return static_cast<float>(static_cast<double>(passed) / static_cast<double>(texels));
}

namespace {

float ScaledCoverage(const std::vector<std::uint8_t>& bgra, std::uint8_t reference, double scale) {
    const std::size_t texels = bgra.size() / 4u;
    std::size_t passed = 0;
    for (std::size_t i = 0; i < texels; ++i) {
        passed += RoundCode(bgra[i * 4u + 3u] * scale) >= reference ? 1u : 0u;
    }
    return texels ? static_cast<float>(static_cast<double>(passed) / static_cast<double>(texels)) : 0.f;
}

}

void ScaleAlphaForCoverage(std::vector<std::uint8_t>& bgra, std::uint8_t reference, float target) {
    if (bgra.size() < 4u || reference == 0) {
        return;
    }
    // Coverage grows with the scale: bisect for the smallest scale in [0, 8] that reaches the
    // target (sa-modding-hub's PreserveAlphaCoverage searches the same range).
    double low = 0.0;
    double high = 8.0;
    for (int step = 0; step < 24; ++step) {
        const double middle = (low + high) * 0.5;
        if (ScaledCoverage(bgra, reference, middle) >= target) {
            high = middle;
        } else {
            low = middle;
        }
    }
    // The smallest scale that reaches the target (8 when none does). Far down the chain a texel
    // covers more than the line, so reaching the target can overshoot it; that keeps a thin line
    // drawn where the nearest coverage would be none at all.
    const double scale = high;
    const std::size_t texels = bgra.size() / 4u;
    for (std::size_t i = 0; i < texels; ++i) {
        bgra[i * 4u + 3u] = RoundCode(bgra[i * 4u + 3u] * scale);
    }
}

std::vector<Level> BuildChain(std::span<const std::uint8_t> bgra, std::int32_t width, std::int32_t height, bool srgb,
                              std::uint8_t alphaReference) {
    std::vector<Level> chain;
    if (!ValidSize(bgra, width, height)) {
        return chain;
    }
    const std::int32_t levels = FullChainLevels(width, height);
    const float target = alphaReference ? AlphaCoverage(bgra, alphaReference) : 0.f;
    chain.reserve(static_cast<std::size_t>(levels > 0 ? levels - 1 : 0));
    // Each level from the previous one before its alpha is scaled.
    Level previous{width, height, std::vector<std::uint8_t>(bgra.begin(), bgra.end())};
    for (std::int32_t level = 1; level < levels; ++level) {
        Level next = Downsample(previous.bgra, previous.width, previous.height, srgb);
        Level stored = next;
        if (alphaReference && target > 0.f && target < 1.f) {
            ScaleAlphaForCoverage(stored.bgra, alphaReference, target);
        }
        chain.push_back(std::move(stored));
        previous = std::move(next);
    }
    return chain;
}

}

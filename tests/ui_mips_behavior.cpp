// Bug 308: an HD radar blip (64 x 64 texels) drawn about 38 pixels wide at 1080p, moving across
// the screen by fractions of a pixel while the player walks. The test draws it in software the
// way the GPU samples it (pixel centres, bilinear filtering, clamp) at 32 sub-pixel offsets and
// measures what the eye reads as jitter: how much the sprite's total brightness and its
// brightness-weighted centre wobble around the smooth motion. Plain bilinear sampling of the
// minified texture (the port before the fix: no mip maps) must show it; sa::ui::BuildMipChain
// sampled trilinearly must not. Also checks the chain itself (sizes, flat colours, alpha
// weighting).
#include "UiMips.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

struct Image {
    int w{}, h{};
    std::vector<float> v; // one channel, brightness * alpha
    float At(int x, int y) const {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return v[static_cast<std::size_t>(y * w + x)];
    }
    float Bilinear(float u, float t) const {
        // Texel centres at (i + 0.5) / size, as Direct3D 10+ samples.
        const float x = u * static_cast<float>(w) - 0.5f, y = t * static_cast<float>(h) - 0.5f;
        const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
        const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
        const float a = At(x0, y0) + (At(x0 + 1, y0) - At(x0, y0)) * fx;
        const float b = At(x0, y0 + 1) + (At(x0 + 1, y0 + 1) - At(x0, y0 + 1)) * fx;
        return a + (b - a) * fy;
    }
};

Image FromBgra(const std::vector<std::uint8_t>& bgra, int w, int h) {
    Image out{w, h, {}};
    out.v.resize(static_cast<std::size_t>(w * h));
    for (int i = 0; i < w * h; ++i) {
        out.v[static_cast<std::size_t>(i)] = static_cast<float>(bgra[static_cast<std::size_t>(i) * 4 + 1]) / 255.0f *
                                             static_cast<float>(bgra[static_cast<std::size_t>(i) * 4 + 3]) / 255.0f;
    }
    return out;
}

// An icon outline as HD radar art has it: a filled disc with a one-texel dark rim and one-texel
// light lines inside, on a transparent background.
std::vector<std::uint8_t> HdBlip(int size) {
    std::vector<std::uint8_t> bgra(static_cast<std::size_t>(size * size) * 4, 0);
    const float c = static_cast<float>(size) * 0.5f;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - c, dy = static_cast<float>(y) + 0.5f - c;
            const float r = std::sqrt(dx * dx + dy * dy);
            std::uint8_t* p = &bgra[static_cast<std::size_t>(y * size + x) * 4];
            if (r > c - 1.0f) {
                continue;
            }
            const bool rim = r > c - 3.0f;
            const bool line = (x % 4 == 0) || (y % 5 == 0);
            const std::uint8_t g = rim ? 20 : line ? 255 : 90;
            p[0] = p[1] = p[2] = g;
            p[3] = 255;
        }
    }
    return bgra;
}

struct Wobble {
    float brightness; // largest deviation of the total brightness from its mean, relative
    float centre;     // largest deviation of the centre from the moving position, pixels
};

Wobble Measure(const std::vector<Image>& levels, int texSize, float drawn, bool trilinear) {
    const int frame = static_cast<int>(drawn) + 8;
    const float lod = std::log2(static_cast<float>(texSize) / drawn);
    std::vector<float> sums, errors;
    for (int step = 0; step < 32; ++step) {
        const float offset = static_cast<float>(step) / 32.0f * 1.7f; // the blip slides 1.7 px
        const float left = 3.0f + offset, top = 3.0f + offset * 0.4f;
        double sum = 0.0, sx = 0.0, sy = 0.0;
        for (int py = 0; py < frame; ++py) {
            for (int px = 0; px < frame; ++px) {
                const float u = (static_cast<float>(px) + 0.5f - left) / drawn;
                const float v = (static_cast<float>(py) + 0.5f - top) / drawn;
                if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
                    continue;
                }
                float value;
                if (!trilinear) {
                    value = levels[0].Bilinear(u, v);
                } else {
                    const int l0 = std::clamp(static_cast<int>(std::floor(lod)), 0, static_cast<int>(levels.size()) - 1);
                    const int l1 = std::min(l0 + 1, static_cast<int>(levels.size()) - 1);
                    const float f = std::clamp(lod - static_cast<float>(l0), 0.0f, 1.0f);
                    value = levels[static_cast<std::size_t>(l0)].Bilinear(u, v) * (1.0f - f) +
                            levels[static_cast<std::size_t>(l1)].Bilinear(u, v) * f;
                }
                sum += value;
                sx += value * (static_cast<double>(px) + 0.5);
                sy += value * (static_cast<double>(py) + 0.5);
            }
        }
        sums.push_back(static_cast<float>(sum));
        const double cx = sx / sum - (left + drawn * 0.5f);
        const double cy = sy / sum - (top + drawn * 0.5f);
        errors.push_back(static_cast<float>(std::sqrt(cx * cx + cy * cy)));
    }
    float mean = 0.0f;
    for (float s : sums) {
        mean += s / static_cast<float>(sums.size());
    }
    // The centre error minus its mean (a constant offset is not jitter).
    float meanError = 0.0f;
    for (float e : errors) {
        meanError += e / static_cast<float>(errors.size());
    }
    Wobble w{0.0f, 0.0f};
    for (float s : sums) {
        w.brightness = std::max(w.brightness, std::fabs(s - mean) / mean);
    }
    for (float e : errors) {
        w.centre = std::max(w.centre, std::fabs(e - meanError));
    }
    return w;
}

void ChainShape() {
    std::vector<std::uint8_t> flat(64 * 32 * 4);
    for (std::size_t i = 0; i < flat.size(); i += 4) {
        flat[i] = 10;
        flat[i + 1] = 128;
        flat[i + 2] = 250;
        flat[i + 3] = 255;
    }
    const auto chain = sa::ui::BuildMipChain(flat.data(), 64, 32);
    Check(chain.size() == 6, "64 x 32 has six levels below it");
    Check(chain.size() == 6 && chain[0].width == 32 && chain[0].height == 16, "level 1 is 32 x 16");
    Check(chain.size() == 6 && chain[5].width == 1 && chain[5].height == 1, "the last level is 1 x 1");
    bool same = true;
    for (const auto& level : chain) {
        for (std::size_t i = 0; i < level.bgra.size(); i += 4) {
            same = same && level.bgra[i] == 10 && level.bgra[i + 1] == 128 && level.bgra[i + 2] == 250 &&
                   level.bgra[i + 3] == 255;
        }
    }
    Check(same, "a flat colour stays the same in every level");

    // A red opaque texel beside three transparent black ones: the average keeps the colour (alpha
    // weighting) and takes a quarter of the alpha.
    std::vector<std::uint8_t> edge(2 * 2 * 4, 0);
    edge[2] = 255;
    edge[3] = 255;
    const auto e = sa::ui::BuildMipChain(edge.data(), 2, 2);
    Check(e.size() == 1 && e[0].bgra[2] == 255 && e[0].bgra[0] == 0 && e[0].bgra[3] == 64,
          "transparent texels do not darken the colour");

    // Odd sizes: 5 x 3 -> 2 x 1 -> 1 x 1.
    std::vector<std::uint8_t> odd(5 * 3 * 4, 200);
    const auto o = sa::ui::BuildMipChain(odd.data(), 5, 3);
    Check(o.size() == 2 && o[0].width == 2 && o[0].height == 1 && o[1].width == 1, "odd sizes halve down to 1 x 1");
    Check(sa::ui::BuildMipChain(nullptr, 4, 4).empty(), "no image, no levels");
}

} // namespace

int main() {
    ChainShape();

    const int texSize = 64;
    const auto bgra = HdBlip(texSize);
    std::vector<Image> levels{FromBgra(bgra, texSize, texSize)};
    for (const auto& level : sa::ui::BuildMipChain(bgra.data(), texSize, texSize)) {
        levels.push_back(FromBgra(level.bgra, level.width, level.height));
    }
    // The blip's half size is _ftol(8 * height / 448): 19 at 1080p, 25 at 1440p, 38 at 2160p.
    for (const float drawn : {38.0f, 50.0f, 24.0f}) {
        const Wobble before = Measure(levels, texSize, drawn, false);
        const Wobble after = Measure(levels, texSize, drawn, true);
        std::printf("blip %d texels drawn %.0f px: bilinear brightness %.4f centre %.4f px; trilinear brightness %.4f centre %.4f px\n",
                    texSize, drawn, before.brightness, before.centre, after.brightness, after.centre);
        // What remains with mip maps is the sprite's edge clipped at pixel centres, which any
        // filtering has: a few hundredths of a pixel.
        Check(after.brightness < 0.025f, "with mip maps the blip's brightness stays steady");
        Check(after.centre < 0.04f, "with mip maps the blip's centre follows its position");
        Check(after.brightness <= before.brightness && after.centre <= before.centre, "mip maps never wobble more");
        if (drawn < 40.0f) {
            // 1.7 times minified and more (1080p, smaller windows): the bug.
            Check(before.centre > 0.08f && before.brightness > 0.05f, "plain bilinear minification wobbles (the bug)");
            Check(before.brightness > 3.0f * after.brightness, "mip maps cut the brightness wobble at least threefold");
            Check(before.centre > 2.0f * after.centre, "mip maps at least halve the centre wobble");
        }
    }

    // The original 16 x 16 blip is magnified (32 px and more): level 0 alone is sampled, so the
    // executable's look is untouched where the chain is not used anyway.
    if (failures == 0) {
        std::printf("ui_mips_behavior: ok\n");
    }
    return failures == 0 ? 0 : 1;
}

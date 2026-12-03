// TextureMips.h: the CPU mip chains of the host's run-time textures (ADR 0031, docs/notes/texture-mips.ru.md).
// Not a port of the executable (it has no such chains), so there is no oracle: these checks pin
// the box filter, the sRGB averaging, odd sizes and the alpha coverage the chain keeps.
#include "TextureMips.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::vector<std::uint8_t> Solid(std::int32_t w, std::int32_t h, std::uint8_t b, std::uint8_t g, std::uint8_t r, std::uint8_t a) {
    std::vector<std::uint8_t> out(static_cast<std::size_t>(w) * h * 4u);
    for (std::size_t i = 0; i < out.size(); i += 4) {
        out[i] = b;
        out[i + 1] = g;
        out[i + 2] = r;
        out[i + 3] = a;
    }
    return out;
}

}

int main() {
    using namespace sa::texmips;
    Check(FullChainLevels(256, 256) == 9, "256x256 has 9 levels");
    Check(FullChainLevels(256, 64) == 9, "the larger side counts");
    Check(FullChainLevels(1, 1) == 1, "1x1 has one level");
    Check(FullChainLevels(5, 3) == 3, "5x3: 5, 2, 1");
    Check(FullChainLevels(0, 4) == 0, "empty size");

    // A full chain of 64x16 ends at 1x1 and keeps a solid colour exactly.
    {
        const auto chain = BuildChain(Solid(64, 16, 10, 128, 250, 77), 64, 16, true, 0);
        Check(chain.size() == 6, "64x16 builds levels 1..6");
        Check(!chain.empty() && chain.back().width == 1 && chain.back().height == 1, "last level is 1x1");
        Check(chain.size() > 1 && chain[1].width == 16 && chain[1].height == 4, "level 2 is 16x4");
        bool same = true;
        for (const Level& level : chain) {
            for (std::size_t i = 0; i < level.bgra.size(); i += 4) {
                same = same && level.bgra[i] == 10 && level.bgra[i + 1] == 128 && level.bgra[i + 2] == 250 && level.bgra[i + 3] == 77;
            }
        }
        Check(same, "a solid colour survives every level in sRGB");
    }

    // Black and white opaque texels: sRGB averaging gives the linear midpoint (code 188), raw gives 128.
    {
        std::vector<std::uint8_t> checker = Solid(2, 2, 0, 0, 0, 255);
        for (int i : {0, 3}) {
            checker[i * 4] = checker[i * 4 + 1] = checker[i * 4 + 2] = 255;
        }
        const Level srgb = Downsample(checker, 2, 2, true);
        const Level raw = Downsample(checker, 2, 2, false);
        Check(srgb.width == 1 && srgb.bgra[0] == 188 && srgb.bgra[2] == 188, "sRGB average of black and white is 188");
        Check(raw.bgra[0] == 128, "raw average of 0 and 255 rounds to 128");
        Check(srgb.bgra[3] == 255, "opaque stays opaque");
    }

    // Premultiplied: two clear white texels do not lighten two opaque red ones; alpha averages to 128.
    {
        std::vector<std::uint8_t> edge = Solid(2, 2, 0, 0, 200, 255);
        for (int i : {1, 3}) {
            edge[i * 4] = edge[i * 4 + 1] = edge[i * 4 + 2] = 255;
            edge[i * 4 + 3] = 0;
        }
        const Level down = Downsample(edge, 2, 2, true);
        Check(down.bgra[0] == 0 && down.bgra[1] == 0 && down.bgra[2] == 200, "clear texels do not bleed their colour");
        Check(down.bgra[3] == 128, "alpha is averaged as stored");
        const Level clear = Downsample(Solid(2, 2, 10, 20, 30, 0), 2, 2, true);
        Check(clear.bgra[0] == 10 && clear.bgra[2] == 30 && clear.bgra[3] == 0, "an all-clear footprint keeps its colour");
    }

    // An odd width keeps every column: 3x1 of 0, 0, 255 (raw) gives one texel of 85.
    {
        std::vector<std::uint8_t> row = Solid(3, 1, 0, 0, 0, 0);
        row[8] = 255;
        const Level down = Downsample(row, 3, 1, false);
        Check(down.width == 1 && down.height == 1 && down.bgra[0] == 85, "3 -> 1 averages all three columns");
    }

    // A wire two texels high in a clear 32x32 texture, alpha test at 140: plain averages lose it
    // below level 1, the coverage scale keeps a line down the chain (ADR 0036, bug 310).
    {
        std::vector<std::uint8_t> wire = Solid(32, 32, 50, 50, 50, 0);
        for (int y = 15; y < 17; ++y) {
            for (int x = 0; x < 32; ++x) {
                wire[(y * 32 + x) * 4 + 3] = 255;
            }
        }
        const std::uint8_t reference = 140;
        const float target = AlphaCoverage(wire, reference);
        Check(std::fabs(target - 2.f / 32.f) < 1e-6f, "level 0 covers 2 rows of 32");
        const auto plain = BuildChain(wire, 32, 32, true, 0);
        const auto kept = BuildChain(wire, 32, 32, true, reference);
        Check(plain.size() == 5 && kept.size() == 5, "32x32 builds 5 levels");
        // Level 1 (16x16): rows 15 and 16 each average with a clear row, alpha 128 < 140.
        Check(AlphaCoverage(plain[0].bgra, reference) == 0.f, "plain level 1 drops the wire");
        Check(std::fabs(AlphaCoverage(kept[0].bgra, reference) - 2.f / 16.f) < 1e-6f, "scaled level 1 keeps both rows");
        // Levels 1..3 need a scale of 140/128, 140/64 and 140/32; level 4 would need 140/16, above
        // the search's 8 (sa-modding-hub's range), and fades as a plain chain does.
        for (std::size_t i = 0; i < 3; ++i) {
            Check(AlphaCoverage(kept[i].bgra, reference) >= target,
                  "level " + std::to_string(i + 1) + " keeps at least level 0's coverage");
        }
        Check(AlphaCoverage(plain[1].bgra, reference) == 0.f && kept[3].bgra[(0 * 2 + 0) * 4 + 3] == 128,
              "level 4 is scaled by the cap: 16 * 8");
        // Colour is not touched by the alpha scale.
        Check(kept[1].bgra[0] == plain[1].bgra[0], "the scale changes alpha only");
    }

    // A fully opaque or fully clear texture is left alone by the scale.
    {
        const auto opaque = BuildChain(Solid(8, 8, 1, 2, 3, 255), 8, 8, true, 140);
        Check(opaque.back().bgra[3] == 255, "opaque stays opaque");
        const auto clear = BuildChain(Solid(8, 8, 1, 2, 3, 0), 8, 8, true, 140);
        Check(clear.back().bgra[3] == 0, "clear stays clear");
    }

    Check(BuildChain(std::vector<std::uint8_t>(12), 2, 2, true, 0).empty(), "a short buffer builds nothing");

    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "texture mips: all checks passed\n";
    return 0;
}

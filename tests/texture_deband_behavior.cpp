// Behaviour of the 8-bit step smoothing of bug 184 (TextureDeband.h). Headless; it is not a port of
// the executable, so there is no oracle.
#include "TextureDeband.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static int failures = 0;
static void Check(bool ok, const char* what)
{
    if (!ok)
    {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

using sa::texdeband::Address;
using sa::texdeband::Deband;

// A horizontal image whose four channels are f(x).
template <typename F>
static std::vector<std::uint8_t> Image(int w, int h, F f)
{
    std::vector<std::uint8_t> v(static_cast<std::size_t>(w * h * 4));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 4; ++c)
                v[static_cast<std::size_t>((y * w + x) * 4 + c)] = static_cast<std::uint8_t>(f(x));
    return v;
}

int main()
{
    const int w = 128, h = 8;
    // A gentle ramp, 0.125 codes per texel, quantised to 8-bit plateaus of 8 texels.
    auto ideal = [](int x) { return 100.0 + x * 0.125; };
    const auto steps = Image(w, h, [&](int x) { return std::floor(ideal(x) + 0.5); });
    const auto smooth = Deband(steps, w, h, Address::Clamp);
    Check(smooth.size() == steps.size(), "same size");
    double before = 0, after = 0;
    int n = 0;
    float maxJump = 0;
    for (int x = 16; x < w - 16; ++x)
    {
        const double target = ideal(x);
        before += std::pow(steps[static_cast<std::size_t>((3 * w + x) * 4)] - target, 2);
        after += std::pow(smooth[static_cast<std::size_t>((3 * w + x) * 4)] - target, 2);
        maxJump = std::fmax(maxJump, std::fabs(smooth[static_cast<std::size_t>((3 * w + x) * 4)] - smooth[static_cast<std::size_t>((3 * w + x - 1) * 4)]));
        ++n;
    }
    before = std::sqrt(before / n);
    after = std::sqrt(after / n);
    Check(after < before * 0.5, "the staircase is at least halved");
    Check(maxJump < 0.5f, "no step of a whole code is left");

    // An edge of 40 codes keeps its shape.
    const auto edge = Image(w, h, [](int x) { return x < 64 ? 50 : 90; });
    const auto edgeOut = Deband(edge, w, h, Address::Clamp);
    Check(edgeOut[static_cast<std::size_t>((2 * w + 63) * 4)] == 50.f && edgeOut[static_cast<std::size_t>((2 * w + 64) * 4)] == 90.f, "a hard edge is kept");

    // A linear ramp of 1 code per texel keeps its values away from the borders.
    const auto line = Image(w, h, [](int x) { return 60 + x; });
    const auto lineOut = Deband(line, w, h, Address::Clamp);
    bool exact = true;
    for (int x = 8; x < w - 8; ++x)
        exact = exact && std::fabs(lineOut[static_cast<std::size_t>((4 * w + x) * 4 + 1)] - (60 + x)) < 1e-3f;
    Check(exact, "a linear ramp is unchanged");

    // Wrap: a tiled texture with a one-code plateau change at its seam is smoothed across the seam.
    const auto tile = Image(32, 32, [](int x) { return x < 16 ? 10 : 11; });
    const auto wrapOut = Deband(tile, 32, 32, Address::Wrap);
    const auto clampOut = Deband(tile, 32, 32, Address::Clamp);
    Check(wrapOut[static_cast<std::size_t>((5 * 32 + 0) * 4)] > 10.f, "wrap reads across the seam");
    Check(clampOut[static_cast<std::size_t>((5 * 32 + 0) * 4)] == 10.f, "clamp does not");

    // Alpha takes part in the closeness: a colour plateau next to transparent texels is not mixed.
    std::vector<std::uint8_t> alpha = Image(w, h, [](int) { return 200; });
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < 64; ++x)
            alpha[static_cast<std::size_t>((y * w + x) * 4 + 3)] = 0;
    const auto alphaOut = Deband(alpha, w, h, Address::Clamp);
    Check(alphaOut[static_cast<std::size_t>((1 * w + 64) * 4 + 3)] == 200.f, "transparent neighbours are excluded");

    // A constant texture and bad input.
    const auto flat = Deband(Image(16, 16, [](int) { return 77; }), 16, 16, Address::Wrap);
    Check(flat[0] == 77.f && flat[flat.size() - 1] == 77.f, "constant stays constant");
    Check(Deband(steps, w, h + 1, Address::Clamp).empty(), "mismatched size is rejected");

    if (failures == 0)
        std::printf("texture_deband_behavior: ok (staircase RMS %.3f -> %.3f codes)\n", before, after);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

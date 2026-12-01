#include "Gamma.h"

#include <cmath>

namespace sa {

float GammaExponent(std::int32_t brightness) {
    // 0x57CBEB: FILD m_PrefsBrightness, FMUL 0.001953125f, FSTP float.
    const float scaled = static_cast<float>(static_cast<double>(brightness) * 0.001953125);
    // 0x747210: FMUL 0.7f, FSTP float (one rounding of the exact product).
    const float g = static_cast<float>(static_cast<double>(scaled) * static_cast<double>(0.7f));
    // 0x747257: FLD 1.0f, FSUB g, FADD 0.2f, FSTP float. The x87 keeps 1 - g exactly; the
    // double here does too (both operands are floats), then the sum is rounded once to double
    // and once to float.
    return static_cast<float>((1.0 - static_cast<double>(g)) + static_cast<double>(0.2f));
}

std::array<std::uint16_t, 256> GammaRamp(std::int32_t brightness) {
    const double exponent = GammaExponent(brightness);
    std::array<std::uint16_t, 256> ramp{};
    for (std::int32_t i = 0; i < 256; ++i) {
        // 0x7472A2: FILD (i + 1), FMUL 0.00390625f (exact), pow, FMUL 65535.0, _ftol.
        const double x = static_cast<double>(i + 1) * 0.00390625;
        ramp[static_cast<std::size_t>(i)] =
            static_cast<std::uint16_t>(static_cast<std::int64_t>(std::pow(x, exponent) * 65535.0));
    }
    return ramp;
}

} // namespace sa

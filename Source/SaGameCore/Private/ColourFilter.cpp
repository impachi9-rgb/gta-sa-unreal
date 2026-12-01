#include "ColourFilter.h"

#include "MapData.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace sa {
namespace {

constexpr float kPass1Mult = 1.0f;               // 0x8D5160
constexpr float kPass2Mult = 1.0f;               // 0x8D5164

// FILD byte, FMUL by the pass multiplier, the clamp to 0..255 (0x859AAC, 0x858B50) and _ftol
// (0x821B40, truncation). The x87 keeps 64-bit mantissas; a double gives the same integer here.
std::uint8_t Scale(std::uint8_t value, double multiplier) {
    double scaled = static_cast<double>(value) * multiplier;
    if (scaled > 255.0) {
        scaled = 255.0;
    } else if (scaled < 0.0) {
        scaled = 0.0;
    }
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(scaled));
}

bool SameKey(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}

ColourFilterTuning ReadStreamIni(std::string_view text, ColourFilterTuning tuning) {
    std::size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string line = LoadLine(text.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto keyEnd = line.find_first_of(" \t");
        const std::string key = line.substr(0, keyEnd);
        const auto valueStart = keyEnd == std::string::npos ? std::string::npos : line.find_first_not_of(" \t", keyEnd);
        const std::string value = valueStart == std::string::npos ? std::string{} : line.substr(valueStart);
        // _atof returns a double; the executable stores it as a float.
        const float number = static_cast<float>(std::atof(value.c_str()));
        if (SameKey(key, "pe_lightchangerate")) {
            tuning.changeRate = number;
        } else if (SameKey(key, "pe_lightingbasecap")) {
            tuning.baseCap = number;
        } else if (SameKey(key, "pe_lightingbasemult")) {
            tuning.baseMult = number;
        }
    }
    return tuning;
}

ColourFilterPasses ApplyPlayerLightToColourFilter(ColourFilterLight& state, const ColourFilterInputs& inputs,
    const ColourFilterTuning& tuning) {
    ColourFilterPasses out{inputs.pass1, inputs.pass2, 1.f};
    if (!inputs.hasPlayer) {
        return out;
    }
    // 0x704887: step = ms_fTimeStep * 0.0005 (stored as a float on the stack).
    const float step = inputs.timeStep * tuning.changeRate;
    // 0x7048AA: |lighting - smoothed| < step takes the lighting itself, else one step towards it.
    const double difference = std::fabs(static_cast<double>(inputs.playerLighting) - state.smoothed);
    if (difference < step) {
        state.smoothed = inputs.playerLighting;
    } else if (inputs.playerLighting <= state.smoothed) {
        state.smoothed = static_cast<float>(static_cast<double>(state.smoothed) - step);
    } else {
        state.smoothed = static_cast<float>(static_cast<double>(state.smoothed) + step);
    }
    // 0x704904: capped at 0.35.
    if (state.smoothed > tuning.baseCap) {
        state.smoothed = tuning.baseCap;
    }
    // 0x704923: (1 - smoothed / 0.35) * 1 + 1, kept on the x87 stack.
    const double factor = (1.0 - static_cast<double>(state.smoothed) / tuning.baseCap) * tuning.baseMult + 1.0;
    out.factor = static_cast<float>(factor);
    const double first = kPass1Mult * factor;
    out.pass1.red = Scale(inputs.pass1.red, first);
    out.pass1.green = Scale(inputs.pass1.green, first);
    out.pass1.blue = Scale(inputs.pass1.blue, first);
    const double second = factor * kPass2Mult;
    out.pass2.red = Scale(inputs.pass2.red, second);
    out.pass2.green = Scale(inputs.pass2.green, second);
    out.pass2.blue = Scale(inputs.pass2.blue, second);
    return out;
}

}

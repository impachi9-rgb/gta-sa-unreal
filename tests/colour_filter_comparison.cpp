// The colour filter inputs of CPostEffects::Render against the executable
// (tools/prepare_colour_filter_oracle.py, docs/notes/colour-survey.ru.md), bit for bit.
#include "ColourFilter.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace {

float FromBits(const std::string& hex) {
    const std::uint32_t value = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
    float result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

std::uint32_t Bits(float value) {
    std::uint32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

// TimeCycle::PostFx1's riots scaling of pass 1 (the x87 product, truncated).
std::uint8_t Riots(int value, float mult) {
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(static_cast<double>(static_cast<std::uint8_t>(value)) * mult));
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: colour_filter_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int cases = 0, failures = 0, walked = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        if (line.rfind("frames", 0) == 0) {
            std::string tag, item;
            words >> tag;
            sa::ColourFilterLight state;
            int frame = 0;
            while (words >> item) {
                const auto colon = item.find(':');
                sa::ColourFilterInputs inputs;
                inputs.pass1 = {66, 66, 48, 254};
                inputs.pass2 = {166, 129, 60, 254};
                inputs.hasPlayer = true;
                inputs.playerLighting = frame >= 10 ? 0.05f : 0.5f;
                inputs.timeStep = 1.0f;
                const auto out = sa::ApplyPlayerLightToColourFilter(state, inputs, {0.0005f, 0.35f, 0.5f});
                if (Bits(state.smoothed) != std::stoul(item.substr(0, colon), nullptr, 16) ||
                    out.pass1.red != std::stoi(item.substr(colon + 1))) {
                    std::printf("walk frame %d: %08x %d, exe %s\n", frame, Bits(state.smoothed), out.pass1.red, item.c_str());
                    ++failures;
                    break;
                }
                ++frame;
                ++walked;
            }
            continue;
        }
        std::string rate, cap, baseMult, riots, step, lighting, smoothed, arrow, after;
        int c[8], e[8];
        if (!(words >> rate >> cap >> baseMult >> riots >> step >> lighting >> smoothed)) {
            continue;
        }
        for (int& v : c) {
            words >> v;
        }
        words >> arrow >> after;
        for (int& v : e) {
            words >> v;
        }
        if (!words) {
            continue;
        }
        ++cases;
        sa::ColourFilterLight state{FromBits(smoothed)};
        sa::ColourFilterInputs inputs;
        const float mult = FromBits(riots);
        inputs.pass1 = {Riots(c[0], mult), Riots(c[1], mult), Riots(c[2], mult), static_cast<std::uint8_t>(c[3])};
        inputs.pass2 = {static_cast<std::uint8_t>(c[4]), static_cast<std::uint8_t>(c[5]), static_cast<std::uint8_t>(c[6]),
            static_cast<std::uint8_t>(c[7])};
        inputs.hasPlayer = true;
        inputs.playerLighting = FromBits(lighting);
        inputs.timeStep = FromBits(step);
        const sa::ColourFilterTuning tuning{FromBits(rate), FromBits(cap), FromBits(baseMult)};
        const auto out = sa::ApplyPlayerLightToColourFilter(state, inputs, tuning);
        const int port[8] = {out.pass1.red, out.pass1.green, out.pass1.blue, out.pass1.alpha, out.pass2.red,
            out.pass2.green, out.pass2.blue, out.pass2.alpha};
        bool same = Bits(state.smoothed) == std::stoul(after, nullptr, 16);
        for (int i = 0; i < 8; ++i) {
            same = same && port[i] == e[i];
        }
        if (!same && ++failures <= 10) {
            std::printf("%s: port %08x %d %d %d %d %d %d %d %d\n", line.c_str(), Bits(state.smoothed), port[0], port[1],
                port[2], port[3], port[4], port[5], port[6], port[7]);
        }
    }
    std::printf("%d cases, %d walk frames, %d failures\n", cases, walked, failures);
    // CStreaming::ReadIniFile (0x5BCCD0) on the stock stream.ini (tabs, case, unknown keys).
    const auto tuning = sa::ReadStreamIni("memory\t\t13500\r\nvehicles\t12\r\nPE_LightChangeRate\t0.001\r\n"
                                          "#pe_lightingbasecap 9\r\npe_lightingbasecap\t0.35\r\npe_lightingbasemult\t0.5\r\n"
                                          "dontbuildpaths\r\n");
    if (tuning.changeRate != 0.001f || tuning.baseCap != 0.35f || tuning.baseMult != 0.5f) {
        std::printf("stream.ini: %g %g %g\n", tuning.changeRate, tuning.baseCap, tuning.baseMult);
        ++failures;
    }
    return cases > 0 && walked > 0 && failures == 0 ? 0 : 1;
}

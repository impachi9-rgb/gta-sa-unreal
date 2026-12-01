// CPlayerInfo::Process's money roll-up and clamp against the executable
// (tools/prepare_money_oracle.py, docs/notes/money.ru.md), bit for bit.
#include "Hud.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: money_comparison <fixture>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        if (line.rfind("roll", 0) == 0) {
            std::string tag;
            words >> tag;
            std::int32_t display = 350, expected = 0;
            int frames = 0;
            while (words >> expected) {
                display = sa::ui::StepDisplayMoney(250350, display);
                ++frames;
                if (display != expected) {
                    std::printf("roll frame %d: %d, exe %d\n", frames, display, expected);
                    ++failures;
                    break;
                }
            }
            std::printf("roll-up of 250000: %d frames\n", frames);
            continue;
        }
        std::int64_t money, display, stepped, clampedMoney, clampedDisplay;
        if (!(words >> money >> display >> stepped >> clampedMoney >> clampedDisplay)) {
            continue;
        }
        ++cases;
        const std::int32_t s = sa::ui::StepDisplayMoney(static_cast<std::int32_t>(money), static_cast<std::int32_t>(display));
        const std::int32_t cm = sa::ui::ClampPlayerMoney(static_cast<std::int32_t>(money));
        const std::int32_t cd = sa::ui::ClampPlayerMoney(s);
        if (s != stepped || cm != clampedMoney || cd != clampedDisplay) {
            if (++failures <= 10) {
                std::printf("money %lld display %lld: port %d %d %d, exe %lld %lld %lld\n", money, display, s, cm, cd,
                            stepped, clampedMoney, clampedDisplay);
            }
        }
    }
    std::printf("%d cases, %d failures\n", cases, failures);
    return cases > 0 && failures == 0 ? 0 : 1;
}

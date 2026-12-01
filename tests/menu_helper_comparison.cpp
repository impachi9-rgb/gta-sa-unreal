#include "FrontendMenu.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

// sa::ui::ChooseMenuHelperText against CMenuManager::DisplayHelperText (0x57E240) of gta_sa.exe
// 1.0 US run in Unicorn (tools/prepare_menu_helper_oracle.py): the text key, its alpha, the distance
// above the bottom and the helper index and alpha it leaves. Argument: fixture file.
int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: menu_helper_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string tag, equals;
        std::int32_t helper = 0, alpha = 0, page = 0, action = 0, step = 0;
        in >> tag >> helper >> alpha >> page >> action >> step >> equals;
        std::string expected;
        std::getline(in, expected);
        if (!expected.empty() && expected[0] == ' ') {
            expected.erase(0, 1);
        }
        if (tag != "helper" || equals != "=") {
            std::cerr << "bad fixture line\n";
            return 1;
        }
        const sa::ui::MenuHelperTextChoice choice = sa::ui::ChooseMenuHelperText(helper, alpha, step, action, page);
        std::ostringstream actual;
        actual << choice.key << ' ' << int(choice.alpha) << ' ' << std::hex << std::setw(8) << std::setfill('0')
               << std::bit_cast<std::uint32_t>(choice.fromBottom) << std::dec << ' ' << helper << ' ' << alpha;
        ++cases;
        if (actual.str() != expected) {
            if (++failed <= 8) {
                std::cerr << line << "\n  port: " << actual.str() << '\n';
            }
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " menu helper texts match the executable\n";
    return failed == 0 ? 0 : 1;
}

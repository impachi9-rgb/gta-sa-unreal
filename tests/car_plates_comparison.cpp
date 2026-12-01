// sa::carplates against CCustomCarPlateMgr of gta_sa.exe 1.0 US (bug 292). Without a fixture the
// behaviour checks run alone; with tools/prepare_car_plates_oracle.py's fixture every character
// position, 400 plate texts with their rand() state and the plate back choices are compared.
#include "CarPlates.h"
#include "Weather.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

void Behaviour() {
    using namespace sa::carplates;
    Check(CharacterPositionInCharSet('A').column == 0 && CharacterPositionInCharSet('A').row == 0, "A at 0,0");
    Check(CharacterPositionInCharSet('z').column == 1 && CharacterPositionInCharSet('z').row == 6, "z as Z at 1,6");
    Check(CharacterPositionInCharSet('9').column == 3 && CharacterPositionInCharSet('9').row == 8, "9 at 3,8");
    Check(CharacterPositionInCharSet(' ').column == 0 && CharacterPositionInCharSet(' ').row == 9, "space blank");

    // The charset's pixel holds its own coordinates; the plate must take character i's cell.
    std::vector<std::uint32_t> charset(kCharsetWidth * kCharsetHeight);
    for (int y = 0; y < kCharsetHeight; ++y) {
        for (int x = 0; x < kCharsetWidth; ++x) {
            charset[y * kCharsetWidth + x] = static_cast<std::uint32_t>(y << 16 | x);
        }
    }
    std::vector<std::uint32_t> plate(kPlateWidth * kPlateHeight);
    Check(RenderPlateText("AB12 3CD", charset, plate), "render");
    // '1' is cell (3,6): x 24.., y 96..; it is character 2 at plate x 16..
    Check(plate[5 * kPlateWidth + 16 + 3] == static_cast<std::uint32_t>((96 + 5) << 16 | (24 + 3)), "1 copied");
    // ' ' is the blank cell (0,9).
    Check(plate[0 * kPlateWidth + 32] == static_cast<std::uint32_t>(144 << 16 | 0), "space copied");
    Check(!RenderPlateText("AB12 3CD", std::span<const std::uint32_t>(charset.data(), 10), plate), "short charset");

    sa::CrtRandom random(1);
    char text[9]{};
    Check(!GeneratePlateText(text, 3, random) && random.State() == 1, "length 3 refused without rand");
    Check(GeneratePlateText(text, 8, random) && std::string(text) == "AM17 5LI", "seed 1 text");
    Check(PlateDesign(0xFF, 1) == 2 && PlateDesign(0xFF, 3) == 1 && PlateDesign(0xFF, 2) == 0 && PlateDesign(1, 1) == 1,
          "designs");
}

int Compare(const char* path) {
    std::ifstream in(path);
    std::string line;
    int rows = 0, mismatches = 0;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string kind;
        row >> kind;
        ++rows;
        bool same = true;
        if (kind == "C") {
            int character, column, rowIndex;
            row >> character >> column >> rowIndex;
            const auto at = sa::carplates::CharacterPositionInCharSet(static_cast<std::uint8_t>(character));
            same = at.column == column && at.row == rowIndex;
        } else if (kind == "T") {
            std::uint32_t seed, after;
            int bytes[8];
            row >> seed;
            for (int& b : bytes) {
                row >> b;
            }
            row >> after;
            sa::CrtRandom random(seed);
            char text[9]{};
            sa::carplates::GeneratePlateText(text, 8, random);
            for (int i = 0; i < 8; ++i) {
                same = same && static_cast<std::uint8_t>(text[i]) == bytes[i];
            }
            same = same && random.State() == after;
        } else if (kind == "D") {
            int level, design, chosen;
            row >> level >> design >> chosen;
            same = sa::carplates::PlateDesign(static_cast<std::uint8_t>(design), level) == chosen;
        } else {
            std::fprintf(stderr, "bad line %d\n", rows);
            return 1;
        }
        if (!same && ++mismatches <= 10) {
            std::fprintf(stderr, "mismatch: %s\n", line.c_str());
        }
    }
    std::printf("car plates: %d rows, %d mismatches\n", rows, mismatches);
    return rows > 0 && mismatches == 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    Behaviour();
    int result = failures == 0 ? 0 : 1;
    if (argc > 1) {
        result |= Compare(argv[1]);
    }
    return result;
}

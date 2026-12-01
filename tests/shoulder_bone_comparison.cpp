#include "AnimBlendClump.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// sa::ShoulderBoneMatrix against CPed::ShoulderBoneRotation (0x5DF560) of gta_sa.exe 1.0 US run
// in Unicorn (tools/prepare_shoulder_bone_oracle.py): the breast bone's whole RwMatrix, bit for
// bit. Argument: fixture file.
namespace {

std::uint32_t Hex(std::istream& in) {
    std::string token;
    in >> token;
    return static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
}

sa::Vector3 V(std::istream& in) {
    const float x = std::bit_cast<float>(Hex(in));
    const float y = std::bit_cast<float>(Hex(in));
    const float z = std::bit_cast<float>(Hex(in));
    return {x, y, z};
}

sa::AnimRwMatrix M(std::istream& in) {
    sa::AnimRwMatrix m;
    m.right = V(in);
    m.flags = Hex(in);
    m.up = V(in);
    Hex(in);
    m.at = V(in);
    Hex(in);
    m.pos = V(in);
    Hex(in);
    return m;
}

std::string Text(const sa::AnimRwMatrix& m) {
    char buffer[16 * 9 + 1];
    const auto b = [](float v) { return std::bit_cast<std::uint32_t>(v); };
    std::snprintf(buffer, sizeof(buffer),
                  "%08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x", b(m.right.x),
                  b(m.right.y), b(m.right.z), m.flags, b(m.up.x), b(m.up.y), b(m.up.z), 0u, b(m.at.x), b(m.at.y),
                  b(m.at.z), 0u, b(m.pos.x), b(m.pos.y), b(m.pos.z), 0u);
    return buffer;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: shoulder_bone_comparison <fixture>\n";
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
        in >> tag;
        const sa::AnimRwMatrix arm = M(in);
        const sa::AnimRwMatrix clavicle = M(in);
        in >> equals;
        std::string expected;
        std::getline(in, expected);
        expected.erase(0, 1);
        if (tag != "shoulder" || equals != "=") {
            std::cerr << "bad fixture line: " << line << '\n';
            return 1;
        }
        const std::string actual = Text(sa::ShoulderBoneMatrix(arm, clavicle));
        ++cases;
        if (actual != expected) {
            if (++failed <= 8) {
                std::cerr << "exe:  " << expected << "\nport: " << actual << '\n';
            }
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " shoulder bones match the executable\n";
    return failed == 0 ? 0 : 1;
}

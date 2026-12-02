#include "CoreGeometry.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>

namespace {

bool Compare(std::istream& input, const char* operation, unsigned row, std::uint32_t actual) {
    std::uint32_t expected{};
    if (input >> expected && actual == expected) return true;
    std::fprintf(stderr, "%s case %u: got %08x, expected %08x\n", operation, row, actual, expected);
    return false;
}

template <typename... Values>
bool CompareFloats(std::istream& input, const char* operation, unsigned row, Values... values) {
    return (Compare(input, operation, row, std::bit_cast<std::uint32_t>(values)) && ...);
}

}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    for (unsigned row = 0; row < 1024; ++row) {
        std::array<float, 18> values{};
        for (auto& value : values) {
            std::uint32_t word{};
            if (!(input >> word)) return 2;
            value = std::bit_cast<float>(word);
        }
        const auto& [left, bottom, right, top, clipLeft, clipBottom, clipRight, clipTop,
                    x, y, mx, my, ax, ay, az, bx, by, bz] = values;
        const sa::RectBounds original{left, bottom, right, top};
        const sa::Point2 point{x, y};
        const auto center = original.Center();
        if (!Compare(input, "IsFlipped", row, original.IsFlipped()) ||
            !Compare(input, "Contains", row, original.Contains(point)) ||
            !Compare(input, "Contains with margin", row, original.Contains(point, mx)) ||
            !CompareFloats(input, "Center", row, center.x, center.y)) return 1;
        auto rect = original;
        if (&rect.Restrict({clipLeft, clipBottom, clipRight, clipTop}) != &rect ||
            !CompareFloats(input, "Restrict", row, rect.left, rect.bottom, rect.right, rect.top)) return 1;
        rect = original;
        rect.Resize(mx, my);
        if (!CompareFloats(input, "Resize", row, rect.left, rect.bottom, rect.right, rect.top)) return 1;
        rect.SetFromCenter(point, my);
        if (!CompareFloats(input, "SetFromCenter", row, rect.left, rect.bottom, rect.right, rect.top)) return 1;
        const sa::Vector3 a{ax, ay, az}, b{bx, by, bz};
        const auto sum = sa::VectorSum(a, b);
        const auto difference = sa::VectorDifference(a, b);
        const auto cross = sa::VectorCross(a, b);
        if (!CompareFloats(input, "Magnitude2D", row, sa::Magnitude2D(a)) ||
            !CompareFloats(input, "VectorSum", row, sum.x, sum.y, sum.z) ||
            !CompareFloats(input, "VectorDifference", row, difference.x, difference.y, difference.z) ||
            !CompareFloats(input, "VectorCross", row, cross.x, cross.y, cross.z)) return 1;
    }
    std::string extra;
    if (input >> extra || !input.eof()) return 2;
    std::puts("Core geometry: 1024 cases, eleven executable functions compared");
}

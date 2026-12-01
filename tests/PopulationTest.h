#pragma once
#include "PopCycle.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

namespace population_test {
inline int failures{};
inline unsigned operation{};
inline void Check(bool value, const char* message) {
    if (!value && failures++ < 30) std::cerr << operation << ": " << message << '\n';
}
inline std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    Check(file.good(), "input opens");
    return {std::istreambuf_iterator<char>(file), {}};
}
inline float Float(std::istream& input) {
    unsigned value{};
    input >> value;
    return std::bit_cast<float>(value);
}
inline int Int(std::istream& input) {
    int v{};
    input >> v;
    return v;
}
inline std::string Table() {
    std::string text;
    for (unsigned i = 0; i < 480; ++i)
        text += "40 30 100 100 100 100 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n";
    return text;
}
inline void Info(std::istream& input, sa::ZoneInfo& info) {
    for (auto& density : info.gangDensity)
        density = static_cast<std::uint8_t>(Int(input));
    info.dealerDensity = static_cast<std::uint8_t>(Int(input));
    info.flags = static_cast<std::uint8_t>(Int(input));
    info.raceFlags = static_cast<std::uint8_t>(Int(input));
}
void PopOracle(const std::filesystem::path& fixture, const std::filesystem::path& data);
void GroupsOracle(const std::filesystem::path& fixture, const std::filesystem::path& data);
}

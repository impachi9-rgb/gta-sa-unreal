#include "BmxLifecycle.h"
#include <array>
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::uint32_t Read() {
        std::uint32_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::uint32_t value) {
        const auto expected = Read();
        if (value != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(value));
    }
};
bool Behavior() {
    if (sa::SetUpBmxWheelColModel() || sa::BurstBmxTyre(255, true)) return false;
    sa::BlowUpBmx(-1, true);
    std::vector<unsigned> calls;
    unsigned marker = 7;
    const sa::BmxDestructionServices services{
        [&] { calls.push_back(0); marker *= 2; },
        [&] { calls.push_back(1); marker += 3; }
    };
    sa::DestroyBmx(services);
    return calls == std::vector<unsigned>{0, 1} && marker == 17;
}
}

int main(int argc, char** argv) {
    if (argc == 1) {
        if (!Behavior()) return 1;
        std::cout << "BMX behavior: inert overrides and ordered destruction passed\n";
        return 0;
    }
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::array<unsigned, 4> coverage{};
    std::size_t cases = 0;
    std::uint32_t operation = 0;
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            operation = row.Read();
            const auto piece = static_cast<std::uint8_t>(row.Read());
            const bool physical = row.Read() != 0;
            const auto culprit = std::bit_cast<std::int32_t>(row.Read());
            const bool cutscene = row.Read() != 0;
            auto marker = row.Read();
            std::vector<std::uint32_t> events;
            const sa::BmxDestructionServices services{
                [&] { events.insert(events.end(), {0, marker}); marker ^= 0xA5A5A5A5u; },
                [&] { events.insert(events.end(), {1, marker}); marker += 3u; }
            };
            ++coverage.at(operation);
            std::uint32_t result = 0;
            switch (operation) {
            case 0: result = sa::SetUpBmxWheelColModel(); break;
            case 1: result = sa::BurstBmxTyre(piece, physical); break;
            case 2: sa::BlowUpBmx(culprit, cutscene); break;
            case 3: sa::DestroyBmx(services); break;
            default: return 2;
            }
            row.Check(result);
            row.Check(marker);
            row.Check(static_cast<std::uint32_t>(events.size()));
            for (const auto event : events) row.Check(event);
            std::string extra;
            if (row.input >> extra) throw std::runtime_error("trailing fixture data");
            ++cases;
        }
        for (const auto count : coverage) if (count != 512) throw std::runtime_error("incomplete coverage");
    } catch (const std::exception& error) {
        std::cerr << "case " << cases << ", operation " << operation << ": " << error.what() << '\n';
        return 1;
    }
    std::cout << "BMX lifecycle: " << cases << " cases, 4 functions, 0 mismatches\n";
}

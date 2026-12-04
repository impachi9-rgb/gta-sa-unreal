#include "Stats.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::uint32_t Read() {
        std::uint32_t result{};
        if (!(input >> result)) throw std::runtime_error("incomplete fixture");
        return result;
    }
    std::int32_t Signed() { return std::bit_cast<std::int32_t>(Read()); }
    float Float() { return std::bit_cast<float>(Read()); }
    void Check(std::uint32_t result) {
        const auto expected = Read();
        if (result != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(result));
    }
};
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t rows = 0;
    std::array<std::size_t, 8> coverage{};
    std::string line, operation;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            if (!(row.input >> operation)) return 2;
            if (operation == "id") {
                ++coverage[0];
                const auto id = static_cast<std::uint16_t>(row.Read());
                row.Check(sa::Stats::IsStatFloat(id));
                row.Check(sa::Stats::IsStatCapped(id));
                std::string name;
                if (!(row.input >> name) || name != sa::Stats::GetStatID(id))
                    throw std::runtime_error("stat ID name mismatch");
            } else if (operation == "time") {
                ++coverage[1];
                const auto value = row.Signed();
                row.Check(static_cast<std::uint32_t>(sa::Stats::ConvertToMins(value)));
                row.Check(static_cast<std::uint32_t>(sa::Stats::ConvertToSecs(value)));
            } else if (operation == "visible") {
                ++coverage[2];
                const auto id = static_cast<std::uint8_t>(row.Read());
                const bool german = row.Read() != 0;
                row.Check(sa::Stats::SafeToShowThisStat(id, german));
            } else if (operation == "mission") {
                ++coverage[3];
                sa::Stats stats;
                const auto id = static_cast<std::uint8_t>(row.Read());
                for (auto& value : stats.missionsAttempted) value = row.Signed();
                row.Check(stats.GetTimesMissionAttempted(id));
                stats.RegisterMissionAttempted(id);
                for (const auto value : stats.missionsAttempted) row.Check(static_cast<std::uint32_t>(value));
                row.Check(stats.GetTimesMissionAttempted(id));
                stats.RegisterMissionPassed(id);
                stats.RegisterMissionAttempted(id);
                for (const auto value : stats.missionsAttempted) row.Check(static_cast<std::uint32_t>(value));
                row.Check(stats.GetTimesMissionAttempted(id));
            } else if (operation == "radio") {
                ++coverage[4];
                sa::Stats stats;
                const auto id = row.Read();
                for (auto& value : stats.favoriteRadio) value = row.Signed();
                auto radio = stats.GetFullFavoriteRadioStationList();
                if (radio.data() != stats.favoriteRadio.data() || radio.size() != 14)
                    throw std::runtime_error("radio list is not a view");
                radio[id] = row.Signed();
                for (const auto value : stats.favoriteRadio) row.Check(static_cast<std::uint32_t>(value));
            } else if (operation == "threshold") {
                ++coverage[5];
                float stored = row.Float();
                const float value = row.Float();
                row.Check(sa::Stats::CheckForThreshold(stored, value));
                row.Check(std::bit_cast<std::uint32_t>(stored));
            } else if (operation == "progress") {
                ++coverage[6];
                sa::Stats stats;
                stats.floats[0] = row.Float();
                stats.floats[1] = row.Float();
                row.Check(std::bit_cast<std::uint32_t>(stats.GetPercentageProgress()));
            } else if (operation == "rating") {
                ++coverage[7];
                sa::Stats stats;
                for (const auto id : {177, 133, 135, 159, 158, 124, 153, 152, 151, 137, 126, 128})
                    stats.ints[static_cast<std::size_t>(id - 120)] = row.Signed();
                stats.player.money = row.Signed();
                stats.player.cheated = row.Read() != 0;
                stats.floats[0] = row.Float();
                stats.floats[1] = row.Float();
                row.Check(static_cast<std::uint32_t>(stats.FindCriminalRatingNumber()));
            } else return 2;
            std::string extra;
            if (row.input >> extra) throw std::runtime_error("trailing fixture data");
            ++rows;
        }
        for (const auto count : coverage) if (count == 0) throw std::runtime_error("missing coverage");
        if (coverage[0] != 65536 || coverage[2] != 1024 || coverage[3] != 1000)
            throw std::runtime_error("incomplete ID/mission coverage");
    } catch (const std::exception& error) {
        std::cerr << "row " << rows << ", " << operation << ": " << error.what() << '\n';
        return 1;
    }
    std::cout << "stats queries: " << rows << " rows, 13 functions, 0 mismatches\n";
}

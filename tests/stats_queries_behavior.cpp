#include "Stats.h"
#include <bit>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void Require(bool condition) {
    if (!condition) throw std::runtime_error("CStats query contract failed");
}
}
int main() {
    try {
        sa::Stats stats;
        stats.missionsAttempted[99] = std::numeric_limits<std::int32_t>::max();
        stats.RegisterMissionAttempted(99);
        Require(stats.missionsAttempted[99] == std::numeric_limits<std::int32_t>::min());
        Require(stats.GetTimesMissionAttempted(99) == 0);
        stats.missionsAttempted[99] = 511;
        Require(stats.GetTimesMissionAttempted(99) == 255);
        stats.RegisterMissionPassed(99);
        stats.RegisterMissionAttempted(99);
        Require(stats.missionsAttempted[99] == -1 && stats.GetTimesMissionAttempted(99) == 255);
        auto radio = stats.GetFullFavoriteRadioStationList();
        radio[13] = -12;
        Require(stats.favoriteRadio[13] == -12);
        float stored = -0.0f;
        Require(!sa::Stats::CheckForThreshold(stored, 40.0f));
        Require(std::bit_cast<std::uint32_t>(stored) == 0x80000000u);
        Require(sa::Stats::CheckForThreshold(stored, std::nextafter(40.0f, 100.0f)));
        stored = std::bit_cast<float>(0x7fc12345u);
        Require(!sa::Stats::CheckForThreshold(stored, 1.0f));
        Require(std::bit_cast<std::uint32_t>(stored) == 0x7fc12345u);
        Require(sa::Stats::GetStatID(81) == "stat_f_81");
        Require(sa::Stats::GetStatID(82) == "stat_i_82");
        Require(sa::Stats::GetStatID(65535) == "stat_i_65535");
        Require(!sa::Stats::SafeToShowThisStat(167, true));
        Require(sa::Stats::SafeToShowThisStat(167, false));
        stats.floats[0] = 1.0f;
        stats.floats[1] = std::numeric_limits<float>::max();
        // Direct EXE oracle: the FDIV intermediate keeps the extended exponent.
        Require(std::bit_cast<std::uint32_t>(stats.GetPercentageProgress()) == 0x02c80002u);
        stats.floats[0] = stats.floats[1] = 0.0f;
        stats.ints[124 - 120] = 16777217;
        // Direct EXE oracle: FILD(16777217) then FMUL(30), not float(16777217) first.
        Require(stats.FindCriminalRatingNumber() == 503316512);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "CStats query behavior: mission wrap/sentinel/byte, radio view, threshold, x87 regressions passed\n";
}

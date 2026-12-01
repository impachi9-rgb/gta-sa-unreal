#pragma once

#include "SaCoreExport.h"
#include "GxtText.h"
#include "Stats.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// The stats pages of the pause menu: CStats::ConstructStatLine (0x55A780) and BuildStatLine
// (0x559230) as the 1.0 US executable builds a page's lines, with the page tables it reads
// (0x8CD8A0..0x8CDE08). docs/notes/pause-menu-pages.ru.md.
namespace sa {

// One row of a stats page table (6 bytes in the image).
struct StatDisplayEntry {
    std::int16_t id{};          // the stat; -99 ends a table
    std::uint8_t format{};      // how the value is printed (1 %.2f, 3 money, 5 weight, 6 miles,
                                // 7 distance, 9 time, 10 a bar; anything else %d)
    std::uint8_t alwaysShow{};  // 0: the line is left out while the stat is not above 0
    std::uint8_t special{};     // the line is built by a case of its own
};
// The tables of pages 0..6; any other page reads the eighth (0x8CDE08).
SA_CORE_API const std::vector<StatDisplayEntry>& StatDisplayPage(std::uint8_t page);

// What ConstructStatLine reads from the rest of the game.
struct StatLineWorld {
    bool metric{};                        // CLocalisation::Metric: FrontEndMenuManager +0x84 (0xBA67CC)
    bool germanGame{};                    // CLocalisation::GermanGame (0x56D200)
    std::uint32_t timeInMilliseconds{};   // CTimer::m_snTimeInMilliseconds (0xB7CB84), stat 320
    float playerArmour{};                 // CWorld::Players[0].m_pPed->m_fArmour (+0x548), stat 164
    // The player's weapon in its active slot (+0x718, the slot's type at +0x5A0), stat 328.
    std::int32_t activeWeaponType{};
    // CPed::GetWeaponSkill (0x5E3B60) of the player for a weapon type (stats 328 and 329):
    // 0 poor, 1 standard, 2 professional.
    std::function<std::int8_t(std::int32_t)> weaponSkill;
    std::int32_t tagsSprayed{};           // CTagManager::ms_numTagged (0xA9AD74), stat 322
    std::int32_t tagsTotal{};             // CTagManager::ms_numTags (0xA9AD70)
    std::int32_t stuntJumpsTotal{};       // CStuntJumpManager::m_iNumJumps (0xA9A89C), stats 144, 145
    std::array<std::int32_t, 3> gangRatings{};          // CGangWars::GangRatings (0x96AB38)
    std::array<std::int32_t, 3> gangRatingStrength{};   // CGangWars::GangRatingStrength (0x96AB2C)
    float territoryUnderControl{};        // CGangWars::TerritoryUnderControlPercentage (0x96AB9C)
    // CAudioEngine::GetRadioStationListenTimes (0x507020): 14 stations.
    std::array<std::int32_t, 14> radioListenTimes{};
};

// The three buffers ConstructStatLine leaves for PrintStats: gString (0xC1B100, the label),
// gString2 (0xC1AED8, the value) and the stat of a bar line (0xB794CC, 0 for none). Kept
// between calls as the executable keeps them; a call that finds no line leaves what an earlier
// case wrote.
struct StatLineBuffers {
    std::vector<ui::GxtChar> label{0};
    std::vector<ui::GxtChar> value{0};
    std::uint16_t barStat{};
};

// CStats::ConstructStatLine (0x55A780): builds line `line` of `page` into `out` and returns 0,
// or returns the number of lines the page has when it has no such line (99999 counts them).
// Calls PopulateFavoriteRadioStationList, which copies world.radioListenTimes into
// stats.favoriteRadio as the executable does.
SA_CORE_API std::int32_t ConstructStatLine(Stats& stats, const StatLineWorld& world, const ui::GxtText& text,
                                           std::int32_t line, std::uint8_t page, StatLineBuffers& out);

// CStats::PopulateFavoriteRadioStationList (0x558EC0): copies the listen times, true when all
// are zero. FindMost/LeastFavoriteRadioStation (0x558FA0, 0x559010) over stations 1..12.
SA_CORE_API bool PopulateFavoriteRadioStationList(Stats& stats, const std::array<std::int32_t, 14>& listenTimes);
SA_CORE_API std::int32_t FindMostFavoriteRadioStation(const Stats& stats);
SA_CORE_API std::int32_t FindLeastFavoriteRadioStation(const Stats& stats);
// CStats::FindCriminalRatingString (0x55A210): the GXT key of the rating's name.
SA_CORE_API const char* FindCriminalRatingString(const Stats& stats);
// CAERadioTrackManager::GetRadioStationNameKey (0x4E8380): FEA_NON (13), FEA_MP3 (12), FEA_R<n-1>.
SA_CORE_API std::string GetRadioStationNameKey(std::int8_t station);

namespace ui {
// 0x719240: a GXT string with every "~x~" formatting token removed. The executable scans on
// past the end of a string with an unclosed '~'; the port stops at its end.
SA_CORE_API void StripFormattingTokens(std::vector<GxtChar>& text);
// 0x69F7E0: a GXT string as text for sprintf, the accented GXT letters mapped to Windows-1252,
// at most 255 characters.
SA_CORE_API std::string GxtToAsciiAccented(const GxtChar* text);
}

}

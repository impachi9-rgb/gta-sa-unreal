#include "StatsDisplay.h"

#include "ExeTablesInternal.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

// Read from the reviewed gta_sa.exe 1.0 US; gta-reversed (which has no body for
// ConstructStatLine) is the map of names only. docs/notes/pause-menu-pages.ru.md.
namespace sa {
namespace {

using ui::GxtChar;

// The page tables 0x8CD8A0, 0x8CD938, 0x8CD9B0, 0x8CD9D8, 0x8CDA70, 0x8CDAC8, 0x8CDBF8 and
// 0x8CDE08 (6-byte rows up to a -99 id, left out here), from the player's executable (ExeTables.h).
constexpr std::uint32_t kPageAddresses[8]{0x8CD8A0, 0x8CD938, 0x8CD9B0, 0x8CD9D8,
                                          0x8CDA70, 0x8CDAC8, 0x8CDBF8, 0x8CDE08};
std::array<std::vector<StatDisplayEntry>, 8> kPages; // per-process: read once from the player's executable

// 0x55B6F8: in a German game the stats 167..209 whose byte is 0 are left out (the low byte of
// the id is what the executable indexes by).
constexpr std::array<std::uint8_t, 43> kGermanShown{0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                                     1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};

// _ftol (0x821B40) as its callers read it: the low 32 bits of the 64-bit result, 0 for NaN
// and values out of the 64-bit range (0x8000000000000000).
std::int32_t Ftol(double v) {
    if (!std::isfinite(v) || v >= 9223372036854775808.0 || v < -9223372036854775808.0) {
        return 0;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(v))));
}

// CStats::GetStatValue (0x558E40) as the x87 stack holds it: a float stat as it is, an int stat
// exactly (FILD), not rounded to a float.
double StatExact(const Stats& stats, std::uint16_t id) {
    if (id < 82) {
        return stats.floats[id];
    }
    return id >= 120 && id < 343 ? static_cast<double>(stats.ints[id - 120]) : 0.0;
}
std::int32_t IntStat(const Stats& stats, std::uint16_t id) { return stats.ints[id - 120]; }

// A product the x87 rounds to single precision (the image runs with precision control 24).
float Single(double v) { return static_cast<float>(v); }

template <class... Args>
std::string Format(const char* format, Args... args) {
    char buffer[512];
    std::snprintf(buffer, sizeof buffer, format, args...);
    return buffer;
}

// "%d" given a double, as the weight lines pass one: sprintf reads the low half of its bits.
std::int32_t LowHalf(double v) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(std::bit_cast<std::uint64_t>(v)));
}

std::vector<GxtChar> Copy(const GxtChar* text) {
    std::vector<GxtChar> out;
    for (; text && *text; ++text) {
        out.push_back(*text);
    }
    out.push_back(0);
    return out;
}

std::string LabelKey(std::int16_t id) {
    // 0x55A820: "STAT00%d", "STAT0%d", "STAT%d" by the signed id.
    return Format(id < 10 ? "STAT00%d" : id < 100 ? "STAT0%d" : "STAT%d", static_cast<int>(id));
}

std::string WeaponKey(std::int32_t index) {
    return Format(index < 10 ? "STWE00%d" : index < 100 ? "STWE0%d" : "STWE%d", static_cast<int>(index));
}

std::string OutOf(const ui::GxtText& text, std::int32_t done, std::int32_t total) {
    return Format(" %d %s %d", static_cast<int>(done), ui::GxtToAsciiAccented(text.Get("FEST_OO")).c_str(),
                  static_cast<int>(total));
}

std::string Time(std::int32_t first, std::int32_t second) {
    // BuildStatLine's two-value form (0x5594B0): "%d:%d", "%d:0%d" below 10.
    return Format(second < 10 ? "%d:0%d" : "%d:%d", static_cast<int>(first), static_cast<int>(second));
}

// The end of most cases (0x55A8D4, 0x5594D7): the label from the line's key without its
// formatting tokens, the value text as it was printed.
std::int32_t Finish(const ui::GxtText& text, const std::string& key, const std::string& value, StatLineBuffers& out) {
    out.label = Copy(text.Get(key.c_str()));
    ui::StripFormattingTokens(out.label);
    out.value = ui::AsciiToGxt(value);
    return 0;
}
// 0x55B68F: a line with no label whose value is the text of a key.
std::int32_t ValueOnly(const ui::GxtText& text, const std::string& key, StatLineBuffers& out) {
    out.label = {0};
    out.value = Copy(text.Get(key.c_str()));
    return 0;
}

}

const std::vector<StatDisplayEntry>& StatDisplayPage(std::uint8_t page) {
    return kPages[page <= 6 ? page : 7];
}

bool PopulateFavoriteRadioStationList(Stats& stats, const std::array<std::int32_t, 14>& listenTimes) {
    bool allZero = true;
    for (std::size_t i = 0; i < 14; ++i) {
        stats.favoriteRadio[i] = listenTimes[i];
        if (listenTimes[i] != 0) {
            allZero = false;
        }
    }
    return allZero;
}

std::int32_t FindMostFavoriteRadioStation(const Stats& stats) {
    std::int32_t station = 1, longest = 0;
    for (std::int32_t i = 1; i <= 12; ++i) {
        if (longest < stats.favoriteRadio[i]) {
            station = i;
            longest = stats.favoriteRadio[i];
        }
    }
    return station;
}

std::int32_t FindLeastFavoriteRadioStation(const Stats& stats) {
    std::int32_t station = 1, shortest = stats.favoriteRadio[1];
    for (std::int32_t i = 1; i <= 12; ++i) {
        if (stats.favoriteRadio[i] < shortest) {
            station = i;
            shortest = stats.favoriteRadio[i];
        }
    }
    return station;
}

const char* FindCriminalRatingString(const Stats& stats) {
    const std::int32_t r = stats.FindCriminalRatingNumber();
    if (r < 0) {
        if (-500 < r) return "RATNG53";
        if (-2000 < r) return "RATNG54";
        if (-4000 < r) return "RATNG55";
        if (r < -5999) return "RATNG57";
        return "RATNG56";
    }
    static constexpr std::int32_t kBelow[] = {20, 50, 75, 100, 120, 150, 200, 240, 270, 300, 335, 370, 400, 450, 500,
                                              550, 600, 610, 650, 700, 850, 1000, 1005, 1150};
    static constexpr const char* kKeys[] = {"RATNG1", "RATNG2", "RATNG3", "RATNG4", "RATNG5", "RATNG6",
                                            "RATNG7", "RATNG8", "RATNG9", "RATNG10", "RATNG11", "RATNG12",
                                            "RATNG13", "RATNG14", "RATNG15", "RATNG16", "RATNG17", "RATNG18",
                                            "RATNG19", "RATNG20", "RATNG21", "RATNG22", "RATNG23", "RATNG24"};
    for (std::size_t i = 0; i < std::size(kBelow); ++i) {
        if (r < kBelow[i]) return kKeys[i];
    }
    if (r < 1300) return IntStat(stats, 133) > 0 ? "RATNG25" : "RATNG24";
    static constexpr std::int32_t kBelow2[] = {1500, 1700, 2000, 2100, 2300, 2500, 2750, 3000, 3500, 4000, 5000,
                                               7500, 10000, 20000, 30000, 40000, 50000, 65000, 80000, 100000,
                                               150000, 200000, 300000, 375000};
    static constexpr const char* kKeys2[] = {"RATNG26", "RATNG27", "RATNG28", "RATNG29", "RATNG30", "RATNG31",
                                             "RATNG32", "RATNG33", "RATNG34", "RATNG35", "RATNG36", "RATNG37",
                                             "RATNG38", "RATNG39", "RATNG40", "RATNG41", "RATNG42", "RATNG43",
                                             "RATNG44", "RATNG45", "RATNG46", "RATNG47", "RATNG48", "RATNG49"};
    for (std::size_t i = 0; i < std::size(kBelow2); ++i) {
        if (r < kBelow2[i]) return kKeys2[i];
    }
    if (r < 500000) {
        // 0x55A702: more than 10 hours in stat 169.
        const std::int32_t hours = Ftol(Single(static_cast<double>(Single(static_cast<double>(IntStat(stats, 169)) *
                                                                          static_cast<double>(1.66666669e-05f))) *
                                               static_cast<double>(0.0166666675f)));
        return hours > 10 ? "RATNG50" : "RATNG49";
    }
    if (r < 1000000 || stats.player.money < 10000001) return "RATNG51";
    return "RATNG52";
}

std::string GetRadioStationNameKey(std::int8_t station) {
    if (station == 13) {
        return "FEA_NON";
    }
    if (station == 12) {
        return "FEA_MP3";
    }
    return Format("FEA_R%d", static_cast<int>(station) - 1);
}

namespace ui {

void StripFormattingTokens(std::vector<GxtChar>& text) {
    std::vector<GxtChar> out;
    for (std::size_t i = 0; i < text.size() && text[i]; ++i) {
        if (text[i] == '~') {
            ++i;
            while (i < text.size() && text[i] && text[i] != '~') {
                ++i;
            }
            if (i >= text.size() || !text[i]) {
                break;
            }
        } else {
            out.push_back(text[i]);
        }
    }
    out.push_back(0);
    text = std::move(out);
}

std::string GxtToAsciiAccented(const GxtChar* text) {
    std::string out;
    for (int i = 0; text && i <= 0xFE && text[i]; ++i) {
        const std::uint8_t c = text[i];
        std::uint8_t o;
        if (c < 0x80) o = c;
        else if (c < 0x84) o = static_cast<std::uint8_t>(c + 0x40);
        else if (c < 0x8E) o = static_cast<std::uint8_t>(c + 0x42);
        else if (c < 0x92) o = static_cast<std::uint8_t>(c + 0x44);
        else if (c < 0x96) o = static_cast<std::uint8_t>(c + 0x47);
        else if (c < 0x9B) o = static_cast<std::uint8_t>(c + 0x49);
        else if (c < 0xA5) o = static_cast<std::uint8_t>(c + 0x4B);
        else if (c < 0xA9) o = static_cast<std::uint8_t>(c + 0x4D);
        else if (c < 0xCD) o = static_cast<std::uint8_t>(c + 0x50);
        else if (c == 0xCD) o = 0xD1;
        else if (c == 0xCE) o = 0xF1;
        else o = c == 0xCF ? 0xBF : '#';
        if (o == 0) {
            break;   // a letter that wraps to 0 ends the string for the %s that reads it
        }
        out.push_back(static_cast<char>(o));
    }
    return out;
}

}

std::int32_t ConstructStatLine(Stats& stats, const StatLineWorld& world, const ui::GxtText& text, std::int32_t line,
                               std::uint8_t page, StatLineBuffers& out) {
    std::int32_t count = 0;
    const auto skill = [&](std::int32_t type) -> std::int8_t { return world.weaponSkill ? world.weaponSkill(type) : 0; };
    for (const StatDisplayEntry& entry : StatDisplayPage(page)) {
        const std::int16_t id = entry.id;
        const std::uint16_t uid = static_cast<std::uint16_t>(id);
        if (!entry.alwaysShow && !(StatExact(stats, uid) > 0.0)) {
            continue;   // 0x55A817: the stat is not above 0
        }
        const std::string key = LabelKey(id);
        if (world.germanGame) {
            const std::uint32_t german = static_cast<std::uint8_t>(id) - 0xA7u;
            if (german <= 0x2A && !kGermanShown[german]) {
                continue;
            }
        }
        out.barStat = 0;
        if (!entry.special) {
            // 0x55A899: the formats.
            if (count != line) {
                if (entry.format == 10) {
                    out.barStat = uid;   // set before the comparison (0x55A8A2)
                }
                ++count;
                continue;
            }
            const double v = StatExact(stats, uid);
            switch (entry.format) {
            case 1: return Finish(text, key, Format("%.2f", v), out);
            case 3: return Finish(text, key, Format("$%.2f", v), out);
            case 4: return Finish(text, key, Format("%d|", static_cast<int>(Ftol(v))), out);
            case 5: {
                const std::int32_t weight = Ftol(v);
                if (world.metric) {
                    const double kgs = Single(static_cast<double>(weight) * static_cast<double>(0.4536f));
                    return Finish(text, key, Format("%dkgs", static_cast<int>(LowHalf(kgs))), out);
                }
                return Finish(text, key, Format("%dlbs", static_cast<int>(weight)), out);
            }
            case 6: {
                const float miles = static_cast<float>(v);   // FSTP float (0x55AA19)
                return Finish(text, key,
                              Format("%.2f %s", static_cast<double>(miles),
                                     ui::GxtToAsciiAccented(text.Get("ST_MILE")).c_str()),
                              out);
            }
            case 7:
                if (world.metric) {
                    return Finish(text, key, Format("%.2fm", v), out);
                }
                return Finish(text, key, Format("%.2fft", static_cast<double>(Single(v * static_cast<double>(3.33333325f)))),
                              out);
            case 9: {
                const std::int32_t value = Ftol(v);
                return Finish(text, key, Time(Stats::ConvertToMins(value), Stats::ConvertToSecs(value)), out);
            }
            case 10:
                out.barStat = uid;
                return Finish(text, key, Format("%d", static_cast<int>(Ftol(v))), out);
            default:
                return Finish(text, key, Format("%d", static_cast<int>(Ftol(v))), out);
            }
        }
        // The special lines (0x55AAD0).
        if (id > 0x101) {
            switch (id) {
            case 320: {   // the time played (0x55AE7E)
                const std::uint32_t minutes = world.timeInMilliseconds / 60000u;
                if (count != line) { ++count; continue; }
                return Finish(text, key,
                              Time(static_cast<std::int32_t>(minutes) / 60, static_cast<std::int32_t>(minutes) % 60), out);
            }
            case 322:   // tags (0x55AE66)
                if (count != line) { ++count; continue; }
                return Finish(text, key, OutOf(text, world.tagsSprayed, world.tagsTotal), out);
            case 323: {   // the gang the player killed most of (0x55AEFB)
                std::int32_t type = 0;
                std::uint32_t most = 0;
                for (std::int32_t t = 7; t < 15; ++t) {
                    const std::uint32_t killed = static_cast<std::uint32_t>(stats.pedsKilled[t]);
                    if (killed > most) {
                        type = t;
                        most = killed;
                    }
                }
                if (type == 0) continue;
                if (count == line) return Finish(text, key, "", out);
                ++count;
                if (count == line) return ValueOnly(text, Format("ST_GNG%d", static_cast<int>(type - 7)), out);
                ++count;
                continue;
            }
            case 324: {   // gang members killed (0x55B005)
                if (count != line) { ++count; continue; }
                std::uint32_t sum = 0;
                for (std::int32_t t = 7; t <= 15; ++t) sum += static_cast<std::uint32_t>(stats.pedsKilled[t]);
                return Finish(text, key, Format("%d", static_cast<int>(static_cast<std::int32_t>(sum))), out);
            }
            case 325:   // 0x55B07A
                if (count != line) { ++count; continue; }
                return Finish(text, key, Format("%d", static_cast<int>(stats.pedsKilled[20])), out);
            case 326:   // the favourite radio station (0x55B344)
            case 327: { // the least favourite (0x55B388)
                if (PopulateFavoriteRadioStationList(stats, world.radioListenTimes)) continue;
                if (count == line) return Finish(text, key, "", out);
                ++count;
                const std::int32_t station =
                    id == 326 ? FindMostFavoriteRadioStation(stats) : FindLeastFavoriteRadioStation(stats);
                const std::string radio = GetRadioStationNameKey(static_cast<std::int8_t>(station));
                if (count == line) return ValueOnly(text, radio, out);
                ++count;
                continue;
            }
            case 328: {   // the weapon in hand and its skill (0x55B3CC)
                const std::uint16_t type16 = static_cast<std::uint16_t>(world.activeWeaponType);
                std::uint8_t index;
                if (type16 == 32) {
                    index = 0x1C;
                } else if (type16 < 22 || type16 > 32) {
                    continue;
                } else {
                    index = static_cast<std::uint8_t>(type16);
                }
                index = static_cast<std::uint8_t>(index - 0x15);
                if (count == line) {
                    const std::uint16_t statId = static_cast<std::uint16_t>(index + 0x44);
                    return Finish(text, key, Format("%d", static_cast<int>(Ftol(StatExact(stats, statId)))), out);
                }
                ++count;
                if (world.activeWeaponType == 32) index = 11;
                const std::string weapon = WeaponKey(index);
                if (count == line) return ValueOnly(text, weapon, out);
                ++count;
                continue;
            }
            case 329: {   // the skill with each weapon (0x55B492)
                if (count == line) return Finish(text, key, "", out);
                ++count;
                for (std::int32_t w = 1; w < 11; ++w) {
                    const std::string weapon = WeaponKey(w);
                    const std::int8_t level = skill(w + 0x15);
                    const char* skillKey = level == 1 ? "WS_STD" : level == 2 ? "WS_PRO" : "WS_POOR";
                    if (count == line) {
                        out.label = Copy(text.Get(weapon.c_str()));
                        out.value = Copy(text.Get(skillKey));
                        return 0;
                    }
                    ++count;
                }
                continue;
            }
            case 330: {   // the respect rank of stat 169's time (0x55B0A6)
                const std::int32_t minutes = Ftol(Single(static_cast<double>(IntStat(stats, 169)) *
                                                         static_cast<double>(1.66666669e-05f)));
                const std::int32_t h = minutes / 60, m = minutes % 60;
                if (h > 0 || m >= 5) {
                    if (count == line) return Finish(text, key, "", out);
                    ++count;
                }
                const char* rank = nullptr;
                if (h <= 0) {
                    if (m < 5) continue;
                    if (m < 10) rank = "ST_PR01";
                    else if (m < 20) rank = "ST_PR02";
                    else if (m < 30) rank = "ST_PR03";
                }
                if (!rank) {
                    if (h <= 1 && m < 0) rank = "ST_PR04";
                    else if (h <= 1 && m < 30) rank = "ST_PR05";
                    else if (h <= 2 && m < 0) rank = "ST_PR06";
                    else if (h <= 2 && m < 30) rank = "ST_PR07";
                    else if (h <= 3 && m < 0) rank = "ST_PR08";
                    else if (h <= 3 && m < 30) rank = "ST_PR09";
                    else if (h <= 4 && m < 0) rank = "ST_PR10";
                    else if (h <= 5 && m < 0) rank = "ST_PR11";
                    else if (h <= 10 && m < 0) rank = "ST_PR12";
                    else if (h <= 20 && m < 0) rank = "ST_PR13";
                    else if (h <= 25 && m < 0) rank = "ST_PR14";
                    else if (h <= 30 && m < 0) rank = "ST_PR15";
                    else if (h <= 49 && m < 2) rank = "ST_PR16";
                    else if (h <= 50 && m < 0) rank = "ST_PR17";
                    else if (h <= 100 && m < 0) rank = "ST_PR18";
                    else rank = "ST_PR19";
                }
                if (count == line) return ValueOnly(text, rank, out);
                ++count;
                continue;
            }
            case 331: case 332: case 333: {   // the gangs' ratings (0x55B528)
                const std::int32_t i = id - 331;
                const std::int32_t gang = world.gangRatings[i];
                if (gang < 0) continue;
                const std::string gangKey = Format("ST_GNG%d", static_cast<int>(gang));
                const std::string labelKey = Format("ST_LAB%d", static_cast<int>(i));
                if (count == line) {
                    out.label = Copy(text.Get(labelKey.c_str()));
                    out.value = Copy(text.Get(gangKey.c_str()));
                    return 0;
                }
                ++count;
                out.value = ui::AsciiToGxt(Format("%d", static_cast<int>(world.gangRatingStrength[i])));
                if (count == line) {
                    out.label = {0};
                    return 0;
                }
                ++count;
                continue;
            }
            case 334: {   // 0x55AECB: stat 35 less stat 37, not below 0
                float v = stats.floats[35] - stats.floats[37];
                if (v < 0.0f) v = 0.0f;
                if (count != line) { ++count; continue; }
                return Finish(text, key, Format("$%.2f", static_cast<double>(v)), out);
            }
            case 337:   // 0x55B056
                if (count != line) { ++count; continue; }
                return Finish(text, key,
                              Format("%0.2f%%", static_cast<double>(Single(static_cast<double>(world.territoryUnderControl) * 100.0))),
                              out);
            default:
                continue;   // 321, 335, 336 and anything past 337
            }
        }
        if (id >= 0xFC) {   // 252..257 (0x55AE07): percentages
            const double v = StatExact(stats, uid);
            if (!(v > 0.0)) continue;
            if (count != line) { ++count; continue; }
            return Finish(text, key, Format("%0.2f%%", v), out);
        }
        switch (id) {
        case 0:   // 0x55AB1F
            if (count != line) { ++count; continue; }
            return Finish(text, key, Format("%0.2f%%", static_cast<double>(stats.GetPercentageProgress())), out);
        case 143: {   // the driving school result (0x55AC59)
            if (count == line) return Finish(text, key, "", out);
            ++count;
            static constexpr const char* kSchool[8] = {"INSTUN", "PRINST", "DBINST", "DBPINS",
                                                        "TRINST", "PRTRST", "QUINST", "PQUINS"};
            const std::uint32_t result = static_cast<std::uint32_t>(IntStat(stats, 143) - 1);
            if (count == line) return ValueOnly(text, result < 8 ? kSchool[result] : "NOSTUC", out);
            ++count;
            continue;
        }
        case 144: case 145:   // 0x55ABC6, 0x55ABE2: stunt jumps
            if (count != line) { ++count; continue; }
            return Finish(text, key, OutOf(text, IntStat(stats, uid), world.stuntJumpsTotal), out);
        case 164:   // 0x55AB02: the armour
            if (count != line) { ++count; continue; }
            return Finish(text, key, Format("%d", static_cast<int>(Ftol(world.playerArmour))), out);
        case 169: case 173: {   // 0x55AD5F, 0x55ADAD: hours and minutes of a millisecond stat
            const std::int32_t minutes = Ftol(Single(static_cast<double>(IntStat(stats, uid)) *
                                                     static_cast<double>(1.66666669e-05f)));
            const std::int32_t h = minutes / 60, m = minutes % 60;
            if (id == 173 && h <= 0 && m <= 0) continue;
            if (count != line) { ++count; continue; }
            return Finish(text, key, Time(h, m), out);
        }
        case 174: case 175: case 213: {   // 0x55AB58, 0x55AB74, 0x55AB3C: "n out of" a fixed count
            if (count != line) { ++count; continue; }
            const std::int32_t total = id == 174 ? 12 : id == 175 ? 25 : 30;
            return Finish(text, key, OutOf(text, IntStat(stats, uid), total), out);
        }
        case 231: case 241: case 243:   // 0x55AB90, 0x55ABFE, 0x55ABAB: "n out of" the next stat
            if (count != line) { ++count; continue; }
            return Finish(text, key, OutOf(text, IntStat(stats, uid), IntStat(stats, static_cast<std::uint16_t>(uid + 1))), out);
        default:
            continue;
        }
    }
    return count;
}

}

namespace sa::exe_tables {

bool LoadStatPages(ExeReader& reader) {
    std::array<std::vector<StatDisplayEntry>, 8> pages;
    for (std::size_t page = 0; page < pages.size(); ++page) {
        for (std::uint32_t row = kPageAddresses[page];; row += 6) {
            StatDisplayEntry entry;
            entry.id = reader.I16(row);
            if (!reader.Ok() || entry.id == -99) break;
            entry.format = reader.U8(row + 2);
            entry.alwaysShow = reader.U8(row + 3);
            entry.special = reader.U8(row + 4);
            // A stat id is below 512; a page of 100 rows has missed its end marker.
            if (entry.id < 0 || entry.id >= 512 || pages[page].size() >= 100) {
                reader.Fail("stats page row out of range");
                break;
            }
            pages[page].push_back(entry);
        }
    }
    if (!reader.Ok()) return false;
    kPages = std::move(pages);
    return true;
}

}

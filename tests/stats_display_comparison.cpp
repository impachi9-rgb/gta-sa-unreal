// The pause menu's pages: CStats::ConstructStatLine against the executable
// (tools/prepare_stats_display_oracle.py), and behaviour checks of the brief history, the stats
// page scroll, the map page's projection, waypoint and gang overlay. Headless: no Unreal.
#include "ExeTablesForTests.h"
#include "AnimBlendHierarchy.h"   // UppercaseKey
#include "FrontendMenu.h"
#include "PauseMapZones.h"
#include "PreviousBriefs.h"
#include "Radar.h"
#include "StatsDisplay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        if (failures < 40) {
            std::cerr << "FAIL: " << what << '\n';
        }
    }
}

using sa::ui::GxtChar;

std::vector<std::uint8_t> Bytes(const std::string& hex) {
    std::vector<std::uint8_t> out;
    if (hex == "-") return out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}

std::vector<std::uint32_t> Hexes(const std::string& list) {
    std::vector<std::uint32_t> out;
    std::stringstream in(list);
    for (std::string item; std::getline(in, item, ',');) {
        out.push_back(static_cast<std::uint32_t>(std::stoul(item, nullptr, 16)));
    }
    return out;
}

float F32(std::uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

void Put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

// An 8-bit GXT file with one table of the given keys.
sa::ui::GxtText MakeText(const std::map<std::string, std::vector<std::uint8_t>>& texts) {
    std::vector<std::pair<std::uint32_t, const std::vector<std::uint8_t>*>> keys;
    for (const auto& [key, text] : texts) keys.push_back({sa::UppercaseKey(key.c_str()), &text});
    std::sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::uint8_t> data, table;
    for (const auto& [hash, text] : keys) {
        Put32(table, static_cast<std::uint32_t>(data.size()));
        Put32(table, hash);
        data.insert(data.end(), text->begin(), text->end());
        data.push_back(0);
    }
    std::vector<std::uint8_t> file{4, 0, 8, 0};
    file.insert(file.end(), {'T', 'K', 'E', 'Y'});
    Put32(file, static_cast<std::uint32_t>(table.size()));
    file.insert(file.end(), table.begin(), table.end());
    file.insert(file.end(), {'T', 'D', 'A', 'T'});
    Put32(file, static_cast<std::uint32_t>(data.size()));
    file.insert(file.end(), data.begin(), data.end());
    sa::ui::GxtText text;
    std::string error;
    Check(text.Load(file, &error), "GXT built: " + error);
    return text;
}

std::string Str(const std::vector<GxtChar>& text) {
    std::string out;
    for (GxtChar c : text) {
        if (!c) break;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

void CompareWithExecutable(const char* path) {
    std::ifstream file(path);
    Check(file.good(), std::string("fixture ") + path);
    std::vector<std::string> lines;
    std::map<std::string, std::vector<std::uint8_t>> texts;
    for (std::string line; std::getline(file, line);) {
        if (line.rfind("text ", 0) == 0) {
            std::istringstream in(line.substr(5));
            std::string key, hex;
            in >> key >> hex;
            texts[key] = Bytes(hex);
        } else {
            lines.push_back(line);
        }
    }
    const sa::ui::GxtText text = MakeText(texts);
    sa::Stats stats;
    sa::StatLineWorld world;
    std::map<std::int32_t, std::int8_t> skills;
    std::size_t compared = 0, mismatches = 0;
    for (const std::string& line : lines) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "world") {
            int metric, german;
            std::string armour, ratings, strength, territory, listen, skillList, floats, ints, peds;
            in >> metric >> german >> world.timeInMilliseconds >> armour >> world.activeWeaponType >> world.tagsSprayed >>
                world.tagsTotal >> world.stuntJumpsTotal >> ratings >> strength >> territory >> listen >> skillList >>
                floats >> ints >> peds;
            world.metric = metric != 0;
            world.germanGame = german != 0;
            world.playerArmour = F32(static_cast<std::uint32_t>(std::stoul(armour, nullptr, 16)));
            world.territoryUnderControl = F32(static_cast<std::uint32_t>(std::stoul(territory, nullptr, 16)));
            const auto r = Hexes(ratings), s = Hexes(strength), l = Hexes(listen), k = Hexes(skillList);
            for (int i = 0; i < 3; ++i) {
                world.gangRatings[i] = static_cast<std::int32_t>(r[i]);
                world.gangRatingStrength[i] = static_cast<std::int32_t>(s[i]);
            }
            for (int i = 0; i < 14; ++i) world.radioListenTimes[i] = static_cast<std::int32_t>(l[i]);
            skills.clear();
            for (std::size_t i = 0; i < k.size(); ++i) skills[22 + static_cast<std::int32_t>(i)] = static_cast<std::int8_t>(k[i]);
            world.weaponSkill = [&skills](std::int32_t type) { return skills.count(type) ? skills[type] : std::int8_t{0}; };
            stats = sa::Stats{};
            const auto f = Hexes(floats), n = Hexes(ints), p = Hexes(peds);
            for (int i = 0; i < 82; ++i) stats.floats[i] = F32(f[i]);
            for (int i = 0; i < 223; ++i) stats.ints[i] = static_cast<std::int32_t>(n[i]);
            for (int i = 0; i < 32; ++i) stats.pedsKilled[i] = static_cast<std::int32_t>(p[i]);
        } else if (kind == "line") {
            int page, lineIndex, result, bar;
            std::string label, value;
            in >> page >> lineIndex >> result >> label >> value >> bar;
            sa::StatLineBuffers out;
            const std::int32_t got = sa::ConstructStatLine(stats, world, text, lineIndex, static_cast<std::uint8_t>(page), out);
            // The bar stat is compared after every call: a count leaves the last bar line's stat.
            bool same = got == result && out.barStat == bar;
            if (same && result == 0 && lineIndex != 99999) {
                const auto wantLabel = Bytes(label), wantValue = Bytes(value);
                same = Str(out.label) == std::string(wantLabel.begin(), wantLabel.end()) &&
                       Str(out.value) == std::string(wantValue.begin(), wantValue.end()) && out.barStat == bar;
                if (!same && mismatches < 20) {
                    std::cerr << "  page " << page << " line " << lineIndex << ": '" << Str(out.label) << "' / '"
                              << Str(out.value) << "' " << out.barStat << ", executable '"
                              << std::string(wantLabel.begin(), wantLabel.end()) << "' / '"
                              << std::string(wantValue.begin(), wantValue.end()) << "' " << bar << '\n';
                }
            } else if (!same && mismatches < 20) {
                std::cerr << "  page " << page << " line " << lineIndex << ": returned " << got << ", executable " << result
                          << '\n';
            }
            if (!same) ++mismatches;
            ++compared;
        }
    }
    Check(compared > 0, "the fixture has lines");
    Check(mismatches == 0, "ConstructStatLine matches the executable (" + std::to_string(mismatches) + " of " +
                               std::to_string(compared) + " lines differ)");
    std::cout << "stats lines compared: " << compared << '\n';
}

void TestPreviousBriefs() {
    sa::ui::PreviousBriefs briefs;
    static const GxtChar texts[25][8] = {};
    briefs.Add(texts[0]);
    briefs.Add(texts[1], {5, -1, -1, -1, -1, -1});
    briefs.Add(texts[0]);   // already listed: not added again
    Check(briefs.Entries()[0].text == texts[1] && briefs.Entries()[1].text == texts[0] && !briefs.Entries()[2].text,
          "a repeat brief is not added again");
    briefs.Add(texts[1]);   // other numbers: a new brief
    Check(briefs.Entries()[0].text == texts[1] && briefs.Entries()[0].numbers[0] == -1 &&
              briefs.Entries()[1].numbers[0] == 5,
          "numbers tell briefs apart");
    for (int i = 2; i < 25; ++i) briefs.Add(texts[i]);
    Check(briefs.Entries()[0].text == texts[24] && briefs.Entries()[19].text == texts[5], "the list keeps the newest 20");
    briefs.Clear();
    Check(!briefs.Entries()[0].text && !briefs.Entries()[19].text, "ClearPreviousBriefArray empties the list");

    std::vector<GxtChar> line{'a', '~', 'a', '~', 'b', 0};
    const GxtChar name[] = {'X', 'Y', 0};
    sa::ui::InsertStringInString(line, name);
    Check(Str(line) == "aXYb", "InsertStringInString replaces ~a~");
    std::vector<GxtChar> two{'~', 'a', '~', '~', 'a', '~', 0};
    sa::ui::InsertStringInString(two, name);
    Check(Str(two) == "XYXY", "InsertStringInString stops at both strings' length");
    std::vector<GxtChar> tokens{'~', 'r', '~', 'H', 'i', '~', 'w', '~', '!', 0};
    sa::ui::StripFormattingTokens(tokens);
    Check(Str(tokens) == "Hi!", "0x719240 drops the formatting tokens");
    const GxtChar accented[] = {'a', 0x80, 0xCD, 0xCF, 0xD5, 0};
    Check(sa::ui::GxtToAsciiAccented(accented) == std::string("a\xC0\xD1\xBF#"), "0x69F7E0 maps the GXT letters");
}

void TestRadio() {
    sa::Stats stats;
    std::array<std::int32_t, 14> times{};
    Check(sa::PopulateFavoriteRadioStationList(stats, times), "no listening time: no favourite line");
    times[0] = 999;   // station 0 is not a candidate
    times[3] = 50;
    times[7] = 50;
    times[12] = 1;
    times[13] = 999;
    Check(!sa::PopulateFavoriteRadioStationList(stats, times), "listening time");
    Check(sa::FindMostFavoriteRadioStation(stats) == 3, "the first longest of stations 1..12");
    Check(sa::FindLeastFavoriteRadioStation(stats) == 1, "the first shortest from station 1");
    Check(sa::GetRadioStationNameKey(3) == "FEA_R2" && sa::GetRadioStationNameKey(12) == "FEA_MP3" &&
              sa::GetRadioStationNameKey(13) == "FEA_NON",
          "radio station keys");
}

void TestMapProjection() {
    using namespace sa::ui;
    Radar radar;
    MapView map;
    map.drawingMap = true;
    map.zoom = 300.0f;
    map.origin = {320.0f, 224.0f};
    radar.SetMapView(&map);
    radar.InitFrontEndMap();
    Screen screen;   // 640 x 448
    // The map page's radar space covers the world: (0, 0) at the origin, north up.
    const Vec2 centre = radar.TransformRadarPointToScreenSpace(radar.TransformRealWorldPointToRadarSpace({0.0f, 0.0f}), screen);
    Check(centre.x == 320.0f && centre.y == 224.0f, "the world centre is the map origin");
    const Vec2 northEast =
        radar.TransformRadarPointToScreenSpace(radar.TransformRealWorldPointToRadarSpace({1495.0f, 1495.0f}), screen);
    Check(std::fabs(northEast.x - 470.0f) < 0.01f && std::fabs(northEast.y - 74.0f) < 0.01f,
          "a point halfway to the world's edge is half the zoom away, north up");
    Vec2 far = radar.TransformRealWorldPointToRadarSpace({5980.0f, 0.0f});
    const float magnitude = radar.LimitRadarPoint(far);
    Check(std::fabs(magnitude - 2.0f) < 1e-5f && far.x == 2.0f, "the map page does not pull points onto the disc");

    // DrawAreaOnRadar: an area inside the world is the rectangle itself, corners from
    // (left, top) clockwise; one past the edge is cut to the square.
    const std::vector<Vec2> area = radar.AreaOnRadar({-1495.0f, -1495.0f, 1495.0f, 1495.0f}, screen);
    Check(area.size() == 4 && std::fabs(area[0].x - 170.0f) < 0.01f && std::fabs(area[0].y - 74.0f) < 0.01f &&
              std::fabs(area[2].x - 470.0f) < 0.01f && std::fabs(area[2].y - 374.0f) < 0.01f,
          "an area's corners on the map page");
    const std::vector<Vec2> edge = radar.AreaOnRadar({2000.0f, -100.0f, 5000.0f, 100.0f}, screen);
    Check(edge.size() == 4 && std::all_of(edge.begin(), edge.end(), [](Vec2 p) { return p.x <= 620.0f + 0.01f; }),
          "an area past the world's edge is cut at it");
    Check(radar.AreaOnRadar({4000.0f, 4000.0f, 5000.0f, 5000.0f}, screen).empty(), "an area off the map draws nothing");
    Screen wide;
    wide.width = 1280;
    wide.height = 896;
    const std::vector<Vec2> stretched = radar.AreaOnRadar({-1495.0f, -1495.0f, 1495.0f, 1495.0f}, wide);
    Check(stretched.size() == 4 && std::fabs(stretched[0].x - 340.0f) < 0.02f && std::fabs(stretched[0].y - 148.0f) < 0.02f,
          "the map page's positions are stretched to the screen");

    // The gang overlay: a zone in radar mode 1 in its colour, mode 2 with a flashing alpha,
    // nothing while gang wars are off, for the whole-map zone or with the filter off.
    std::vector<GangOverlayZone> zones{
        {-2999, -2999, 2999, 2999, 0, 1, {255, 0, 0, 255}, true},       // info 0: skipped
        {0, 0, 100, 100, 5, 1, {200, 0, 200, 120}, true},
        {200, 200, 300, 300, 6, 2, {0, 200, 0, 200}, true},
        {400, 400, 500, 500, 7, 1, {0, 0, 200, 200}, false},             // no gang war here
        {600, 600, 700, 700, 8, 0, {0, 0, 200, 200}, true},              // radar mode 0
    };
    GangOverlayInputs in;
    in.zones = &zones;
    in.timeInMsPauseMode = 256;   // sin(pi / 2) = 1: full alpha
    DrawList list;
    radar.DrawRadarGangOverlay(list, screen, in, true);
    Check(list.Primitives().empty(), "no overlay while gang wars are off");
    in.gangWarsActive = true;
    radar.DrawRadarGangOverlay(list, screen, in, true);
    Check(list.Primitives().size() == 2, "two zones drawn");
    if (list.Primitives().size() == 2) {
        Check(list.Primitives()[0].vertices[0].colour == Rgba{200, 0, 200, 120}, "radar mode 1 keeps the colour");
        Check(list.Primitives()[1].vertices[0].colour.a == 200, "radar mode 2 flashes: full at a quarter period");
    }
    list.Clear();
    in.timeInMsPauseMode = 768;   // sin(3 pi / 2) = -1: transparent
    radar.DrawRadarGangOverlay(list, screen, in, true);
    Check(list.Primitives().size() == 2 && list.Primitives()[1].vertices[0].colour.a == 0,
          "radar mode 2 flashes: gone at three quarters");
    list.Clear();
    map.showGangAreaBlips = false;
    radar.DrawRadarGangOverlay(list, screen, in, true);
    Check(list.Primitives().empty(), "the gang areas filter hides the overlay");
    map.showGangAreaBlips = true;
    list.Clear();
    radar.DrawRadarGangOverlay(list, screen, in, false);
    Check(list.Primitives().empty(), "the HUD's overlay is not drawn");

    // The waypoint the map page sets: a coord blip, blip only, with the waypoint sprite.
    const std::int32_t blip = radar.SetWaypoint({100.0f, -200.0f});
    const std::int32_t index = radar.GetActualBlipArrayIndex(blip);
    Check(index >= 0, "the waypoint takes a trace");
    if (index >= 0) {
        const RadarTrace& t = radar.Traces()[index];
        Check(t.Type() == kBlipCoord && t.Display() == kBlipDisplayBlipOnly && t.sprite == kRadarSpriteWaypoint &&
                  t.position.x == 100.0f && t.position.y == -200.0f,
              "the waypoint trace");
    }
    radar.ClearBlip(blip);
    Check(radar.GetActualBlipArrayIndex(blip) == -1, "a cleared waypoint's handle names nothing");
}

void TestGangOverlayZones() {
    sa::TheZones zones;
    zones.Init();
    const auto overlay = sa::GangOverlayZones(zones, [](unsigned) { return false; });
    Check(overlay.size() == zones.NavigationZones().size(), "one overlay entry per navigation zone");
    Check(std::none_of(overlay.begin(), overlay.end(), [](const sa::ui::GangOverlayZone& z) { return z.canStartGangWar; }),
          "CanPlayerStartAGangWarHere is asked per zone");
}

void TestStatsPageCounts() {
    sa::Stats stats;
    stats.Init();
    sa::StatLineWorld world;
    const sa::ui::GxtText text = MakeText({{"STAT021", {'F', 'a', 't'}}});
    sa::StatLineBuffers out;
    // A new game: the lines shown whatever the value, as the tables mark them.
    const std::int32_t player = sa::ConstructStatLine(stats, world, text, 99999, 0, out);
    Check(player == 15, "page 0 of a new game: its 15 always-shown lines, no respect rank yet (" +
                            std::to_string(player) + ")");
    Check(sa::ConstructStatLine(stats, world, text, 0, 0, out) == 0 && Str(out.label) == "Fat" && out.barStat == 21,
          "the first line of page 0 is the fat bar");
    Check(sa::ConstructStatLine(stats, world, text, 99999, 9, out) == sa::ConstructStatLine(stats, world, text, 99999, 7, out),
          "pages past 6 read the last table");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    TestPreviousBriefs();
    TestRadio();
    TestMapProjection();
    TestGangOverlayZones();
    TestStatsPageCounts();
    if (argc > 1) {
        CompareWithExecutable(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "pause menu pages: all checks passed\n";
    return 0;
}

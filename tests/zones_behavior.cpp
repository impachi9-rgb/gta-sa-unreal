#include "TheZones.h"

#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <type_traits>
#include <vector>

namespace {

int failures{};
unsigned operation{};
void Check(bool ok, const char* text) {
    if (!ok && failures++ < 20) { std::cerr << operation << ": " << text << '\n'; }
}
std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    Check(file.good(), "input opens");
    return {std::istreambuf_iterator<char>(file), {}};
}
std::string Decode(std::string_view hex) {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::string text;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        text += static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1]));
    }
    return text;
}
float Float(std::istream& input) {
    unsigned raw{};
    input >> raw;
    return std::bit_cast<float>(raw);
}
sa::Vector3 Point(std::istream& input) {
    const auto x = Float(input), y = Float(input), z = Float(input);
    return {x, y, z};
}

void PopulationBehavior(sa::TheZones& z);
void TimerBehavior(sa::TheZones& z);

void Behavior() {
    sa::TheZones z;
    Check(z.NavigationZones().size() == 1 && z.MapZones().size() == 1 && z.ZoneInfos().size() == 1,
          "root zones exist");
    Check(z.ZoneInfos()[0].PopulationType() == 5 && z.ZoneInfos()[0].PopulationRaces() == 15,
          "default population fields");
    Check(
        z.LoadZonesFromIpl("zone-extra\nsmall, 0, 10.9, 20.9, 30.9, -10.9, -20.9, -30.9, 1, text\n"
                           "small, 1, -1, -1, -1, 1, 1, 1, 2, local\nignored, 2, 0, 0, 0, 1, 1, 1, "
                           "0, ignored\nend-extra\n"),
        "zone prefix IPL parses");
    Check(z.NavigationZones().size() == 3 && z.ZoneInfos().size() == 2,
          "duplicate info labels share state; type 2 creates nothing");
    const auto* first = z.GetNavigationZone(1);
    Check(first && first->minimum[0] == -10 && first->maximum[2] == 30,
          "float endpoints sort before integer truncation");
    Check(z.PointLiesWithinZone({10, 20, 30}, *first) &&
              !z.PointLiesWithinZone({10.1f, 20, 30}, *first),
          "inclusive quantized boundaries");
    Check(z.FindSmallestZoneForPosition({0, 0, 0}) == 2 &&
              z.FindSmallestZoneForPosition({0, 0, 0}, true) == 1,
          "local navigation is excluded only by explicit type-zero filter");
    Check(z.FindZone({0, 0, 0}, "SMALL", sa::ZoneType::Information) &&
              z.FindZone({0, 0, 0}, "TEXT", sa::ZoneType::Navigation) &&
              !z.FindZone({0, 0, 0}, "small", sa::ZoneType::Information),
          "find selects label, is case sensitive");
    Check(z.FindZoneByLabel("SMALL") == 1 &&
              z.FindZoneByLabel("SMALL", sa::ZoneType::Navigation) == -1,
          "label lookup supports only information selector");
    Check(z.CreateZone("map", 3, {-100, -100, -100}, {100, 100, 100}, 3, "map"),
          "map zone creates");
    Check(z.GetLevelFromPosition({0, 0, 0}) == sa::ZoneLevel::LasVenturas &&
              z.GetLevelFromPosition({9000, 9000, 9000}) == sa::ZoneLevel::Countryside,
          "map region with root fallback");
    PopulationBehavior(z);
    TimerBehavior(z);
}

void PopulationBehavior(sa::TheZones& z) {
    z.GetZoneInfoForZone(1)->colour.alpha = 17;
    Check(z.SetZoneRadarColours(2, 7, 1, 2, 3) && z.GetZoneInfoForZone(1)->colour.alpha == 17 &&
              z.GetZoneInfoForZone(1)->RadarMode() == 3,
          "shared radar info, alpha preserved, mode uses two bits");
    Check(z.SetZonePopulationType("SMALL", 255) && z.SetZonePopulationRace("SMALL", 0xA2) &&
              z.SetZoneNoCops("SMALL", true) && z.SetZoneDealerStrength("SMALL", 97) &&
              z.SetZoneGangStrength("SMALL", 9, 83),
          "population and gang setters");
    auto* info = z.GetZoneInfoForZone(1);
    info->raceFlags |= 0xA0;
    z.InitZonesPopulationSettings();
    Check(info->colour.red == 1 && info->colour.alpha == 17 && info->flags == 5 &&
              info->raceFlags == 0xAF && info->dealerDensity == 0 && info->gangDensity[9] == 0,
          "population reset preserves colour and upper race flags");
    std::array<sa::ZoneRadarColour, 3> colours{{{100, 0, 0, 0}, {0, 100, 0, 0}, {0, 0, 100, 0}}};
    const std::array<std::uint8_t, 2> eligible{1, 1};
    z.FillZonesWithGangColours(false, colours, eligible);
    Check(info->colour.alpha == 0 && info->RadarMode() == 0,
          "empty gang density has zero radar alpha");
    info->gangDensity[0] = 1;
    info->gangDensity[1] = 1;
    z.FillZonesWithGangColours(false, colours, eligible);
    Check(info->colour.red == 50 && info->colour.green == 50 && info->colour.alpha == 55 &&
              info->RadarMode() == 1,
          "weighted gang colour and minimum nonzero alpha");
    const auto count = z.NavigationZones().size();
    Check(!z.LoadZonesFromIpl("zone\nnew 0 0 0 0 1 1 1 0 NEW\nmalformed\nend") &&
              z.NavigationZones().size() == count,
          "IPL transaction rolls back");
    Check(z.LoadZonesFromIpl("path\n0 1\nend\nzone\nnew 0 0 0 0 1 1 1 0 NEW\nend") &&
              z.NavigationZones().size() == count,
          "native path-section early exit");
    Check(!z.GetNavigationZone(999) && !z.GetZoneInfo(999) &&
              !z.SetZoneGangStrength("SMALL", 10, 1),
          "invalid indexes are safe");
}

void TimerBehavior(sa::TheZones& z) {
    sa::ZoneUpdateInputs in;
    in.playerPosition = {0, 0, 0};
    z.Update(in);
    Check(z.State().zonesRevealed == 0, "initial timer delta is exactly 5000 and does not update");
    in.timeInMilliseconds = 1;
    z.Update(in);
    Check(z.GetCurrentZoneLockedOrUnlocked(in.playerPosition) && z.State().zonesRevealed == 1,
          "strictly over five seconds reveals one tile");
    in.playerPosition = {700, 0, 0};
    in.timeInMilliseconds = 5001;
    z.Update(in);
    Check(z.State().zonesRevealed == 1, "exact five-second delta does not reveal");
    in.timeInMilliseconds = 5002;
    z.Update(in);
    Check(z.State().zonesRevealed == 2, "next millisecond updates");
    const auto last = z.State().lastUpdateTime;
    z.Init();
    Check(z.State().timerInitialized && z.State().lastUpdateTime == last &&
              z.State().zonesRevealed == 0,
          "Init preserves native static timer state");
    Check(z.CalcZoneVisitedIndex({0, 0, 0}) == 54 &&
              z.CalcZoneVisitedIndex({3000, 3000, 0}) == 99 &&
              !z.CalcZoneVisitedIndex({3000, 0, 0}),
          "native flattened byte indices with safe bounds");
}

void CapacityBehavior() {
    sa::TheZones zones;
    for (unsigned i = 1; i < 380; ++i) {
        Check(zones.CreateZone("duplicate", 0, {0, 0, 0}, {1, 1, 1}, 0, "text"),
              "last navigation slot is usable");
    }
    Check(!zones.CreateZone("overflow", 0, {0, 0, 0}, {1, 1, 1}, 0, "text") &&
              zones.NavigationZones().size() == 380,
          "navigation capacity is checked before writing");
    for (unsigned i = 1; i < 39; ++i) {
        Check(zones.CreateZone("maplabel", 3, {0, 0, 0}, {1, 1, 1}, 0, "text"),
              "last map slot is usable");
    }
    Check(!zones.CreateZone("overflow", 3, {0, 0, 0}, {1, 1, 1}, 0, "text") &&
              zones.MapZones().size() == 39,
          "map capacity is checked before writing");
    Check(zones.FindZoneByLabel("DUPLICA") == 1 && zones.FindZoneByLabel("DUPLICATE") == -1,
          "stored labels are uppercase and truncated to seven bytes");
}

template <class T> void Compare(std::istream& input, const T& object, const char* text) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(object);
    for (auto byte : bytes) {
        unsigned expected{};
        input >> expected;
        Check(byte == expected, text);
    }
}
void ZoneRecord(std::istream& input, const sa::Zone& zone) {
    const auto words = std::bit_cast<std::array<std::uint32_t, 8>>(zone);
    for (auto word : words) {
        unsigned expected{};
        input >> expected;
        Check(word == expected, "exe zone record");
    }
}

void Spatial(std::istream& s, sa::TheZones& z, char kind) {
    if (kind == 'Q') {
        const auto point = Point(s);
        unsigned normal{}, zero{}, level{}, info{}, out{}, index{};
        s >> normal >> zero >> level >> info >> out;
        const auto* zi = z.GetZoneInfo(point, &index);
        Check(z.FindSmallestZoneForPosition(point, false) == normal &&
                  z.FindSmallestZoneForPosition(point, true) == zero &&
                  static_cast<unsigned>(z.GetLevelFromPosition(point)) == level && index == out &&
                  zi == z.GetZoneInfo(info),
              "exe spatial queries");
    } else if (kind == 'D') {
        unsigned a{}, b{}, distance{}, contained{};
        s >> a >> b >> distance >> contained;
        const auto& first = *z.GetNavigationZone(a);
        const auto& second = *z.GetNavigationZone(b);
        Check(std::bit_cast<unsigned>(z.Calc2DDistanceBetween2Zones(first, second)) == distance &&
                  z.ZoneIsEntirelyContainedWithinOtherZone(first, second) == bool(contained),
              "exe zone distance/containment");
    } else {
        const auto p = Point(s);
        unsigned selector{}, found{};
        std::string label;
        int index{};
        s >> selector >> label >> found >> index;
        const auto type = static_cast<sa::ZoneType>(selector);
        Check(z.FindZone(p, label, type) == bool(found) && z.FindZoneByLabel(label, type) == index,
              "exe name queries");
    }
}

void State(std::istream& s, sa::TheZones& z, char kind) {
    if (kind == 'U') {
        bool direct{};
        s >> direct;
        sa::ZoneUpdateInputs in;
        in.playerPosition = Point(s);
        s >> in.timeInMilliseconds >> in.currentArea >> in.playerOffMap;
        if (direct) {
            z.SetCurrentZoneAsUnlocked(in);
        } else {
            z.Update(in);
        }
        unsigned level{}, clock{}, initialized{};
        int revealed{};
        std::string visited;
        s >> level >> revealed >> clock >> initialized >> visited;
        const auto& state = z.State();
        const auto decoded = Decode(visited);
        Check(static_cast<unsigned>(state.currentLevel) == level &&
                  state.zonesRevealed == revealed && state.lastUpdateTime == clock &&
                  state.timerInitialized == bool(initialized),
              "exe update state");
        Check(decoded.size() == state.visited.size(), "visited length");
        for (unsigned i = 0; i < state.visited.size() && i < decoded.size(); ++i) {
            Check(state.visited[i] == static_cast<unsigned char>(decoded[i]), "exe visited grid");
        }
    } else if (kind == 'V') {
        const auto x = Float(s), y = Float(s);
        bool expected{};
        s >> expected;
        Check(z.GetCurrentZoneLockedOrUnlocked({x, y, 0}) == expected, "exe visited query");
    } else if (kind == 'G') {
        bool disabled{};
        s >> disabled;
        std::array<sa::ZoneRadarColour, 3> colours;
        for (auto& c : colours) {
            unsigned r{}, g{}, b{}, a{};
            s >> r >> g >> b >> a;
            c = {std::uint8_t(r), std::uint8_t(g), std::uint8_t(b), std::uint8_t(a)};
        }
        std::vector<std::uint8_t> eligibility(z.ZoneInfos().size());
        for (auto& e : eligibility) {
            unsigned n{};
            s >> n;
            e = static_cast<std::uint8_t>(n);
        }
        z.FillZonesWithGangColours(disabled, colours, eligibility);
    } else {
        unsigned i{};
        s >> i;
        if (kind == 'W') {
            std::array<std::uint8_t, 17> bytes{};
            for (auto& b : bytes) {
                unsigned n{};
                s >> n;
                b = static_cast<std::uint8_t>(n);
            }
            *z.GetZoneInfo(i) = std::bit_cast<sa::ZoneInfo>(bytes);
        } else {
            unsigned mode{}, r{}, g{}, b{};
            s >> mode >> r >> g >> b;
            Check(z.SetZoneRadarColours(i, std::uint8_t(mode), std::uint8_t(r), std::uint8_t(g),
                                        std::uint8_t(b)),
                  "radar setter accepts valid index");
        }
    }
}

void Comparison(const char* fixture, const char* data) {
    static_assert(sizeof(sa::Zone) == 32 && sizeof(sa::ZoneInfo) == 17);
    sa::TheZones z;
    std::string error;
    for (const auto* name : {"map.zon", "info.zon"}) {
        if (!z.LoadZonesFromIpl(Read(std::filesystem::path(data) / name), &error)) {
            Check(false, error.c_str());
            return;
        }
    }
    std::ifstream s(fixture);
    char kind{};
    bool parsed = true;
    while (s >> kind) {
        ++operation;
        if (kind == 'C') {
            unsigned nav{}, map{}, info{};
            s >> nav >> map >> info;
            Check(z.NavigationZones().size() == nav && z.MapZones().size() == map &&
                      z.ZoneInfos().size() == info,
                  "exe zone counts");
        } else if (kind == 'N' || kind == 'M' || kind == 'I') {
            unsigned i{};
            s >> i;
            if (kind == 'I') {
                Compare(s, *z.GetZoneInfo(i), "exe info record");
            } else {
                ZoneRecord(s, kind == 'N' ? *z.GetNavigationZone(i) : *z.GetMapZone(i));
            }
        } else if (kind == 'Q' || kind == 'D' || kind == 'F') {
            Spatial(s, z, kind);
        } else if (kind == 'Z') {
            z.Init();
        } else if (kind == 'B') {
            z.InitZonesPopulationSettings();
        } else if (kind == 'E') {
            z.ResetZonesRevealed();
        } else if (kind == 'L') {
            std::string hex;
            s >> hex;
            Check(z.LoadZonesFromIpl(Decode(hex)), "synthetic IPL loads");
        } else if (kind == 'U' || kind == 'V' || kind == 'G' || kind == 'W' || kind == 'R') {
            State(s, z, kind);
        } else {
            Check(false, "unknown oracle operation");
        }
        if (s.fail()) {
            parsed = false;
            break;
        }
    }
    Check(parsed && s.eof() && operation > 10000, "zone fixture consumed");
    std::cout << operation << " executable zone operations.\n";
}

}
int main(int argc, char** argv) {
    if (argc == 3) {
        Comparison(argv[1], argv[2]);
    } else {
        Behavior();
        CapacityBehavior();
    }
    return failures ? 1 : 0;
}

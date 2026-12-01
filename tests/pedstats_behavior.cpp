#include "PedStats.h"

#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

namespace {

int failures{};
unsigned operation{};
void Check(bool ok, const char* text) {
    if (!ok && failures++ < 20) { std::cerr << operation << ": " << text << '\n'; }
}
std::string Read(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    Check(f.good(), "input opens");
    return {std::istreambuf_iterator<char>(f), {}};
}
std::string Decode(std::string_view hex) {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::string text;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        text += static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1]));
    }
    return text;
}

void StatsBehavior() {
    sa::PedStats stats;
    Check(stats.Stats()[42].id == 0 && stats.Stats()[42].fleeDistance == 20 &&
              stats.Stats()[42].headingChangeRate == 15 && stats.Stats()[42].fear == 50 &&
              stats.Stats()[42].defendWeakness == 1,
          "native defaults for all 43 slots");
    Check(stats.LoadPedStats("# comment\nLONG_STAT 12.5 7.25 257 -1 258 259 .75 1.25 65537 255\n"
                             "SECOND 3 4 5 6 7 8 9 10 11 12\n"),
          "stats fields parse in file order");
    const auto& s = stats.Stats()[0];
    Check(s.id == 0 && stats.Stats()[1].id == 1 && s.fear == 1 && s.temper == 255 &&
              s.lawfulness == 2 && s.sexiness == 3 && s.flags == 1 && s.defaultDecisionMaker == -1,
          "integer columns narrow to native widths");
    Check(s.fleeDistance == 12.5f && s.headingChangeRate == 7.25f && s.attackStrength == .75f &&
              s.defendWeakness == 1.25f,
          "float stats keep source units");
    Check(stats.GetPedStatType("SECOND") == 1 && stats.GetPedStatType("missing") == 16 &&
              stats.GetPedStatInfo("LONG_STAT") == &s && !stats.GetPedStatInfo("missing"),
          "stat queries and fallback");
    Check(stats.LoadPedStats("A 1 2 3 4 5 6 7 8 9 10\n") && stats.Stats()[0].name[2] == 'N' &&
              stats.LoadedCount() == 1 && stats.GetPedStatType("SECOND") == 1,
          "reload leaves old name tail and later records");
    const auto distance = stats.Stats()[0].fleeDistance;
    Check(!stats.LoadPedStats("A 99 2 3 4 5 6 7 8 9 10\nBAD") &&
              stats.Stats()[0].fleeDistance == distance,
          "stat rollback");
    std::string overflow;
    for (unsigned i = 0; i < 44; ++i) {
        overflow += "A 1 2 3 4 5 6 7 8 9 10\n";
    }
    Check(!stats.LoadPedStats(overflow) && stats.Stats()[0].fleeDistance == distance,
          "44th stat is rejected with no partial overwrite");
    Check(stats.Initialise("A 1 2 3 4 5 6 7 8 9 10") && !stats.GetPedStatInfo("SECOND") &&
              !stats.GetPedStatByArrayIndex(43),
          "explicit initialise restores defaults, invalid indexes safe");
}

void RelationshipsBehavior() {
    sa::PedTypes types;
    Check(types.LoadPedData("CIVMALE\nHate COP GANG1 UNKNOWN\nRespect CIVFEMALE\nHate GANG2\n"),
          "ped data loads");
    using K = sa::AcquaintanceKind;
    Check(types.GetPedTypeAcquaintances(K::Hate, 4) == (1u << 8) &&
              types.GetPedTypeAcquaintances(K::Respect, 4) == (1u << 5),
          "repeated categories replace masks; unknown targets ignored");
    Check(types.FindPedType("MISSION8") == 31 && types.FindPedType("civmale") == 32 &&
              types.GetPedFlag(32) == 0 && types.GetPedFlag(-1) == 0x80000000u,
          "name sentinel and native signed shift guard");
    Check(types.PoliceDontCareAboutCrimesAgainstPedType(17) &&
              types.PoliceDontCareAboutCrimesAgainstPedType(16) &&
              !types.PoliceDontCareAboutCrimesAgainstPedType(18),
          "police exception types");
    Check(types.SetAcquaintances(K::Like, 4, 3) && types.SetAcquaintances(K::Hate, 4, 3) &&
              types.SetPedTypeAsAcquaintance(K::Like, 4, 7),
          "overlapping masks can be constructed");
    Check(types.GetPedTypeAcquaintances(K::Like, 4) == 3 &&
              types.GetPedTypeAcquaintances(K::Hate, 4) == 3,
          "any overlap returns early without adding missing bits or clearing other categories");
    Check(types.SetPedTypeAsAcquaintance(K::Ignore, 4, 7) &&
              types.GetPedTypeAcquaintances(K::Like, 4) == 0 &&
              types.GetPedTypeAcquaintances(K::Hate, 4) == 0,
          "new category clears mask bits from all other categories");
    Check(types.ClearPedTypeAsAcquaintance(K::Ignore, 4, 3) &&
              types.GetPedTypeAcquaintances(K::Ignore, 4) == 4 &&
              types.ClearPedTypeAcquaintances(K::Ignore, 4),
          "clear bits and category");
    Check(!types.LoadPedData("CIVMALE\nLike COP\nUNKNOWN\nHate COP") &&
              types.GetPedTypeAcquaintances(K::Like, 4) == 0,
          "unsafe source type is rejected transactionally");
    Check(!types.SetAcquaintances(K::Hate, 32, 1) && !types.GetPedTypeAcquaintances(32),
          "invalid ped indexes safe");
}

template <class T> void Compare(std::istream& s, const T& object, const char* text) {
    const auto words = std::bit_cast<std::array<std::uint32_t, sizeof(T) / 4>>(object);
    for (unsigned i = 0; i < words.size(); ++i) {
        std::uint32_t expected{};
        s >> expected;
        if (words[i] != expected && failures < 20) {
            std::cerr << "word " << i << ' ' << words[i] << " != " << expected << ' ';
        }
        Check(words[i] == expected, text);
    }
}

void Acquaintance(std::istream& s, sa::PedTypes& types, char kind) {
    unsigned ped{}, category{};
    std::uint32_t mask{};
    s >> ped >> category >> mask;
    const auto relation = static_cast<sa::AcquaintanceKind>(category);
    bool ok{};
    if (kind == 'R') {
        ok = types.SetAcquaintances(relation, ped, mask);
    } else if (kind == 'T') {
        ok = types.SetPedTypeAsAcquaintance(relation, ped, mask);
    } else if (kind == 'C') {
        ok = types.ClearPedTypeAcquaintances(relation, ped);
    } else {
        ok = types.ClearPedTypeAsAcquaintance(relation, ped, mask);
    }
    Check(ok, "acquaintance operation accepts valid input");
    Compare(s, *types.GetPedTypeAcquaintances(ped), "exe acquaintance masks");
    unsigned expected{};
    s >> expected;
    Check(types.GetPedTypeAcquaintances(relation, ped) == expected, "exe acquaintance getter");
}

void Comparison(const char* fixture, const char* data) {
    static_assert(sizeof(sa::PedStat) == 52 && sizeof(sa::PedAcquaintances) == 20);
    sa::PedStats stats;
    sa::PedTypes types;
    Check(stats.Initialise(Read(std::filesystem::path(data) / "pedstats.dat")), "local stats load");
    Check(types.Initialise(Read(std::filesystem::path(data) / "ped.dat")), "local types load");
    std::ifstream s(fixture);
    char kind{};
    bool parsed = true;
    while (s >> kind) {
        ++operation;
        if (kind == 'S' || kind == 'A') {
            unsigned i{};
            s >> i;
            if (kind == 'S') {
                Compare(s, *stats.GetPedStatByArrayIndex(i), "exe stat record");
            } else {
                Compare(s, *types.GetPedTypeAcquaintances(i), "exe acquaintance row");
            }
        } else if (kind == 'N') {
            std::string name;
            unsigned id{};
            int index{};
            s >> name >> id >> index;
            const auto* found = stats.GetPedStatInfo(name);
            Check(stats.GetPedStatType(name) == id &&
                      (found ? int(found - stats.Stats().data()) : -1) == index,
                  "exe stat lookup");
        } else if (kind == 'F') {
            std::string name;
            int expected{};
            s >> name >> expected;
            Check(types.FindPedType(name) == expected, "exe type lookup");
        } else if (kind == 'G') {
            int id{};
            unsigned mask{}, police{};
            s >> id >> mask >> police;
            Check(types.GetPedFlag(id) == mask &&
                      types.PoliceDontCareAboutCrimesAgainstPedType(id) == bool(police),
                  "exe type flag/police queries");
        } else if (kind == 'L' || kind == 'P') {
            std::string hex;
            s >> hex;
            Check(kind == 'L' ? stats.LoadPedStats(Decode(hex)) : types.LoadPedData(Decode(hex)),
                  "synthetic input loads");
        } else if (kind == 'R' || kind == 'T' || kind == 'C' || kind == 'X') {
            Acquaintance(s, types, kind);
        } else {
            Check(false, "unknown oracle operation");
        }
        if (s.fail()) {
            parsed = false;
            break;
        }
    }
    Check(parsed && s.eof() && operation > 2300, "ped fixture consumed");
    std::cout << operation << " executable ped operations.\n";
}

}
int main(int argc, char** argv) {
    if (argc == 3) {
        Comparison(argv[1], argv[2]);
    } else {
        StatsBehavior();
        RelationshipsBehavior();
    }
    return failures ? 1 : 0;
}

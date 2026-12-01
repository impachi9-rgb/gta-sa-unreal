#include "PedStats.h"

#include "SurfaceHandlingText.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace sa {
namespace {

bool ParseStat(PedStat& s, const std::vector<std::string_view>& t) {
    if (t.size() < 11 || t[0].size() >= s.name.size()) { return false; }
    std::array<std::int32_t, 6> integers{};
    for (unsigned i = 0; i < 4; ++i) {
        if (!datafile::Integer(t[i + 3], integers[i])) { return false; }
    }
    if (!datafile::Integer(t[9], integers[4]) || !datafile::Integer(t[10], integers[5]) ||
        !datafile::Float(t[1], s.fleeDistance) || !datafile::Float(t[2], s.headingChangeRate) ||
        !datafile::Float(t[7], s.attackStrength) || !datafile::Float(t[8], s.defendWeakness)) {
        return false;
    }
    std::copy(t[0].begin(), t[0].end(), s.name.begin());
    s.name[t[0].size()] = 0;
    s.fear = static_cast<std::uint8_t>(integers[0]);
    s.temper = static_cast<std::uint8_t>(integers[1]);
    s.lawfulness = static_cast<std::uint8_t>(integers[2]);
    s.sexiness = static_cast<std::uint8_t>(integers[3]);
    s.flags = static_cast<std::uint16_t>(integers[4]);
    s.defaultDecisionMaker = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(integers[5]));
    return true;
}

}

bool PedStats::Initialise(std::string_view bytes, std::string* error) {
    PedStats pending;
    if (!pending.LoadPedStats(bytes, error)) { return false; }
    *this = std::move(pending);
    return true;
}

bool PedStats::LoadPedStats(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = stats_;
    datafile::Lines lines(bytes, true);
    std::string line;
    unsigned index{};
    while (lines.Next(line)) {
        if (line.empty() || line.starts_with('#')) { continue; }
        if (index >= pending.size() || !ParseStat(pending[index], datafile::Tokens(line))) {
            if (error) { *error = "Malformed ped stat or more than 43 records"; }
            return false;
        }
        pending[index].id = index;
        ++index;
    }
    stats_ = pending;
    loadedCount_ = index;
    return true;
}

const PedStat* PedStats::GetPedStatByArrayIndex(unsigned index) const {
    return index < stats_.size() ? &stats_[index] : nullptr;
}

const PedStat* PedStats::GetPedStatInfo(std::string_view name) const {
    name = name.substr(0, name.find('\0'));
    for (const auto& stat : stats_) {
        if (name == std::string_view(stat.name.data())) { return &stat; }
    }
    return nullptr;
}

unsigned PedStats::GetPedStatType(std::string_view name) const {
    const auto* stat = GetPedStatInfo(name);
    return stat ? static_cast<unsigned>(stat - stats_.data()) : 16;
}

}

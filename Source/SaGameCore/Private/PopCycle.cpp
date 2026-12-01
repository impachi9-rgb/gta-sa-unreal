#include "PopCycle.h"
#include "PopulationText.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace sa {
namespace {
bool ParseEntry(const std::vector<std::string_view>& tokens, PopCycleEntry& entry) {
    if (tokens.size() < 24) return false;
    std::array<std::uint8_t, 24> values{};
    for (unsigned i = 0; i < values.size(); ++i) {
        int value;
        if (!population_text::Integer(tokens[i], value)) return false;
        values[i] = static_cast<std::uint8_t>(value);
    }
    entry = {values[0], values[1], values[2], values[3], values[4], values[5], {}};
    std::copy(values.begin() + 6, values.end(), entry.groups.begin());
    const int sum = std::accumulate(entry.groups.begin(), entry.groups.end(), 0);
    if (!sum) return false;
    const float scale = 100.0f / float(sum);
    unsigned largest = 0;
    int normalizedSum = 0;
    for (unsigned i = 0; i < entry.groups.size(); ++i) {
        entry.groups[i] = static_cast<std::uint8_t>(int(float(entry.groups[i]) * scale));
        normalizedSum += entry.groups[i];
        if (entry.groups[i] >= entry.groups[largest]) largest = i;
    }
    entry.groups[largest] = static_cast<std::uint8_t>(entry.groups[largest] + 100 - normalizedSum);
    return true;
}
}

bool PopCycle::Load(std::string_view bytes, std::string* error) {
    decltype(entries_) parsed{};
    unsigned record = 0;
    while (!bytes.empty()) {
        const auto tokens = population_text::Tokens(population_text::Line(bytes));
        if (tokens.empty() || tokens[0].starts_with('/')) continue;
        if (record == parsed.size()) return population_text::Fail(error, "Too many popcycle rows");
        const unsigned zone = record / 24, week = (record / 12) % 2, time = record % 12;
        if (!ParseEntry(tokens, parsed[(time * 2 + week) * 20 + zone]))
            return population_text::Fail(error, "Invalid popcycle row or zero group weights");
        ++record;
    }
    if (record != parsed.size()) return population_text::Fail(error, "Incomplete popcycle table");
    entries_ = parsed;
    state_.timeIndex = state_.weekIndex = 0;
    state_.zoneType = unsigned(-1);
    state_.infoZone.reset();
    if (error) error->clear();
    return true;
}

const PopCycleEntry* PopCycle::Entry(unsigned time, unsigned week, unsigned zone) const {
    return time < 12 && week < 2 && zone < 20 ? &entries_[(time * 2 + week) * 20 + zone] : nullptr;
}

int PopCycle::GetCurrentPercOtherPeds(const PopCycleInputs& inputs) const {
    const auto* entry = Entry(state_.timeIndex, state_.weekIndex, state_.zoneType);
    if (!entry) return 0;
    const float factor =
        inputs.taxiMission || inputs.frenzy ? 1.0f : 1.0f - std::sqrt(inputs.rain) * 0.8f;
    return static_cast<int>(float(entry->other) * factor);
}

void PopCycle::UpdatePercentages(const ZoneInfo& info, const PopCycleInputs& inputs) {
    auto& s = state_;
    const auto& e = *Entry(s.timeIndex, s.weekIndex, s.zoneType);
    const int gangSum = std::accumulate(info.gangDensity.begin(), info.gangDensity.end(), 0);
    s.percDealers = std::min(0.1f, float(info.dealerDensity) * 0.01f);
    s.percGangs = std::min(0.5f, float(gangSum) * 0.01f);
    s.percCops =
        s.percGangs >= 0.15f ? std::max(0.03f, 0.3f - s.percGangs) : std::max(0.02f, s.percGangs);
    const auto type = info.PopulationType();
    if (type == 4 || type == 14 || type == 16) s.percCops = std::max(0.1f, s.percCops);
    if (type == 5) s.percCops = std::max(0.05f, s.percCops);
    if (type == 8 || type == 17) s.percCops = 0.0f;
    const float sum = (s.percCops + s.percGangs) + s.percDealers;
    if (sum > 1.0f) {
        const float inverse = 1.0f / sum;
        s.percOther = 0.0f;
        s.percDealers *= inverse;
        s.percGangs *= inverse;
        s.percCops *= inverse;
    } else s.percOther = ((1.0f - s.percDealers) - s.percGangs) - s.percCops;
    const float dealer = (float(e.dealers) * s.percDealers) * 0.01f;
    const float gang = (float(e.gangs) * s.percGangs) * 0.01f;
    const float cop = (float(e.cops) * s.percCops) * 0.01f;
    const float otherCar = (float(e.other) * s.percOther) * 0.01f;
    const float otherPed = (float(GetCurrentPercOtherPeds(inputs)) * s.percOther) * 0.01f;
    const float maxPeds = float(inputs.riots ? std::max(20, int(e.maxPeds)) : e.maxPeds);
    s.riotLighting = inputs.riots && (1.0f - inputs.dayNightBalance) > 0.5f
                         ? std::max(0.6f, s.riotLighting - 0.01f)
                         : std::min(1.0f, s.riotLighting + 0.01f);
    s.dealerPeds = dealer * maxPeds;
    s.gangPeds = gang * maxPeds;
    s.copPeds = cop * maxPeds;
    s.otherPeds = otherPed * maxPeds;
    s.dealerCars = dealer * float(e.maxCars);
    s.gangCars = gang * float(e.maxCars);
    s.copCars = cop * float(e.maxCars);
    s.otherCars = otherCar * float(e.maxCars);
    if (inputs.riots) {
        s.dealerCars *= 0.75f;
        s.gangCars *= 0.75f;
        s.copCars *= 0.75f;
        s.otherCars *= 0.75f;
    }
}

void PopCycle::UpdateDealerStrengths(TheZones& zones, const PopCycleInputs& inputs,
                                     CrtRandom& random) {
    constexpr std::array chances{0.05f, 0.2f, 0.3f, 0.35f, 0.4f, 0.5f, 0.55f, 0.6f,
                                 0.65f, 0.7f, 0.7f, 0.7f,  0.7f, 0.7f, 0.7f};
    if (!inputs.gangWarsActive || inputs.now / 60000 == inputs.previous / 60000) return;
    for (unsigned i = 0; i < zones.ZoneInfos().size(); ++i) {
        auto& info = *zones.GetZoneInfo(i);
        if (info.gangDensity[0] <= 10 && info.gangDensity[1] <= 10 && info.gangDensity[2] <= 10)
            continue;
        const float draw = float(random.Next()) * (1.0f / 32767.0f);
        if (draw < chances[std::min(unsigned(info.dealerDensity), 14u)] && info.dealerDensity < 15)
            ++info.dealerDensity;
    }
}

bool PopCycle::Update(TheZones& zones, const PopCycleInputs& inputs, CrtRandom& random) {
    if (inputs.hour >= 24 || !std::isfinite(inputs.rain) || inputs.rain < 0.0f ||
        !std::isfinite(inputs.dayNightBalance))
        return false;
    auto& s = state_;
    if (inputs.weekday <= 7) {
        if (inputs.weekday == 0 || inputs.weekday == 7) s.weekIndex = 1;
        else if (inputs.weekday == 1) s.weekIndex = inputs.hour < 20;
        else if (inputs.weekday == 6) s.weekIndex = inputs.hour >= 20;
        else s.weekIndex = 0;
    }
    s.timeIndex = inputs.hour >> 1;
    if (inputs.playerPosition.z < 950.0f || !s.infoZone) {
        unsigned index = 0;
        const auto* info = zones.GetZoneInfo(inputs.playerPosition, &index);
        if (!info || info->PopulationType() >= 20) return false;
        s.navigationZone = index;
        s.infoZone = unsigned(zones.GetNavigationZone(index)->infoIndex);
        s.zoneType = info->PopulationType();
    }
    auto* info = s.infoZone ? zones.GetZoneInfo(*s.infoZone) : nullptr;
    if (!info || !Entry(s.timeIndex, s.weekIndex, s.zoneType)) return false;
    UpdatePercentages(*info, inputs);
    UpdateDealerStrengths(zones, inputs, random);
    s.dodgyness = float(info->dealerDensity) * 0.07f;
    for (const auto density : info->gangDensity)
        s.dodgyness += float(density) * 0.01f;
    s.dodgyness = std::min(s.dodgyness, 1.0f);
    s.gangArea = std::accumulate(info->gangDensity.begin(), info->gangDensity.end(), 0) > 20;
    return true;
}

bool PopCycle::PlayerKilledADealer(TheZones& zones) {
    if (!state_.infoZone) return false;
    auto* info = zones.GetZoneInfo(*state_.infoZone);
    if (!info) return false;
    if (info->dealerDensity) --info->dealerDensity;
    return true;
}
}

#include "TheZones.h"

#include <algorithm>
#include <bit>

namespace sa {

void TheZones::InitZonesPopulationSettings() {
    for (auto& info : info_) {
        info.gangDensity.fill(0);
        info.dealerDensity = 0;
        info.flags = 5;
        info.raceFlags |= 15;
    }
}

void TheZones::ResetZonesRevealed() {
    state_.visited.fill(0);
    state_.zonesRevealed = 0;
}

ZoneInfo* TheZones::InfoByLabel(std::string_view label) {
    const auto index = FindZoneByLabel(label);
    return index < 0 ? nullptr : GetZoneInfoForZone(static_cast<unsigned>(index));
}

bool TheZones::SetZoneRadarColours(unsigned index, std::uint8_t mode, std::uint8_t red,
                                   std::uint8_t green, std::uint8_t blue) {
    auto* info = GetZoneInfoForZone(index);
    if (!info) { return false; }
    info->flags = static_cast<std::uint8_t>((info->flags & ~0x60u) | ((mode & 3u) << 5));
    info->colour.red = red;
    info->colour.green = green;
    info->colour.blue = blue;
    return true;
}

bool TheZones::SetZonePopulationType(std::string_view label, std::uint8_t value) {
    auto* info = InfoByLabel(label);
    if (!info) { return false; }
    info->flags = static_cast<std::uint8_t>((info->flags & ~31u) | (value & 31));
    return true;
}
bool TheZones::SetZonePopulationRace(std::string_view label, std::uint8_t value) {
    auto* info = InfoByLabel(label);
    if (!info) { return false; }
    info->raceFlags = static_cast<std::uint8_t>((info->raceFlags & ~15u) | (value & 15));
    return true;
}
bool TheZones::SetZoneNoCops(std::string_view label, bool value) {
    auto* info = InfoByLabel(label);
    if (!info) { return false; }
    info->flags = static_cast<std::uint8_t>((info->flags & ~128u) | (value ? 128u : 0u));
    return true;
}
bool TheZones::SetZoneDealerStrength(std::string_view label, std::uint8_t value) {
    auto* info = InfoByLabel(label);
    if (!info) { return false; }
    info->dealerDensity = value;
    return true;
}
bool TheZones::SetZoneGangStrength(std::string_view label, unsigned gang, std::uint8_t value) {
    auto* info = InfoByLabel(label);
    if (!info || gang >= 10) { return false; }
    info->gangDensity[gang] = value;
    return true;
}

void TheZones::FillZonesWithGangColours(bool disabled,
                                        const std::array<ZoneRadarColour, 3>& colours,
                                        std::span<const std::uint8_t> eligible) {
    for (unsigned i = 0; i < infoCount_; ++i) {
        auto& z = info_[i];
        const unsigned sum = z.gangDensity[0] + z.gangDensity[1] + z.gangDensity[2];
        const unsigned divisor = std::max(1u, sum);
        const auto channel = [&](auto member) {
            return static_cast<std::uint8_t>((colours[0].*member * z.gangDensity[0] +
                                              colours[1].*member * z.gangDensity[1] +
                                              colours[2].*member * z.gangDensity[2]) /
                                             divisor);
        };
        z.colour = {channel(&ZoneRadarColour::red), channel(&ZoneRadarColour::green),
                    channel(&ZoneRadarColour::blue),
                    static_cast<std::uint8_t>(sum ? std::clamp(sum * 3, 55u, 120u) : 0)};
        const bool mode = sum && !disabled && i < eligible.size() && eligible[i];
        z.flags = static_cast<std::uint8_t>((z.flags & ~0x60u) | (mode ? 0x20u : 0u));
    }
}

std::optional<unsigned> TheZones::CalcZoneVisitedIndex(const Vector3& position) {
    constexpr float kScale = std::bit_cast<float>(0x3ADA740Eu);
    const float x = (position.x + 3000.f) * kScale, y = (position.y + 3000.f) * kScale;
    if (!(x >= -2147483648.f && x < 2147483648.f && y >= -2147483648.f && y < 2147483648.f)) {
        return {};
    }
    const int column = static_cast<std::uint8_t>(static_cast<std::int32_t>(x));
    const int row = static_cast<std::uint8_t>(static_cast<std::int32_t>(y));
    const int index = column * 10 - row + 9;
    if (index < 0 || index >= 100) { return {}; }
    return static_cast<unsigned>(index);
}

bool TheZones::GetCurrentZoneLockedOrUnlocked(const Vector3& position) const {
    const auto index = CalcZoneVisitedIndex(position);
    return index && state_.visited[*index];
}

bool TheZones::SetZoneWasVisited(const Vector3& position, bool visited) {
    const auto index = CalcZoneVisitedIndex(position);
    if (!index || state_.visited[*index] == static_cast<unsigned>(visited)) { return false; }
    state_.visited[*index] = visited;
    return true;
}

void TheZones::SetCurrentZoneAsUnlocked(const ZoneUpdateInputs& in) {
    state_.currentLevel = GetLevelFromPosition(in.playerPosition);
    if (!in.playerOffMap && in.currentArea == 0 && SetZoneWasVisited(in.playerPosition, true)) {
        ++state_.zonesRevealed;
    }
}

void TheZones::Update(const ZoneUpdateInputs& in) {
    if (!state_.timerInitialized) {
        state_.timerInitialized = true;
        state_.lastUpdateTime = in.timeInMilliseconds - 5000u;
    }
    if (in.currentArea != 0) {
        state_.lastUpdateTime = in.timeInMilliseconds;
    } else if (in.timeInMilliseconds - state_.lastUpdateTime > 5000u) {
        SetCurrentZoneAsUnlocked(in);
        state_.lastUpdateTime = in.timeInMilliseconds;
    }
}

}

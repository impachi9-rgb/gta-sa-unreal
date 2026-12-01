#include "TheZones.h"
#include "SaveBytes.h"

#include "SurfaceHandlingText.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace sa {
namespace {

std::array<char, 8> Label(std::string_view text) {
    std::array<char, 8> result{};
    for (unsigned i = 0; i < 7 && i < text.size() && text[i]; ++i) {
        result[i] = text[i] >= 'a' && text[i] <= 'z' ? static_cast<char>(text[i] - 32) : text[i];
    }
    return result;
}

bool Coordinate(float value, std::int16_t& result) {
    if (!(value >= -2147483648.f && value < 2147483648.f)) { return false; }
    result =
        std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::int32_t>(value)));
    return true;
}

bool OtherSection(std::string_view line) {
    for (auto name :
         {"inst", "mult", "cull", "occl", "grge", "enex", "pick", "cars", "jump", "tcyc", "auzo"}) {
        if (line.starts_with(name)) { return true; }
    }
    return false;
}

}

TheZones::TheZones() {
    Init();
}

void TheZones::Init() {
    for (auto& z : navigation_) {
        const auto level = z.level;
        z = {};
        z.level = level;
    }
    for (auto& z : map_) {
        const auto level = z.level;
        z = {};
        z.level = level;
        z.type = ZoneType::Map;
    }
    navigationCount_ = mapCount_ = infoCount_ = 0;
    InitZonesPopulationSettings();
    ResetZonesRevealed();
    state_.currentLevel = ZoneLevel::Countryside;
    CreateZone("SAN_AND", 0, {-3000, -3000, -2000}, {3000, 3000, 2000}, 0, "SAN_AND");
    CreateZone("THEMAP", 3, {-3000, -3000, -2000}, {3000, 3000, 2000}, 0, "THEMAP");
}

namespace {

// CZone (0x20): the two labels, the box as int16, m_nZoneExtraIndexInfo, m_nType, m_nLevel.
void PutZone(savebytes::Out& out, const Zone& z) {
    out.Raw(z.infoLabel.data(), 8);
    out.Raw(z.textLabel.data(), 8);
    for (const std::int16_t v : z.minimum) out.Put(v);
    for (const std::int16_t v : z.maximum) out.Put(v);
    out.Put(z.infoIndex);
    out.Put(static_cast<std::uint8_t>(z.type));
    out.Put(static_cast<std::uint8_t>(z.level));
}

void GetZone(savebytes::In& in, Zone& z) {
    in.Raw(z.infoLabel.data(), 8);
    in.Raw(z.textLabel.data(), 8);
    for (std::int16_t& v : z.minimum) v = in.Get<std::int16_t>();
    for (std::int16_t& v : z.maximum) v = in.Get<std::int16_t>();
    z.infoIndex = in.Get<std::int16_t>();
    z.type = static_cast<ZoneType>(in.Get<std::uint8_t>());
    z.level = static_cast<ZoneLevel>(in.Get<std::uint8_t>());
}

// CZoneInfo (0x11): ten gang densities, the dealer density, the radar colour (r, g, b, a at
// +0x0B, as SetZoneRadarColours 0x572CC0 writes it), the flag byte and the race flags.
void PutInfo(savebytes::Out& out, const ZoneInfo& z) {
    out.Raw(z.gangDensity.data(), 10);
    out.Put(z.dealerDensity);
    out.Put(z.colour);
    out.Put(z.flags);
    out.Put(z.raceFlags);
}

void GetInfo(savebytes::In& in, ZoneInfo& z) {
    in.Raw(z.gangDensity.data(), 10);
    z.dealerDensity = in.Get<std::uint8_t>();
    z.colour = in.Get<ZoneRadarColour>();
    z.flags = in.Get<std::uint8_t>();
    z.raceFlags = in.Get<std::uint8_t>();
}

} // namespace

std::vector<std::uint8_t> TheZones::Save() const {
    savebytes::Out out;
    out.Put(static_cast<std::uint32_t>(state_.currentLevel)); // an enum, four bytes in the executable
    out.Put(navigationCount_);
    out.Put(infoCount_);
    out.Put(mapCount_);
    for (std::size_t i = 0; i < navigationCount_; ++i) PutZone(out, navigation_[i]);
    for (std::size_t i = 0; i < infoCount_; ++i) PutInfo(out, info_[i]);
    for (std::size_t i = 0; i < mapCount_; ++i) PutZone(out, map_[i]);
    out.Raw(state_.visited.data(), state_.visited.size());
    out.Put(state_.zonesRevealed);
    return std::move(out.bytes);
}

std::size_t TheZones::Load(const std::uint8_t* data, std::size_t size) {
    Init();
    savebytes::In in{data, size};
    // m_CurrLevel: the port keeps the low byte (the levels are 0..3).
    state_.currentLevel = static_cast<ZoneLevel>(in.Get<std::uint32_t>() & 0xFF);
    navigationCount_ = in.Get<std::uint16_t>();
    infoCount_ = in.Get<std::uint16_t>();
    mapCount_ = in.Get<std::uint16_t>();
    if (navigationCount_ > navigation_.size() || infoCount_ > info_.size() || mapCount_ > map_.size()) {
        navigationCount_ = infoCount_ = mapCount_ = 0;
        Init();
        return 0;
    }
    for (std::size_t i = 0; i < navigationCount_; ++i) GetZone(in, navigation_[i]);
    for (std::size_t i = 0; i < infoCount_; ++i) GetInfo(in, info_[i]);
    for (std::size_t i = 0; i < mapCount_; ++i) GetZone(in, map_[i]);
    in.Raw(state_.visited.data(), state_.visited.size());
    state_.zonesRevealed = in.Get<std::int32_t>();
    return in.ok ? in.at : 0;
}

bool TheZones::CreateZone(std::string_view name, std::int32_t type, Vector3 first, Vector3 second,
                          std::uint8_t level, std::string_view text) {
    if (type != 0 && type != 1 && type != 3) { return true; }
    const bool map = type == 3;
    if ((map && mapCount_ == map_.size()) || (!map && navigationCount_ == navigation_.size())) {
        return false;
    }
    Zone pending;
    pending.infoLabel = Label(name);
    pending.textLabel = Label(text);
    const std::array<float, 3> a{first.x, first.y, first.z}, b{second.x, second.y, second.z};
    for (unsigned i = 0; i < 3; ++i) {
        if (!std::isfinite(a[i]) || !std::isfinite(b[i]) ||
            !Coordinate(std::min(a[i], b[i]), pending.minimum[i]) ||
            !Coordinate(std::max(a[i], b[i]), pending.maximum[i])) {
            return false;
        }
    }
    pending.type = static_cast<ZoneType>(type);
    pending.level = static_cast<ZoneLevel>(level);
    if (map) {
        map_[mapCount_++] = pending;
        return true;
    }
    auto infoIndex = infoCount_;
    for (unsigned i = 0; i < navigationCount_; ++i) {
        if (navigation_[i].infoLabel == pending.infoLabel) {
            infoIndex = navigation_[i].infoIndex;
            break;
        }
    }
    if (infoIndex == infoCount_) { ++infoCount_; }
    pending.infoIndex = static_cast<std::int16_t>(infoIndex);
    navigation_[navigationCount_++] = pending;
    return true;
}

bool TheZones::LoadZone(std::string_view record, std::string* error) {
    if (error) { error->clear(); }
    const auto t = datafile::Tokens(record);
    Vector3 a{}, b{};
    std::int32_t type{}, level{};
    const bool valid =
        t.size() >= 10 && datafile::Integer(t[1], type) && datafile::Float(t[2], a.x) &&
        datafile::Float(t[3], a.y) && datafile::Float(t[4], a.z) && datafile::Float(t[5], b.x) &&
        datafile::Float(t[6], b.y) && datafile::Float(t[7], b.z) && datafile::Integer(t[8], level);
    if (!valid || !CreateZone(t[0], type, a, b, static_cast<std::uint8_t>(level), t[9])) {
        if (error) { *error = "Malformed zone record or zone capacity exceeded"; }
        return false;
    }
    return true;
}

bool TheZones::LoadZonesFromIpl(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = *this;
    enum class Section { None, Zone, Other, Path };
    Section section{};
    datafile::Lines lines(bytes, false);
    std::string line;
    while (lines.Next(line)) {
        if (line.empty() || line.starts_with('#')) { continue; }
        if (section != Section::None) {
            if (line.starts_with("end")) {
                section = Section::None;
            } else if (section == Section::Path) {
                break;
            } else if (section == Section::Zone && !pending.LoadZone(line, error)) {
                return false;
            }
        } else if (line.starts_with("zone")) {
            section = Section::Zone;
        } else if (line.starts_with("path")) {
            section = Section::Path;
        } else if (OtherSection(line)) {
            section = Section::Other;
        }
    }
    *this = std::move(pending);
    return true;
}

}

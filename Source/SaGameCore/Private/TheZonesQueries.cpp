#include "TheZones.h"

#include <algorithm>
#include <cmath>

namespace sa {

const Zone* TheZones::GetNavigationZone(unsigned i) const {
    return i < navigationCount_ ? &navigation_[i] : nullptr;
}
const Zone* TheZones::GetMapZone(unsigned i) const {
    return i < mapCount_ ? &map_[i] : nullptr;
}
ZoneInfo* TheZones::GetZoneInfo(unsigned i) {
    return i < infoCount_ ? &info_[i] : nullptr;
}
const ZoneInfo* TheZones::GetZoneInfo(unsigned i) const {
    return i < infoCount_ ? &info_[i] : nullptr;
}
ZoneInfo* TheZones::GetZoneInfoForZone(unsigned i) {
    return i < navigationCount_ ? GetZoneInfo(navigation_[i].infoIndex) : nullptr;
}

bool TheZones::PointLiesWithinZone(const Vector3& p, const Zone& z) {
    return z.minimum[0] <= p.x && z.maximum[0] >= p.x && z.minimum[1] <= p.y &&
           z.maximum[1] >= p.y && z.minimum[2] <= p.z && z.maximum[2] >= p.z;
}

bool TheZones::ZoneIsEntirelyContainedWithinOtherZone(const Zone& a, const Zone& b) {
    for (unsigned i = 0; i < 3; ++i) {
        if (a.minimum[i] < b.minimum[i] || a.maximum[i] > b.maximum[i]) { return false; }
    }
    return true;
}

float TheZones::Calc2DDistanceBetween2Zones(const Zone& a, const Zone& b) {
    const auto delta = [](int a1, int a2, int b1, int b2) {
        return a1 > b2 ? a1 - b2 : a2 < b1 ? b1 - a2 : 0;
    };
    const float dx =
        static_cast<float>(delta(a.minimum[0], a.maximum[0], b.minimum[0], b.maximum[0]));
    const float dy =
        static_cast<float>(delta(a.minimum[1], a.maximum[1], b.minimum[1], b.maximum[1]));
    return std::sqrt(dx * dx + dy * dy);
}

ZoneLevel TheZones::GetLevelFromPosition(const Vector3& point) const {
    for (unsigned i = 1; i < mapCount_; ++i) {
        if (PointLiesWithinZone(point, map_[i])) { return map_[i].level; }
    }
    return map_[0].level;
}

unsigned TheZones::FindSmallestZoneForPosition(const Vector3& point, bool onlyZero) const {
    const auto size = [](const Zone& z) {
        return static_cast<std::uint32_t>(z.maximum[0] - z.minimum[0] + z.maximum[1] -
                                          z.minimum[1]);
    };
    unsigned best{};
    auto minimum = size(navigation_[0]);
    for (unsigned i = 1; i < navigationCount_; ++i) {
        const auto& z = navigation_[i];
        if (onlyZero && z.type != ZoneType::Navigation) { continue; }
        if (PointLiesWithinZone(point, z) && size(z) < minimum) {
            best = i;
            minimum = size(z);
        }
    }
    return best;
}

const ZoneInfo* TheZones::GetZoneInfo(const Vector3& point, unsigned* index) const {
    const auto zone = FindSmallestZoneForPosition(point, false);
    if (index) { *index = zone; }
    return GetZoneInfo(navigation_[zone].infoIndex);
}

bool TheZones::FindZone(const Vector3& p, const std::array<char, 8>& name, ZoneType type) const {
    if (type != ZoneType::Navigation && type != ZoneType::Information) { return false; }
    for (unsigned i = 0; i < navigationCount_; ++i) {
        const auto& z = navigation_[i];
        const auto& label = type == ZoneType::Information ? z.infoLabel : z.textLabel;
        if (label == name && PointLiesWithinZone(p, z)) { return true; }
    }
    return false;
}

bool TheZones::FindZone(const Vector3& p, std::string_view name, ZoneType type) const {
    std::array<char, 8> packed{};
    name = name.substr(0, name.find('\0'));
    std::copy_n(name.begin(), std::min(name.size(), packed.size()), packed.begin());
    return FindZone(p, packed, type);
}

std::int16_t TheZones::FindZoneByLabel(std::string_view label, ZoneType type) const {
    label = label.substr(0, label.find('\0'));
    if (type != ZoneType::Information || label.size() > 7) { return -1; }
    std::array<char, 8> packed{};
    std::copy(label.begin(), label.end(), packed.begin());
    for (unsigned i = 0; i < navigationCount_; ++i) {
        if (navigation_[i].infoLabel == packed) { return static_cast<std::int16_t>(i); }
    }
    return -1;
}

}

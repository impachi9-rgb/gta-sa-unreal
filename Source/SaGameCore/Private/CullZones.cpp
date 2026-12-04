#include "CullZones.h"
#include "PedPhysicsInternal.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <utility>

namespace sa {
// Adapted from gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Renderer/zonecull.cpp, 0x72DDE0. Keep PC24 rounding with wide x87 exponents.
bool IsPointWithinArbitraryArea(float x, float y, const std::array<std::array<float,2>,4>& corners) {
    using pedphys::Round24;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const auto& a = corners[i];
        const auto& b = corners[(i+1)%corners.size()];
        const auto dx = Round24(static_cast<double>(x)-a[0]);
        const auto dy = Round24(static_cast<double>(y)-a[1]);
        const auto sx = Round24(static_cast<double>(b[0])-a[0]);
        const auto sy = Round24(static_cast<double>(b[1])-a[1]);
        const auto side = Round24(Round24(dx*sy)-Round24(dy*sx));
        if (side < 0.0) { return false; }
    }
    return true;
}

namespace {

template <typename... Args>
int Scan(const char* text, const char* format, Args... args) {
#if defined(_MSC_VER)
    return sscanf_s(text, format, args...);
#else
    return std::sscanf(text, format, args...);
#endif
}

// _ftol2 at 0x821B40 truncates to int64; the callers store its low word/byte.
std::uint64_t TruncatedBits(float value) {
    if (!std::isfinite(value) || value >= 0x1p63f || value < -0x1p63f) {
        return std::uint64_t{1} << 63;
    }
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
}

std::int16_t Short(float value) {
    return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(TruncatedBits(value)));
}

std::int8_t Byte(float value) {
    return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(TruncatedBits(value)));
}

// One side of the box test of 0x72D850: the offset from the corner projected on a side vector
// (FILD the side, FMUL the float offset, FADDP, rounded to float at PC=24) must lie in
// [0, |side|^2]. The squared length is integer arithmetic that wraps at 32 bits, loaded with FILD
// and compared without rounding it to float (0x72D8F0, 0x72D93E); a NaN fails both tests.
bool OnSide(float dx, float dy, std::int16_t sideX, std::int16_t sideY) {
    const float along = static_cast<float>(sideX) * dx + static_cast<float>(sideY) * dy;
    if (!(along >= 0.0f)) {
        return false;
    }
    const std::uint32_t lengthBits = static_cast<std::uint32_t>(sideX * sideX) + static_cast<std::uint32_t>(sideY * sideY);
    const double length = static_cast<double>(std::bit_cast<std::int32_t>(lengthBits));
    return static_cast<double>(along) <= length;
}

// 0x72D970 / 0x72D9F0: OR of the flags (sign-extended from the short) of every zone holding the point.
std::int32_t CombinedFlags(std::span<const CullAttributeZone> zones, const Vector3& point) {
    std::int32_t combined = 0;
    for (const CullAttributeZone& zone : zones) {
        if (zone.definition.IsPointWithin(point)) {
            combined |= zone.flags;
        }
    }
    return combined;
}

bool OtherSection(std::string_view line) {
    constexpr std::array names{"inst", "mult", "zone", "occl", "grge", "enex", "pick", "cars", "jump", "tcyc", "auzo"};
    return std::any_of(names.begin(), names.end(), [line](auto name) { return line.starts_with(name); });
}

// LoadLine (0x536F80) uses fgets with 512 bytes, normalizes controls/commas and skips leading spaces.
bool NextLine(std::string_view text, std::size_t& position, std::string& line) {
    if (position >= text.size()) {
        return false;
    }
    const auto limit = std::min(text.size() - position, std::size_t{511});
    std::size_t length{};
    while (length < limit && text[position + length] != '\n') {
        ++length;
    }
    if (length < limit) {
        ++length;
    }
    line.assign(text.substr(position, length));
    position += length;
    line.resize(std::min(line.find('\0'), line.size()));
    for (auto& c : line) {
        if (static_cast<unsigned char>(c) < ' ' || c == ',') {
            c = ' ';
        }
    }
    line.erase(0, line.find_first_not_of(' '));
    return true;
}

}

// The box every Add*Zone stores (0x72DB50, 0x72DC10, 0x72DF70 write it the same way): the IPL
// gives a centre and two half sides; the zone keeps the corner and the two full sides, each
// truncated by _ftol to a short in this order: x then y of the corner (centre - side1 - side2,
// subtracted in that order), side 1 doubled (FADD ST0,ST0), the floor, side 2 doubled, the ceiling.
void CullZoneDefinition::Init(const Vector3& center, float v1x, float v1y, float minZ,
    float v2x, float v2y, float maxZ) {
    const float cornerXf = center.x - v1x - v2x;
    const float cornerYf = center.y - v1y - v2y;
    cornerX = Short(cornerXf);
    cornerY = Short(cornerYf);
    vector1X = Short(v1x + v1x);
    vector1Y = Short(v1y + v1y);
    minimumZ = Short(minZ);
    vector2X = Short(v2x + v2x);
    vector2Y = Short(v2y + v2y);
    maximumZ = Short(maxZ);
}

// 0x72D850: strictly between the floor and the ceiling (FILD the short, FCOMP the point's z),
// then on both sides of the corner's parallelogram.
bool CullZoneDefinition::IsPointWithin(const Vector3& point) const {
    const bool aboveFloor = static_cast<float>(minimumZ) < point.z;
    const bool belowCeiling = static_cast<float>(maximumZ) > point.z;
    if (!aboveFloor || !belowCeiling) {
        return false;
    }
    const float dx = point.x - static_cast<float>(cornerX);
    const float dy = point.y - static_cast<float>(cornerY);
    return OnSide(dx, dy, vector1X, vector1Y) && OnSide(dx, dy, vector2X, vector2Y);
}

// 0x72D6B0: only the attribute zones and the two flag words; tunnels, mirrors and the military
// switch stay. The executable's arrays hold 1300 attribute, 40 tunnel and 72 mirror zones and
// do not check the counts; the port's lists grow.
void CullZones::Init() {
    attributes_.clear();
    state_.currentFlagsCamera = 0;
    state_.currentFlagsPlayer = 0;
}

// 0x72DF70: a zone with a tunnel bit (0x80 or 0x800) is also a tunnel zone with every flag; the
// attribute zone keeps the rest (AND 0xF77F) and is not added when nothing is left.
void CullZones::AddCullZone(const Vector3& center, float v1x, float v1y, float minZ,
    float v2x, float v2y, float maxZ, std::uint16_t flags) {
    constexpr std::uint16_t tunnelBits = kCullTunnel | kCullTunnelTransition;
    if ((flags & tunnelBits) != 0) {
        AddTunnelAttributeZone(center, v1x, v1y, minZ, v2x, v2y, maxZ, flags);
        flags &= static_cast<std::uint16_t>(~tunnelBits);
    }
    if (flags != 0) {
        CullAttributeZone zone;
        zone.definition.Init(center, v1x, v1y, minZ, v2x, v2y, maxZ);
        zone.flags = std::bit_cast<std::int16_t>(flags);
        attributes_.push_back(zone);
    }
}

// 0x72DB50
void CullZones::AddTunnelAttributeZone(const Vector3& center, float v1x, float v1y, float minZ,
    float v2x, float v2y, float maxZ, std::uint16_t flags) {
    CullAttributeZone zone;
    zone.definition.Init(center, v1x, v1y, minZ, v2x, v2y, maxZ);
    zone.flags = std::bit_cast<std::int16_t>(flags);
    tunnels_.push_back(zone);
}

// 0x72DC10: the box, then (0x72DCB1..0x72DD0D) the low byte of the flags (+0x17), the plane
// value (+0x10) and each normal component in hundredths: FMUL 100.0 (0x858628), _ftol, the low
// byte (+0x14..+0x16).
void CullZones::AddMirrorAttributeZone(const Vector3& center, float v1x, float v1y, float minZ,
    float v2x, float v2y, float maxZ, std::uint16_t flags, float mirrorV, float nx, float ny, float nz) {
    const auto hundredths = [](float component) { return Byte(component * 100.0f); };
    CullMirrorZone& added = mirrors_.emplace_back();
    added.definition.Init(center, v1x, v1y, minZ, v2x, v2y, maxZ);
    added.flags = static_cast<std::uint8_t>(flags & 0xFFu);
    added.mirrorV = mirrorV;
    added.normalX = hundredths(nx);
    added.normalY = hundredths(ny);
    added.normalZ = hundredths(nz);
}

std::int32_t CullZones::FindAttributesForCoors(const Vector3& point) const {
    return CombinedFlags(attributes_, point);
}

std::int32_t CullZones::FindTunnelAttributesForCoors(const Vector3& point) const {
    return CombinedFlags(tunnels_, point);
}

// 0x72DA70: the first mirror zone holding the point.
const CullMirrorZone* CullZones::FindMirrorAttributesForCoors(const Vector3& point) const {
    for (const auto& zone : mirrors_) {
        if (zone.definition.IsPointWithin(point)) {
            return &zone;
        }
    }
    return nullptr;
}

// 0x72DAD0: the first attribute zone with the stairs flag (0x2) that holds the player
// (the executable asks CWorld::FindPlayerCoors; the caller passes it here).
const CullAttributeZone* CullZones::FindZoneWithStairsAttributeForPlayer(const Vector3& point) const {
    for (const auto& zone : attributes_) {
        if ((zone.flags & kCullStairs) != 0 && zone.definition.IsPointWithin(point)) {
            return &zone;
        }
    }
    return nullptr;
}

// 0x72DEC0: every 8 frames, frame 2 reads the camera's zone flags (0xC87ABC), frame 6 the player's
// (0xC87AB8); a live player in a military zone gets wanted level 5 without drop unless the zones
// are switched off (0xC87ACD).
CullZoneEvents CullZones::Update(const CullZoneInputs& in) {
    if ((in.frameCounter & 7) == 2) {
        state_.currentFlagsCamera = FindAttributesForCoors(in.cameraPosition);
    } else if ((in.frameCounter & 7) == 6) {
        state_.currentFlagsPlayer = FindAttributesForCoors(in.playerPosition);
        if (!state_.militaryZonesDisabled && (state_.currentFlagsPlayer & kCullMilitaryZone) != 0 && in.playerAlive) {
            return {true};
        }
    }
    return {};
}

bool CullZones::ParseCullLine(const std::string& line) {
    Vector3 center;
    float v1x{}, v1y{}, minZ{}, v2x{}, v2y{}, maxZ{}, nx{}, ny{}, nz{}, mirrorV{};
    int flags{}, unused{};
    const int mirrorFields = Scan(line.c_str(), "%f %f %f %f %f %f %f %f %f %d %f %f %f %f",
        &center.x, &center.y, &center.z, &v1x, &v1y, &minZ, &v2x, &v2y, &maxZ, &flags, &nx, &ny, &nz, &mirrorV);
    if (mirrorFields != 14 && Scan(line.c_str(), "%f %f %f %f %f %f %f %f %f %d %d",
        &center.x, &center.y, &center.z, &v1x, &v1y, &minZ, &v2x, &v2y, &maxZ, &flags, &unused) != 11) {
        return false;
    }
    for (const float value : {center.x, center.y, center.z, v1x, v1y, minZ, v2x, v2y, maxZ}) {
        if (!std::isfinite(value)) {
            return false;
        }
    }
    if (mirrorFields == 14) {
        if (!std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz) || !std::isfinite(mirrorV)) {
            return false;
        }
        AddMirrorAttributeZone(center, v1x, v1y, minZ, v2x, v2y, maxZ,
            static_cast<std::uint16_t>(flags), mirrorV, nx, ny, nz);
    } else {
        AddCullZone(center, v1x, v1y, minZ, v2x, v2y, maxZ, static_cast<std::uint16_t>(flags));
    }
    return true;
}

bool CullZones::LoadIpl(std::string_view text, std::string* error) {
    CullZones pending = *this;
    enum class Section { None, Cull, Other, Path };
    Section section{};
    std::size_t position{}, lineNumber{};
    std::string line;
    if (error) {
        error->clear();
    }
    while (NextLine(text, position, line)) {
        ++lineNumber;
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        if (section != Section::None) {
            if (line.starts_with("end")) {
                section = Section::None;
            } else if (section == Section::Path) {
                // LoadScene stops after processing the first path record.
                break;
            } else if (section == Section::Cull && !pending.ParseCullLine(line)) {
                if (error) {
                    *error = "Invalid cull record at input buffer line " + std::to_string(lineNumber);
                }
                return false;
            }
        } else if (line.starts_with("cull")) {
            section = Section::Cull;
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

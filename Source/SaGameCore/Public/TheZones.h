#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

enum class ZoneType : std::uint8_t { Navigation, LocalNavigation, Information, Map };
enum class ZoneLevel : std::uint8_t { Countryside, LosSantos, SanFierro, LasVenturas };

struct Zone {
    std::array<char, 8> infoLabel{}, textLabel{};
    std::array<std::int16_t, 3> minimum{}, maximum{};
    std::int16_t infoIndex{};
    ZoneType type{};
    ZoneLevel level{};
};

struct ZoneRadarColour {
    std::uint8_t red{}, green{}, blue{}, alpha{};
};

struct ZoneInfo {
    std::array<std::uint8_t, 10> gangDensity{};
    std::uint8_t dealerDensity{};
    ZoneRadarColour colour;
    std::uint8_t flags{}, raceFlags{};
    unsigned PopulationType() const { return flags & 31; }
    unsigned RadarMode() const { return (flags >> 5) & 3; }
    bool NoCops() const { return (flags & 128) != 0; }
    unsigned PopulationRaces() const { return raceFlags & 15; }
};

struct ZoneUpdateInputs {
    Vector3 playerPosition{};
    std::uint32_t timeInMilliseconds{};
    std::int32_t currentArea{};
    bool playerOffMap{};
};

struct TheZonesState {
    std::array<std::uint8_t, 100> visited{};
    std::int32_t zonesRevealed{};
    ZoneLevel currentLevel{};
    std::uint32_t lastUpdateTime{};
    bool timerInitialized{};
};

class SA_CORE_API TheZones {
public:
    TheZones();
    void Init();
    void InitZonesPopulationSettings();
    void ResetZonesRevealed();
    bool LoadZonesFromIpl(std::string_view bytes, std::string* error = nullptr);
    bool LoadZone(std::string_view record, std::string* error = nullptr);
    bool CreateZone(std::string_view infoLabel, std::int32_t type, Vector3 first, Vector3 second,
                    std::uint8_t level, std::string_view textLabel);
    std::span<const Zone> NavigationZones() const { return {navigation_.data(), navigationCount_}; }
    std::span<const Zone> MapZones() const { return {map_.data(), mapCount_}; }
    std::span<const ZoneInfo> ZoneInfos() const { return {info_.data(), infoCount_}; }
    const TheZonesState& State() const { return state_; }
    const Zone* GetNavigationZone(unsigned index) const;
    const Zone* GetMapZone(unsigned index) const;
    ZoneInfo* GetZoneInfo(unsigned index);
    const ZoneInfo* GetZoneInfo(unsigned index) const;
    const ZoneInfo* GetZoneInfo(const Vector3& point, unsigned* zoneIndex = nullptr) const;
    ZoneInfo* GetZoneInfoForZone(unsigned navigationIndex);
    static bool PointLiesWithinZone(const Vector3& point, const Zone& zone);
    static bool ZoneIsEntirelyContainedWithinOtherZone(const Zone& inner, const Zone& outer);
    static float Calc2DDistanceBetween2Zones(const Zone& first, const Zone& second);
    ZoneLevel GetLevelFromPosition(const Vector3& point) const;
    unsigned FindSmallestZoneForPosition(const Vector3& point, bool onlyTypeZero = false) const;
    bool FindZone(const Vector3& point, std::string_view name, ZoneType type) const;
    bool FindZone(const Vector3& point, const std::array<char, 8>& name, ZoneType type) const;
    std::int16_t FindZoneByLabel(std::string_view label,
                                 ZoneType type = ZoneType::Information) const;
    bool SetZoneRadarColours(unsigned navigationIndex, std::uint8_t mode, std::uint8_t red,
                             std::uint8_t green, std::uint8_t blue);
    bool SetZonePopulationType(std::string_view label, std::uint8_t value);
    bool SetZonePopulationRace(std::string_view label, std::uint8_t value);
    bool SetZoneNoCops(std::string_view label, bool value);
    bool SetZoneDealerStrength(std::string_view label, std::uint8_t value);
    bool SetZoneGangStrength(std::string_view label, unsigned gang, std::uint8_t value);
    void FillZonesWithGangColours(bool disabled, const std::array<ZoneRadarColour, 3>& colours,
                                  std::span<const std::uint8_t> canStartGangWar);
    static std::optional<unsigned> CalcZoneVisitedIndex(const Vector3& position);
    bool GetCurrentZoneLockedOrUnlocked(const Vector3& position) const;
    bool SetZoneWasVisited(const Vector3& position, bool visited);
    void SetCurrentZoneAsUnlocked(const ZoneUpdateInputs& inputs);
    void Update(const ZoneUpdateInputs& inputs);
    // CTheZones::Save (0x5D2E60), block 10 of a saved game: m_CurrLevel (4 bytes), the three
    // counts (u16), every navigation zone (0x20), zone info (0x11) and map zone (0x20) as they
    // lie in memory, ZonesVisited (100) and ZonesRevealed.
    std::vector<std::uint8_t> Save() const;
    // CTheZones::Load (0x5D2F40): Init, then the same fields. Returns the bytes used, or 0 for a
    // short block or a count over the tables (the executable would write past them).
    std::size_t Load(const std::uint8_t* data, std::size_t size);

private:
    ZoneInfo* InfoByLabel(std::string_view label);
    std::array<Zone, 380> navigation_{};
    std::array<Zone, 39> map_{};
    std::array<ZoneInfo, 380> info_{};
    std::uint16_t navigationCount_{}, mapCount_{}, infoCount_{};
    TheZonesState state_;
};

}

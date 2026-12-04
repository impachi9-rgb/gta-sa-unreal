#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

// 0x72DDE0: four ordered half-plane tests; edges are included. Corners are not reordered.
SA_CORE_API bool IsPointWithinArbitraryArea(float x, float y, const std::array<std::array<float,2>,4>& corners);

enum CullZoneAttribute : std::uint16_t {
    kCullNone = 0,
    kCullCamCloseIn = 0x0001,
    kCullStairs = 0x0002,
    kCullFirstPerson = 0x0004,
    kCullNoRain = 0x0008,
    kCullNoPolice = 0x0010,
    kCullUnknown20 = 0x0020,
    kCullLoadCollision = 0x0040,
    kCullTunnelTransition = 0x0080,
    kCullPoliceAbandonCars = 0x0100,
    kCullInRoomForAudio = 0x0200,
    kCullFewerPeds = 0x0400,
    kCullTunnel = 0x0800,
    kCullMilitaryZone = 0x1000,
    kCullCameraTunnel = 0x2000,
    kCullExtraAirResistance = 0x4000,
    kCullFewerCars = 0x8000
};

// CZoneDef stores truncated signed shorts, not the original floating-point box.
struct SA_CORE_API CullZoneDefinition {
    std::int16_t cornerX{}, cornerY{};
    std::int16_t vector1X{}, vector1Y{};
    std::int16_t vector2X{}, vector2Y{};
    std::int16_t minimumZ{}, maximumZ{};

    void Init(const Vector3& center, float vector1x, float vector1y, float minZ,
        float vector2x, float vector2y, float maxZ);
    bool IsPointWithin(const Vector3& point) const;
};

struct CullAttributeZone {
    CullZoneDefinition definition;
    std::int16_t flags{};
};

struct CullMirrorZone {
    CullZoneDefinition definition;
    float mirrorV{};
    std::int8_t normalX{}, normalY{}, normalZ{};
    std::uint8_t flags{};
};

struct CullZoneInputs {
    std::uint32_t frameCounter{};
    Vector3 cameraPosition{};
    Vector3 playerPosition{};
    bool playerAlive{true};
};

struct CullZoneEvents {
    bool setWantedLevel5NoDrop{};
};

struct CullZoneState {
    std::int32_t currentFlagsCamera{};
    std::int32_t currentFlagsPlayer{};
    bool militaryZonesDisabled{};
};

class SA_CORE_API CullZones {
public:
    // Like 0x72D6B0, Init leaves tunnel/mirror lists and the military switch intact.
    void Init();
    bool LoadIpl(std::string_view text, std::string* error = nullptr);
    void AddCullZone(const Vector3& center, float vector1x, float vector1y, float minZ,
        float vector2x, float vector2y, float maxZ, std::uint16_t flags);
    void AddTunnelAttributeZone(const Vector3& center, float vector1x, float vector1y, float minZ,
        float vector2x, float vector2y, float maxZ, std::uint16_t flags);
    void AddMirrorAttributeZone(const Vector3& center, float vector1x, float vector1y, float minZ,
        float vector2x, float vector2y, float maxZ, std::uint16_t flags, float mirrorV,
        float normalX, float normalY, float normalZ);
    std::int32_t FindAttributesForCoors(const Vector3& point) const;
    std::int32_t FindTunnelAttributesForCoors(const Vector3& point) const;
    const CullMirrorZone* FindMirrorAttributesForCoors(const Vector3& point) const;
    const CullAttributeZone* FindZoneWithStairsAttributeForPlayer(const Vector3& player) const;
    CullZoneEvents Update(const CullZoneInputs& in);
    void SetMilitaryZonesDisabled(bool disabled) { state_.militaryZonesDisabled = disabled; }
    const CullZoneState& State() const { return state_; }
    std::span<const CullAttributeZone> AttributeZones() const { return attributes_; }
    std::span<const CullAttributeZone> TunnelZones() const { return tunnels_; }
    std::span<const CullMirrorZone> MirrorZones() const { return mirrors_; }

    bool CamCloseInForPlayer() const { return (state_.currentFlagsPlayer & kCullCamCloseIn) != 0; }
    bool CamStairsForPlayer() const { return (state_.currentFlagsPlayer & kCullStairs) != 0; } // 0x72DD30
    bool Cam1stPersonForPlayer() const { return (state_.currentFlagsPlayer & kCullFirstPerson) != 0; } // 0x72DD40
    bool NoPolice() const { return (state_.currentFlagsPlayer & kCullNoPolice) != 0; } // 0x72DD50
    bool PoliceAbandonCars() const { return (state_.currentFlagsPlayer & kCullPoliceAbandonCars) != 0; } // 0x72DD60
    bool InRoomForAudio() const { return (state_.currentFlagsCamera & kCullInRoomForAudio) != 0; } // 0x72DD70
    bool FewerCars() const { return (state_.currentFlagsPlayer & kCullFewerCars) != 0; } // 0x72DD80
    bool FewerPeds() const { return (state_.currentFlagsPlayer & kCullFewerPeds) != 0; }
    bool CamNoRain() const { return (state_.currentFlagsCamera & kCullNoRain) != 0; } // 0x72DDB0
    bool PlayerNoRain() const { return (state_.currentFlagsPlayer & kCullNoRain) != 0; } // 0x72DDC0
    bool DoINeedToLoadCollision() const { return (state_.currentFlagsPlayer & kCullLoadCollision) != 0; } // 0x72DDA0
    bool DoExtraAirResistanceForPlayer() const { return (state_.currentFlagsPlayer & kCullExtraAirResistance) != 0; }
    bool CameraTunnelZone() const { return (state_.currentFlagsCamera & kCullCameraTunnel) != 0; }

private:
    bool ParseCullLine(const std::string& line);

    CullZoneState state_{};
    std::vector<CullAttributeZone> attributes_;
    std::vector<CullAttributeZone> tunnels_;
    std::vector<CullMirrorZone> mirrors_;
};

}

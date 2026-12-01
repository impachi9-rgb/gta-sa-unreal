#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sa {

struct PathNodeAddress {
    std::uint16_t area{0xFFFF}, node{0xFFFF};
    bool operator==(const PathNodeAddress&) const = default;
    bool IsValid() const { return area != 0xFFFF && node != 0xFFFF; }
};

enum class PathType : std::uint8_t { Vehicle, Pedestrian };

struct PathNode {
    std::array<std::int16_t,3> position{};
    std::int16_t searchDistance{32766}, baseLink{};
    PathNodeAddress address;
    std::uint8_t width{}, floodFill{};
    std::uint32_t flags{};
    Vector3 Position() const {
        return {position[0] * .125f,position[1] * .125f,position[2] * .125f};
    }
    unsigned NumLinks() const { return flags & 15; }
    bool SwitchedOff() const { return (flags & 0x20) != 0; }
    bool Water() const { return (flags & 0x80) != 0; }
    bool CanSwitch() const { return ((flags >> 20) & 15) != 1 && ((flags >> 20) & 15) != 2; }
};

struct PathNavigationNode {
    std::array<std::int16_t,2> position{};
    PathNodeAddress attachedTo;
    std::array<std::int8_t,2> direction{};
    std::int8_t width{};
    std::uint8_t lanes{};
    std::uint16_t flags{};
};

struct PathArea {
    bool loaded{};
    std::uint32_t vehicleNodes{}, pedestrianNodes{}, numAddresses{};
    std::vector<PathNode> nodes;
    std::vector<PathNavigationNode> navigation;
    std::vector<PathNodeAddress> links;
    std::vector<std::uint16_t> navigationLinks;
    std::vector<std::uint8_t> linkLengths, intersectionFlags;
    std::array<std::int32_t,16> dynamicLinkBaseIds{}, dynamicLinkIds{};
};

struct PathClosestOptions {
    PathType type{PathType::Pedestrian};
    float maxDistance{999999.875f};
    bool avoidSwitchedOff{true};
    bool skipMarked{};
    bool boatsOnly{};
};

struct PathPairResult {
    PathNodeAddress first, second;
    float heading{};
};

struct PathScriptResult {
    Vector3 position{};
    float heading{};
    bool found{};
};

struct PathSearchInputs {
    PathType type{PathType::Pedestrian};
    Vector3 origin{}, target{};
    PathNodeAddress originHint, targetHint, forbidden;
    std::uint32_t maxNodes{8};
    float maxSearchDistance{999999.875f};
    float maxSearchDepth{999999.875f};
    bool sameLaneOnly{}, allowWaterTransitions{}, forBoats{};
    // A failed expansion leaves the original output distance untouched.
    float initialDistance{100000.f};
};

struct PathSearchResult {
    std::vector<PathNodeAddress> nodes;
    float distance{100000.f};
    bool found{};
};

struct PathRoadSwitch {
    float minX{}, maxX{}, minY{}, maxY{}, minZ{}, maxZ{};
    bool off{}, cars{true};
    // CNodesSwitchedOnOrOff's two padding bytes, kept from a loaded saved game (zeros otherwise).
    std::array<std::uint8_t, 2> padding{};
};

// The box of SWITCH_ROADS_ON/OFF (0x01E7/0x01E8, cases at 0x47DC30/0x47DD14) and
// SWITCH_PED_ROADS_ON/OFF (0x022A/0x022B, 0x47EBB6/0x47ECA7): each pair of corners is swapped
// when the first is greater (FCOMP, TEST AH,0x41), so equal or NaN corners stay as given.
SA_CORE_API PathRoadSwitch ScriptRoadSwitch(const Vector3& first, const Vector3& second, bool off, bool cars);

class SA_CORE_API PathFind {
public:
    bool LoadPathFindData(std::uint16_t area, std::span<const std::uint8_t> bytes,
        std::string* error = nullptr);
    bool ValidateLoadedGraph(std::string* error = nullptr) const;
    bool AllAreasLoaded() const;
    const std::array<PathArea,64>& Areas() const { return areas_; }
    const PathNode* GetPathNode(PathNodeAddress address) const;
    static int FindXRegionForCoors(float coordinate);
    static int FindRegionForCoors(const Vector3& point);
    PathNodeAddress FindNodeClosestToCoors(const Vector3& point,
        const PathClosestOptions& options = {}) const;
    PathNodeAddress FindNthNodeClosestToCoors(const Vector3& point, const PathClosestOptions& options,
        int nth, PathNodeAddress* lastSkipped = nullptr);
    PathPairResult FindNodePairClosestToCoors(const Vector3& point, PathType type,
        float minLinkLength, float maxDistance, bool avoidSwitchedOff = false, bool boats = false) const;
    PathScriptResult FindNodeCoorsForScript(PathNodeAddress first) const;
    PathScriptResult FindNodeCoorsForScript(PathNodeAddress first, PathNodeAddress second) const;
    float FindNodeOrientationForCarPlacement(PathNodeAddress address) const;
    bool IsWaterNodeNearby(const Vector3& point, float radius) const;
    bool These2NodesAreAdjacent(PathNodeAddress first, PathNodeAddress second) const;
    bool TestCrossesRoad(PathNodeAddress first, PathNodeAddress second) const;
    bool TestForPedTrafficLight(PathNodeAddress first, PathNodeAddress second) const;
    PathSearchResult DoPathSearch(const PathSearchInputs& in) const;
    PathSearchResult ComputeRoute(PathType type, const Vector3& origin, const Vector3& target,
        PathNodeAddress originHint = {}) const;
    bool TestCoorsCloseness(PathType type, const Vector3& origin, const Vector3& target) const;
    void SwitchRoadsOffInArea(const PathRoadSwitch& area, bool backToOriginal = false);
    void SwitchPedRoadsOffInArea(PathRoadSwitch area, bool backToOriginal = false);
    void TidyUpNodeSwitchesAfterMission();
    void MarkRoadNodeAsDontWander(const Vector3& point);
    void UnMarkAllRoadNodesAsDontWander();
    void SetLinksBridgeLights(float minX, float maxX, float minY, float maxY, bool enabled);
    std::span<const PathRoadSwitch> RoadSwitches() const { return switches_; }
    // CPathFind::Save (0x5D34C0) / Load (0x5D3500), block 5 of a saved game: m_nNumNodeSwitches
    // and each CNodesSwitchedOnOrOff (0x1C bytes: the box, isOff, isCars, two padding bytes).
    // Load only replaces the list: the nodes of an area take it when the area loads
    // (LoadPathFindData). It returns the bytes used, or 0 for a short block or a count over 64
    // (the exe reads past its table).
    std::vector<std::uint8_t> SaveSwitches() const;
    std::size_t LoadSwitches(const std::uint8_t* data, std::size_t size);

private:
    struct SearchWorkspace;
    PathNode* MutableNode(PathNodeAddress address);
    float DistanceToLinks(const PathNode& node, const Vector3& point) const;
    void ClosestInRegion(unsigned area, const Vector3& point, const PathClosestOptions& options,
        PathNodeAddress& closest, float& distance) const;
    void SwitchRegion(unsigned area, const PathRoadSwitch& bounds, bool original);
    unsigned CountSwitchableNeighbours(const PathNode& node) const;
    std::array<PathNodeAddress,2> SwitchNode(PathNode& node, bool off, bool original);
    const PathNavigationNode* Navigation(const PathNode& from, unsigned link) const;
    std::array<PathArea,64> areas_;
    std::vector<PathRoadSwitch> switches_;
};

}

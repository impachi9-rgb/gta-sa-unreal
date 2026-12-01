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

struct WaterRenderParameters {
    float z{};
    float bigWaves{}, smallWaves{};
    std::int8_t flowX{}, flowY{};
};

struct WaterVertexInput {
    std::int32_t x{}, y{};
    WaterRenderParameters parameters;
};

struct WaterVertex {
    std::int16_t x{}, y{};
    WaterRenderParameters parameters;
};

// Stored polygon bits: render mark 1, invisible 2, limited depth 4.
template <std::size_t N> struct WaterPolygon {
    std::array<std::uint16_t, N> vertices{};
    std::uint8_t flags{};
};
using WaterQuad = WaterPolygon<4>;
using WaterTriangle = WaterPolygon<3>;

struct WaterWaveInputs {
    std::uint32_t timeInMilliseconds{};
    std::uint32_t waterTimeOffset{};
    float wavyness{};
    float sunGlare{};
};

struct WaterWaveResult {
    float height{};
    Vector3 normal{0,0,1};
    float colorMultiplier{}, glare{};
};

// Game clock minutes do not participate in height/wave queries in 1.0 US.
SA_CORE_API WaterWaveResult CalculateWaterWaves(std::int32_t x, std::int32_t y,
    float bigWaves, float smallWaves, const WaterWaveInputs& in, float initialHeight = 0.f);

struct WaterSubmersionInputs {
    Vector3 cameraPosition{};
    Vector3 cameraForward{0,1,0};
    float previousCameraDepth{};
    WaterWaveInputs waves;
};

struct WaterSubmersionResult {
    float underWaterness{};
    float cameraDepth{};
};

struct WaterFogState {
    float fade{}, control{};
    bool fadingOut{};
};

// CWeather::Update's timecycle-alpha hysteresis, independent of water polygons.
SA_CORE_API WaterFogState CalculateWaterFog(std::uint16_t timecycleWaterFogAlpha,
    WaterFogState previous);

class SA_CORE_API WaterLevel {
public:
    // Replaces all water data. Invalid records leave the existing scene intact.
    bool ReadWaterLevels(std::string_view text, std::string* error = nullptr);
    // 0xFFFF reports an index-capacity failure; no exception is required by the UE module.
    std::uint16_t AddWaterLevelVertex(WaterVertexInput vertex);
    bool AddWaterLevelQuad(const std::array<WaterVertexInput, 4>& vertices, std::uint32_t flags);
    bool AddWaterLevelTriangle(const std::array<WaterVertexInput, 3>& vertices, std::uint32_t flags);
    bool FillQuadsAndTrianglesList();

    // On a failed candidate the output values may still change, as in the executable.
    // Supply both wave pointers or neither. Omitting them skips quad Z filtering only.
    bool GetWaterLevelNoWaves(const Vector3& point, float& level,
        float* bigWaves = nullptr, float* smallWaves = nullptr) const;
    bool GetWaterLevel(const Vector3& point, float& level, bool touchingWater,
        const WaterWaveInputs& in, Vector3* normal = nullptr) const;
    WaterSubmersionResult CalculateSubmersion(const WaterSubmersionInputs& in) const;

    std::span<const WaterVertex> Vertices() const { return vertices_; }
    std::span<const WaterQuad> Quads() const { return quads_; }
    std::span<const WaterTriangle> Triangles() const { return triangles_; }
    const std::array<std::uint16_t, 144>& WaterBlocks() const { return blocks_; }
    std::span<const std::uint16_t> WaterBlockList() const { return blockList_; }

private:
    bool ParseRecord(const std::string& line);
    bool AddToBlock(int x, int y, std::uint16_t polygon);
    bool TestPolygon(std::uint16_t polygon, const Vector3& point, float& level,
        float* bigWaves, float* smallWaves) const;

    std::vector<WaterVertex> vertices_;
    std::vector<WaterQuad> quads_;
    std::vector<WaterTriangle> triangles_;
    std::array<std::uint16_t, 144> blocks_{};
    std::vector<std::uint16_t> blockList_;
};

}

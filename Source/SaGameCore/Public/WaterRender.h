#pragma once

#include "SaCoreExport.h"
#include "WaterLevel.h"
#include "WorldScan.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace sa {

// One RwIm3DVertex as CWaterLevel writes it: position, ARGB colour, texture coordinates.
struct WaterRenderVertex {
    float x{}, y{}, z{};
    std::uint32_t color{};
    float u{}, v{};
};

// What each RwIm3DTransform/RwIm3DRenderIndexedPrimitive pair of RenderWater draws.
enum class WaterRenderPass : std::uint8_t {
    Seabed,   // texture seabd32, depth write on: the sea floor under the blocks at the map edge
    Surface,  // texture waterclear256 (wrap), depth write off, src alpha / inv src alpha
};

struct WaterRenderBatch {
    WaterRenderPass pass{};
    std::vector<WaterRenderVertex> vertices;
    std::vector<std::uint16_t> indices;  // triangle list
};

// CWaterLevel::ms_WaterFog entry (0xC21188..0xC213B8), written by SetUpWaterFog (0x6EA9F0).
struct WaterFogBox {
    std::int16_t minX{}, minY{}, maxX{}, maxY{};
    float z{};
};

struct WaterRenderInputs {
    // TheCamera's position (its matrix, or its placement without one).
    Vector3 cameraPosition{};
    // ScanThroughBlocks (0x6E6D10): the camera position and the four far-plane corners of the
    // RenderWare frustum in world space, in the executable's order (see the host).
    std::array<ScanPoint, 5> frustum{};
    // CGame::currArea != 0: only interior water (z above 950) is marked.
    bool inInterior{};
    // CCamera::IsSphereVisible against the view and, with a mirror active, the mirror view.
    std::function<bool(const Vector3& centre, float radius)> sphereVisible;
    // _rand (0x821B1E), called twice per frame for the wake layer's jitter.
    std::function<std::int32_t()> rand;
    WaterWaveInputs waves;        // CTimer::m_snTimeInMilliseconds, m_nWaterTimeOffset, wavyness
    float timeStep{};             // CTimer::ms_fTimeStep
    std::uint32_t frameCounter{}; // CTimer::m_FrameCounter
    // CTimeCycle::m_CurrentColours m_fWaterRed/Green/Blue/Alpha (0xB7C508..0xB7C514).
    float waterRed{}, waterGreen{}, waterBlue{}, waterAlpha{};
    Vector3 playerPosition{};     // FindPlayerCoors for SetUpWaterFog
};

// CGame::CanSeeWaterFromCurrArea (0x53C4B0): the outside world (0) and area 5.
SA_CORE_API bool CanSeeWaterFromArea(std::int32_t currArea);

struct WaterFogInputs {
    float underWaterness{};       // CWeather::UnderWaterness (0xC8132C)
    float waterFogControl{};      // CWeather::WaterFogFogControl (0xC81338)
    float timeStep{};
};

struct WaterFogLayer {
    WaterFogBox box;
    float z{};
};

struct WaterFogOutput {
    // CPostEffects::DrawQuad over the screen while the player is inside a fog box;
    // colour 0x8D37EC (RGB), alpha below. Zero when nothing is drawn.
    std::uint8_t screenRed{}, screenGreen{}, screenBlue{}, screenAlpha{};
    bool drawScreen{};
    // Horizontal quads (two triangles each, no texture, alpha blended) of colour layerColor.
    std::vector<WaterFogLayer> layers;
    std::uint32_t layerColor{};   // ARGB
};

// CWaterLevel's drawing: PreRenderWater (0x6EB710), RenderWater (0x6EF650) and
// RenderWaterFog (0x6E7760), producing the vertex buffers the executable hands to RenderWare.
class SA_CORE_API WaterRenderer {
public:
    // PreRenderWater: ScanThroughBlocks marks the polygons in the blocks under the camera,
    // then the texture flow follows m_CurrentDesiredFlow.
    void PreRender(const WaterLevel& water, const WaterRenderInputs& in);
    // The two halves of PreRender: ScanThroughBlocks (0x6E6D10) and the flow step.
    void ScanThroughBlocks(const WaterLevel& water, const WaterRenderInputs& in);
    void UpdateFlow(float timeStep);
    // RenderWater: the seabed at the map edge, then the surface. Batches are in draw order.
    void Render(const WaterLevel& water, const WaterRenderInputs& in);
    // RenderWaterFog: consumes the fog boxes of the last Render.
    WaterFogOutput RenderFog(const WaterFogInputs& in);

    const std::vector<WaterRenderBatch>& Batches() const { return batches_; }
    const std::vector<WaterFogBox>& FogBoxes() const { return fogBoxes_; }
    bool PlayerInsideWaterFog() const { return state_.playerInsideFog; }
    // High-detail pieces narrower than 2 m that the executable would divide by zero on.
    std::uint32_t DegenerateSkipped() const { return degenerateSkipped_; }

    // Persistent state of the executable's globals, for tests and saves.
    struct State {
        std::array<float, 4> shift{0.5f, 0.5f, 0.5f, 0.5f};  // 0x8D3824..0x8D3830
        float flowX{}, flowY{};                               // m_CurrentFlow (0xC22890)
        float desiredFlowX{}, desiredFlowY{};                 // m_CurrentDesiredFlow (0xC22898)
        float fogInside{};                                    // 0xC228EC
        float fogInsideTimer{};                               // 0xC228F0
        bool playerInsideFog{};                               // gbPlayerIsInsideWaterFog (0xC228E8)
    };
    State& Persistent() { return state_; }

private:
    struct RenPar {
        float z{}, big{}, small{};
    };
    void BlockHit(const WaterLevel& water, std::int32_t x, std::int32_t y, bool inInterior);
    void Flush();
    WaterRenderVertex& Push();
    void RenderWaterTriangle(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2, std::int32_t y2,
        RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3);
    void RenderWaterRectangle(std::int32_t minX, std::int32_t maxX, std::int32_t y1, std::int32_t y2,
        RenPar p1, RenPar p2, RenPar p3, RenPar p4);
    void RenderFlatWaterTriangle(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2, std::int32_t y2,
        RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3);
    void RenderFlatWaterTriangleOneLayer(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2,
        std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3, int layer);
    void RenderFlatWaterRectangle(std::int32_t minX, std::int32_t maxX, std::int32_t y1, std::int32_t y2,
        RenPar p1, RenPar p2, RenPar p3, RenPar p4);
    void RenderFlatWaterRectangleOneLayer(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
        std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4, int layer);
    void RenderHighDetailWaterRectangle(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
        std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4);
    void RenderHighDetailWaterRectangleOneLayer(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
        std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4, int layer, std::int32_t nx,
        std::int32_t ny);
    void RenderHighDetailWaterTriangle(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2,
        std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3);
    void RenderHighDetailWaterTriangleOneLayer(std::int32_t x1, std::int32_t y1, RenPar p1,
        std::int32_t x2, std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3,
        int layer, std::int32_t n);
    void SplitWaterRectangleAlongXLine(std::int32_t split, std::int32_t minX, std::int32_t maxX,
        std::int32_t y1, std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4);
    void SplitWaterTriangleAlongXLine(std::int32_t split, std::int32_t x1, std::int32_t y1, RenPar p1,
        std::int32_t x2, std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3);
    void SplitWaterTriangleAlongYLine(std::int32_t split, std::int32_t x1, std::int32_t y1, RenPar p1,
        std::int32_t x2, std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3);
    void SetUpWaterFog(std::int32_t minX, std::int32_t minY, std::int32_t maxX, std::int32_t maxY);
    void RenderSeabedQuad(std::int32_t blockX, std::int32_t blockY, float x0, float x1, float y0, float y1);
    void RenderSeabedGrid(std::int32_t blockX, std::int32_t blockY, float x0, float x1, float y0, float y1);

    State state_;
    std::vector<std::uint8_t> quadMarks_, triangleMarks_;
    std::vector<std::int16_t> outsideX_, outsideY_;   // m_BlocksToBeRenderedOutsideWorld
    std::vector<WaterRenderBatch> batches_;
    WaterRenderPass pass_{};
    // TempBufferVertices (0xC4D958) and TempBufferIndices (0xC4B958) with their counts
    // (0xC4B950, 0xC4B954). The storage persists: see the high-detail layer 1.
    std::vector<WaterRenderVertex> vertices_;
    std::size_t vertexCount_{};
    std::vector<std::uint16_t> indices_;
    std::vector<WaterFogBox> fogBoxes_;
    std::uint32_t degenerateSkipped_{};
    std::vector<std::array<std::uint8_t, 3>> gridColors_;  // 0xC20968/0xC20168/0xC1F968
    // Per Render call.
    const WaterLevel* water_{};
    const WaterRenderInputs* in_{};
    std::int32_t rangeMinX_{}, rangeMaxX_{}, rangeMinY_{}, rangeMaxY_{};
    std::array<float, 4> textureShift_{};   // 0xC21184 (u0), 0xC21180 (v0), 0xC2117C (u1), 0xC21178 (v1)
    std::array<std::uint8_t, 3> waterColor_{};
    std::uint32_t layerAlpha_[2]{};          // WaterLayerAlpha (0x8D3808, 0x8D380C)
};

}

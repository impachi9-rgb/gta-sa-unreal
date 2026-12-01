// CWaterLevel's drawing, ported from the gta_sa.exe 1.0 US disassembly. Names and the overall
// structure follow gta-reversed WaterLevel.cpp; where they differ, the executable is followed
// (docs/notes/water.ru.md lists the places). The x87 runs with 24-bit precision control, so
// every add, multiply, divide and square root rounds to float, which float arithmetic
// reproduces; fsin/fcos are the exception (see UpdateTextureShift).
#include "WaterRender.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr std::int32_t kDetailedWaterDist = 48;   // DETAILEDWATERDIST (0x8D37D0)
constexpr std::int32_t kBigPolySize = 168;        // RenderFlat* split above 0xA8 (bSplitBigPolys 0x8D37F4)
constexpr float kLayerScale[2] = {F(0x3DA3D70A), F(0x3D23D70A)};  // 0.08 (0x859018), 0.04 (0x858CEC)
constexpr float kFlatColorScale = F(0x3F13B646);  // 0.577 (0x872004)
constexpr float kUvBias = 7.0f;                   // 0x858F48
constexpr std::uint32_t kSeabedColor = 0xFF505050;
constexpr float kSeabedZ = -70.0f;
constexpr float kBlockSize = 500.0f;              // 0x858B58
constexpr float kWorldHalf = 3000.0f;             // 0x859A94
constexpr float kSeabedUvScale = 8.0f;            // 0x859000
constexpr float kSeabedFarDistance = 600.0f;      // 0x8D3934
constexpr float kEdgeStrip = F(0x3D23D70A);       // 0.04
constexpr float kEdgeStripFar = F(0x3F75C28F);    // 0.96
constexpr float kInteriorZ = 950.0f;              // 0x858F4C
constexpr std::size_t kOutsideBlocksMax = 70;
constexpr std::size_t kFogBoxesMax = 70;          // 0x46
constexpr float kWaterFogHeight = 12.0f;          // m_fWaterFogHeight (0x8D37E4)
constexpr std::int32_t kWaterFogDensity = 26;     // m_WaterFogDensity (0x8D37E0)
constexpr float kWaterFogFadeRate = F(0x3D23D70A);  // 0x8D37F0
constexpr float kWaterFogUnderwaterLimit = F(0x3F08F5C3);  // 0.535 (0x8D514C)
constexpr std::uint32_t kWaterFogColor = 0x05FFFFFF;        // 0x8D37E8 as ARGB
constexpr std::uint8_t kWaterFogScreenAlpha = 40;           // 0x8D37EF, colour 0x8D37EC white

// _ftol (0x821B40): truncation through 64 bits, low 32 bits kept.
std::int32_t Ftol(float value) {
    if (!std::isfinite(value) || value >= 0x1p63f || value < -0x1p63f) {
        return std::bit_cast<std::int32_t>(0x80000000u);
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(value)));
}

std::uint8_t FtolByte(float value) { return static_cast<std::uint8_t>(Ftol(value)); }

double Floor(float value) { return std::floor(static_cast<double>(value)); }

// x - floor(x): floor (0x8219F0) on the double, the difference rounded to float.
float Fraction(float value) { return static_cast<float>(static_cast<double>(value) - Floor(value)); }

std::uint32_t Argb(std::uint32_t alpha, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    return ((((alpha << 8) | r) << 8 | g) << 8) | b;
}

}

// FUN_006E5280: b * t + a * (1 - t); the flows become zero and never reach a vertex.
#define SA_WATER_LERP(a, b, t) RenPar{ (b).z * (t) + (a).z * (1.0f - (t)), \
    (b).big * (t) + (a).big * (1.0f - (t)), (b).small * (t) + (a).small * (1.0f - (t)) }

bool CanSeeWaterFromArea(std::int32_t currArea) { return currArea == 0 || currArea == 5; }

WaterRenderVertex& WaterRenderer::Push() {
    if (vertices_.size() <= vertexCount_) {
        vertices_.resize(vertexCount_ + 1);
    }
    return vertices_[vertexCount_++];
}

void WaterRenderer::Flush() {
    // FUN_006E7680: RwIm3DTransform and RwIm3DRenderIndexedPrimitive when vertices are pending.
    if (vertexCount_ != 0) {
        WaterRenderBatch batch;
        batch.pass = pass_;
        batch.vertices.assign(vertices_.begin(), vertices_.begin() + static_cast<std::ptrdiff_t>(vertexCount_));
        batch.indices = indices_;
        batches_.push_back(std::move(batch));
    }
    vertexCount_ = 0;
    indices_.clear();
}

// CWaterLevel::BlockHit (0x6E6CA0) with MarkQuadsAndPolysToBeRendered (0x6E5810).
void WaterRenderer::BlockHit(const WaterLevel& water, std::int32_t x, std::int32_t y, bool inInterior) {
    const auto mark = [&](std::uint16_t encoded) {
        const auto id = static_cast<std::size_t>(encoded & 0x3FFF);
        const auto type = encoded >> 14;
        if (type == 1) {
            const auto& quad = water.Quads()[id];
            const bool interior = water.Vertices()[quad.vertices[0]].parameters.z > kInteriorZ;
            if ((quad.flags & 2) == 0 && interior == inInterior) {
                quadMarks_[id] = 1;
            }
        } else if (type == 2) {
            const auto& triangle = water.Triangles()[id];
            const bool interior = water.Vertices()[triangle.vertices[0]].parameters.z > kInteriorZ;
            if ((triangle.flags & 2) == 0 && interior == inInterior) {
                triangleMarks_[id] = 1;
            }
        }
    };
    if (x >= 0 && x < 12 && y >= 0 && y < 12) {
        const auto block = water.WaterBlocks()[static_cast<std::size_t>(x * 12 + y)];
        if ((block >> 14) == 3) {
            const auto list = water.WaterBlockList();
            for (std::size_t i = block & 0x3FFF; i < list.size() && (list[i] >> 14) != 0; ++i) {
                mark(list[i]);
            }
        } else {
            mark(block);
        }
    }
    if ((x <= 0 || x >= 11 || y <= 0 || y >= 11) && outsideX_.size() < kOutsideBlocksMax) {
        outsideX_.push_back(static_cast<std::int16_t>(x));
        outsideY_.push_back(static_cast<std::int16_t>(y));
    }
}

void WaterRenderer::PreRender(const WaterLevel& water, const WaterRenderInputs& in) {
    // CGame::CanSeeWaterFromCurrArea is the host's decision: it does not call PreRender.
    ScanThroughBlocks(water, in);
    // FindNearestWaterAndItsFlow (0x6E9D70) every 32nd frame is not ported: every vertex flow in
    // the shipped water.dat is zero, so m_CurrentDesiredFlow stays at its initial zero.
    UpdateFlow(in.timeStep);
    // HandleBeachToysStuff (0x6EAB50) is not ported (no object creation).
}

void WaterRenderer::ScanThroughBlocks(const WaterLevel& water, const WaterRenderInputs& in) {
    quadMarks_.resize(water.Quads().size());
    triangleMarks_.resize(water.Triangles().size());
    // ScanThroughBlocks (0x6E6D10): the frustum points / 500 + 6 in block units.
    outsideX_.clear();
    outsideY_.clear();
    std::array<ScanPoint, 5> points{};
    for (std::size_t i = 0; i < points.size(); ++i) {
        points[i] = {in.frustum[i].x * F(0x3B03126F) + 6.0f, in.frustum[i].y * F(0x3B03126F) + 6.0f};
    }
    ScanWorld(points, [&](std::int32_t x, std::int32_t y) { BlockHit(water, x, y, in.inInterior); });
}

// PreRenderWater (0x6EB710): m_CurrentFlow approaches the desired flow by 0.001 * time step.
void WaterRenderer::UpdateFlow(float timeStep) {
    const float step = timeStep * F(0x3A83126F);
    const auto approach = [step](float& current, float desired) {
        const float delta = desired - current;
        const float distance = delta < 0.0f ? -delta : delta;
        if (step <= distance) {
            current = 0.0f <= delta ? current + step : current - step;
        } else {
            current = desired;
        }
    };
    approach(state_.flowX, state_.desiredFlowX);
    approach(state_.flowY, state_.desiredFlowY);
}

void WaterRenderer::Render(const WaterLevel& water, const WaterRenderInputs& in) {
    water_ = &water;
    in_ = &in;
    batches_.clear();
    vertexCount_ = 0;
    indices_.clear();
    fogBoxes_.clear();
    quadMarks_.resize(water.Quads().size());
    triangleMarks_.resize(water.Triangles().size());
    // SetCameraRange (0x6E9C80): the high-detail square, on even coordinates.
    const auto rangeMin = [](float p) {
        return 2 * Ftol(static_cast<float>(Floor((p - static_cast<float>(kDetailedWaterDist)) * 0.5f)));
    };
    const auto rangeMax = [](float p) {
        return 2 * Ftol(static_cast<float>(std::ceil(static_cast<double>((p + static_cast<float>(kDetailedWaterDist)) * 0.5f))));
    };
    rangeMinX_ = rangeMin(in.cameraPosition.x);
    rangeMaxX_ = rangeMax(in.cameraPosition.x);
    rangeMinY_ = rangeMin(in.cameraPosition.y);
    rangeMaxY_ = rangeMax(in.cameraPosition.y);

    // The seabed under the blocks at the map edge, as a quad when far, a grid when near.
    pass_ = WaterRenderPass::Seabed;
    for (std::size_t i = 0; i < outsideX_.size(); ++i) {
        const std::int32_t bx = outsideX_[i], by = outsideY_[i];
        const float dx = in.cameraPosition.x - ((static_cast<float>(bx) + 0.5f) * kBlockSize - kWorldHalf);
        const float dy = in.cameraPosition.y - ((static_cast<float>(by) + 0.5f) * kBlockSize - kWorldHalf);
        const bool far = kSeabedFarDistance <= std::sqrt(dx * dx + dy * dy);
        float x0 = 0.0f, x1 = 1.0f, y0 = 0.0f, y1 = 1.0f;
        bool alongX = false, alongY = false;
        if (bx < 0 || by < 0 || bx > 11 || by > 11) {
            alongX = true;
        } else {
            if (bx == 0) {
                x1 = kEdgeStrip;
                alongX = true;
            } else if (bx == 11) {
                x0 = kEdgeStripFar;
                x1 = 1.0f;
                alongX = true;
            }
            if (by == 0) {
                y1 = kEdgeStrip;
                alongY = true;
            } else if (by == 11) {
                y0 = kEdgeStripFar;
                y1 = 1.0f;
                alongY = true;
            }
        }
        if (alongX) {
            far ? RenderSeabedQuad(bx, by, x0, x1, 0.0f, 1.0f) : RenderSeabedGrid(bx, by, x0, x1, 0.0f, 1.0f);
        }
        if (alongY) {
            far ? RenderSeabedQuad(bx, by, 0.0f, 1.0f, y0, y1) : RenderSeabedGrid(bx, by, 0.0f, 1.0f, y0, y1);
        }
    }
    Flush();

    // The texture shifts (0x6EF8E2..0x6EFAF9).
    pass_ = WaterRenderPass::Surface;
    auto& shift = state_.shift;
    const float flowStepX = in.timeStep * state_.flowX * F(0x3D23D70A);
    shift[0] = kLayerScale[0] * flowStepX + shift[0];
    const float flowStepY = in.timeStep * state_.flowY * F(0x3D23D70A);
    shift[1] = kLayerScale[0] * flowStepY + shift[1];
    for (int i : {0, 1}) {
        if (1.0f < shift[i]) {
            shift[i] = shift[i] - 1.0f;
        }
    }
    shift[2] = flowStepX * kLayerScale[1] + shift[2];
    shift[3] = flowStepY * kLayerScale[1] + shift[3];
    for (int i : {2, 3}) {
        if (1.0f < shift[i]) {
            shift[i] = shift[i] - 1.0f;
        }
    }
    // fsin/fcos leave a full-width result that the next multiply rounds once to float; the
    // double here differs from it only below the last float bit (see the note).
    const float wavyness = in.waves.wavyness;
    const float angle0 = static_cast<float>(static_cast<std::int32_t>(in.waves.timeInMilliseconds & 0xFFF)) * F(0x3AC90FDB);
    textureShift_[0] = static_cast<float>(std::sin(static_cast<double>(angle0)) * wavyness) * kLayerScale[0] + shift[0];
    textureShift_[1] = static_cast<float>(std::cos(static_cast<double>(angle0)) * wavyness) * kLayerScale[0] + shift[1];
    const float angle1 = static_cast<float>(static_cast<std::int32_t>(in.waves.timeInMilliseconds & 0x1FFF)) * F(0x3A490FDB);
    textureShift_[2] = shift[2];
    textureShift_[3] = static_cast<float>(std::cos(static_cast<double>(angle1)) * F(0x3CC49BA6)) + shift[3];
    // Two _rand calls give the wake layer's jitter (0xC21174, 0xC21170); the wakes are not drawn.
    if (in.rand) {
        in.rand();
        in.rand();
    }
    waterColor_ = {FtolByte(in.waterRed), FtolByte(in.waterGreen), FtolByte(in.waterBlue)};
    const std::int32_t alpha1 = Ftol(in.waterAlpha * 0.5f);
    layerAlpha_[1] = static_cast<std::uint32_t>(alpha1);
    const std::int32_t alpha0 = (alpha1 << 8) / (0x100 - alpha1);
    layerAlpha_[0] = alpha0 < 0x100 ? static_cast<std::uint32_t>(alpha0) : 0xFFu;

    const auto& vertices = water.Vertices();
    const auto par = [&](std::uint16_t v) {
        const auto& p = vertices[v].parameters;
        return RenPar{p.z, p.bigWaves, p.smallWaves};
    };
    for (std::size_t i = 0; i < water.Triangles().size(); ++i) {
        if (triangleMarks_[i] & 1) {
            const auto& v = water.Triangles()[i].vertices;
            RenderWaterTriangle(vertices[v[0]].x, vertices[v[0]].y, par(v[0]), vertices[v[1]].x,
                vertices[v[1]].y, par(v[1]), vertices[v[2]].x, vertices[v[2]].y, par(v[2]));
            triangleMarks_[i] = 0;
        }
    }
    for (std::size_t i = 0; i < water.Quads().size(); ++i) {
        if (quadMarks_[i] & 1) {
            const auto& v = water.Quads()[i].vertices;
            RenderWaterRectangle(vertices[v[0]].x, vertices[v[1]].x, vertices[v[0]].y, vertices[v[2]].y,
                par(v[0]), par(v[1]), par(v[2]), par(v[3]));
            quadMarks_[i] = 0;
        }
    }
    // The open sea in the blocks outside the map.
    const RenPar sea{0.0f, 1.0f, 0.0f};
    for (std::size_t i = 0; i < outsideX_.size(); ++i) {
        const std::int32_t bx = outsideX_[i], by = outsideY_[i];
        if (bx < 0 || bx >= 12 || by < 0 || by >= 12) {
            RenderWaterRectangle(bx * 500 - 3000, bx * 500 + 500 - 3000, by * 500 - 3000,
                by * 500 + 500 - 3000, sea, sea, sea, sea);
        }
    }
    Flush();
    // RenderBoatWakes (CBoat::RenderAllWakePointBoats) is not ported.
    water_ = nullptr;
    in_ = nullptr;
}

// FUN_006E6870: one quad of the seabed for a far block (or its edge strip).
void WaterRenderer::RenderSeabedQuad(std::int32_t bx, std::int32_t by, float x0, float x1, float y0, float y1) {
    const float u0 = x0 * kSeabedUvScale, v0 = y0 * kSeabedUvScale;
    const float wx0 = (static_cast<float>(bx) + x0) * kBlockSize - kWorldHalf;
    const float wy0 = (y0 + static_cast<float>(by)) * kBlockSize - kWorldHalf;
    const float v1 = y1 * kSeabedUvScale;
    const float wy1 = (static_cast<float>(by) + y1) * kBlockSize - kWorldHalf;
    const float u1 = x1 * kSeabedUvScale;
    const float wx1 = (static_cast<float>(bx) + x1) * kBlockSize - kWorldHalf;
    const auto base = static_cast<std::uint16_t>(vertexCount_);
    Push() = {wx0, wy0, kSeabedZ, kSeabedColor, u0, v0};
    Push() = {wx0, wy1, kSeabedZ, kSeabedColor, u0, v1};
    Push() = {wx1, wy0, kSeabedZ, kSeabedColor, u1, v0};
    Push() = {wx1, wy1, kSeabedZ, kSeabedColor, u1, v1};
    indices_.insert(indices_.end(), {base, static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2),
        static_cast<std::uint16_t>(base + 3), static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2)});
}

// FUN_006E6A10: the seabed of a near block as a grid of quads, four per block side.
void WaterRenderer::RenderSeabedGrid(std::int32_t bx, std::int32_t by, float x0, float x1, float y0, float y1) {
    const float width = x1 - x0;
    std::int32_t columns = Ftol(width * 4.0f);
    columns = columns < 1 ? 1 : columns;
    const float height = y1 - y0;
    std::int32_t rows = Ftol(height * 4.0f);
    rows = rows < 1 ? 1 : rows;
    for (std::int32_t i = 0; i < columns; ++i) {
        const float a = static_cast<float>(i) * width / static_cast<float>(columns) + x0;
        const float b = static_cast<float>(i + 1) * width / static_cast<float>(columns) + x0;
        const float ua = kSeabedUvScale * a;
        const float xa = (static_cast<float>(bx) + a) * kBlockSize - kWorldHalf;
        const float ub = b * kSeabedUvScale;
        const float xb = (static_cast<float>(bx) + b) * kBlockSize - kWorldHalf;
        for (std::int32_t j = 0; j < rows; ++j) {
            const float c = static_cast<float>(j) * (y1 - y0) / static_cast<float>(rows) + y0;
            const float d = static_cast<float>(j + 1) * (y1 - y0) / static_cast<float>(rows) + y0;
            const float vc = c * kSeabedUvScale;
            const float yc = (static_cast<float>(by) + c) * kBlockSize - kWorldHalf;
            const float vd = d * kSeabedUvScale;
            const float yd = (static_cast<float>(by) + d) * kBlockSize - kWorldHalf;
            const auto base = static_cast<std::uint16_t>(vertexCount_);
            Push() = {xa, yc, kSeabedZ, kSeabedColor, ua, vc};
            Push() = {xa, yd, kSeabedZ, kSeabedColor, ua, vd};
            Push() = {xb, yc, kSeabedZ, kSeabedColor, ub, vc};
            Push() = {xb, yd, kSeabedZ, kSeabedColor, ub, vd};
            indices_.insert(indices_.end(), {base, static_cast<std::uint16_t>(base + 1),
                static_cast<std::uint16_t>(base + 2), static_cast<std::uint16_t>(base + 3),
                static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2)});
        }
    }
}

// RenderWaterTriangle (0x6EE240). Vertex 1 and 2 share y (x1 < x2); vertex 3 lies under one.
void WaterRenderer::RenderWaterTriangle(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2,
    std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3) {
    if (rangeMaxX_ <= x1 || x2 <= rangeMinX_) {
        RenderFlatWaterTriangle(x1, y1, p1, x2, y2, p2, x3, y3, p3);
        return;
    }
    const std::int32_t minY = y1 < y3 ? y1 : y3, maxY = y1 < y3 ? y3 : y1;
    if (rangeMaxY_ <= minY || maxY <= rangeMinY_) {
        RenderFlatWaterTriangle(x1, y1, p1, x2, y2, p2, x3, y3, p3);
    } else if (rangeMaxX_ < x2) {
        SplitWaterTriangleAlongXLine(rangeMaxX_, x1, y1, p1, x2, y2, p2, x3, y3, p3);
    } else if (x1 < rangeMinX_) {
        SplitWaterTriangleAlongXLine(rangeMinX_, x1, y1, p1, x2, y2, p2, x3, y3, p3);
    } else if (rangeMaxY_ < maxY) {
        SplitWaterTriangleAlongYLine(rangeMaxY_, x1, y1, p1, x2, y2, p2, x3, y3, p3);
    } else if (minY < rangeMinY_) {
        SplitWaterTriangleAlongYLine(rangeMinY_, x1, y1, p1, x2, y2, p2, x3, y3, p3);
    } else {
        RenderHighDetailWaterTriangle(x1, y1, p1, x2, y2, p2, x3, y3, p3);
    }
}

// RenderWaterRectangle (0x6EC5D0); SplitWaterRectangleAlongYLine is inlined in it.
void WaterRenderer::RenderWaterRectangle(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
    std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4) {
    const std::int32_t minY = y1 < y2 ? y1 : y2, maxY = y1 < y2 ? y2 : y1;
    if (rangeMaxX_ <= minX || maxX <= rangeMinX_ || rangeMaxY_ <= minY || maxY <= rangeMinY_) {
        RenderFlatWaterRectangle(minX, maxX, y1, y2, p1, p2, p3, p4);
        SetUpWaterFog(minX, minY, maxX, maxY);
        return;
    }
    if (rangeMaxX_ < maxX) {
        SplitWaterRectangleAlongXLine(rangeMaxX_, minX, maxX, y1, y2, p1, p2, p3, p4);
        return;
    }
    if (minX < rangeMinX_) {
        SplitWaterRectangleAlongXLine(rangeMinX_, minX, maxX, y1, y2, p1, p2, p3, p4);
        return;
    }
    const auto splitY = [&](std::int32_t split) {
        const float t = static_cast<float>(split - y1) / static_cast<float>(y2 - y1);
        RenderWaterRectangle(minX, maxX, y1, split, p1, p2, SA_WATER_LERP(p1, p3, t), SA_WATER_LERP(p2, p4, t));
        RenderWaterRectangle(minX, maxX, split, y2, SA_WATER_LERP(p1, p3, t), SA_WATER_LERP(p2, p4, t), p3, p4);
    };
    if (minY < rangeMinY_) {
        splitY(rangeMinY_);
    } else if (rangeMaxY_ < maxY) {
        splitY(rangeMaxY_);
    } else {
        RenderHighDetailWaterRectangle(minX, maxX, y1, y2, p1, p2, p3, p4);
    }
}

// RenderFlatWaterTriangle (0x6EE080).
void WaterRenderer::RenderFlatWaterTriangle(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2,
    std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3) {
    if (x2 - x1 <= kBigPolySize) {
        RenderFlatWaterTriangleOneLayer(x1, y1, p1, x2, y2, p2, x3, y3, p3, 0);
        RenderFlatWaterTriangleOneLayer(x1, y1, p1, x2, y2, p2, x3, y3, p3, 1);
    } else {
        SplitWaterTriangleAlongXLine((x1 + x2) / 2, x1, y1, p1, x2, y2, p2, x3, y3, p3);
    }
}

// RenderFlatWaterTriangle_OneLayer (0x6E8ED0).
void WaterRenderer::RenderFlatWaterTriangleOneLayer(std::int32_t x1, std::int32_t y1, RenPar p1,
    std::int32_t x2, std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3, int layer) {
    if (indices_.size() >= 0xFFD || vertexCount_ >= 0x7FD) {
        Flush();
    }
    const float scale = kLayerScale[layer];
    const float u = Fraction(static_cast<float>(x1) * scale + textureShift_[layer * 2]) - kUvBias;
    float v = Fraction(static_cast<float>(y1) * scale + textureShift_[layer * 2 + 1]);
    v = y3 - y1 < 1 ? v + kUvBias : v - kUvBias;
    const std::uint32_t color = Argb(layerAlpha_[layer], FtolByte(static_cast<float>(waterColor_[0]) * kFlatColorScale),
        FtolByte(static_cast<float>(waterColor_[1]) * kFlatColorScale),
        FtolByte(static_cast<float>(waterColor_[2]) * kFlatColorScale));
    const auto base = static_cast<std::uint16_t>(vertexCount_);
    Push() = {static_cast<float>(x1), static_cast<float>(y1), p1.z + 0.0f, color, u, v};
    Push() = {static_cast<float>(x2), static_cast<float>(y2), p2.z + 0.0f, color,
        static_cast<float>(x2 - x1) * scale + u, static_cast<float>(y2 - y1) * scale + v};
    Push() = {static_cast<float>(x3), static_cast<float>(y3), p3.z + 0.0f, color,
        static_cast<float>(x3 - x1) * scale + u, static_cast<float>(y3 - y1) * scale + v};
    indices_.insert(indices_.end(), {base, static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2)});
}

// RenderFlatWaterRectangle (0x6EBEC0): halves above 168 m, recursing into itself.
void WaterRenderer::RenderFlatWaterRectangle(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
    std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4) {
    if (maxX - minX > kBigPolySize) {
        const std::int32_t mid = (minX + maxX) / 2;
        const RenPar p12 = SA_WATER_LERP(p1, p2, 0.5f), p34 = SA_WATER_LERP(p3, p4, 0.5f);
        RenderFlatWaterRectangle(minX, mid, y1, y2, p1, p12, p3, p34);
        RenderFlatWaterRectangle(mid, maxX, y1, y2, p12, p2, p34, p4);
    } else if (y2 - y1 > kBigPolySize) {
        const std::int32_t mid = (y1 + y2) / 2;
        const RenPar p13 = SA_WATER_LERP(p1, p3, 0.5f), p24 = SA_WATER_LERP(p2, p4, 0.5f);
        RenderFlatWaterRectangle(minX, maxX, y1, mid, p1, p2, p13, p24);
        // The executable passes the second corner where the third belongs (0x6EC3F1..): the
        // far half's near-left corner takes p2's height and waves. Measured in Unicorn.
        RenderFlatWaterRectangle(minX, maxX, mid, y2, p13, p24, p2, p4);
    } else {
        RenderFlatWaterRectangleOneLayer(minX, maxX, y1, y2, p1, p2, p3, p4, 0);
        RenderFlatWaterRectangleOneLayer(minX, maxX, y1, y2, p1, p2, p3, p4, 1);
    }
}

// RenderFlatWaterRectangle_OneLayer (0x6E9940).
void WaterRenderer::RenderFlatWaterRectangleOneLayer(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
    std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4, int layer) {
    if (indices_.size() >= 0xFFA || vertexCount_ >= 0x7FC) {
        Flush();
    }
    const float scale = kLayerScale[layer];
    const float u0 = Fraction(static_cast<float>(minX) * scale + textureShift_[layer * 2]) - kUvBias;
    float v0 = Fraction(static_cast<float>(y1) * scale + textureShift_[layer * 2 + 1]);
    v0 = y2 - y1 > 0 ? v0 - kUvBias : v0 + kUvBias;
    const std::uint32_t color = Argb(layerAlpha_[layer], FtolByte(static_cast<float>(waterColor_[0]) * kFlatColorScale),
        FtolByte(static_cast<float>(waterColor_[1]) * kFlatColorScale),
        FtolByte(static_cast<float>(waterColor_[2]) * kFlatColorScale));
    const float u1 = static_cast<float>(maxX - minX) * scale + u0;
    const float v1 = static_cast<float>(y2 - y1) * scale + v0;
    const auto base = static_cast<std::uint16_t>(vertexCount_);
    Push() = {static_cast<float>(minX), static_cast<float>(y1), p1.z + 0.0f, color, u0, v0};
    Push() = {static_cast<float>(maxX), static_cast<float>(y1), p2.z + 0.0f, color, u1, v0};
    Push() = {static_cast<float>(minX), static_cast<float>(y2), p3.z + 0.0f, color, u0, v1};
    Push() = {static_cast<float>(maxX), static_cast<float>(y2), p4.z + 0.0f, color, u1, v1};
    indices_.insert(indices_.end(), {base, static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2),
        static_cast<std::uint16_t>(base + 3), static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2)});
}

// RenderHighDetailWaterRectangle (0x6EB810).
void WaterRenderer::RenderHighDetailWaterRectangle(std::int32_t minX, std::int32_t maxX, std::int32_t y1,
    std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4) {
    const Vector3 centre{static_cast<float>(minX + maxX) * 0.5f, static_cast<float>(y1 + y2) * 0.5f, p1.z};
    const float hx = static_cast<float>(maxX - minX) * 0.5f;
    const float hy = static_cast<float>(y1 - y2) * 0.5f;
    if (!in_->sphereVisible || !in_->sphereVisible(centre, std::sqrt(hx * hx + hy * hy))) {
        return;
    }
    const std::int32_t minY = y1 < y2 ? y1 : y2, maxY = y1 < y2 ? y2 : y1;
    const std::int32_t nx = (maxX - minX) / 2;
    const std::int32_t ny = (maxY - minY) / 2;
    if (nx == 0 || ny == 0) {
        // The grid divides by these: the executable faults. Even map coordinates (all of
        // water.dat) never get here; the port skips the piece and counts it.
        ++degenerateSkipped_;
        return;
    }
    if (ny * nx * 6 < 0x1000 && (ny + 1) * (nx + 1) < 0x800) {
        SetUpWaterFog(minX, minY, maxX, maxY);
        RenderHighDetailWaterRectangleOneLayer(minX, maxX, y1, y2, p1, p2, p3, p4, 0, nx, ny);
        RenderHighDetailWaterRectangleOneLayer(minX, maxX, y1, y2, p1, p2, p3, p4, 1, nx, ny);
    } else if (ny < nx) {
        SplitWaterRectangleAlongXLine(minX + (nx / 2) * 2, minX, maxX, y1, y2, p1, p2, p3, p4);
    } else {
        const std::int32_t split = minY + (ny / 2) * 2;
        const float t = static_cast<float>(split - y1) / static_cast<float>(y2 - y1);
        RenderWaterRectangle(minX, maxX, y1, split, p1, p2, SA_WATER_LERP(p1, p3, t), SA_WATER_LERP(p2, p4, t));
        RenderWaterRectangle(minX, maxX, split, y2, SA_WATER_LERP(p1, p3, t), SA_WATER_LERP(p2, p4, t), p3, p4);
    }
}

// FUN_006E91D0: one layer of the 2 m grid of a high-detail rectangle. The cells below the
// diagonal interpolate from the first corner, the others from the fourth.
void WaterRenderer::RenderHighDetailWaterRectangleOneLayer(std::int32_t minX, std::int32_t maxX,
    std::int32_t y1, std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4, int layer, std::int32_t nx,
    std::int32_t ny) {
    gridColors_.resize(0x800);
    std::size_t gridIndex = 0;
    Flush();
    const float sx = 1.0f / static_cast<float>(nx);
    const std::int32_t stepX = (maxX - minX) / nx;
    const float sy = 1.0f / static_cast<float>(ny);
    const std::int32_t stepY = (y2 - y1) / ny;
    const float zx = (p2.z - p1.z) * sx, zy = (p3.z - p1.z) * sy;
    const float bx = (p2.big - p1.big) * sx, by = (p3.big - p1.big) * sy;
    const float smx = (p2.small - p1.small) * sx, smy = (p3.small - p1.small) * sy;
    const std::int32_t backX = (minX - maxX) / nx, backY = (y1 - y2) / ny;
    const float zx4 = (p3.z - p4.z) * sx, zy4 = (p2.z - p4.z) * sy;
    const float bx4 = (p3.big - p4.big) * sx, by4 = (p2.big - p4.big) * sy;
    const float smx4 = (p3.small - p4.small) * sx, smy4 = (p2.small - p4.small) * sy;
    const float scale = kLayerScale[layer];
    const float baseU = Fraction(static_cast<float>(minX) * scale + textureShift_[layer * 2]);
    const float baseV = Fraction(static_cast<float>(y1) * scale + textureShift_[layer * 2 + 1]);
    const Vector3& camera = in_->cameraPosition;
    for (std::int32_t j = 0; j <= ny; ++j) {
        const float fj = static_cast<float>(j);
        const float fjs = fj * sy;
        const std::int32_t offY = stepY * j;
        for (std::int32_t i = 0; i <= nx; ++i) {
            const float fi = static_cast<float>(i);
            std::int32_t x, y;
            float z, big, small;
            if (1.0f <= fi * sx + fjs) {
                const float ri = static_cast<float>(nx - i), rj = static_cast<float>(ny - j);
                z = ri * zx4 + rj * zy4 + p4.z;
                big = ri * bx4 + rj * by4 + p4.big;
                small = ri * smx4 + rj * smy4 + p4.small;
                y = backY * (ny - j) + y2;
                x = backX * (nx - i) + maxX;
            } else {
                z = fi * zx + fj * zy + p1.z;
                big = fi * bx + fj * by + p1.big;
                small = fj * smy + fi * smx + p1.small;
                y = y1 + offY;
                x = stepX * i + minX;
            }
            const float dx = camera.x - static_cast<float>(x);
            const float dy = camera.y - static_cast<float>(y);
            const float d = std::sqrt(dx * dx + dy * dy) / static_cast<float>(kDetailedWaterDist);
            float fade = 0.0f;
            if (d <= 1.0f) {
                fade = 0.75f < d ? (1.0f - d) * 4.0f : 1.0f;
            }
            const auto index = static_cast<std::uint16_t>(vertexCount_);
            WaterRenderVertex& vertex = Push();
            if (layer == 0) {
                const auto waves = CalculateWaterWaves(x, y, fade * big, small * fade, in_->waves, z);
                vertex.u = static_cast<float>(stepX * i) * scale + baseU;
                vertex.v = static_cast<float>(offY) * scale + baseV;
                vertex.x = static_cast<float>(x);
                vertex.y = static_cast<float>(y);
                vertex.z = waves.height;
                const std::array<std::uint8_t, 3> rgb{
                    FtolByte(static_cast<float>(waterColor_[0]) * waves.colorMultiplier),
                    FtolByte(static_cast<float>(waterColor_[1]) * waves.colorMultiplier),
                    FtolByte(static_cast<float>(waterColor_[2]) * waves.colorMultiplier)};
                vertex.color = Argb(layerAlpha_[0], rgb[0], rgb[1], rgb[2]);
                gridColors_[gridIndex++] = rgb;
            } else {
                const auto& rgb = gridColors_[gridIndex++];
                vertex.u = static_cast<float>(stepX * i) * scale + baseU;
                vertex.v = static_cast<float>(offY) * scale + baseV;
                vertex.color = Argb(layerAlpha_[1], rgb[0], rgb[1], rgb[2]);
            }
            if (j != 0 && i != 0) {
                const auto row = static_cast<std::uint16_t>(index - nx);
                indices_.insert(indices_.end(), {static_cast<std::uint16_t>(row - 2),
                    static_cast<std::uint16_t>(row - 1), static_cast<std::uint16_t>(index - 1), index,
                    static_cast<std::uint16_t>(row - 1), static_cast<std::uint16_t>(index - 1)});
            }
        }
    }
}

// RenderHighDetailWaterTriangle (0x6EDDC0).
void WaterRenderer::RenderHighDetailWaterTriangle(std::int32_t x1, std::int32_t y1, RenPar p1, std::int32_t x2,
    std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3) {
    const Vector3 centre{static_cast<float>(x1 + x2 + x3) * F(0x3EAAAAAA),
        static_cast<float>(y1 + y2 + y3) * F(0x3EAAAAAA), p1.z};
    if (!in_->sphereVisible || !in_->sphereVisible(centre, static_cast<float>(x2 - x1) * F(0x3F35C28F))) {
        return;
    }
    const std::int32_t n = (x2 - x1) / 2;
    if (n == 0) {
        // As for the rectangle: a triangle narrower than 2 m divides by zero in the executable.
        ++degenerateSkipped_;
        return;
    }
    std::int32_t count = 0;
    for (std::int32_t k = 1; k <= n + 1; ++k) {
        count += k;
    }
    if (n * n * 3 < 0x1000 && count < 0x800) {
        RenderHighDetailWaterTriangleOneLayer(x1, y1, p1, x2, y2, p2, x3, y3, p3, 0, n);
        RenderHighDetailWaterTriangleOneLayer(x1, y1, p1, x2, y2, p2, x3, y3, p3, 1, n);
    } else {
        SplitWaterTriangleAlongXLine(x1 + (n / 2) * 2, x1, y1, p1, x2, y2, p2, x3, y3, p3);
    }
}

// FUN_006E8780: one layer of the 2 m grid of a high-detail triangle, rows from the right-angle
// corner towards vertex 3. Unlike the rectangle, the colour does not follow the wave normal.
void WaterRenderer::RenderHighDetailWaterTriangleOneLayer(std::int32_t x1, std::int32_t y1, RenPar p1,
    std::int32_t x2, std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3, int layer,
    std::int32_t n) {
    gridColors_.resize(0x800);
    std::size_t gridIndex = 0;
    Flush();
    const float inverse = 1.0f / static_cast<float>(n);
    float dz, dbig, dsmall, z0, big0, small0;
    std::int32_t dx, originX, originY;
    if (x1 == x3) {
        dz = p2.z - p1.z;
        dx = x2 - x1;
        originX = x1;
        dbig = p2.big - p1.big;
        dsmall = p2.small - p1.small;
        z0 = p1.z;
        big0 = p1.big;
        small0 = p1.small;
        originY = y1;
    } else {
        dz = p1.z - p2.z;
        dx = x1 - x2;
        originX = x2;
        dbig = p1.big - p2.big;
        dsmall = p1.small - p2.small;
        big0 = p2.big;
        small0 = p2.small;
        originY = y2;
        z0 = p2.z;
    }
    const float smallX = dsmall * inverse;
    const float zY = (p3.z - z0) * inverse;
    const float bigX = dbig * inverse;
    const std::int32_t stepX = dx / n;
    const float bigY = (p3.big - big0) * inverse;
    const float zX = dz * inverse;
    const std::int32_t stepY = (y3 - originY) / n;
    const float smallY = (p3.small - small0) * inverse;
    const float scale = kLayerScale[layer];
    const float baseU = Fraction(static_cast<float>(originX) * scale + textureShift_[layer * 2]);
    const float baseV = Fraction(static_cast<float>(originY) * scale + textureShift_[layer * 2 + 1]);
    const std::array<std::uint8_t, 3> flat{FtolByte(static_cast<float>(waterColor_[0]) * kFlatColorScale),
        FtolByte(static_cast<float>(waterColor_[1]) * kFlatColorScale),
        FtolByte(static_cast<float>(waterColor_[2]) * kFlatColorScale)};
    const Vector3& camera = in_->cameraPosition;
    for (std::int32_t j = 0; j <= n; ++j) {
        const float fj = static_cast<float>(j);
        const float zj = zY * fj, bigj = bigY * fj, smallj = fj * smallY;
        const std::int32_t y = originY + stepY * j;
        const float fy = static_cast<float>(y);
        for (std::int32_t i = 0; i <= n - j; ++i) {
            const float fi = static_cast<float>(i);
            const float z = zX * fi + zj + z0;
            const float small = fi * smallX + smallj + small0;
            const std::int32_t x = originX + stepX * i;
            const float fx = static_cast<float>(x);
            const float ddx = camera.x - fx, ddy = camera.y - fy;
            const float d = std::sqrt(ddx * ddx + ddy * ddy) / static_cast<float>(kDetailedWaterDist);
            float fade = 0.0f;
            if (d <= 1.0f) {
                fade = 0.75f < d ? (1.0f - d) * 4.0f : 1.0f;
            }
            const auto index = static_cast<std::uint16_t>(vertexCount_);
            WaterRenderVertex& vertex = Push();
            if (layer == 0) {
                const float big = bigX * fi + bigj + big0;
                const auto waves = CalculateWaterWaves(x, y, fade * big, small * fade, in_->waves, z);
                vertex.u = static_cast<float>(stepX * i) * scale + baseU;
                vertex.v = static_cast<float>(stepY * j) * scale + baseV;
                vertex.x = fx;
                vertex.y = fy;
                vertex.z = waves.height;
                vertex.color = Argb(layerAlpha_[0], flat[0], flat[1], flat[2]);
                gridColors_[gridIndex++] = flat;
            } else {
                const auto& rgb = gridColors_[gridIndex++];
                vertex.u = static_cast<float>(stepX * i) * scale + baseU;
                vertex.v = static_cast<float>(stepY * j) * scale + baseV;
                vertex.color = Argb(layerAlpha_[1], rgb[0], rgb[1], rgb[2]);
            }
            if (j != 0 && i != 0) {
                const auto back = static_cast<std::uint16_t>(index + (j - n));
                indices_.insert(indices_.end(), {index, static_cast<std::uint16_t>(index - 1),
                    static_cast<std::uint16_t>(back - 3), index, static_cast<std::uint16_t>(back - 2),
                    static_cast<std::uint16_t>(back - 3)});
            }
        }
        if (j != 0) {
            const auto end = static_cast<std::uint16_t>(vertexCount_);
            const auto back = static_cast<std::uint16_t>(end + (j - n));
            indices_.insert(indices_.end(), {static_cast<std::uint16_t>(end - 1),
                static_cast<std::uint16_t>(back - 2), static_cast<std::uint16_t>(back - 3)});
        }
    }
}

// SplitWaterRectangleAlongXLine (0x6E73A0).
void WaterRenderer::SplitWaterRectangleAlongXLine(std::int32_t split, std::int32_t minX, std::int32_t maxX,
    std::int32_t y1, std::int32_t y2, RenPar p1, RenPar p2, RenPar p3, RenPar p4) {
    const float t = static_cast<float>(split - minX) / static_cast<float>(maxX - minX);
    const RenPar p34 = SA_WATER_LERP(p3, p4, t);
    const RenPar p12 = SA_WATER_LERP(p1, p2, t);
    RenderWaterRectangle(minX, split, y1, y2, p1, p12, p3, p34);
    RenderWaterRectangle(split, maxX, y1, y2, p12, p2, p34, p4);
}

// SplitWaterTriangleAlongXLine (0x6ECF00): a triangle, a rectangle and a triangle.
void WaterRenderer::SplitWaterTriangleAlongXLine(std::int32_t split, std::int32_t x1, std::int32_t y1, RenPar p1,
    std::int32_t x2, std::int32_t /*y2*/, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3) {
    const std::int32_t w = split - x1;
    const float t = static_cast<float>(w) / static_cast<float>(x2 - x1);
    if (x1 == x3) {
        const RenPar a = SA_WATER_LERP(p3, p2, t);
        const RenPar b = SA_WATER_LERP(p3, p1, t);
        const std::int32_t ys = ((y1 - y3) * w) / (x2 - x1) + y3;
        RenderWaterTriangle(x1, ys, b, split, ys, a, x3, y3, p3);
        const RenPar c = SA_WATER_LERP(p1, p2, t);
        RenderWaterRectangle(x1, split, y1, ys, p1, c, b, a);
        RenderWaterTriangle(split, y1, c, x2, y1, p2, split, ys, a);
    } else {
        const RenPar a = SA_WATER_LERP(p2, p3, t);
        const RenPar b = SA_WATER_LERP(p1, p3, t);
        const std::int32_t ys = ((y3 - y1) * w) / (x2 - x1) + y1;
        RenderWaterTriangle(split, ys, b, x2, ys, a, x2, y3, p3);
        const RenPar c = SA_WATER_LERP(p1, p2, t);
        RenderWaterRectangle(split, x2, y1, ys, c, p2, b, a);
        RenderWaterTriangle(x1, y1, p1, split, y1, c, split, ys, b);
    }
}

// SplitWaterTriangleAlongYLine (0x6EE5A0).
void WaterRenderer::SplitWaterTriangleAlongYLine(std::int32_t split, std::int32_t x1, std::int32_t y1, RenPar p1,
    std::int32_t x2, std::int32_t y2, RenPar p2, std::int32_t x3, std::int32_t y3, RenPar p3) {
    const std::int32_t d = split - y1, h = y3 - y1;
    const float t = static_cast<float>(d) / static_cast<float>(h);
    if (x1 == x3) {
        const std::int32_t xs = ((x1 - x2) * d) / h + x2;
        RenderWaterTriangle(xs, y1, SA_WATER_LERP(p2, p1, t), x2, y2, p2, xs, split, SA_WATER_LERP(p2, p3, t));
        if (y1 < y3) {
            RenderWaterRectangle(x1, xs, y1, split, p1, SA_WATER_LERP(p2, p1, t), SA_WATER_LERP(p1, p3, t),
                SA_WATER_LERP(p2, p3, t));
        } else {
            RenderWaterRectangle(x1, xs, split, y1, SA_WATER_LERP(p1, p3, t), SA_WATER_LERP(p2, p3, t), p1,
                SA_WATER_LERP(p2, p1, t));
        }
        RenderWaterTriangle(x1, split, SA_WATER_LERP(p1, p3, t), xs, split, SA_WATER_LERP(p2, p3, t), x3, y3, p3);
    } else {
        const std::int32_t xs = ((x2 - x1) * d) / h + x1;
        RenderWaterTriangle(x1, y1, p1, xs, y1, SA_WATER_LERP(p1, p2, t), xs, split, SA_WATER_LERP(p1, p3, t));
        if (y1 < y3) {
            RenderWaterRectangle(xs, x2, y1, split, SA_WATER_LERP(p1, p2, t), p2, SA_WATER_LERP(p1, p3, t),
                SA_WATER_LERP(p2, p3, t));
        } else {
            RenderWaterRectangle(xs, x2, split, y1, SA_WATER_LERP(p1, p3, t), SA_WATER_LERP(p1, p3, t),
                SA_WATER_LERP(p1, p2, t), p2);
        }
        RenderWaterTriangle(xs, split, SA_WATER_LERP(p1, p3, t), x2, split, SA_WATER_LERP(p2, p3, t), x3, y3, p3);
    }
}

// SetUpWaterFog (0x6EA9F0): a box for RenderWaterFog over each drawn rectangle with waves.
void WaterRenderer::SetUpWaterFog(std::int32_t minX, std::int32_t minY, std::int32_t maxX, std::int32_t maxY) {
    if (fogBoxes_.size() >= kFogBoxesMax) {
        return;
    }
    const Vector3& player = in_->playerPosition;
    float level = 0.0f, big = 0.0f, small = 0.0f;
    float z = 0.0f;
    if (water_->GetWaterLevelNoWaves({static_cast<float>(minX), static_cast<float>(minY), 0.0f}, level, &big, &small)) {
        if (big == 0.0f && small == 0.0f) {
            return;
        }
        z = level;
    }
    const bool below = player.z < kWaterFogHeight + z;
    const bool insideX = !(player.x < static_cast<float>(minX)) && !(static_cast<float>(maxX) < player.x);
    const bool insideY = !(player.y < static_cast<float>(minY)) && !(static_cast<float>(maxY) < player.y);
    if (below && insideX && insideY) {
        state_.playerInsideFog = true;
    }
    fogBoxes_.push_back({static_cast<std::int16_t>(minX), static_cast<std::int16_t>(minY),
        static_cast<std::int16_t>(maxX), static_cast<std::int16_t>(maxY), z});
}

// RenderWaterFog (0x6E7760). m_bWaterFog and m_bWaterFogScript start set (0x8D37D4/5).
WaterFogOutput WaterRenderer::RenderFog(const WaterFogInputs& in) {
    WaterFogOutput out;
    const std::vector<WaterFogBox> boxes = std::move(fogBoxes_);
    fogBoxes_.clear();
    if (!(in.underWaterness < kWaterFogUnderwaterLimit)) {
        return out;
    }
    const std::int32_t layers = Ftol(static_cast<float>(kWaterFogDensity) * in.waterFogControl);
    if (layers == 0) {
        return out;
    }
    const float spacing = kWaterFogHeight / static_cast<float>(layers);
    if (state_.playerInsideFog) {
        state_.fogInside = in.timeStep * kWaterFogFadeRate + state_.fogInside;
        if (1.0f < state_.fogInside) {
            state_.fogInside = 1.0f;
        }
        state_.fogInsideTimer = 40.0f;
    } else {
        state_.fogInsideTimer = state_.fogInsideTimer - in.timeStep;
        if (state_.fogInsideTimer <= 0.0f) {
            state_.fogInsideTimer = 0.0f;
            state_.fogInside = state_.fogInside - in.timeStep * kWaterFogFadeRate;
            if (state_.fogInside <= 0.0f) {
                state_.fogInside = 0.0f;
            }
        }
    }
    state_.playerInsideFog = false;
    if (0.0f < state_.fogInside) {
        const std::int32_t screen = Ftol(static_cast<float>(kWaterFogScreenAlpha) * state_.fogInside);
        out.drawScreen = true;
        out.screenRed = out.screenGreen = out.screenBlue = 0xFF;
        out.screenAlpha = FtolByte(static_cast<float>(screen) * in.waterFogControl);
        if (state_.fogInside == 1.0f) {
            return out;
        }
    }
    const std::int32_t drawn = Ftol((1.0f - state_.fogInside) * static_cast<float>(layers));
    out.layerColor = kWaterFogColor;
    for (const auto& box : boxes) {
        float z = box.z;
        for (std::int32_t k = 0; k < drawn; ++k) {
            out.layers.push_back({box, z});
            z = z + spacing;
        }
    }
    return out;
}

#undef SA_WATER_LERP

}

// Compares WorldScan and WaterRenderer with tools/prepare_water_render_oracle.py, which runs
// CWorldScan::ScanWorld, RenderWater, RenderWaterFog and PreRenderWater's flow step from
// gta_sa.exe 1.0 US in Unicorn. Usage: water_render_comparison <fixture> <water.dat>
#include "WaterRender.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Fail(const std::string& what) {
    if (++failures <= 25) {
        std::cerr << what << '\n';
    }
}

float Bits(std::uint32_t value) { return std::bit_cast<float>(value); }
std::uint32_t Of(float value) { return std::bit_cast<std::uint32_t>(value); }

// tools/prepare_water_render_oracle.py visible_rule: stands in for CCamera::IsSphereVisible.
bool VisibleRule(const sa::Vector3& centre, float radius) {
    return ((Of(centre.x) ^ (Of(centre.y) >> 3) ^ (Of(radius) >> 7)) % 7) != 0;
}

class Reader {
public:
    explicit Reader(std::istream& stream) : stream_(stream) {}
    std::istringstream Line() {
        std::string line;
        std::getline(stream_, line);
        return std::istringstream(line);
    }

private:
    std::istream& stream_;
};

template <typename T> T Next(std::istringstream& line) {
    T value{};
    line >> value;
    return value;
}

void CompareScans(Reader& reader) {
    auto header = reader.Line();
    const int count = Next<int>(header);
    for (int c = 0; c < count; ++c) {
        auto pointsLine = reader.Line();
        const int n = Next<int>(pointsLine);
        std::vector<sa::ScanPoint> points(static_cast<std::size_t>(n));
        for (auto& p : points) {
            p.x = Bits(Next<std::uint32_t>(pointsLine));
            p.y = Bits(Next<std::uint32_t>(pointsLine));
        }
        auto callsLine = reader.Line();
        const int calls = Next<int>(callsLine);
        std::vector<std::pair<std::int32_t, std::int32_t>> expected(static_cast<std::size_t>(calls));
        for (auto& call : expected) {
            call.first = Next<std::int32_t>(callsLine);
            call.second = Next<std::int32_t>(callsLine);
        }
        std::vector<std::pair<std::int32_t, std::int32_t>> actual;
        sa::ScanWorld(points, [&](std::int32_t x, std::int32_t y) { actual.emplace_back(x, y); });
        if (actual != expected) {
            Fail("scan " + std::to_string(c) + ": " + std::to_string(actual.size()) + " cells, expected " +
                 std::to_string(expected.size()));
        }
    }
}

void CompareVertex(const std::string& where, const sa::WaterRenderVertex& v, std::istringstream& line) {
    const std::uint32_t x = Next<std::uint32_t>(line), y = Next<std::uint32_t>(line), z = Next<std::uint32_t>(line);
    const std::uint32_t color = Next<std::uint32_t>(line), u = Next<std::uint32_t>(line), w = Next<std::uint32_t>(line);
    if (Of(v.x) != x || Of(v.y) != y || Of(v.z) != z || v.color != color || Of(v.u) != u || Of(v.v) != w) {
        char text[256];
        std::snprintf(text, sizeof(text), "%s: (%08x %08x %08x %08x %08x %08x) expected (%08x %08x %08x %08x %08x %08x)",
            where.c_str(), Of(v.x), Of(v.y), Of(v.z), v.color, Of(v.u), Of(v.v), x, y, z, color, u, w);
        Fail(text);
    }
}

void CompareRenders(Reader& reader, const sa::WaterLevel& water) {
    auto header = reader.Line();
    const int count = Next<int>(header);
    sa::WaterRenderer renderer;
    for (int c = 0; c < count; ++c) {
        auto line = reader.Line();
        Next<std::string>(line);
        const std::int32_t area = Next<std::int32_t>(line);
        sa::WaterRenderInputs in;
        in.cameraPosition = {Bits(Next<std::uint32_t>(line)), Bits(Next<std::uint32_t>(line)), Bits(Next<std::uint32_t>(line))};
        for (auto& p : in.frustum) {
            p.x = Bits(Next<std::uint32_t>(line));
            p.y = Bits(Next<std::uint32_t>(line));
        }
        in.waves.timeInMilliseconds = Next<std::uint32_t>(line);
        in.waves.waterTimeOffset = Next<std::uint32_t>(line);
        in.waves.wavyness = Bits(Next<std::uint32_t>(line));
        in.waves.sunGlare = Bits(Next<std::uint32_t>(line));
        in.timeStep = Bits(Next<std::uint32_t>(line));
        auto& state = renderer.Persistent();
        state.flowX = Bits(Next<std::uint32_t>(line));
        state.flowY = Bits(Next<std::uint32_t>(line));
        for (auto& s : state.shift) {
            s = Bits(Next<std::uint32_t>(line));
        }
        in.waterRed = Bits(Next<std::uint32_t>(line));
        in.waterGreen = Bits(Next<std::uint32_t>(line));
        in.waterBlue = Bits(Next<std::uint32_t>(line));
        in.waterAlpha = Bits(Next<std::uint32_t>(line));
        in.playerPosition = {Bits(Next<std::uint32_t>(line)), Bits(Next<std::uint32_t>(line)), Bits(Next<std::uint32_t>(line))};
        std::vector<std::int32_t> rands{Next<std::int32_t>(line), Next<std::int32_t>(line)};
        state.playerInsideFog = Next<int>(line) != 0;
        in.inInterior = area != 0;
        in.sphereVisible = VisibleRule;
        std::size_t randIndex = 0;
        in.rand = [&] { return rands[randIndex++ % rands.size()]; };
        renderer.ScanThroughBlocks(water, in);
        renderer.Render(water, in);
        const std::string where = "render " + std::to_string(c);
        auto batchesLine = reader.Line();
        const auto batches = static_cast<std::size_t>(Next<int>(batchesLine));
        const auto& actual = renderer.Batches();
        if (actual.size() != batches) {
            Fail(where + ": " + std::to_string(actual.size()) + " batches, expected " + std::to_string(batches));
        }
        for (std::size_t b = 0; b < batches; ++b) {
            auto sizes = reader.Line();
            const auto nv = static_cast<std::size_t>(Next<int>(sizes));
            const auto ni = static_cast<std::size_t>(Next<int>(sizes));
            auto verticesLine = reader.Line();
            auto indicesLine = reader.Line();
            if (b >= actual.size()) {
                continue;
            }
            const auto& batch = actual[b];
            const std::string at = where + " batch " + std::to_string(b);
            if (batch.vertices.size() != nv || batch.indices.size() != ni) {
                Fail(at + ": " + std::to_string(batch.vertices.size()) + "/" + std::to_string(batch.indices.size()) +
                     " expected " + std::to_string(nv) + "/" + std::to_string(ni));
                continue;
            }
            for (std::size_t v = 0; v < nv; ++v) {
                CompareVertex(at + " vertex " + std::to_string(v), batch.vertices[v], verticesLine);
            }
            for (std::size_t i = 0; i < ni; ++i) {
                if (batch.indices[i] != Next<std::uint16_t>(indicesLine)) {
                    Fail(at + " index " + std::to_string(i));
                    break;
                }
            }
        }
        auto boxesLine = reader.Line();
        const auto boxes = static_cast<std::size_t>(Next<int>(boxesLine));
        const bool inside = Next<int>(boxesLine) != 0;
        if (renderer.FogBoxes().size() != boxes || renderer.PlayerInsideWaterFog() != inside) {
            Fail(where + ": fog boxes " + std::to_string(renderer.FogBoxes().size()) + " expected " + std::to_string(boxes));
        }
        for (const float s : state.shift) {
            if (Of(s) != Next<std::uint32_t>(boxesLine)) {
                Fail(where + ": texture shift");
            }
        }
        for (std::size_t i = 0; i < boxes; ++i) {
            auto box = reader.Line();
            if (i >= renderer.FogBoxes().size()) {
                continue;
            }
            const auto& b = renderer.FogBoxes()[i];
            if (b.minX != Next<int>(box) || b.minY != Next<int>(box) || b.maxX != Next<int>(box) ||
                b.maxY != Next<int>(box) || Of(b.z) != Next<std::uint32_t>(box)) {
                Fail(where + ": fog box " + std::to_string(i));
            }
        }
        // RenderWaterFog.
        auto fogLine = reader.Line();
        Next<std::string>(fogLine);
        sa::WaterFogInputs fog;
        fog.underWaterness = Bits(Next<std::uint32_t>(fogLine));
        fog.waterFogControl = Bits(Next<std::uint32_t>(fogLine));
        fog.timeStep = in.timeStep;
        state.fogInside = Bits(Next<std::uint32_t>(fogLine));
        state.fogInsideTimer = Bits(Next<std::uint32_t>(fogLine));
        const auto out = renderer.RenderFog(fog);
        auto quadsLine = reader.Line();
        const int quads = Next<int>(quadsLine);
        if (quads != (out.drawScreen ? 1 : 0)) {
            Fail(where + ": fog screen quad");
        } else if (quads == 1) {
            const int r = Next<int>(quadsLine), g = Next<int>(quadsLine), bl = Next<int>(quadsLine), a = Next<int>(quadsLine);
            if (r != out.screenRed || g != out.screenGreen || bl != out.screenBlue || a != out.screenAlpha) {
                Fail(where + ": fog screen colour " + std::to_string(out.screenRed) + " " + std::to_string(out.screenAlpha) +
                     " expected " + std::to_string(r) + " " + std::to_string(g) + " " + std::to_string(bl) + " " + std::to_string(a));
            }
        }
        std::vector<sa::WaterRenderVertex> fogVertices;
        for (const auto& layer : out.layers) {
            const float x0 = layer.box.minX, x1 = layer.box.maxX, y0 = layer.box.minY, y1 = layer.box.maxY;
            const float xs[6] = {x0, x1, x1, x0, x1, x0};
            const float ys[6] = {y0, y0, y1, y0, y1, y1};
            for (int k = 0; k < 6; ++k) {
                fogVertices.push_back({xs[k], ys[k], layer.z, out.layerColor, 0.0f, 0.0f});
            }
        }
        auto fogBatchesLine = reader.Line();
        const int fogBatches = Next<int>(fogBatchesLine);
        std::size_t fogIndex = 0;
        for (int b = 0; b < fogBatches; ++b) {
            auto vertices = reader.Line();
            const int nv = Next<int>(vertices);
            for (int v = 0; v < nv; ++v, ++fogIndex) {
                if (fogIndex >= fogVertices.size()) {
                    Fail(where + ": fog vertex count");
                    break;
                }
                // The fog quads leave the texture coordinates of the buffer as they were.
                const std::uint32_t x = Next<std::uint32_t>(vertices), y = Next<std::uint32_t>(vertices),
                    z = Next<std::uint32_t>(vertices), color = Next<std::uint32_t>(vertices);
                Next<std::uint32_t>(vertices);
                Next<std::uint32_t>(vertices);
                const auto& f = fogVertices[fogIndex];
                if (Of(f.x) != x || Of(f.y) != y || Of(f.z) != z || f.color != color) {
                    Fail(where + ": fog vertex " + std::to_string(fogIndex));
                }
            }
        }
        if (fogIndex != fogVertices.size()) {
            Fail(where + ": fog vertices " + std::to_string(fogVertices.size()) + " expected " + std::to_string(fogIndex));
        }
        auto fogState = reader.Line();
        if (Of(state.fogInside) != Next<std::uint32_t>(fogState) || Of(state.fogInsideTimer) != Next<std::uint32_t>(fogState) ||
            state.playerInsideFog != (Next<int>(fogState) != 0)) {
            Fail(where + ": fog state");
        }
    }
}

void CompareFlows(Reader& reader) {
    auto header = reader.Line();
    const int count = Next<int>(header);
    sa::WaterRenderer renderer;
    for (int c = 0; c < count; ++c) {
        auto line = reader.Line();
        auto& state = renderer.Persistent();
        state.flowX = Bits(Next<std::uint32_t>(line));
        state.flowY = Bits(Next<std::uint32_t>(line));
        state.desiredFlowX = Bits(Next<std::uint32_t>(line));
        state.desiredFlowY = Bits(Next<std::uint32_t>(line));
        renderer.UpdateFlow(Bits(Next<std::uint32_t>(line)));
        if (Of(state.flowX) != Next<std::uint32_t>(line) || Of(state.flowY) != Next<std::uint32_t>(line)) {
            Fail("flow " + std::to_string(c));
        }
    }
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: water_render_comparison <fixture> <water.dat>\n";
        return 2;
    }
    std::ifstream data(argv[2], std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(data)), std::istreambuf_iterator<char>());
    sa::WaterLevel water;
    std::string error;
    if (!water.ReadWaterLevels(text, &error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::ifstream fixture(argv[1]);
    Reader reader(fixture);
    CompareScans(reader);
    const int afterScans = failures;
    CompareRenders(reader, water);
    const int afterRenders = failures;
    CompareFlows(reader);
    std::cout << "scan failures " << afterScans << ", render failures " << afterRenders - afterScans
              << ", flow failures " << failures - afterRenders << '\n';
    return failures == 0 ? 0 : 1;
}

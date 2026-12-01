// Headless checks of WaterRenderer and ScanWorld that need no executable.
// The bit-exact comparison with gta_sa.exe is tests/water_render_comparison.cpp.
#include "WaterRender.h"

#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <utility>

namespace {

int failures = 0;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

sa::WaterRenderInputs Inputs(float x, float y, float range) {
    sa::WaterRenderInputs in;
    in.cameraPosition = {x, y, 10.0f};
    in.frustum = {{{x - range, y + range}, {x + range, y + range}, {x + range, y - range},
                   {x - range, y - range}, {x, y}}};
    in.sphereVisible = [](const sa::Vector3&, float) { return true; };
    in.rand = [] { return 0; };
    in.waves = {1000, 0, 1.0f, 0.0f};
    in.timeStep = 1.0f;
    in.waterRed = 40.0f;
    in.waterGreen = 80.0f;
    in.waterBlue = 120.0f;
    in.waterAlpha = 200.0f;
    return in;
}

std::size_t Vertices(const sa::WaterRenderer& renderer, sa::WaterRenderPass pass) {
    std::size_t count = 0;
    for (const auto& batch : renderer.Batches()) {
        if (batch.pass == pass) {
            count += batch.vertices.size();
            for (const auto index : batch.indices) {
                Check(index < batch.vertices.size(), "index inside its batch");
            }
            Check(batch.indices.size() % 3 == 0, "triangle list");
        }
    }
    return count;
}

}

int main() {
    // A square from (0.5, 0.5) to (2.5, 2.5) covers the nine cells 0..2 by rows from the bottom.
    std::set<std::pair<int, int>> cells;
    const sa::ScanPoint square[] = {{0.5f, 0.5f}, {2.5f, 0.5f}, {2.5f, 2.5f}, {0.5f, 2.5f}, {0.5f, 0.5f}};
    sa::ScanWorld(square, [&](std::int32_t x, std::int32_t y) { cells.emplace(x, y); });
    Check(cells.size() == 9 && cells.count({0, 0}) && cells.count({2, 2}), "square scan covers 3x3 cells");
    cells.clear();
    const sa::ScanPoint line[] = {{1.0f, 1.0f}, {4.0f, 1.0f}};
    sa::ScanWorld(line, [&](std::int32_t x, std::int32_t y) { cells.emplace(x, y); });
    Check(cells.empty(), "two points make no hull");

    Check(sa::CanSeeWaterFromArea(0) && sa::CanSeeWaterFromArea(5) && !sa::CanSeeWaterFromArea(1),
          "water is seen outside and in area 5 only");

    // One 40 m quad at height 2 with waves, and one far away (flat, two layers).
    sa::WaterLevel water;
    const std::string data =
        "-20 -20 2 0 0 1 1  20 -20 2 0 0 1 1  -20 20 2 0 0 1 1  20 20 2 0 0 1 1  1\n"
        "1000 1000 0 0 0 0 0  1100 1000 0 0 0 0 0  1000 1100 0 0 0 0 0  1100 1100 0 0 0 0 0  1\n";
    std::string error;
    Check(water.ReadWaterLevels(data, &error), "synthetic water loads: " + error);

    sa::WaterRenderer renderer;
    auto near = Inputs(0.0f, 0.0f, 600.0f);
    renderer.PreRender(water, near);
    renderer.Render(water, near);
    // 20 x 20 cells of 2 m: 21 x 21 vertices per layer.
    Check(Vertices(renderer, sa::WaterRenderPass::Surface) == 2 * 21 * 21, "high-detail grid near the camera");
    Check(Vertices(renderer, sa::WaterRenderPass::Seabed) == 0, "no seabed in the middle of the map");
    float lowest = 1e9f, highest = -1e9f;
    for (const auto& batch : renderer.Batches()) {
        for (const auto& v : batch.vertices) {
            lowest = std::fmin(lowest, v.z);
            highest = std::fmax(highest, v.z);
        }
    }
    Check(lowest < 2.0f && highest > 2.0f, "waves move the surface around its level");
    Check(renderer.FogBoxes().size() == 1, "a high-detail rectangle with waves sets up a fog box");
    // The layers' alpha: 100 for layer 1, (100 << 8) / 156 = 164 for layer 0.
    Check((renderer.Batches().front().vertices.front().color >> 24) == 164, "layer 0 alpha");

    auto far = Inputs(1050.0f, 1050.0f, 100.0f);
    far.cameraPosition = {0.0f, 0.0f, 10.0f};
    renderer.PreRender(water, far);
    renderer.Render(water, far);
    Check(Vertices(renderer, sa::WaterRenderPass::Surface) == 2 * 4, "flat quad far away: two layers of four");

    // At the map edge the open sea and the seabed appear.
    auto edge = Inputs(2900.0f, 0.0f, 900.0f);
    renderer.PreRender(water, edge);
    renderer.Render(water, edge);
    Check(Vertices(renderer, sa::WaterRenderPass::Seabed) > 0, "seabed under the edge blocks");
    Check(Vertices(renderer, sa::WaterRenderPass::Surface) > 0, "open sea outside the map");

    // The texture shift wraps below 1 as the flow moves it.
    auto& state = renderer.Persistent();
    state.flowX = 1.0f;
    state.shift[0] = 0.999f;
    auto flowing = Inputs(0.0f, 0.0f, 100.0f);
    flowing.timeStep = 10.0f;
    renderer.PreRender(water, flowing);
    renderer.Render(water, flowing);
    Check(state.shift[0] < 1.0f, "texture shift wraps");

    // Water fog: no layers while the camera is under water, layers otherwise.
    sa::WaterFogInputs fog{0.0f, 1.0f, 1.0f};
    renderer.PreRender(water, near);
    renderer.Render(water, near);
    const auto out = renderer.RenderFog(fog);
    Check(!out.layers.empty(), "fog layers over the water");
    renderer.PreRender(water, near);
    renderer.Render(water, near);
    Check(!renderer.FogBoxes().empty(), "fog boxes again");
    fog.underWaterness = 1.0f;
    Check(renderer.RenderFog(fog).layers.empty(), "no fog layers under water");

    std::cout << (failures == 0 ? "water_render_behavior: ok\n" : "water_render_behavior: failed\n");
    return failures == 0 ? 0 : 1;
}

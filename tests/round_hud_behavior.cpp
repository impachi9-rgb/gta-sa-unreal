#include "Hud.h"
#include "Radar.h"
#include "UiDraw.h"

#include <cmath>
#include <iostream>
#include <string>

// RoundHud (UiDraw.h), the sa-aspect-ratio-fixes deviation: the radar and the sniper scope
// surround at one scale on both axes. Off, the executable's oval stays (the radar oracles
// cover that path bit for bit); on, a radar unit is as many pixels wide as tall.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

}

int main() {
    sa::ui::Radar radar;
    radar.Initialise();
    for (const auto& [w, h] : {std::pair{1920, 1080}, std::pair{2560, 1080}, std::pair{1024, 768}}) {
        const std::string at = std::to_string(w) + "x" + std::to_string(h);
        sa::ui::Screen oval{w, h};
        sa::ui::Screen round{w, h};
        round.round.radar = round.round.blips = round.round.crosshair = round.round.scope = true;

        const auto centre = radar.TransformRadarPointToScreenSpace({0.0f, 0.0f}, round);
        const auto east = radar.TransformRadarPointToScreenSpace({1.0f, 0.0f}, round);
        const auto north = radar.TransformRadarPointToScreenSpace({0.0f, 1.0f}, round);
        const float unit = static_cast<float>(h) / 448.0f;
        Check(Near(east.x - centre.x, centre.y - north.y), at + ": the round radar's radii differ");
        Check(Near(east.x - centre.x, 43.0f * unit), at + ": the round radar is not 86 units across");
        Check(Near(centre.x, (40.0f + 43.0f) * unit), at + ": the round radar's left margin");
        Check(Near(static_cast<float>(h) - centre.y, (28.0f + 43.0f) * unit), at + ": the round radar's bottom margin");

        const auto ovalCentre = radar.TransformRadarPointToScreenSpace({0.0f, 0.0f}, oval);
        const auto ovalEast = radar.TransformRadarPointToScreenSpace({1.0f, 0.0f}, oval);
        Check(Near(ovalEast.x - ovalCentre.x, 47.0f * static_cast<float>(w) / 640.0f), at + ": the executable's radar changed");

        // The sniper surround leaves a round hole 420 units of height wide.
        sa::ui::DrawList list;
        sa::ui::DrawOuterZoomBox(list, round, 7, 34);
        const auto& p = list.Primitives();
        Check(p.size() == 4, at + ": the sniper surround is four rectangles");
        if (p.size() == 4) {
            float leftEdge = 0.0f, rightEdge = 1e9f;
            for (const auto& prim : p) {
                float minX = 1e9f, maxX = -1e9f;
                for (int i = 0; i < prim.count; ++i) {
                    minX = std::fmin(minX, prim.vertices[i].x);
                    maxX = std::fmax(maxX, prim.vertices[i].x);
                }
                if (minX <= 0.0f && maxX < static_cast<float>(w)) leftEdge = std::fmax(leftEdge, maxX);
                if (maxX >= static_cast<float>(w) && minX > 0.0f) rightEdge = std::fmin(rightEdge, minX);
            }
            Check(Near(rightEdge - leftEdge, 420.0f * unit - 2.0f), at + ": the sniper scope hole is not round");
        }
    }
    if (failures == 0) {
        std::cout << "round_hud_behavior: OK\n";
    }
    return failures == 0 ? 0 : 1;
}

#include "EntityLighting.h"

#include <cmath>
#include <iostream>

// Expectations from SetLightsWithTimeOfDayColour (0x7354E0), CPhysical::GetLightingFromCol
// (0x5447B0), CRenderer::SetupLightingForEntity (0x553E40) and
// SetLightColoursForPedsCarsAndObjects (0x735D90) in the gta_sa.exe 1.0 US disassembly.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-6f;
}

}

int main() {
    const sa::TimeCycle cycle; // all colours zero, riots multiplier 1
    Check(Near(sa::GetLightingFromCol(cycle, 1.0f, true), 1.0f), "interior: zero ambient plus the contact brightness");
    // Outdoors with zero post effect colours: lighting * (0 + 0.5) + 0.
    Check(Near(sa::GetLightingFromCol(cycle, 1.0f, false), 0.5f), "outdoors halves the lighting without post effects");
    Check(Near(sa::EntityLightingMultiplier(cycle, 1.0f, 1.0f), 1.0f), "(1 * 0.95 + 0.05) * 1");
    Check(Near(sa::EntityLightingMultiplier(cycle, 0.0f, 1.0f), 0.05f), "a black contact surface keeps 5 percent");
    Check(Near(sa::EntityLightingMultiplier(cycle, 1.0f, 0.5f), 0.5f), "anti-lights scale the multiplier");

    // The per-vertex ped light: ambient plus the directional light on vertices facing against
    // its direction, times the material colour, clamped.
    {
        sa::EntityLights l;
        l.ambientRed = l.ambientGreen = l.ambientBlue = 0.25f;
        l.directionalRed = l.directionalGreen = l.directionalBlue = 0.5f;
        l.directionalAt = {0.0f, 0.0f, -1.0f};
        const auto up = sa::LightPedVertex(l, {0.0f, 0.0f, 2.0f});
        Check(Near(up.red, 0.75f) && Near(up.blue, 0.75f), "a vertex facing the light: ambient + directional");
        const auto down = sa::LightPedVertex(l, {0.0f, 0.0f, -1.0f});
        Check(Near(down.green, 0.25f), "a vertex facing away keeps the ambient");
        const auto side = sa::LightPedVertex(l, {1.0f, 0.0f, 1.0f}, {2.0f, 1.0f, 0.5f});
        Check(Near(side.red, 1.0f) && Near(side.green, 0.25f + 0.5f * 0.70710677f) &&
                  Near(side.blue, 0.5f * (0.25f + 0.5f * 0.70710677f)),
              "half facing, times the material colour, clamped to 1");
    }

    const auto flash = sa::SetLightsWithTimeOfDayColour(cycle, 1.0f, true);
    Check(Near(flash.ambientObjRed, 1) && Near(flash.ambientObjGreen, 1) && Near(flash.ambientObjBlue, 1),
        "a lightning flash makes the object ambient white");
    Check(Near(flash.directional, 0), "the directional light follows the illumination only");

    sa::FrameLights frame;
    frame.ambientObjRed = 0.2f;
    frame.ambientObjGreen = 0.4f;
    frame.ambientObjBlue = 0.6f;
    frame.directional = 0.8f;
    frame.directionalAt = {0, 0, -1};
    const auto lights = sa::SetLightColoursForPedsCarsAndObjects(cycle, frame, 0.5f);
    Check(Near(lights.ambientRed, 0.1f) && Near(lights.ambientGreen, 0.2f) && Near(lights.ambientBlue, 0.3f),
        "ambient scales by the multiplier");
    Check(Near(lights.directionalRed, 0.4f) && Near(lights.directionalBlue, 0.4f), "directional grey scales too");
    Check(Near(lights.directionalAt.z, -1), "the direction passes through");
    return failures == 0 ? 0 : 1;
}

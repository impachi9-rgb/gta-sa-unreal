#include "EntityLighting.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

// TEST_ADD_AMBIENT_LIGHT_FRAC (0x8CD7B8), 0.5 in the executable's data.
constexpr float kAddAmbientLightFrac = 0.5f;

}

EntityLightingTimeCycle EntityLightingInputs(const TimeCycle& cycle) {
    const ColourSet& colours = cycle.Current();
    EntityLightingTimeCycle in;
    in.riotsLightMult = cycle.laRiotsLightMult;
    in.ambientRedObj = colours.ambientRedObj;
    in.ambientGreenObj = colours.ambientGreenObj;
    in.ambientBlueObj = colours.ambientBlueObj;
    in.ambientBeforeBrightnessRed = colours.ambientBeforeBrightnessRed;
    in.ambientBeforeBrightnessGreen = colours.ambientBeforeBrightnessGreen;
    in.ambientBeforeBrightnessBlue = colours.ambientBeforeBrightnessBlue;
    in.postFx1Red = colours.postFx1Red;
    in.postFx1Green = colours.postFx1Green;
    in.postFx1Blue = colours.postFx1Blue;
    in.postFx2Red = colours.postFx2Red;
    in.postFx2Green = colours.postFx2Green;
    in.postFx2Blue = colours.postFx2Blue;
    in.illumination = colours.illumination;
    // m_vecDirnLightToSun, a constant of CTimeCycle::Initialise; not the sun's m_VectorToSun.
    in.dirnLightToSun = TimeCycle::DirnLightToSun();
    in.brightnessAddedToAmbient = cycle.BrightnessAddedToAmbient();
    return in;
}

FrameLights SetLightsWithTimeOfDayColour(const EntityLightingTimeCycle& cycle, float coronasLightsMult,
    bool lightningFlash) {
    FrameLights lights;
    // 0x735543..0x735585: GetAmbientRed_Obj and the others (0x560360..0x560380) load the field
    // as it is (no riots multiplier, unlike GetAmbientRed at 0x560330), times CCoronas::LightsMult.
    lights.ambientObjRed = cycle.ambientRedObj * coronasLightsMult;
    lights.ambientObjGreen = cycle.ambientGreenObj * coronasLightsMult;
    lights.ambientObjBlue = cycle.ambientBlueObj * coronasLightsMult;
    if (lightningFlash) {
        lights.ambientObjRed = lights.ambientObjGreen = lights.ambientObjBlue = 1.0f;
    }
    // 0x7355E9: illumination * 0.99609375 (0x86C2F4) * LightsMult, one grey for all channels.
    lights.directional = cycle.illumination * 0.99609375f * coronasLightsMult;
    // The light's frame looks along -m_vecDirnLightToSun (0x735618 onwards).
    lights.directionalAt = {-cycle.dirnLightToSun.x, -cycle.dirnLightToSun.y, -cycle.dirnLightToSun.z};
    return lights;
}

FrameLights SetLightsWithTimeOfDayColour(const TimeCycle& cycle, float coronasLightsMult, bool lightningFlash) {
    return SetLightsWithTimeOfDayColour(EntityLightingInputs(cycle), coronasLightsMult, lightningFlash);
}

float GetLightingFromCol(const EntityLightingTimeCycle& cycle, float contactSurfaceBrightness, bool interiorLighting) {
    const float riots = cycle.riotsLightMult;
    // 0x5447BD..0x5447E8: blue, plus red, plus green (the getters 0x560390..0x5603B0 apply the
    // riots multiplier), times 0x863C10 (0.333333f, not 1 / 3), plus the contact brightness.
    float sum = riots * cycle.ambientBeforeBrightnessBlue;
    sum = riots * cycle.ambientBeforeBrightnessRed + sum;
    sum = riots * cycle.ambientBeforeBrightnessGreen + sum;
    float lighting = sum * std::bit_cast<float>(0x3EAAAA9Fu) + contactSurfaceBrightness;
    if (!interiorLighting) {
        // 0x5447EE..0x54483A: the post effect colour sums (blue + green + red) / 765 (0x863C0C).
        const float sum1 = cycle.postFx1Blue + cycle.postFx1Green + cycle.postFx1Red;
        const float sum2 = cycle.postFx2Blue + cycle.postFx2Green + cycle.postFx2Red;
        lighting *= sum1 * (1.0f / 765.0f) * kAddAmbientLightFrac + (1.0f - kAddAmbientLightFrac);
        lighting += sum2 * (1.0f / 765.0f) * kAddAmbientLightFrac;
    }
    return lighting;
}

float GetLightingFromCol(const TimeCycle& cycle, float contactSurfaceBrightness, bool interiorLighting) {
    return GetLightingFromCol(EntityLightingInputs(cycle), contactSurfaceBrightness, interiorLighting);
}

float EntityLightingMultiplier(const EntityLightingTimeCycle& cycle, float contactSurfaceBrightness, float pointLights) {
    // 0x553EB8..0x553EDE: the factor 1 - 0.05 (0x858624, 0x863E08) is stored before the call.
    const float keep = 1.0f - 0.05f;
    return (GetLightingFromCol(cycle, contactSurfaceBrightness, true) * keep + 0.05f) * pointLights;
}

float EntityLightingMultiplier(const TimeCycle& cycle, float contactSurfaceBrightness, float pointLights) {
    return EntityLightingMultiplier(EntityLightingInputs(cycle), contactSurfaceBrightness, pointLights);
}

EntityLights SetLightColoursForPedsCarsAndObjects(const EntityLightingTimeCycle& cycle, const FrameLights& frame,
    float multiplier) {
    EntityLights lights;
    lights.directionalRed = multiplier * frame.directional;
    lights.directionalGreen = multiplier * frame.directional;
    lights.directionalBlue = multiplier * frame.directional;
    // 0x735DEF..0x735E1B: each channel gets its own added brightness; gta-reversed
    // (afbc26d7, app_light.cpp) adds the red one to all three.
    const Vector3& added = cycle.brightnessAddedToAmbient;
    lights.ambientRed = added.x + multiplier * frame.ambientObjRed;
    lights.ambientGreen = added.y + multiplier * frame.ambientObjGreen;
    lights.ambientBlue = added.z + multiplier * frame.ambientObjBlue;
    lights.directionalAt = frame.directionalAt;
    lights.fxEnvMapLightMult = multiplier;
    return lights;
}

EntityLights SetLightColoursForPedsCarsAndObjects(const TimeCycle& cycle, const FrameLights& frame, float multiplier) {
    return SetLightColoursForPedsCarsAndObjects(EntityLightingInputs(cycle), frame, multiplier);
}

EntityLights SetupLightingForEntity(const EntityLightingTimeCycle& cycle, const FrameLights& frame,
    float contactSurfaceBrightness, float pointLights, bool renderScorched) {
    if (renderScorched) {
        // 0x553E44..0x553E6A: SetFxEnvMapLightMult gets the 1.0 the stub at 0x401FC0 builds
        // (the dwords at 0x1560700 and 0x4E9CA6 added, the carry dropped), then the scorched lights.
        EntityLights lights;
        lights.ambientRed = lights.ambientGreen = lights.ambientBlue = 0.18f; // 0x3E3851EC
        lights.directionalAt = frame.directionalAt;
        lights.fxEnvMapLightMult = 1.0f;
        return lights;
    }
    return SetLightColoursForPedsCarsAndObjects(cycle, frame,
        EntityLightingMultiplier(cycle, contactSurfaceBrightness, pointLights));
}

VertexColour LightPedVertex(const EntityLights& lights, const Vector3& normal, const VertexColour& material) {
    const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    const auto facing = [&](const Vector3& at) {
        return length > 0.0f ? std::max(-(normal.x * at.x + normal.y * at.y + normal.z * at.z) / length, 0.0f) : 0.0f;
    };
    const float main = facing(lights.directionalAt);
    float red = lights.ambientRed + lights.directionalRed * main;
    float green = lights.ambientGreen + lights.directionalGreen * main;
    float blue = lights.ambientBlue + lights.directionalBlue * main;
    for (const pointlights::ExtraDirectionalLight& extra : lights.extra.lights) {
        if (extra.on) {
            const float f = facing(extra.at);
            red += extra.red * f;
            green += extra.green * f;
            blue += extra.blue * f;
        }
    }
    return {std::clamp(material.red * red, 0.0f, 1.0f), std::clamp(material.green * green, 0.0f, 1.0f),
            std::clamp(material.blue * blue, 0.0f, 1.0f)};
}

namespace {

// 0x858F10 (1/30) and 0x863E0C (1/15), as float.
constexpr float kOneThirtieth = 1.0f / 30.0f;
constexpr float kOneFifteenth = 1.0f / 15.0f;

// The inlined form with 1/30: day * (1 - balance) + night * balance, each nibble times 1/30.
float LightingThirtieths(std::uint8_t lighting, float dnBalance) {
    const float day = static_cast<float>(lighting & 0xF) * kOneThirtieth;
    const float night = static_cast<float>(lighting >> 4) * kOneThirtieth;
    return (1.0f - dnBalance) * day + night * dnBalance;
}

}

float ColLightingCurrent(std::uint8_t lighting, float dnBalance, float scale) {
    const float day = static_cast<float>(lighting & 0xF) * scale * kOneFifteenth;
    const float night = static_cast<float>(lighting >> 4) * scale * kOneFifteenth;
    return day * (1.0f - dnBalance) + night * dnBalance;
}

float PedContactSurfaceBrightness(float previous, std::uint8_t groundLighting, float dnBalance, float timeStep,
    bool player) {
    const float lighting = LightingThirtieths(groundLighting, dnBalance);
    if (!player) {
        return lighting; // 0x5E2A13
    }
    // 0x5E29A9: CTimer::ms_fTimeStep * 0.1 (0x8D21E4) of the way.
    const float rate = timeStep * 0.1f;
    return lighting * rate + (1.0f - rate) * previous;
}

float VehicleContactSurfaceBrightness(const std::array<std::uint8_t, 4>& wheelLighting, float dnBalance) {
    float sum = LightingThirtieths(wheelLighting[0], dnBalance);
    for (std::size_t w = 1; w < 4; ++w) {
        sum = sum + LightingThirtieths(wheelLighting[w], dnBalance);
    }
    return sum * 0.25f;
}

}

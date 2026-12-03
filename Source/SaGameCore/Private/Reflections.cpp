#include "Reflections.h"

#include "CarEnvMap.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <string>

// Ray-traced reflections (Reflections.h). Not a port: a deviation behind an option; the inputs
// are the executable's own values for the same surfaces.
namespace sa::reflections {

Setup Choose(const Request& request) {
    Setup setup;
    if (!request.asked) {
        return setup;
    }
    if (!request.sunOn) {
        setup.fallback = Fallback::NoSun;
        return setup;
    }
    if (!request.rayTracingAvailable) {
        setup.fallback = Fallback::NoRayTracing;
        return setup;
    }
    setup.mode = Mode::RayTraced;
    return setup;
}

const char* FallbackText(Fallback fallback) {
    switch (fallback) {
    case Fallback::None:
        return "none";
    case Fallback::NoSun:
        return "the sun option is off (reflections need Sun or Sun RT: only its lit materials take them)";
    case Fallback::NoRayTracing:
        return "this run cannot trace rays (a DXR card on Direct3D 12, a package with r.RayTracing=1 and "
               "r.RayTracing.Enable not held at 0)";
    }
    return "unknown";
}

Surface CarSurface(std::uint32_t materialFlags, std::uint8_t shininess, float specularity) {
    Surface surface;
    const bool cam = (materialFlags & kCarMaterialShineCam) != 0;
    const bool wave = (materialFlags & kCarMaterialShineWave) != 0;
    const bool highlight = (materialFlags & kCarMaterialSpecularity) != 0;
    if (!cam && !wave && !highlight) {
        return surface;  // the executable reflects nothing there
    }
    // The env map's strength at normal incidence with gSpecIntensity at 1: the camera stage adds
    // env x shininess / 255 (TFACTOR, 0x5D9B4A), the wave blends env by 24 / 255 (0x5D9CB8; the
    // wave wins when both are set). A highlight alone is a plain dielectric (F0 0.04).
    float strength = 0.04f;
    if (wave) {
        strength = 24.0f / 255.0f;
    } else if (cam) {
        strength = static_cast<float>(shininess) / 255.0f;
    }
    surface.specular = std::clamp(strength / kMaxF0, 0.0f, 1.0f);
    surface.replacesEnvMap = cam || wave;
    if (highlight && specularity > 0.0f) {
        const float power = specularity * 100.0f;  // the highlight's D3D power, 0x5D9900
        const float alpha = std::sqrt(2.0f / (power + 2.0f));
        surface.roughness = std::clamp(std::sqrt(alpha), kMinRoughness, kMaxTracedRoughness);
    } else {
        surface.roughness = kCarEnvRoughness;
    }
    return surface;
}

Surface GlassSurface(std::uint32_t materialFlags, std::uint8_t shininess, GlassStrength strength) {
    // The env map's strength of CarSurface; the highlight's power is left out (see the header).
    Surface surface = CarSurface(materialFlags & (kCarMaterialShineCam | kCarMaterialShineWave), shininess, 0.0f);
    if (surface.specular <= 0.0f && (materialFlags & kCarMaterialSpecularity) != 0) {
        surface = CarSurface(kCarMaterialSpecularity, shininess, 0.0f);  // a highlight alone: F0 0.04
    }
    if (surface.specular > 0.0f) {
        surface.roughness = kGlassRoughness;
        if (strength == GlassStrength::Physical) {
            surface.specular = kGlassF0 / kMaxF0;  // glass's F0, whatever the env map's strength
        }
    }
    return surface;
}

float EnvBrdfApprox(float specular, float roughness, float nDotV) {
    // BRDF.ush EnvBRDFApprox (Karis), as the copies' FRESNEL_SHADER writes it.
    const float n = std::clamp(std::fabs(nDotV), 0.0f, 1.0f);
    const float f0 = 0.08f * specular;
    const float f90 = std::clamp(50.0f * f0, 0.0f, 1.0f);
    const float r0 = 1.0f - roughness;
    const float r1 = roughness * -0.0275f + 0.0425f;
    const float r2 = roughness * -0.572f + 1.04f;
    const float r3 = roughness * 0.022f - 0.04f;
    const float a004 = std::min(r0 * r0, std::exp2(-9.28f * n)) * r0 + r1;
    return std::clamp(f0 * (-1.04f * a004 + r2) + f90 * (1.04f * a004 + r3), 0.0f, 1.0f);
}

BlendShares GlassBlend(float alpha, float fresnel, GlassStrength strength) {
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    const float f = std::clamp(fresnel, 0.0f, 1.0f);
    const float opacity = a + (1.0f - a) * f;
    BlendShares shares;
    shares.colour = (1.0f - f) * a;
    shares.behind = 1.0f - opacity;
    shares.reflection = strength == GlassStrength::Physical ? f : opacity * f;
    return shares;
}

float DisplayToLinear(float encoded) {
    const float x = std::max(encoded, 0.0f);
    return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
}

float LinearToDisplay(float linear) {
    const float x = std::max(linear, 0.0f);
    return x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
}

// The same arithmetic as LINEAR_GLASS_SHADER in tools/ue_rt_translucent_materials.py.
LinearGlassPixel GlassLinear(float behind, float colour, float alpha, float fresnel, float reflection) {
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    const float f = std::clamp(fresnel, 0.0f, 1.0f);
    const float exe = behind + (colour - behind) * a;
    LinearGlassPixel pixel;
    pixel.opacity = a + (1.0f - a) * f;
    pixel.target = LinearToDisplay(f * DisplayToLinear(reflection) + (1.0f - f) * DisplayToLinear(exe));
    pixel.emissive = pixel.target - behind * (1.0f - pixel.opacity);
    return pixel;
}

Surface WetRoadSurface(float wetRoads) {
    Surface surface;
    const float wet = std::clamp(wetRoads, 0.0f, 1.0f);
    if (wet <= 0.0f) {
        return surface;
    }
    surface.specular = kWaterSpecular * wet;
    surface.roughness = kWetRoughnessDamp + (kWetRoughnessSoaked - kWetRoughnessDamp) * wet;
    return surface;
}

Surface WaterSurface() {
    Surface surface;
    surface.specular = kWaterSpecular;
    surface.roughness = kWaterRoughness;
    return surface;
}

namespace {
// tools/road_textures.py: the textures of the world that lie on the carriageways of the car paths
// over a paved collision surface (bug 341, ADR 0189). Lower case, sorted.
constexpr std::string_view kRoadTextures[] = {
#include "RoadTextures.inc"
};
}  // namespace

std::span<const std::string_view> RoadTextureNames() {
    return kRoadTextures;
}

bool IsRoadTextureName(std::string_view name) {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::binary_search(std::begin(kRoadTextures), std::end(kRoadTextures), std::string_view(lower));
}

}  // namespace sa::reflections

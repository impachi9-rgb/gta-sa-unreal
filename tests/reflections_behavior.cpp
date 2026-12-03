// Ray-traced reflections (Reflections.h, ADR 0184): headless behaviour checks. Not a port of the
// executable, so there is no oracle: the inputs (the car env map's flags and shininess, the
// highlight's power) are the executable's, checked by car_envmap_executable_comparison.
#include "CarEnvMap.h"
#include "Reflections.h"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <string>

using namespace sa;
using namespace sa::reflections;

namespace {

int failures{};

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

bool Near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }

void Choice() {
    Request request;
    Check(Choose(request).mode == Mode::Off && Choose(request).fallback == Fallback::None, "not asked: off, nothing to log");
    request.sunOn = true;
    request.rayTracingAvailable = true;
    Check(Choose(request).mode == Mode::Off && Choose(request).fallback == Fallback::None, "the sun and RT alone ask nothing");
    request.asked = true;
    Check(Choose(request).mode == Mode::RayTraced && Choose(request).fallback == Fallback::None, "asked, sun, RT: traced");
    request.rayTracingAvailable = false;
    Check(Choose(request).mode == Mode::Off && Choose(request).fallback == Fallback::NoRayTracing, "no RT: off, said so");
    request.sunOn = false;
    Check(Choose(request).fallback == Fallback::NoSun, "no sun is reported first, wherever the run is");
    request.rayTracingAvailable = true;
    Check(Choose(request).mode == Mode::Off && Choose(request).fallback == Fallback::NoSun, "no sun: off, said so");
    Check(std::string(FallbackText(Fallback::NoSun)).find("Sun") != std::string::npos &&
              std::string(FallbackText(Fallback::NoRayTracing)).find("Direct3D 12") != std::string::npos,
          "the fallbacks say what is missing");
}

void Cars() {
    // No env map and no highlight: the executable reflects nothing, neither does the port.
    const Surface none = CarSurface(0, 200, 0.5f);
    Check(none.specular == 0.0f && none.roughness == 1.0f && !none.replacesEnvMap, "a plain material takes no reflection");

    // The camera env map at a low shininess: F0 = shininess / 255, Specular = F0 / 0.08.
    const Surface cam = CarSurface(kCarMaterialShineCam, 10, 0.0f);
    Check(Near(cam.specular, (10.0f / 255.0f) / kMaxF0), "camera env map: its strength at normal incidence");
    Check(cam.replacesEnvMap, "the camera env map is replaced, not doubled");
    Check(Near(cam.roughness, kCarEnvRoughness), "env map without a highlight: the env roughness");
    // The usual car shininess (0.09 -> 22 after the plugin's truncation) is past F0 0.08.
    const CarEnvMapMaterialData packed = PackCarEnvMapMaterial(1.0f, 1.0f, 1.0f, 1.0f, 0.09f);
    Check(packed.shininess == 22, "0.09 packs to 22 (0x5D8BE0)");
    Check(CarSurface(kCarMaterialShineCam, packed.shininess, 0.0f).specular == 1.0f, "a dielectric's F0 is capped at 0.08");

    // The wave blends by 24 / 255 whatever the shininess, and wins over the camera.
    const Surface wave = CarSurface(kCarMaterialShineWave | kCarMaterialShineCam, 0, 0.0f);
    Check(Near(wave.specular, 1.0f) && wave.replacesEnvMap, "the wave's alpha 24 / 255 is past the cap too");
    Check(Near(CarSurface(kCarMaterialShineWave, 255, 0.0f).specular, CarSurface(kCarMaterialShineWave, 0, 0.0f).specular),
          "the wave ignores shininess");

    // A highlight alone: a plain dielectric, the env map (none) untouched, roughness from the power.
    const Surface shine = CarSurface(kCarMaterialSpecularity, 0, 0.5f);
    Check(Near(shine.specular, 0.5f) && !shine.replacesEnvMap, "a highlight alone is F0 0.04 and replaces nothing");
    const float alpha = std::sqrt(2.0f / (50.0f + 2.0f));
    Check(Near(shine.roughness, std::fmin(std::sqrt(alpha), kMaxTracedRoughness)), "power 50: Phong-to-microfacet roughness");
    Check(CarSurface(kCarMaterialSpecularity, 0, 0.05f).roughness <= kMaxTracedRoughness, "a dull highlight stays traced");
    Check(CarSurface(kCarMaterialSpecularity, 0, 1.0e7f).roughness == kMinRoughness, "very sharp: the minimum");
    Check(CarSurface(kCarMaterialSpecularity, 0, 2.0f).roughness < CarSurface(kCarMaterialSpecularity, 0, 0.5f).roughness,
          "a sharper highlight is smoother");
    // Both: the env's strength, the highlight's roughness.
    const Surface both = CarSurface(kCarMaterialShineCam | kCarMaterialSpecularity, 4, 1.0f);
    Check(Near(both.specular, (4.0f / 255.0f) / kMaxF0) && both.replacesEnvMap, "both: the env's strength");
    Check(Near(both.roughness, std::fmax(kMinRoughness, std::fmin(std::sqrt(std::sqrt(2.0f / 102.0f)), kMaxTracedRoughness))),
          "both: the highlight's roughness");
    Check(Near(CarSurface(kCarMaterialSpecularity | kCarMaterialShineCam, 4, 0.0f).roughness, kCarEnvRoughness),
          "a highlight flag with specularity 0 falls back to the env roughness");
}

void Roads() {
    const Surface dry = WetRoadSurface(0.0f);
    Check(dry.specular == 0.0f && dry.roughness == 1.0f, "dry roads do not reflect");
    Check(WetRoadSurface(-1.0f).specular == 0.0f, "below 0 is dry");
    const Surface soaked = WetRoadSurface(1.0f);
    Check(Near(soaked.specular, kWaterSpecular) && Near(soaked.roughness, kWetRoughnessSoaked), "soaked: water's F0, smooth");
    Check(Near(WetRoadSurface(3.0f).specular, kWaterSpecular), "above 1 is soaked");
    const Surface damp = WetRoadSurface(0.25f);
    Check(Near(damp.specular, kWaterSpecular * 0.25f) && damp.roughness < kWetRoughnessDamp && damp.roughness > kWetRoughnessSoaked,
          "damp: weaker and rougher");
    Check(WetRoadSurface(0.001f).roughness <= kMaxTracedRoughness, "any wetness stays in the traced range");
    Check(!WetRoadSurface(0.5f).replacesEnvMap, "roads have no env map");
    float last = 2.0f;
    bool falling = true;
    for (int i = 1; i <= 100; ++i) {
        const float roughness = WetRoadSurface(static_cast<float>(i) / 100.0f).roughness;
        falling &= roughness < last;
        last = roughness;
    }
    Check(falling, "wetter is smoother");
}

void Water() {
    // Stage 3b (ADR 0197): the water surface reflects as water, inside Lumen's traced range.
    const Surface water = WaterSurface();
    Check(Near(water.specular, kWaterSpecular) && Near(water.specular * kMaxF0, 0.02f), "water's F0 is 0.02");
    Check(water.roughness > 0.0f && water.roughness <= kMaxTracedRoughness, "the water is traced");
    Check(Near(water.roughness, kWetRoughnessSoaked), "the water is as smooth as a soaked road");
    Check(!water.replacesEnvMap, "the water has no env map to replace");
}

void Glass() {
    // Stage 3b (ADR 0197): the Infernus windscreen (vehiclegeneric256, wave env map, shininess
    // 0.09, specularity 0.25) reflects as strongly as its env map at normal incidence, as a mirror.
    const std::uint32_t windscreen = kCarMaterialShineWave | kCarMaterialSpecularity;
    constexpr GlassStrength exe = GlassStrength::Executable;
    constexpr GlassStrength physical = GlassStrength::Physical;
    const Surface glass = GlassSurface(windscreen, 23, exe);
    const Surface paint = CarSurface(windscreen, 23, 0.25f);
    Check(Near(glass.specular, paint.specular) && glass.specular > 0.0f, "glass keeps the env map's F0");
    Check(Near(glass.roughness, kGlassRoughness), "glass is a mirror");
    Check(paint.roughness > 0.3f, "the highlight's power would make the windscreen a blur");
    Check(glass.replacesEnvMap, "the reflection replaces the glass's env map");
    for (const GlassStrength strength : {exe, physical}) {
        Check(GlassSurface(0, 200, strength).specular == 0.0f && GlassSurface(0, 200, strength).roughness == 1.0f,
              "glass without an env map or a highlight reflects nothing, as in the executable");
    }
    const Surface shine = GlassSurface(kCarMaterialSpecularity, 0, exe);
    Check(Near(shine.specular * kMaxF0, 0.04f) && Near(shine.roughness, kGlassRoughness) && !shine.replacesEnvMap,
          "a highlight alone: plain glass, F0 0.04");
    Check(Near(GlassSurface(kCarMaterialShineCam, 10, exe).specular, CarSurface(kCarMaterialShineCam, 10, 0.0f).specular),
          "a camera env map: its shininess");

    // ADR 0198: physical glass, F0 0.04 whatever the env map's strength, still a mirror that
    // replaces the env map.
    for (const std::uint32_t flags : {windscreen, std::uint32_t{kCarMaterialShineCam}, std::uint32_t{kCarMaterialSpecularity}}) {
        const Surface real = GlassSurface(flags, 10, physical);
        Check(Near(real.specular * kMaxF0, kGlassF0) && Near(real.roughness, kGlassRoughness),
              "physical glass: F0 0.04, a mirror");
        Check(real.replacesEnvMap == GlassSurface(flags, 10, exe).replacesEnvMap, "the env map is replaced as before");
    }
}

void GlassFresnel() {
    // EnvBRDFApprox for glass (Specular 0.5, roughness 0.05): about 4 % head on, near 1 grazing,
    // rising monotonically.
    const float specular = kGlassF0 / kMaxF0;
    const float head = EnvBrdfApprox(specular, kGlassRoughness, 1.0f);
    const float graze = EnvBrdfApprox(specular, kGlassRoughness, 0.0f);
    Check(head > 0.035f && head < 0.05f, "glass head on: about 4 %");
    Check(graze > 0.85f, "glass at a grazing angle: nearly a mirror (EnvBRDFApprox gives 0.90 at roughness 0.05)");
    float last = graze;
    bool falls = true;
    for (int i = 1; i <= 20; ++i) {
        const float f = EnvBrdfApprox(specular, kGlassRoughness, static_cast<float>(i) / 20.0f);
        falls = falls && f <= last + 1e-6f;
        last = f;
    }
    Check(falls, "the weight falls from grazing to head on");
    Check(Near(EnvBrdfApprox(specular, kGlassRoughness, -0.3f), EnvBrdfApprox(specular, kGlassRoughness, 0.3f)),
          "a back face reflects as its front (|N.V|)");
    Check(EnvBrdfApprox(0.0f, kGlassRoughness, 0.0f) == 0.0f, "Specular 0: no reflection, also at grazing");

    // The blends: nothing is created or lost. With what is behind, C and the reflection all 1,
    // the pixel is 1.
    for (const float alpha : {0.0f, 0.3f, 0.6f, 1.0f}) {
        for (const float f : {0.0f, 0.04f, 0.2f, 0.9f, 1.0f}) {
            const BlendShares real = GlassBlend(alpha, f, GlassStrength::Physical);
            Check(Near(real.reflection + real.colour + real.behind, 1.0f), "premultiplied glass conserves energy");
            Check(Near(real.reflection, f), "premultiplied: the reflection at its full Fresnel weight");
            const BlendShares old = GlassBlend(alpha, f, GlassStrength::Executable);
            Check(old.reflection + old.colour + old.behind <= 1.0f + 1e-5f, "straight blend adds nothing");
            Check(Near(old.reflection, (alpha + (1.0f - alpha) * f) * f), "straight: the opacity scales the reflection");
            Check(Near(old.colour, real.colour) && Near(old.behind, real.behind), "the colour and behind are the same");
        }
    }
    // The faint windscreen of ADR 0197: alpha 0.3 at |N.V| 0.4 (a raked windscreen from the
    // front). Physical glass reflects about twice as strongly though its F0 is half.
    const float oldF = EnvBrdfApprox(1.0f, kGlassRoughness, 0.4f);
    const float newF = EnvBrdfApprox(specular, kGlassRoughness, 0.4f);
    const float oldShare = GlassBlend(0.3f, oldF, GlassStrength::Executable).reflection;
    const float newShare = GlassBlend(0.3f, newF, GlassStrength::Physical).reflection;
    Check(newShare > 1.5f * oldShare, "physical glass reflects visibly more than the executable's strength");
}

void RoadNames() {
    // tools/road_textures.py's table (bug 341, ADR 0189): measured from where the cars drive.
    const auto names = RoadTextureNames();
    Check(names.size() >= 50, "the table has the road textures");
    bool sorted = true;
    bool lower = true;
    for (std::size_t i = 0; i < names.size(); ++i) {
        sorted &= i == 0 || names[i - 1] < names[i];
        for (const char c : names[i]) {
            lower &= !(c >= 'A' && c <= 'Z');
        }
        Check(IsRoadTextureName(names[i]), std::string(names[i]) + " of the table is a road");
    }
    Check(sorted, "the table is sorted and has no duplicates (the lookup is a binary search)");
    Check(lower, "the table is lower case (the lookup lowers the name)");
    // The asphalt of downtown Los Santos (Market, bug 341) and of its crossings, any case.
    for (const char* road : {"snpedtest1", "SNPEDTEST1", "crossing_law", "Crossing_LAW"}) {
        Check(IsRoadTextureName(road), std::string(road) + " is a road");
    }
    // Pavements, kerbs, walls and the grass beside the same roads; no name at all.
    for (const char* other : {"sidewalk4_lae", "sidelatino1_lae", "newpavement", "backstageceiling1_128",
                              "starpave_law", "sjmhoodlawn41", "grass", "tattcolor", ""}) {
        Check(!IsRoadTextureName(other), std::string("'") + other + "' is not a road");
    }
}

}  // namespace

int main() {
    Choice();
    Cars();
    Roads();
    Water();
    Glass();
    GlassFresnel();
    RoadNames();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "reflections: all checks passed\n";
    return 0;
}

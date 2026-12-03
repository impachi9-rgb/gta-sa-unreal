// Ray-traced GI and AO (GlobalIllumination.h, ADR 0196): headless behaviour checks. Not a port of
// the executable, so there is no oracle: these check the choice, the engine variables the host sets
// and the sun's balance under GI.
#include "GlobalIllumination.h"

#include <cmath>
#include <iostream>
#include <map>
#include <string>

using namespace sa::gi;

namespace {

int failures{};

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

std::map<std::string, float> AsMap(const Setup& setup, bool reflections) {
    std::map<std::string, float> values;
    for (const Variable& variable : Variables(setup, reflections)) {
        values[variable.name] = variable.value;
    }
    return values;
}

void Choice() {
    Request request;
    Setup setup = Choose(request);
    Check(setup.gi == Gi::Off && setup.ao == Ao::Off && !setup.UsesRays(), "nothing asked: off");
    Check(setup.giFallback == Fallback::None && setup.aoFallback == Fallback::None, "nothing asked: nothing to log");
    request.sunOn = true;
    request.rayTracingAvailable = true;
    Check(!Choose(request).UsesRays(), "the sun and RT alone ask nothing");

    request.giAsked = true;
    setup = Choose(request);
    Check(setup.gi == Gi::LumenHardware && setup.ao == Ao::Off, "gi alone: Lumen GI, no AO");
    request.aoAsked = true;
    setup = Choose(request);
    Check(setup.gi == Gi::LumenHardware && setup.ao == Ao::LumenShortRange, "gi and ao: Lumen's short-range AO");
    request.giAsked = false;
    setup = Choose(request);
    Check(setup.gi == Gi::Off && setup.ao == Ao::RayTraced && setup.UsesRays(), "ao alone: RTAO");
    Check(setup.giFallback == Fallback::None, "gi not asked: no gi fallback to log");

    request.giAsked = true;
    request.rayTracingAvailable = false;
    setup = Choose(request);
    Check(!setup.UsesRays() && setup.giFallback == Fallback::NoRayTracing && setup.aoFallback == Fallback::NoRayTracing,
          "no RT: both off, both said");
    request.sunOn = false;
    setup = Choose(request);
    Check(setup.giFallback == Fallback::NoSun && setup.aoFallback == Fallback::NoSun, "no sun is reported first");
    request.rayTracingAvailable = true;
    Check(!Choose(request).UsesRays(), "no sun: off wherever the run is");
    Check(std::string(FallbackText(Fallback::NoSun)).find("Sun") != std::string::npos &&
              std::string(FallbackText(Fallback::NoRayTracing)).find("Direct3D 12") != std::string::npos,
          "the fallbacks say what is missing");
}

void EngineVariables() {
    const Setup off;
    const auto defaults = AsMap(off, false);
    // The list never changes, so the "off" setup restores what any setup set.
    Setup gi;
    gi.gi = Gi::LumenHardware;
    Setup giAo = gi;
    giAo.ao = Ao::LumenShortRange;
    Setup rtao;
    rtao.ao = Ao::RayTraced;
    for (const Setup& setup : {gi, giAo, rtao}) {
        for (bool reflections : {false, true}) {
            const auto values = Variables(setup, reflections);
            const auto base = Variables(off, false);
            bool same = values.size() == base.size();
            for (std::size_t i = 0; same && i < values.size(); ++i) {
                same = values[i].name == base[i].name;
            }
            Check(same, "every setup lists the same variables in the same order");
        }
    }
    Check(defaults.at("r.DynamicGlobalIlluminationMethod") == 0.0f, "off: the project's no GI");
    Check(defaults.at("r.Lumen.HardwareRayTracing.LightingMode") == 0.0f, "off: the engine's surface cache mode");
    Check(defaults.at("r.Lumen.ScreenProbeGather.ShortRangeAO") == 1.0f &&
              defaults.at("r.Lumen.ScreenProbeGather.ShortRangeAO.HardwareRayTracing") == 0.0f,
          "off: the engine's short-range AO defaults");
    Check(defaults.at("r.RayTracing.AmbientOcclusion") == -1.0f && defaults.at("r.AmbientOcclusionStaticFraction") == -1.0f,
          "off: RTAO and the static fraction follow the post process (none)");
    Check(defaults.at("r.RayTracing.AmbientOcclusion.SamplesPerPixel") == -1.0f, "off: RTAO's rays follow the post process");
    Check(AsMap(off, true) == defaults, "the reflections alone change nothing here (their host sets r.ReflectionMethod)");

    auto v = AsMap(gi, false);
    Check(v["r.DynamicGlobalIlluminationMethod"] == 1.0f, "gi: Lumen GI");
    Check(v["r.Lumen.ScreenProbeGather.ShortRangeAO"] == 0.0f, "gi without ao: no short-range AO either");
    Check(v["r.RayTracing.AmbientOcclusion"] == -1.0f, "gi: no RTAO");
    Check(v["r.Lumen.HardwareRayTracing.LightingMode"] == 0.0f, "gi without reflections: the surface cache");
    Check(AsMap(gi, true)["r.Lumen.HardwareRayTracing.LightingMode"] == 2.0f,
          "gi with reflections: hit lighting for the reflections, as standalone");

    v = AsMap(giAo, false);
    Check(v["r.Lumen.ScreenProbeGather.ShortRangeAO"] == 1.0f &&
              v["r.Lumen.ScreenProbeGather.ShortRangeAO.HardwareRayTracing"] == 1.0f,
          "gi and ao: short-range AO, hardware traced");
    Check(v["r.RayTracing.AmbientOcclusion"] == -1.0f && v["r.AmbientOcclusionStaticFraction"] == -1.0f,
          "gi and ao: no RTAO (Lumen GI ignores it)");

    v = AsMap(rtao, false);
    Check(v["r.DynamicGlobalIlluminationMethod"] == 0.0f, "ao alone: no GI");
    Check(v["r.RayTracing.AmbientOcclusion"] == 1.0f && v["r.AmbientOcclusionStaticFraction"] == 1.0f,
          "ao alone: RTAO on the whole scene colour");
    Check(v["r.RayTracing.AmbientOcclusion.SamplesPerPixel"] == static_cast<float>(kRtaoSamplesPerPixel) &&
              kRtaoSamplesPerPixel == 4,
          "ao alone: four rays per pixel (ADR 0199)");
    Check(AsMap(giAo, false)["r.RayTracing.AmbientOcclusion.SamplesPerPixel"] == -1.0f, "gi and ao: RTAO's rays untouched");
    Check(v["r.Lumen.ScreenProbeGather.ShortRangeAO.HardwareRayTracing"] == 0.0f, "ao alone: no Lumen AO");
}

void SunBalanceUnderGi() {
    const SunBalance plain = Balance(Gi::Off, 0.4f);
    Check(plain.share == 0.4f && plain.sunScale == 1.0f && plain.sunIndirect == 0.0f,
          "without GI the sun is as before: its share, full intensity, no bounce");
    Check(Balance(Gi::Off, 3.0f).share == 1.0f && Balance(Gi::Off, -1.0f).share == 0.0f, "the share is clamped");
    const SunBalance gi = Balance(Gi::LumenHardware, 0.4f);
    Check(gi.share == kGiShare && gi.sunScale == kGiSunScale && gi.sunIndirect == 1.0f, "GI: the measured balance");
    Check(gi.share > 0.4f && gi.share <= 1.0f, "GI moves more of the colour to the albedo side");
    Check(gi.sunScale > 0.0f && gi.sunScale <= 1.0f, "GI never makes the sun stronger");
    Check(Balance(Gi::LumenHardware, 0.1f).share == kGiShare, "GI's share does not depend on -SaSunShare");
}

}  // namespace

int main() {
    Choice();
    EngineVariables();
    SunBalanceUnderGi();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "gi: all checks passed\n";
    return 0;
}

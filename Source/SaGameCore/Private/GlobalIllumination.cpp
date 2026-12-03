#include "GlobalIllumination.h"

#include <algorithm>

// Ray-traced GI and AO (GlobalIllumination.h). Not a port: a deviation behind two options.
namespace sa::gi {

namespace {
Fallback Missing(const Request& request) {
    if (!request.sunOn) {
        return Fallback::NoSun;
    }
    if (!request.rayTracingAvailable) {
        return Fallback::NoRayTracing;
    }
    return Fallback::None;
}
}  // namespace

Setup Choose(const Request& request) {
    Setup setup;
    const Fallback missing = Missing(request);
    if (request.giAsked) {
        setup.giFallback = missing;
        if (missing == Fallback::None) {
            setup.gi = Gi::LumenHardware;
        }
    }
    if (request.aoAsked) {
        setup.aoFallback = missing;
        if (missing == Fallback::None) {
            setup.ao = setup.gi == Gi::LumenHardware ? Ao::LumenShortRange : Ao::RayTraced;
        }
    }
    return setup;
}

const char* FallbackText(Fallback fallback) {
    switch (fallback) {
    case Fallback::None:
        return "none";
    case Fallback::NoSun:
        return "the sun option is off (they need Sun or Sun RT: only its lit materials take indirect light and occlusion)";
    case Fallback::NoRayTracing:
        return "this run cannot trace rays (a DXR card on Direct3D 12, a package with r.RayTracing=1 and "
               "r.RayTracing.Enable not held at 0)";
    }
    return "unknown";
}

std::vector<Variable> Variables(const Setup& setup, bool reflections) {
    const bool gi = setup.gi == Gi::LumenHardware;
    const bool rtao = setup.ao == Ao::RayTraced;
    const bool lumenAo = setup.ao == Ao::LumenShortRange;
    return {
        // Lumen GI (the project's 0: none). Read into the view's post process every frame
        // (SceneView.cpp, StartFinalPostprocessSettings).
        {"r.DynamicGlobalIlluminationMethod", gi ? 1.0f : 0.0f},
        // With GI the reflections' hits use the surface cache unless asked otherwise: 2 keeps the
        // hit lighting they have standalone (engine default 0).
        {"r.Lumen.HardwareRayTracing.LightingMode", gi && reflections ? 2.0f : 0.0f},
        // Lumen's short-range AO: on with the ao option, off without it (engine default 1; it only
        // runs under Lumen GI), traced against the ray tracing scene (engine default 0: screen space).
        {"r.Lumen.ScreenProbeGather.ShortRangeAO", gi && !lumenAo ? 0.0f : 1.0f},
        {"r.Lumen.ScreenProbeGather.ShortRangeAO.HardwareRayTracing", lumenAo ? 1.0f : 0.0f},
        // RTAO without GI (engine default -1: the post process volume, which has none), applied to
        // the whole scene colour as the static fraction (engine default -1: the post process's 1).
        {"r.RayTracing.AmbientOcclusion", rtao ? 1.0f : -1.0f},
        {"r.AmbientOcclusionStaticFraction", rtao ? 1.0f : -1.0f},
        // RTAO's rays per pixel (engine default -1: the post process volume's 1, grainy; ADR 0198).
        {"r.RayTracing.AmbientOcclusion.SamplesPerPixel", rtao ? static_cast<float>(kRtaoSamplesPerPixel) : -1.0f},
    };
}

SunBalance Balance(Gi gi, float sunShare) {
    SunBalance balance;
    balance.share = std::clamp(sunShare, 0.0f, 1.0f);
    if (gi == Gi::LumenHardware) {
        balance.share = kGiShare;
        balance.sunScale = kGiSunScale;
        balance.sunIndirect = 1.0f;
    }
    return balance;
}

}  // namespace sa::gi

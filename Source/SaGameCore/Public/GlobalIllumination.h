#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <string>
#include <vector>

// Ray-traced global illumination and ambient occlusion of the "Modern" graphics
// (docs/notes/ray-tracing.ru.md stage 3a, ADR 0196). Nothing of it is in the executable: its world
// is lit by the prelight baked into the vertex colours plus the timecycle's ambient, its peds and
// cars by the CPU / vertex-shader lights, and none of it bounces or occludes at run time. Both are
// deliberate deviations behind the "gi" and "ao" options, off by default and under Original.
//
// The host draws them with Unreal's renderer:
//   * gi:  Lumen global illumination, hardware ray traced (Lumen's surface cache for the ray hits;
//          with the ray-traced reflections on, hit lighting for the reflections as before);
//   * ao:  without GI, Unreal's ray-traced ambient occlusion (RTAO) applied as the "static
//          fraction" to the whole scene colour, so it darkens the executable's colour (the lit
//          copies' emissive) as well; with GI, Lumen's own short-range AO, hardware ray traced,
//          which Unreal applies to the indirect light only (with Lumen GI the renderer neither
//          computes RTAO nor applies a static fraction: DiffuseIndirectComposite.usf).
// Both fall only on the sun's lit copies of the materials (tools/ue_lit_materials.py; an unlit
// material takes no indirect light and, with GI, no AO), so both need the "light" option on (Sun
// or Sun RT), and a run that can trace rays.
//
// How GI meets the prelight (ADR 0196, measured with tools/gi_balance.py). A lit copy draws the
// executable's colour C split by the sun's share k: Emissive C (1 - k), BaseColor C k, and the sun
// gives C k back on a level surface in full light. Lumen adds BaseColor x its indirect light, which
// carries the sun's bounce and the emissive's bounce (the prelight seen by its neighbours). Added as
// is, every surface ends up brighter than the executable's colour: the prelight already holds the
// bake's bounce and ambient, so that is double lighting. With GI on, the host therefore moves a
// larger part of C to the albedo side (share kGiShare) and lowers the sun's direct light (scale
// kGiSunScale) so that, averaged over the frame, the surfaces in full sun and the ones in shadow
// keep the brightness they have without GI: the indirect light then only redistributes it (shadows
// lighter where light bounces in, darker in corners and under overhangs, colour bleeding) instead of
// adding to the prelight.
namespace sa::gi {

enum class Gi : std::uint8_t {
    Off,
    LumenHardware,  // Lumen GI, hardware ray traced
};

enum class Ao : std::uint8_t {
    Off,
    RayTraced,        // RTAO, static fraction 1 (the whole scene colour)
    LumenShortRange,  // Lumen's short-range AO, hardware ray traced (the indirect light only)
};

enum class Fallback : std::uint8_t {
    None,
    NoSun,         // asked for, but the sun option is off: no material takes the light
    NoRayTracing,  // asked for, but the run cannot trace rays (D3D11, no DXR, ray tracing held off)
};

struct Request {
    bool giAsked{};              // -SaGlobalIllumination (the "RT" value of the "gi" option)
    bool aoAsked{};              // -SaAmbientOcclusion (the "RT" value of the "ao" option)
    bool sunOn{};                // the "light" option is Sun or Sun RT (SaSunLight::IsOn)
    bool rayTracingAvailable{};  // the run can trace rays and r.RayTracing.Enable could be set
};

struct Setup {
    Gi gi{Gi::Off};
    Ao ao{Ao::Off};
    Fallback giFallback{Fallback::None};
    Fallback aoFallback{Fallback::None};

    bool UsesRays() const { return gi != Gi::Off || ao != Ao::Off; }
};

// Off unless asked for, with the sun on and ray tracing available; the first missing condition is
// the fallback the host logs once (the sun first, wherever the run is). AO picks Lumen's short-range
// AO when GI runs, RTAO otherwise.
SA_CORE_API Setup Choose(const Request& request);
SA_CORE_API const char* FallbackText(Fallback fallback);

// One console variable the host sets at the game's override level, with its value for a setup.
// Every setup gives the same list in the same order; the setup with nothing on gives each one the
// project's or the engine's default, so switching the options off restores every variable an
// earlier setup set (the host never reads and remembers a value).
struct Variable {
    std::string name;
    float value{};
};

// `reflections`: the ray-traced reflections run as well (ADR 0184). With Lumen GI their ray hits
// keep Unreal's hit lighting (standalone reflections force it; with GI it follows
// r.Lumen.HardwareRayTracing.LightingMode, whose default is the surface cache).
SA_CORE_API std::vector<Variable> Variables(const Setup& setup, bool reflections);

// RTAO's rays per pixel (ADR 0198). One ray (the engine's default) leaves a grain on the ground
// that Unreal's AO denoiser does not remove; measured at Grove Street 12:00, 1440p with
// tools/ao_grain.ps1 (the frames' fine detail beyond the AO-off frame's, display bytes): 1 ray
// +0.53, 2 rays +0.39, 4 rays -0.21 (none); 16 samples of the denoiser's history filter instead
// changed nothing (+0.53). The AO's mean darkening is the same at every count (4.4 %).
constexpr std::int32_t kRtaoSamplesPerPixel = 4;

// The sun with GI (see the top of the file): the lit share of the executable's colour and the
// scale of the sun's direct light. Without GI: the sun's own share and 1, nothing changes.
struct SunBalance {
    float share{};
    float sunScale{1.0f};
    float sunIndirect{};  // the sun light's IndirectLightingIntensity: its bounce feeds Lumen GI
};
// Measured at Grove Street, 12:00 and 23:00, clear (ADR 0196, tools/gi_balance.py): the sun scale
// splits the difference between noon (0.9 keeps the lit surfaces) and night (1.0: GI adds little).
constexpr float kGiShare = 0.42f;
constexpr float kGiSunScale = 0.97f;
SA_CORE_API SunBalance Balance(Gi gi, float sunShare);

}  // namespace sa::gi

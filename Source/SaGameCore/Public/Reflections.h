#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <span>
#include <string_view>

// Ray-traced reflections of the "Modern" graphics (docs/notes/ray-tracing.ru.md stage 2, ADR 0184).
// Nothing of it is in the executable: on PC its only reflections are the cars' env map
// (CCustomCarEnvMapPipeline, CarEnvMap.h) and the water's own reflected pass. This is a deliberate
// deviation behind the "reflections" option, off by default and under the Original mode.
//
// The host draws them with Unreal's Lumen reflections, hardware ray traced with hit lighting and
// without Lumen's global illumination ("standalone"). Only the sun's lit copies of the materials
// take reflections (an unlit material has no specular), so the option needs the "light" option on
// (Sun or Sun RT), and a run that can trace rays.
//
// SA's data has no roughness or specular. The values below come from what the executable has for
// the same surfaces, and each mapping is a choice of this deviation, written down here and in the
// ADR:
//   * a car material with an env map or a highlight (CarEnvMapMaterialFlags) reflects with the
//     strength of its env map at normal incidence, and its own env map is then not drawn (the
//     reflection replaces it, never both);
//   * a road reflects when the roads are wet (CWeather::WetRoads), as a water film: dry roads do
//     not reflect at all;
//   * car glass and the water reflect through their lit translucent copies (stage 3b, below).
namespace sa::reflections {

enum class Mode : std::uint8_t {
    Off,
    RayTraced,  // Lumen hardware ray-traced reflections, hit lighting, no Lumen GI
};

enum class Fallback : std::uint8_t {
    None,
    NoSun,         // asked for, but the sun option is off: no material takes the light
    NoRayTracing,  // asked for, but the run cannot trace rays (D3D11, no DXR, ray tracing held off)
};

struct Request {
    bool asked{};                // -SaReflections (the "RT" value of the "reflections" option)
    bool sunOn{};                // the "light" option is Sun or Sun RT (SaSunLight::IsOn)
    bool rayTracingAvailable{};  // the run can trace rays and r.RayTracing.Enable could be set
};

struct Setup {
    Mode mode{Mode::Off};
    Fallback fallback{Fallback::None};
};

// Off unless asked for, with the sun on and ray tracing available; the first missing condition
// is the fallback the host logs once. The sun is checked first: without it there is nothing to
// reflect on, wherever the run is.
SA_CORE_API Setup Choose(const Request& request);
SA_CORE_API const char* FallbackText(Fallback fallback);

// Unreal's default-lit inputs of a surface: Specular (0..1, F0 = 0.08 x Specular for a dielectric)
// and Roughness (0..1). Specular 0 takes no reflection; that is every surface's value with the
// option off, and the value the lit copies had before this stage.
struct Surface {
    float specular{};
    float roughness{1.0f};
    bool replacesEnvMap{};  // the car material's own env map is not drawn (no double reflection)
};

// The F0 of a reflection that matches the executable's env map strength at normal incidence: the
// camera env map adds env x shininess (TFACTOR = shininess / 255 x specIntensity at 1), so
// Specular = shininess / 0.08, clamped. Car paint is a dielectric: F0 is at most 0.08.
constexpr float kMaxF0 = 0.08f;
// Roughness of a car material with a reflection but no highlight: the env map is a 128 px sky,
// sharp enough to read; 0.2 keeps it a clear mirror and within Lumen's traced range.
constexpr float kCarEnvRoughness = 0.2f;
// Lumen traces reflections only below r.Lumen.Reflections.MaxRoughnessToTrace (0.4); rougher
// pixels take no traced reflection and, without Lumen GI or a sky light, none at all. A car's
// mapped roughness is clamped under it, so every car material that reflects in the executable
// reflects here.
constexpr float kMaxTracedRoughness = 0.38f;
constexpr float kMinRoughness = 0.05f;

// A car material (CarEnvMap.h): flags of CarEnvMapMaterialFlags, the plugin's shininess byte, and
// RpMaterial's specularity. The highlight's Phong power (specularity x 100, 0x5D9900) gives the
// roughness through the usual Phong-to-microfacet match, alpha = sqrt(2 / (power + 2)),
// roughness = sqrt(alpha), clamped to [kMinRoughness, kMaxTracedRoughness].
SA_CORE_API Surface CarSurface(std::uint32_t materialFlags, std::uint8_t shininess, float specularity);

// The wet roads (CWeather::WetRoads, 0..1): a film of water. Specular 0.25 (water's F0 0.02) times
// the wetness; roughness from 0.38 when barely wet down to 0.08 when soaked. Dry: no reflection.
constexpr float kWaterSpecular = 0.25f;
constexpr float kWetRoughnessDamp = 0.38f;
constexpr float kWetRoughnessSoaked = 0.08f;
SA_CORE_API Surface WetRoadSurface(float wetRoads);

// Stage 3b (ADR 0197): the blended surfaces, drawn with Lumen's front-layer translucency
// reflections on a lit translucent copy of their material (the host's choice; nothing changes
// with the option off).
//   * Car glass and the other blended car materials (M_GtaCarVertex_Alpha) take GlassSurface: the
//     F0 of CarSurface (the same env map flags and strength in the executable) on a smooth surface.
//     The highlight's power is not the glass's roughness: a windscreen's specularity 0.25 maps to
//     0.52, clamped to 0.38, where Lumen's reflection is a dim blur (EnvBRDF's grazing weight at
//     most 0.29 there, against 0.74 for a mirror); the frames of the windscreen showed no sky even
//     at a grazing angle (ADR 0197). The lit copy reweights the blend by the reflection's share
//     (tools/ue_rt_translucent_materials.py), so the opacity does not hide it.
//   * The water (CWaterLevel::RenderWater, water.ru.md): the executable on PC reflects nothing
//     there (waterclear256 times the vertex colour, blended). A water surface, F0 0.02 (Specular
//     kWaterSpecular) and nearly a mirror: the mesh's normals are flat (the waves move the
//     vertices only), so the roughness stands for the ripples the texture draws.
constexpr float kWaterRoughness = 0.08f;
SA_CORE_API Surface WaterSurface();
// Glass is a polished sheet: a mirror within Lumen's traced range (kMinRoughness).
constexpr float kGlassRoughness = kMinRoughness;
// How strongly car glass reflects (ADR 0198).
//   * Physical (the default of the reflections): glass's own Fresnel, F0 0.04 (n = 1.5) at normal
//     incidence rising to about 1 at grazing angles, the reflection at its full weight F. The lit
//     copy blends premultiplied (M_GtaCarVertex_Alpha_Fresnel_Lit, BLEND_AlphaComposite), so the
//     glass's opacity no longer scales the reflection down (GlassReflectionWeight).
//   * Executable (-SaReflectionsGlassExe): the env map's strength of CarSurface on the straight
//     translucent copy M_GtaCarVertex_Alpha_Lit, whose blend scales the reflection by the opacity
//     A' as the executable's blend scaled its env map (ADR 0197): faint (bug of the RT pass).
// Which blended car materials reflect is the executable's either way: those with an env map or a
// highlight; the others reflect nothing, as in the executable.
enum class GlassStrength : std::uint8_t { Physical, Executable };
constexpr float kGlassF0 = 0.04f;
SA_CORE_API Surface GlassSurface(std::uint32_t materialFlags, std::uint8_t shininess, GlassStrength strength);

// The weight of the reflection the engine adds for these Specular and Roughness at this angle
// (|N.V|): UE's EnvBRDFApprox (BRDF.ush) with F0 = 0.08 x Specular and F90 = saturate(50 F0), the
// F the lit translucent copies compute (tools/ue_rt_translucent_materials.py, FRESNEL_SHADER).
SA_CORE_API float EnvBrdfApprox(float specular, float roughness, float nDotV);
// A lit translucent copy draws C (the executable's colour) at opacity A over what is behind it,
// with the reflection's share F: opacity A' = A + (1 - A) F, colour C (1 - F) A / A' (ADR 0197).
// The share of the reflection in the final pixel:
//   * premultiplied (GlassStrength::Physical, BLEND_AlphaComposite): F;
//   * straight (GlassStrength::Executable and the water, BLEND_Translucent): A' F, the opacity
//     scaling the reflection with the colour.
// And what is behind keeps (1 - A') in both, C keeps (1 - F) A: nothing is added twice.
struct BlendShares {
    float reflection{};
    float colour{};
    float behind{};
};
SA_CORE_API BlendShares GlassBlend(float alpha, float fresnel, GlassStrength strength);

// The glass pixel composed in linear light (ADR 0200, the default of the reflections). The port's
// scene colour holds display-encoded values (tools/ue_display_space.py: sRGB, decoded only by
// M_GtaDisplayDecode before the tonemapper), and so does the reflection Lumen traces (the hit
// materials' emissive is encoded the same way). Weighting the reflection by F in those values
// (GlassBlend) adds a sky of 190/255 at F 0.07 as 13/255; the same light added in linear light
// adds several times that, as on real glass. The copy M_GtaCarVertex_Alpha_Linear_Lit samples the
// front-layer reflection itself and writes
//     T = encode(F decode(R) + (1 - F) decode(lerp(B, C, A)))
// where lerp(B, C, A) is the executable's blend of the glass's colour over what is behind it, kept
// in display values as the executable does (the tint stays the executable's; only the reflection's
// share is light). It keeps the premultiplied opacity A' = A + (1 - A) F, so it writes
// T - B (1 - A') and the engine's blend adds the B (1 - A') back. Per channel, values 0..1 and over.
// encode/decode are sRGB (IEC 61966-2-1), the scene's encoding; the menu brightness
// (M_GtaDisplayDecode's exponent) is a display ramp applied after, as CGamma's in the executable.
SA_CORE_API float DisplayToLinear(float encoded);
SA_CORE_API float LinearToDisplay(float linear);
struct LinearGlassPixel {
    float target{};    // T, the pixel the glass leaves over B
    float emissive{};  // what the copy writes: T - B (1 - A')
    float opacity{};   // A'
};
SA_CORE_API LinearGlassPixel GlassLinear(float behind, float colour, float alpha, float fresnel, float reflection);

// Whether a world texture is a road surface (asphalt, crossings, junctions, freeways), by its name
// in the game's TXDs, case-insensitive. SA has no road flag on a material and its names do not say
// it (the asphalt of most of Los Santos is "snpedtest1"; bug 341: the name rule of ADR 0184 missed
// it). The names come from tools/road_textures.py, which measures where the cars drive: a texture
// whose upward area lies on the carriageways of the car path links (nodes*.dat, lanes x 5.4 m)
// over a paved collision surface (data/surfinfo.dat: DEFAULT, TARMAC*, PAVEMENT*, concrete,
// painted ground), for a quarter of its area and at least 100 m2 (ADR 0189). LOD models have no
// collision and are not measured: a far LOD road stays dry.
SA_CORE_API bool IsRoadTextureName(std::string_view name);
// The table itself (lower case, sorted), for the checks.
SA_CORE_API std::span<const std::string_view> RoadTextureNames();

}  // namespace sa::reflections

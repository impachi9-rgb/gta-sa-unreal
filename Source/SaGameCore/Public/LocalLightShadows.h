#pragma once

#include "SaCoreExport.h"
#include "PointLights.h"

#include <array>
#include <cstdint>

// Ray-traced shadows of local lights, a "Modern" graphics option (docs/notes/ray-tracing.ru.md
// stage 3b, ADR 0197). Nothing of it is in the executable: CPointLights (PointLights.h) lights only
// the peds, vehicles and objects drawn after it, per vertex, through extra directional lights and
// CPhysical::m_fDynamicLighting; nothing it lights casts a shadow, and the street lamps and
// headlights never light the world's buildings or roads (the headlights' pools on the road are
// CShadows' light textures, drawn on their own). This is a deliberate deviation behind the
// "localshadows" option, off by default and under the Original mode.
//
// The host turns the step's CPointLights list into a bounded set of Unreal local lights with
// hardware ray-traced shadows: a point light for kPointLight (lamps, fires, explosions), a spot
// light for kDirectional (headlights, brake lights). They light the sun's lit copies of the
// materials (SaSunLight.h): the copies' BaseColor is the executable's colour times the sun's share,
// so the option needs the "light" option on, like the reflections, and a run that can trace rays.
//
// Each mapping below is a choice of this deviation, from the executable's own values:
//   * the light's colour is CPointLights' (already faded with the distance to the camera by
//     CPointLights::AddLight); its strength in Unreal (unitless, no inverse-square falloff) is
//     pi x kIntensity, so a surface facing a light at full strength takes BaseColor x colour, as
//     the sun's normalisation does (SunLight.h);
//   * the falloff over the light's range is GenerateLightsAffectingObject's for the extra
//     directional light (full within half the range, linear to zero at the range) fitted with
//     Unreal's (1 - (d / r)^2)^e: e = kFalloffExponent;
//   * a kDirectional light turns away from what is behind it (max(2 x (cos - 0.5), 0) in
//     GenerateLightsAffectingObject): a spot light with the outer cone at 60 degrees (cos 0.5) and
//     the inner at 0 (Unreal squares the cone's linear mask);
//   * a headlight's light is at the car's centre in the executable (CVehicle::DoVehicleLights,
//     0x6E2753: the matrix position, 20 m ahead); a ray-traced shadow from there would be the
//     car's own body. The Unreal light of a kDirectional light that belongs to no entity (the
//     headlights; the brake lights belong to their car and already sit 4 m behind it) moves
//     Budget::headlightOffsetMetres along its axis, past the front of a car. A longer vehicle
//     (a bus) still shadows its own headlights in part;
//   * anti-lights (kAntiLight, darkening) and the fog-only types have no Unreal counterpart and
//     are left out.
namespace sa::localshadows {

enum class Mode : std::uint8_t {
    Off,
    RayTraced,  // Unreal point and spot lights with hardware ray-traced shadows
};

enum class Fallback : std::uint8_t {
    None,
    NoSun,         // asked for, but the sun option is off: no material takes a light
    NoRayTracing,  // asked for, but the run cannot trace rays (D3D11, no DXR, ray tracing held off)
};

struct Request {
    bool asked{};                // -SaLocalShadows (the "RT" value of the "localshadows" option)
    bool sunOn{};                // the "light" option is Sun or Sun RT
    bool rayTracingAvailable{};  // the run can trace rays and r.RayTracing.Enable could be set
};

struct Setup {
    Mode mode{Mode::Off};
    Fallback fallback{Fallback::None};
};

// Off unless asked for, with the sun on and ray tracing available; the first missing condition is
// the fallback the host logs once (the sun first, as for the reflections).
SA_CORE_API Setup Choose(const Request& request);
SA_CORE_API const char* FallbackText(Fallback fallback);

// The cost's bound: at most maxLights lights, each lighting a volume within radiusMetres of the
// camera. A ray-traced local light costs one shadow ray per pixel it lights, so both bound the
// cost whatever the scene holds (CPointLights keeps up to 32 lights within their range + 15 m).
constexpr std::int32_t kMaxLights = 16;           // the most a budget may ask for
constexpr std::int32_t kDefaultMaxLights = 8;
constexpr float kDefaultRadiusMetres = 60.0f;
constexpr float kMaxRadiusMetres = 200.0f;
constexpr float kDefaultHeadlightOffsetMetres = 3.0f;  // past an ordinary car's half length (Infernus 2.4 m)
struct Budget {
    std::int32_t maxLights{kDefaultMaxLights};
    float radiusMetres{kDefaultRadiusMetres};
    float headlightOffsetMetres{kDefaultHeadlightOffsetMetres};
};
// A budget from the run's switches, clamped to [0, kMaxLights] lights and [0, kMaxRadiusMetres].
SA_CORE_API Budget ClampBudget(std::int32_t maxLights, float radiusMetres);

constexpr float kIntensity = 1.0f;          // x pi in the host: BaseColor x colour at full strength

// The strength that gives a ped or a vehicle the light the executable gives it (ADR 0199). The
// executable lights an entity with the extra directional light per vertex, unscaled by anything:
// the vertex colour gains colour x falloff x facing on top of the ambient, so the texel gains
// albedo x colour x falloff x facing. The lit copies draw BaseColor = C x share, where C is the
// executable's colour of the entity: albedo x its RenderWare lighting, at night mostly the ambient
// A of SetLightColoursForPedsCarsAndObjects. An Unreal light of strength pi x s adds
// BaseColor x colour x falloff x facing x s = albedo x A x share x s x colour x ...; s = 1 /
// (share x A) would give back the executable's term if C were albedo x A alone. It is not: the
// drawn C of a ped carries more than the ambient (measured, below), so s = kEntityMatch /
// (share x A), kEntityMatch measured. A is the mean of the ambient's channels (the light has one
// strength); it is floored at kMinimumAmbientLevel so a black ambient does not make the light
// unbounded. share 0 (the sun off) gives 0: no lit copy takes the light.
//
// Measured with tools/local_light_calibration.ps1 -Headlight (CJ 5, 8 and 11 m in front of an
// Admiral's headlights, Grove Street 23:00, the light the executable's per-vertex lighting adds
// against the Unreal light's, display bytes; ADR 0199): with s = 1 the Unreal light was 0.179,
// 0.185 and 0.182 of the executable's (the same at every distance: the falloff fits), at ambient
// 0.162/0.154/0.113 (A 0.143) and share 0.40: s = 5.5 would match, kEntityMatch = 5.5 x 0.40 x
// 0.143 = 0.315. With that (x5.51) the Unreal light was 0.73, 0.85 and 0.88 of the executable's
// (the frame's bytes respond a little less than linearly): its own match, x1.22 on average, gives
// kEntityMatch = 0.385 (x6.7 in that scene).
constexpr float kEntityMatch = 0.385f;
constexpr float kMinimumAmbientLevel = 0.05f;
SA_CORE_API float EntityMatchScale(float ambientRed, float ambientGreen, float ambientBlue, float share);
constexpr float kFalloffExponent = 0.74f;   // least squares of min(1, 2 (1 - x)) by (1 - x^2)^e, x in (0, 1)
constexpr float kSpotOuterDegrees = 60.0f;  // GenerateLightsAffectingObject's facing reaches 0 at cos 0.5
constexpr float kSpotInnerDegrees = 0.0f;

// One Unreal light of the set, in GTA coordinates (metres; the host mirrors y).
struct LocalLight {
    Vector3 position{};
    Vector3 direction{};    // a spot light's axis (unit), zero for a point light
    float radiusMetres{};   // the attenuation radius: CPointLights' range
    float red{}, green{}, blue{};
    bool spot{};
    std::int32_t affected{-1};  // the entity the light belongs to (CPointLights' m_pEntity), -1 none
    std::uint8_t type{};        // CPointLights' type
    std::int32_t listIndex{};   // its index in the step's list (a stable order for equal keys)
};

struct Selection {
    std::array<LocalLight, kMaxLights> lights{};
    std::int32_t count{};
    std::int32_t candidates{};  // lights of the list that could be drawn (type, colour, direction)
    std::int32_t outOfRadius{}; // candidates whose lit volume is beyond the budget's radius
};

// The lights the host draws this step: the list's point and directional lights with a colour
// (a headlight moved by the budget's offset),
// whose lit sphere comes within the budget's radius of the camera, nearest first (the distance
// from the camera to the sphere: max(0, distance - range); ties by the brightest channel, then
// by list order), at most the budget's count.
SA_CORE_API Selection Select(const pointlights::PointLights& list, const Vector3& camera, const Budget& budget);

// The light of the previous step a light of this step continues (for the drawn frame's
// interpolation between steps): the same type and owner within kMatchMetres, nearest first; -1
// when none (the light then appears where it is).
constexpr float kMatchMetres = 5.0f;
SA_CORE_API std::int32_t Match(const Selection& previous, const LocalLight& light);

// No double light (ADR 0199): the list the executable's per-vertex lighting of peds, vehicles and
// objects (GenerateLightsAffectingObject) reads while the option draws: the step's list without
// the lights of the selection, the others (lights beyond the budget, anti-lights, fog-only
// entries) in their order. A drawn light then lights an entity once, as the Unreal light with its
// shadow, instead of twice. An empty selection gives the list unchanged.
SA_CORE_API pointlights::PointLights WithoutDrawn(const pointlights::PointLights& list, const Selection& selection);

}  // namespace sa::localshadows
